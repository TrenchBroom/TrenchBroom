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

#include "ui/UvOriginTool.h"

#include "base/PreferenceManager.h"
#include "gl/ActiveShader.h"
#include "gl/Material.h"
#include "gl/OrthographicCamera.h"
#include "gl/PrimType.h"
#include "gl/Shaders.h"
#include "gl/VertexType.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushGeometry.h"
#include "mdl/Hit.h"
#include "mdl/HitFilter.h"
#include "mdl/PickResult.h"
#include "prefs/Preferences.h"
#include "render/Circle.h"
#include "render/EdgeRenderer.h"
#include "render/RenderBatch.h"
#include "render/RenderContext.h"
#include "render/Renderable.h"
#include "render/Transformation.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"

#include "vm/distance.h"
#include "vm/intersection.h"
#include "vm/line.h"
#include "vm/mat.h"
#include "vm/mat_ext.h"
#include "vm/vec.h"

#include <vector>

namespace tb::ui
{
namespace
{

std::tuple<vm::line3d, vm::line3d> computeOriginHandles(
  const UvViewState& state, const BrushFaceUvAdapter& adapter)
{
  const auto toWorld =
    adapter.face()->fromUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});

  const auto origin = vm::vec3d{originInViewCoords(state, adapter)};
  const auto linePoint = toWorld * origin;
  return {
    vm::line3d{
      linePoint, vm::normalize(toWorld * (origin + vm::vec3d{0, 1, 0}) - linePoint)},
    vm::line3d{linePoint, (toWorld * (origin + vm::vec3d{1, 0, 0}) - linePoint)},
  };
}

vm::vec2f getSelector(const InputState& inputState)
{
  using namespace mdl::HitFilters;

  const auto& xHandleHit =
    inputState.pickResult().first(type(UvOriginTool::XHandleHitType));
  const auto& yHandleHit =
    inputState.pickResult().first(type(UvOriginTool::YHandleHitType));

  return vm::vec2f{
    xHandleHit.isMatch() ? 1.0f : 0.0f, yHandleHit.isMatch() ? 1.0f : 0.0f};
}

vm::vec2f computeHitPoint(const BrushFaceUvAdapter& adapter, const vm::ray3d& ray)
{
  const auto& boundary = adapter.face()->boundary();
  const auto distance = *vm::intersect_ray_plane(ray, boundary);
  const auto hitPoint = vm::point_at_distance(ray, distance);
  const auto transform =
    adapter.face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
  return vm::vec2f{transform * hitPoint};
}

vm::vec2f snapDelta(
  const UvViewState& state, const BrushFaceUvAdapter& adapter, const vm::vec2f& delta)
{
  contract_pre(adapter.valid());

  if (vm::is_zero(delta, vm::Cf::almost_zero()))
  {
    return delta;
  }

  // The delta is given in non-translated and non-scaled UV coordinates because that's how
  // the origin is stored. We have to convert to translated and scaled UV coordinates to
  // do our snapping because that's how computeDistanceFromUvGrid works.
  // Finally, we will convert the distance back to non-translated and non-scaled UV
  // coordinates and snap the delta to the distance.

  const auto w2fTransform =
    adapter.face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
  const auto w2tTransform = adapter.face()->toUvCoordSystemMatrix(
    adapter.face()->uvAttributes().offset, adapter.face()->uvAttributes().scale);
  const auto f2wTransform =
    adapter.face()->fromUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
  const auto t2wTransform = adapter.face()->fromUvCoordSystemMatrix(
    adapter.face()->uvAttributes().offset, adapter.face()->uvAttributes().scale);
  const auto f2tTransform = w2tTransform * f2wTransform;
  const auto t2fTransform = w2fTransform * t2wTransform;

  const auto newOriginInFaceCoords = originInViewCoords(state, adapter) + delta;
  const auto newOriginInUvCoords =
    vm::vec2f{f2tTransform * vm::vec3d{newOriginInFaceCoords}};

  // now snap to the vertices
  // TODO: this actually doesn't work because we're snapping to the X or Y coordinate of
  // the vertices instead, we must snap to the edges!
  auto distanceInUvCoords = vm::vec2f::max();
  for (const auto* vertex : adapter.face()->vertices())
  {
    distanceInUvCoords = vm::abs_min(
      distanceInUvCoords,
      vm::vec2f{w2tTransform * vertex->position()} - newOriginInUvCoords);
  }

  // and to the UV grid
  if (gl::getTexture(adapter.material()))
  {
    distanceInUvCoords = vm::abs_min(
      distanceInUvCoords,
      computeDistanceFromUvGrid(state, adapter, vm::vec3d{newOriginInUvCoords}));
  }

  // finally snap to the face center
  const auto faceCenter = vm::vec2f{w2tTransform * adapter.face()->boundsCenter()};
  distanceInUvCoords = vm::abs_min(distanceInUvCoords, faceCenter - newOriginInUvCoords);

  // now we have a distance in the scaled and translated UV coordinate system so we
  // transform the new position plus distance back to the unscaled and untranslated UV
  // coordinate system and take the actual distance
  const auto distanceInFaceCoords =
    newOriginInFaceCoords
    - vm::vec2f{t2fTransform * vm::vec3d{newOriginInUvCoords + distanceInUvCoords}};
  return snapDelta(state, delta, -distanceInFaceCoords);
}

