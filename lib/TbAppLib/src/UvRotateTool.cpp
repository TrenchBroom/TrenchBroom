/*
 Copyright (C) 2010 Kristian Duske

 This file is part of TrenchBroom.

 TrenchBroom is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 TrenchBroom is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with TrenchBroom. If not, see <http://www.gnu.org/licenses/>.
 */

#include "ui/UvRotateTool.h"

#include "base/PreferenceManager.h"
#include "gl/ActiveShader.h"
#include "gl/OrthographicCamera.h"
#include "gl/Shaders.h"
#include "gl/VboManager.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushGeometry.h"
#include "mdl/Hit.h"
#include "mdl/HitFilter.h"
#include "mdl/Map.h"
#include "mdl/Map_Brushes.h"
#include "mdl/PickResult.h"
#include "mdl/TransactionScope.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "prefs/Preferences.h"
#include "render/Circle.h"
#include "render/RenderBatch.h"
#include "render/RenderContext.h"
#include "render/Renderable.h"
#include "render/Transformation.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"
#include "kd/optional_utils.h"

#include "vm/intersection.h"
#include "vm/mat.h"
#include "vm/mat_ext.h"
#include "vm/vec.h"

#include <optional>

namespace tb::ui
{
namespace
{

constexpr auto CenterHandleRadius = 2.5;
constexpr auto RotateHandleRadius = 32.0;
constexpr auto RotateHandleWidth = 5.0;

float measureAngle(
  const UvViewState& state, const BrushFaceUvAdapter& adapter, const vm::vec2f& point)
{
  const auto origin = originInViewCoords(state, adapter);
  return vm::mod(adapter.face()->measureUvAngle(origin, point), 360.0f);
}

float snapAngle(
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const float angle,
  const float distToOrigin)
{
  const float angles[] = {
    vm::mod(angle + 0.0f, 360.0f),
    vm::mod(angle + 90.0f, 360.0f),
    vm::mod(angle + 180.0f, 360.0f),
    vm::mod(angle + 270.0f, 360.0f),
  };
  auto minDelta = std::numeric_limits<float>::max();

  const auto toFace =
    adapter.face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
  for (const auto* edge : adapter.face()->edges())
  {
    const auto startInFaceCoords = vm::vec2f{toFace * edge->firstVertex()->position()};
    const auto endInFaceCoords = vm::vec2f{toFace * edge->secondVertex()->position()};
    const auto edgeAngle =
      vm::mod(adapter.face()->measureUvAngle(startInFaceCoords, endInFaceCoords), 360.0f);

    for (size_t i = 0; i < 4; ++i)
    {
      if (std::abs(angles[i] - edgeAngle) < std::abs(minDelta))
      {
        minDelta = angles[i] - edgeAngle;
      }
    }
  }

  // These constants and the use of POW don't have a rational -- they were just determined
  // by trial and error.
  const auto threshold = 150.0f / std::pow(distToOrigin, 0.8f) / state.camera.zoom();
  if (std::abs(minDelta) < threshold)
  {
    return angle - minDelta;
  }
  return angle;
}

render::Circle makeCircle(
  const UvViewState& state, const float radius, const size_t segments, const bool fill)
{
  const auto zoom = state.camera.zoom();
  return render::Circle{radius / zoom, segments, fill};
}

class Render : public render::DirectRenderable
{
private:
  const UvViewState& m_state;
  const BrushFaceUvAdapter& m_adapter;
  bool m_highlight;
  render::Circle m_center;
  render::Circle m_outer;

public:
  Render(
    const UvViewState& state,
    const BrushFaceUvAdapter& adapter,
    const float centerRadius,
    const float outerRadius,
    const bool highlight)
    : m_state{state}
    , m_adapter{adapter}
    , m_highlight{highlight}
    , m_center{makeCircle(state, centerRadius, 10, true)}
    , m_outer{makeCircle(state, outerRadius, 32, false)}
  {
  }

  void prepare(gl::Gl& gl, gl::VboManager& vboManager) override
  {
    m_center.prepare(gl, vboManager);
    m_outer.prepare(gl, vboManager);
  }

  void render(render::RenderContext& renderContext) override
  {
    auto& gl = renderContext.gl();

    const auto fromFace =
      m_adapter.face()->fromUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});

    const auto& boundary = m_adapter.face()->boundary();
    const auto toPlane = vm::plane_projection_matrix(boundary.distance, boundary.normal);
    const auto fromPlane = vm::invert(toPlane);

