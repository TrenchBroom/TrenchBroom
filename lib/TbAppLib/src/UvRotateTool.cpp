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
#include "mdl/Hit.h"
#include "mdl/HitFilter.h"
#include "mdl/Map.h"
#include "mdl/PickResult.h"
#include "mdl/TransactionScope.h"
#include "prefs/Preferences.h"
#include "render/Circle.h"
#include "render/RenderBatch.h"
#include "render/RenderContext.h"
#include "render/Renderable.h"
#include "render/Transformation.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/UvAdapter.h"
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

std::optional<vm::vec3d> computeHitPoint(const UvAdapter& adapter, const vm::ray3d& ray)
{
  return vm::intersect_ray_plane(ray, adapter.plane())
         | kdl::optional_transform(
           [&](const auto distance) { return vm::point_at_distance(ray, distance); });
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
  const UvAdapter& m_adapter;
  bool m_highlight;
  render::Circle m_center;
  render::Circle m_outer;

public:
  Render(
    const UvViewState& state,
    const UvAdapter& adapter,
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

    const auto plane = m_adapter.plane();
    const auto toPlane = vm::plane_projection_matrix(plane.distance, plane.normal);
    const auto fromPlane = vm::invert(toPlane);

    const auto originPosition = toPlane * m_adapter.viewToWorld()
                                * vm::vec3d{originInViewCoords(m_state, m_adapter)};
    const auto centerPosition = toPlane * m_adapter.center();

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
      const auto translation = vm::translation_matrix(vm::vec3d{centerPosition});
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
  const UvAdapter& m_adapter;
  vm::vec3d m_lastPoint;

public:
  UvRotateDragTracker(
    mdl::Map& map,
    const UvViewState& state,
    const UvAdapter& adapter,
    const vm::vec3d& initialPoint)
    : m_map{map}
    , m_state{state}
    , m_adapter{adapter}
    , m_lastPoint{initialPoint}
  {
    m_map.startTransaction("Rotate UV", mdl::TransactionScope::LongRunning);
  }

  bool update(const InputState& inputState) override
  {
    const auto snap = !inputState.modifierKeysDown(ModifierKeys::CtrlCmd);

    m_lastPoint = m_adapter.rotate(
      m_map,
      m_state,
      m_lastPoint,
      *computeHitPoint(m_adapter, inputState.pickRay()),
      snap);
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

std::optional<vm::vec3d> computeInitialPoint(
  const UvAdapter& adapter, const InputState& inputState)
{
  using namespace mdl::HitFilters;

  const auto& angleHandleHit =
    inputState.pickResult().first(type(UvRotateTool::AngleHandleHitType));
  if (angleHandleHit.isMatch())
  {
    return angleHandleHit.hitPoint();
  }

  if (inputState.modifierKeysPressed(ModifierKeys::CtrlCmd))
  {
    // If Ctrl is pressed, allow starting the drag anywhere, not just on the handle
    return computeHitPoint(adapter, inputState.pickRay());
  }

  return std::nullopt;
}

} // namespace

const mdl::HitType::Type UvRotateTool::AngleHandleHitType = mdl::HitType::freeType();

UvRotateTool::UvRotateTool(
  MapDocument& document, const UvViewState& state, const UvAdapter& adapter)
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

  const auto plane = m_adapter.plane();

  const auto& pickRay = inputState.pickRay();
  if (const auto distance = vm::intersect_ray_plane(pickRay, plane))
  {
    const auto hitPoint = vm::point_at_distance(pickRay, *distance);

    const auto toPlane = vm::plane_projection_matrix(plane.distance, plane.normal);

    const auto originOnPlane = toPlane * m_adapter.viewToWorld()
                               * vm::vec3d{originInViewCoords(m_state, m_adapter)};
    const auto hitPointOnPlane = toPlane * hitPoint;

    const auto zoom = double(m_state.camera.zoom());
    const auto error =
      vm::abs(RotateHandleRadius / zoom - vm::distance(hitPointOnPlane, originOnPlane));
    if (error <= RotateHandleWidth / zoom)
    {
      pickResult.addHit(mdl::Hit{AngleHandleHitType, *distance, hitPoint, 0, error});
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

  if (!m_adapter.canTransform())
  {
    return nullptr;
  }

  const auto initialPoint = computeInitialPoint(m_adapter, inputState);
  if (!initialPoint)
  {
    return nullptr;
  }

  return std::make_unique<UvRotateDragTracker>(
    m_document.map(), m_state, m_adapter, *initialPoint);
}

void UvRotateTool::render(
  const InputState& inputState, render::RenderContext&, render::RenderBatch& renderBatch)
{
  using namespace mdl::HitFilters;

  if (inputState.anyToolDragging() || !m_adapter.valid() || !m_adapter.canTransform())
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