using EdgeVertex = gl::VertexTypes::P3C4::Vertex;

std::vector<EdgeVertex> getHandleVertices(
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const vm::vec2b& highlightHandle)
{
  const auto xColor =
    highlightHandle.x() ? RgbaF{1.0f, 0.0f, 0.0f, 1.0f} : RgbaF{0.7f, 0.0f, 0.0f, 1.0f};
  const auto yColor =
    highlightHandle.y() ? RgbaF{1.0f, 0.0f, 0.0f, 1.0f} : RgbaF{0.7f, 0.0f, 0.0f, 1.0f};

  vm::vec3d x1, x2, y1, y2;
  computeOriginHandleVertices(state, adapter, x1, x2, y1, y2);

  return {
    EdgeVertex{vm::vec3f{x1}, xColor.toVec()},
    EdgeVertex{vm::vec3f{x2}, xColor.toVec()},
    EdgeVertex{vm::vec3f{y1}, yColor.toVec()},
    EdgeVertex{vm::vec3f{y2}, yColor.toVec()}};
}

void renderLineHandles(
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const vm::vec2b& highlightHandles,
  render::RenderBatch& renderBatch)
{
  auto edgeRenderer = render::DirectEdgeRenderer{
    gl::VertexArray::move(getHandleVertices(state, adapter, highlightHandles)),
    gl::PrimType::Lines};
  edgeRenderer.renderOnTop(renderBatch, 0.5f);
}

class RenderOrigin : public render::DirectRenderable
{
private:
  const UvViewState& m_state;
  const BrushFaceUvAdapter& m_adapter;
  bool m_highlight;
  render::Circle m_originHandle;

public:
  RenderOrigin(
    const UvViewState& state,
    const BrushFaceUvAdapter& adapter,
    const float originRadius,
    const bool highlight)
    : m_state{state}
    , m_adapter{adapter}
    , m_highlight{highlight}
    , m_originHandle{makeCircle(m_state, originRadius, 16, true)}
  {
  }

private:
  static render::Circle makeCircle(
    const UvViewState& state, const float radius, const size_t segments, const bool fill)
  {
    const float zoom = state.camera.zoom();
    return render::Circle{radius / zoom, segments, fill};
  }

  void prepare(gl::Gl& gl, gl::VboManager& vboManager) override
  {
    m_originHandle.prepare(gl, vboManager);
  }

  void render(render::RenderContext& renderContext) override
  {
    auto& gl = renderContext.gl();

    const auto fromFace =
      m_adapter.face()->fromUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});

    const auto& boundary = m_adapter.face()->boundary();
    const auto toPlane = vm::plane_projection_matrix(boundary.distance, boundary.normal);
    const auto fromPlane = vm::invert(toPlane);
    const auto originPosition(
      toPlane * fromFace * vm::vec3d{originInViewCoords(m_state, m_adapter)});

    const auto& handleColor = pref(Preferences::HandleColor);
    const auto& highlightColor = pref(Preferences::SelectedHandleColor);

    const auto toWorldTransform = render::MultiplyModelMatrix{
      renderContext.transformation(), vm::mat4x4f{*fromPlane}};
    const auto translation = vm::translation_matrix(vm::vec3d{originPosition});
    const auto centerTransform = render::MultiplyModelMatrix{
      renderContext.transformation(), vm::mat4x4f{translation}};

    auto shader = gl::ActiveShader{
      gl, renderContext.shaderManager(), gl::Shaders::VaryingPUniformCShader};
    shader.set("Color", m_highlight ? highlightColor.to<RgbaF>() : handleColor);
    m_originHandle.render(gl, shader.program());
  }
};

void renderOriginHandle(
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const bool highlight,
  render::RenderBatch& renderBatch)
{
  renderBatch.addOneShot(std::make_unique<RenderOrigin>(
    state, adapter, UvOriginTool::OriginHandleRadius, highlight));
}

class UvOriginDragTracker : public GestureTracker
{
private:
  UvViewState& m_state;
  const BrushFaceUvAdapter& m_adapter;
  vm::vec2f m_selector;
  vm::vec2f m_lastPoint;

public:
  UvOriginDragTracker(
    UvViewState& state, const BrushFaceUvAdapter& adapter, const InputState& inputState)
    : m_state{state}
    , m_adapter{adapter}
    , m_selector{getSelector(inputState)}
    , m_lastPoint{computeHitPoint(m_adapter, inputState.pickRay())}
  {
  }

  bool update(const InputState& inputState) override
  {
    const auto curPoint = computeHitPoint(m_adapter, inputState.pickRay());
    const auto delta = curPoint - m_lastPoint;

    const auto snapped = !inputState.modifierKeysDown(ModifierKeys::CtrlCmd)
                           ? snapDelta(m_state, m_adapter, delta * m_selector)
                           : delta * m_selector;
    if (vm::is_zero(snapped, vm::Cf::almost_zero()))
    {
      return true;
    }

    setOriginInViewCoords(
      m_state, m_adapter, originInViewCoords(m_state, m_adapter) + snapped);
    m_lastPoint = m_lastPoint + snapped;

    return true;
  }