    const auto originPosition =
      toPlane * fromFace * vm::vec3d{originInViewCoords(m_state, m_adapter)};
    const auto faceCenterPosition = toPlane * m_adapter.face()->boundsCenter();

    const auto& handleColor = pref(Preferences::HandleColor);
    const auto& highlightColor = pref(Preferences::SelectedHandleColor);

    auto shader = gl::ActiveShader{
      gl, renderContext.shaderManager(), gl::Shaders::VaryingPUniformCShader};
    const auto toWorldTransform = render::MultiplyModelMatrix{
      renderContext.transformation(), vm::mat4x4f{*fromPlane}};
    {
      const auto translation = vm::translation_matrix(vm::vec3d{originPosition});
      const auto centerTransform = render::MultiplyModelMatrix{
        renderContext.transformation(), vm::mat4x4f{translation}};
      shader.set("Color", m_highlight ? highlightColor.to<RgbaF>() : handleColor);
      m_outer.render(gl, shader.program());
    }

    {
      const auto translation = vm::translation_matrix(vm::vec3d{faceCenterPosition});
      const auto centerTransform = render::MultiplyModelMatrix{
        renderContext.transformation(), vm::mat4x4f{translation}};
      shader.set("Color", highlightColor);
      m_center.render(gl, shader.program());
    }
  }
};

class UvRotateDragTracker : public GestureTracker
{
private:
  mdl::Map& m_map;
  const UvViewState& m_state;
  const BrushFaceUvAdapter& m_adapter;
  float m_initialAngle;

public:
  UvRotateDragTracker(
    mdl::Map& map,
    const UvViewState& state,
    const BrushFaceUvAdapter& adapter,
    const float initialAngle)
    : m_map{map}
    , m_state{state}
    , m_adapter{adapter}
    , m_initialAngle{initialAngle}
  {
    m_map.startTransaction("Rotate UV", mdl::TransactionScope::LongRunning);
  }

  bool update(const InputState& inputState) override
  {
    contract_pre(m_adapter.valid());

    const auto& boundary = m_adapter.face()->boundary();
    const auto& pickRay = inputState.pickRay();
    const auto curPointDistance = vm::intersect_ray_plane(pickRay, boundary);
    const auto curPoint = vm::point_at_distance(pickRay, *curPointDistance);
    const auto distToOrigin = vm::length(curPoint - m_state.origin);

    const auto toFaceOld =
      m_adapter.face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
    const auto toWorld =
      m_adapter.face()->fromUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});

    const auto curPointInFaceCoords = vm::vec2f{toFaceOld * curPoint};
    const auto curAngle = measureAngle(m_state, m_adapter, curPointInFaceCoords);

    const auto angle = curAngle - m_initialAngle;
    const auto snappedAngle = vm::correct(
      !inputState.modifierKeysDown(ModifierKeys::CtrlCmd)
        ? snapAngle(m_state, m_adapter, angle, float(distToOrigin))
        : angle,
      4,
      0.0f);

    const auto oldCenterInFaceCoords = originInViewCoords(m_state, m_adapter);
    const auto oldCenterInWorldCoords = toWorld * vm::vec3d{oldCenterInFaceCoords};

    setBrushFaceAttributes(m_map, {.rotation = mdl::SetValue{snappedAngle}});

    // Correct the offsets.
    const auto toFaceNew =
      m_adapter.face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
    const auto newCenterInFaceCoords = vm::vec2f{toFaceNew * oldCenterInWorldCoords};

    const auto delta = (oldCenterInFaceCoords - newCenterInFaceCoords)
                       / m_adapter.face()->uvAttributes().scale;
    const auto newOffset =
      vm::correct(m_adapter.face()->uvAttributes().offset + delta, 4, 0.0f);

    setBrushFaceAttributes(
      m_map,
      {
        .xOffset = mdl::SetValue{newOffset.x()},
        .yOffset = mdl::SetValue{newOffset.y()},
      });

    return true;
  }

  void end(const InputState&) override { m_map.commitTransaction(); }

  void cancel() override { m_map.cancelTransaction(); }

  void render(const InputState&, render::RenderContext&, render::RenderBatch& renderBatch)
    const override
  {
    renderBatch.addOneShot(std::make_unique<Render>(
      m_state, m_adapter, float(CenterHandleRadius), float(RotateHandleRadius), true));
  }
};

std::optional<vm::vec2f> hitPointInFaceCoords(
  const BrushFaceUvAdapter& adapter, const InputState& inputState)
{
  using namespace mdl::HitFilters;

  const auto toFace =
    adapter.face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});

  const auto& angleHandleHit =
    inputState.pickResult().first(type(UvRotateTool::AngleHandleHitType));
  if (angleHandleHit.isMatch())
  {
    return vm::vec2f{toFace * angleHandleHit.hitPoint()};
  }

  if (inputState.modifierKeysPressed(ModifierKeys::CtrlCmd))
  {
    // If Ctrl is pressed, allow starting the drag anywhere, not just on the handle
    const auto& boundary = adapter.face()->boundary();
    const auto& pickRay = inputState.pickRay();
    return vm::intersect_ray_plane(pickRay, boundary)
           | kdl::optional_transform([&](const auto distanceToFace) {
               const auto hitPoint = vm::point_at_distance(pickRay, distanceToFace);
               return vm::vec2f{toFace * hitPoint};
             });
  }

  return std::nullopt;
}

std::optional<float> computeInitialAngle(
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const InputState& inputState)
{
  return hitPointInFaceCoords(adapter, inputState)
         | kdl::optional_transform([&](const auto& point) {
             return measureAngle(state, adapter, point)
                    - adapter.face()->uvAttributes().rotation;
           });
}

} // namespace

const mdl::HitType::Type UvRotateTool::AngleHandleHitType = mdl::HitType::freeType();

UvRotateTool::UvRotateTool(
  MapDocument& document, const UvViewState& state, const BrushFaceUvAdapter& adapter)
  : ToolController{}
  , Tool{true}
  , m_document{document}
  , m_state{state}
  , m_adapter{adapter}
{
}

Tool& UvRotateTool::tool()
{
  return *this;
}

const Tool& UvRotateTool::tool() const
{
  return *this;
}

void UvRotateTool::pick(const InputState& inputState, mdl::PickResult& pickResult)
{
  if (!m_adapter.valid())
  {
    return;
  }

  const auto& boundary = m_adapter.face()->boundary();

  const auto& pickRay = inputState.pickRay();
  if (const auto distanceToFace = vm::intersect_ray_plane(pickRay, boundary))
  {
    const auto hitPoint = vm::point_at_distance(pickRay, *distanceToFace);

    const auto fromFace =
      m_adapter.face()->fromUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
    const auto toPlane = vm::plane_projection_matrix(boundary.distance, boundary.normal);

    const auto originOnPlane =
      toPlane * fromFace * vm::vec3d{originInViewCoords(m_state, m_adapter)};
    const auto hitPointOnPlane = toPlane * hitPoint;

    const auto zoom = double(m_state.camera.zoom());
    const auto error =
      vm::abs(RotateHandleRadius / zoom - vm::distance(hitPointOnPlane, originOnPlane));
    if (error <= RotateHandleWidth / zoom)
    {
      pickResult.addHit(
        mdl::Hit{AngleHandleHitType, *distanceToFace, hitPoint, 0, error});
    }
  }
}

std::unique_ptr<GestureTracker> UvRotateTool::doAcceptMouseDrag(
  const InputState& inputState)
{
  contract_pre(m_adapter.valid());

  if (
    !(inputState.modifierKeysPressed(ModifierKeys::None)
      || inputState.modifierKeysPressed(ModifierKeys::CtrlCmd))
    || !inputState.mouseButtonsPressed(MouseButtons::Left))
  {
    return nullptr;
  }

  if (!m_adapter.face()->uvAttributes().valid())
  {
    return nullptr;
  }

  const auto initialAngle = computeInitialAngle(m_state, m_adapter, inputState);
  if (!initialAngle)
  {
    return nullptr;
  }

  return std::make_unique<UvRotateDragTracker>(
    m_document.map(), m_state, m_adapter, *initialAngle);
}

void UvRotateTool::render(
  const InputState& inputState, render::RenderContext&, render::RenderBatch& renderBatch)
{
  using namespace mdl::HitFilters;

  if (
    inputState.anyToolDragging() || !m_adapter.valid()
    || !m_adapter.face()->uvAttributes().valid())
  {
    return;
  }

  const auto highlight =
    inputState.modifierKeysPressed(ModifierKeys::CtrlCmd)
    || inputState.pickResult().first(type(AngleHandleHitType)).isMatch();
  renderBatch.addOneShot(std::make_unique<Render>(
    m_state, m_adapter, float(CenterHandleRadius), float(RotateHandleRadius), highlight));
}

bool UvRotateTool::cancel()
{
  return false;
}

} // namespace tb::ui