  void end(const InputState&) override {}
  void cancel() override {}

  void render(const InputState&, render::RenderContext&, render::RenderBatch& renderBatch)
    const override
  {
    const auto highlightHandles = vm::vec2b{m_selector.x() > 0.0, m_selector.y() > 0.0};

    renderLineHandles(m_state, m_adapter, highlightHandles, renderBatch);
    renderOriginHandle(m_state, m_adapter, true, renderBatch);
  }
};

} // namespace

const mdl::HitType::Type UvOriginTool::XHandleHitType = mdl::HitType::freeType();
const mdl::HitType::Type UvOriginTool::YHandleHitType = mdl::HitType::freeType();
const double UvOriginTool::MaxPickDistance = 5.0;
const float UvOriginTool::OriginHandleRadius = 5.0f;

UvOriginTool::UvOriginTool(UvViewState& state, const BrushFaceUvAdapter& adapter)
  : ToolController{}
  , Tool{true}
  , m_state{state}
  , m_adapter{adapter}
{
}

Tool& UvOriginTool::tool()
{
  return *this;
}

const Tool& UvOriginTool::tool() const
{
  return *this;
}

void UvOriginTool::pick(const InputState& inputState, mdl::PickResult& pickResult)
{
  if (m_adapter.valid())
  {
    const auto [xHandle, yHandle] = computeOriginHandles(m_state, m_adapter);

    const auto fromTex =
      m_adapter.face()->fromUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
    const auto origin = fromTex * vm::vec3d{originInViewCoords(m_state, m_adapter)};

    const auto& pickRay = inputState.pickRay();
    const auto oDistance = vm::distance(pickRay, origin);
    if (
      oDistance.distance
      <= static_cast<double>(OriginHandleRadius / m_state.camera.zoom()))
    {
      const auto hitPoint = vm::point_at_distance(pickRay, oDistance.position);
      pickResult.addHit(mdl::Hit{
        XHandleHitType, oDistance.position, hitPoint, xHandle, oDistance.distance});
      pickResult.addHit(mdl::Hit{
        YHandleHitType, oDistance.position, hitPoint, xHandle, oDistance.distance});
    }
    else
    {
      const auto xDistance = vm::distance(pickRay, xHandle);
      const auto yDistance = vm::distance(pickRay, yHandle);

      contract_assert(!xDistance.parallel);
      contract_assert(!yDistance.parallel);

      const auto maxDistance =
        MaxPickDistance / static_cast<double>(m_state.camera.zoom());
      if (xDistance.distance <= maxDistance)
      {
        const auto hitPoint = vm::point_at_distance(pickRay, xDistance.position1);
        pickResult.addHit(mdl::Hit{
          XHandleHitType, xDistance.position1, hitPoint, xHandle, xDistance.distance});
      }

      if (yDistance.distance <= maxDistance)
      {
        const auto hitPoint = vm::point_at_distance(pickRay, yDistance.position1);
        pickResult.addHit(mdl::Hit{
          YHandleHitType, yDistance.position1, hitPoint, yHandle, yDistance.distance});
      }
    }
  }
}

std::unique_ptr<GestureTracker> UvOriginTool::doAcceptMouseDrag(
  const InputState& inputState)
{
  using namespace mdl::HitFilters;

  contract_pre(m_adapter.valid());

  if (
    !inputState.modifierKeysPressed(ModifierKeys::None)
    || !inputState.mouseButtonsPressed(MouseButtons::Left))
  {
    return nullptr;
  }

  const auto& xHandleHit = inputState.pickResult().first(type(XHandleHitType));
  const auto& yHandleHit = inputState.pickResult().first(type(YHandleHitType));

  if (!xHandleHit.isMatch() && !yHandleHit.isMatch())
  {
    return nullptr;
  }

  return std::make_unique<UvOriginDragTracker>(m_state, m_adapter, inputState);
}

void UvOriginTool::render(
  const InputState& inputState, render::RenderContext&, render::RenderBatch& renderBatch)
{
  using namespace mdl::HitFilters;

  if (m_adapter.valid() && !inputState.anyToolDragging())
  {
    const auto& xHandleHit =
      inputState.pickResult().first(type(UvOriginTool::XHandleHitType));
    const auto& yHandleHit =
      inputState.pickResult().first(type(UvOriginTool::YHandleHitType));

    const auto highlightHandles = vm::vec2b{xHandleHit.isMatch(), yHandleHit.isMatch()};

    renderLineHandles(m_state, m_adapter, highlightHandles, renderBatch);
    renderOriginHandle(
      m_state, m_adapter, xHandleHit.isMatch() || yHandleHit.isMatch(), renderBatch);
  }
}

bool UvOriginTool::cancel()
{
  return false;
}

} // namespace tb::ui
