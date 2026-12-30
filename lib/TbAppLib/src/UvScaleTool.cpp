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

#include "ui/UvScaleTool.h"

#include "gl/OrthographicCamera.h"
#include "gl/PrimType.h"
#include "gl/VertexType.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushGeometry.h"
#include "mdl/Hit.h"
#include "mdl/HitFilter.h"
#include "mdl/Map.h"
#include "mdl/Map_Brushes.h"
#include "mdl/PickResult.h"
#include "mdl/TransactionScope.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "render/EdgeRenderer.h"
#include "render/RenderBatch.h"
#include "render/RenderContext.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/UvOriginTool.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"
#include "kd/optional_utils.h"

#include "vm/intersection.h"
#include "vm/ray.h"
#include "vm/vec.h"

#include <numeric>
#include <vector>

namespace tb::ui
{
namespace
{

vm::vec2i getScaleHandle(const mdl::Hit& xHit, const mdl::Hit& yHit)
{
  const auto x = xHit.isMatch() ? xHit.target<int>() : 0;
  const auto y = yHit.isMatch() ? yHit.target<int>() : 0;
  return vm::vec2i{x, y};
}

std::tuple<vm::vec2i, vm::vec2b> getHandleAndSelector(const InputState& inputState)
{
  using namespace mdl::HitFilters;

  const auto& xHit = inputState.pickResult().first(type(UvScaleTool::XHandleHitType));
  const auto& yHit = inputState.pickResult().first(type(UvScaleTool::YHandleHitType));

  return {getScaleHandle(xHit, yHit), vm::vec2b{xHit.isMatch(), yHit.isMatch()}};
}

std::optional<vm::vec2f> getHitPoint(
  const BrushFaceUvAdapter& adapter, const vm::ray3d& pickRay)
{
  const auto& boundary = adapter.face()->boundary();
  return vm::intersect_ray_plane(pickRay, boundary)
         | kdl::optional_transform([&](const auto facePointDist) {
             const auto facePoint = vm::point_at_distance(pickRay, facePointDist);
             const auto toTex = adapter.face()->toUvCoordSystemMatrix({0, 0}, {1, 1});

             return vm::vec2f{toTex * facePoint};
           });
}

vm::vec2f getScaledTranslatedHandlePos(
  const UvViewState& state, const BrushFaceUvAdapter& adapter, const vm::vec2i handle)
{
  return vm::vec2f{handle} * vm::vec2f{stripeSize(state, adapter)};
}

vm::vec2f getHandlePos(
  const UvViewState& state, const BrushFaceUvAdapter& adapter, const vm::vec2i handle)
{
  const auto toWorld = adapter.face()->fromUvCoordSystemMatrix(
    adapter.face()->uvAttributes().offset, adapter.face()->uvAttributes().scale);
  const auto toTex =
    adapter.face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});

  return vm::vec2f{
    toTex * toWorld * vm::vec3d{getScaledTranslatedHandlePos(state, adapter, handle)}};
}

vm::vec2f snap(
  const UvViewState& state, const BrushFaceUvAdapter& adapter, const vm::vec2f& position)
{
  const auto toTex =
    adapter.face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});

  const auto vertices = adapter.face()->vertices();
  auto distance = std::accumulate(
    std::begin(vertices),
    std::end(vertices),
    vm::vec2f::max(),
    [&](const vm::vec2f& current, const mdl::BrushVertex* vertex) {
      const auto vertex2 = vm::vec2f{toTex * vertex->position()};
      return vm::abs_min(current, position - vertex2);
    });

  for (size_t i = 0; i < 2; ++i)
  {
    if (vm::abs(distance[i]) > 8.0f / state.camera.zoom())
    {
      distance[i] = 0.0f;
    }
  }

  return position - distance;
}

using EdgeVertex = gl::VertexTypes::P3::Vertex;

std::vector<EdgeVertex> getHandleVertices(
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const vm::vec2i& handle,
  const vm::vec2b& selector)
{
  const auto stripe = stripeSize(state, adapter);
  const auto pos = stripe * vm::vec2d{handle};

  vm::vec3d h1, h2, v1, v2;
  computeScaleHandleVertices(state, adapter, pos, v1, v2, h1, h2);

  auto vertices = std::vector<EdgeVertex>{};
  vertices.reserve(4);

  if (selector.x())
  {
    vertices.emplace_back(vm::vec3f{v1});
    vertices.emplace_back(vm::vec3f{v2});
  }

  if (selector.y())
  {
    vertices.emplace_back(vm::vec3f{h1});
    vertices.emplace_back(vm::vec3f{h2});
  }

  return vertices;
}

void renderHighlight(
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const vm::vec2i& handle,
  const vm::vec2b& selector,
  render::RenderBatch& renderBatch)
{
  static const auto color = RgbaF{1.0f, 0.0f, 0.0f, 1.0f};

  auto handleRenderer = render::DirectEdgeRenderer{
    gl::VertexArray::move(getHandleVertices(state, adapter, handle, selector)),
    gl::PrimType::Lines};
  handleRenderer.render(renderBatch, color, 1.0f);
}

class UvScaleDragTracker : public GestureTracker
{
private:
  mdl::Map& m_map;
  const UvViewState& m_state;
  const BrushFaceUvAdapter& m_adapter;
  vm::vec2i m_handle;
  vm::vec2b m_selector;
  vm::vec2f m_lastHitPoint; // in non-scaled, non-translated UV coordinates
public:
  UvScaleDragTracker(
    mdl::Map& map,
    const UvViewState& state,
    const BrushFaceUvAdapter& adapter,
    const vm::vec2i& handle,
    const vm::vec2b& selector,
    const vm::vec2f& initialHitPoint)
    : m_map{map}
    , m_state{state}
    , m_adapter{adapter}
    , m_handle{handle}
    , m_selector{selector}
    , m_lastHitPoint{initialHitPoint}
  {
    m_map.startTransaction("Scale UV", mdl::TransactionScope::LongRunning);
  }

  bool update(const InputState& inputState) override
  {
    const auto curPoint = getHitPoint(m_adapter, inputState.pickRay());
    if (!curPoint)
    {
      return false;
    }

    const auto dragDeltaFaceCoords = *curPoint - m_lastHitPoint;

    const auto curHandlePosUvCoords =
      getScaledTranslatedHandlePos(m_state, m_adapter, m_handle);
    const auto newHandlePosFaceCoords =
      getHandlePos(m_state, m_adapter, m_handle) + dragDeltaFaceCoords;
    const auto newHandlePosSnapped = !inputState.modifierKeysDown(ModifierKeys::CtrlCmd)
                                       ? snap(m_state, m_adapter, newHandlePosFaceCoords)
                                       : newHandlePosFaceCoords;

    const auto originHandlePosFaceCoords = originInViewCoords(m_state, m_adapter);
    const auto originHandlePosUvCoords = originInTexelCoords(m_state, m_adapter);

    const auto newHandleDistFaceCoords = newHandlePosSnapped - originHandlePosFaceCoords;
    const auto curHandleDistUvCoords = curHandlePosUvCoords - originHandlePosUvCoords;

    auto newScale = m_adapter.face()->uvAttributes().scale;
    for (size_t i = 0; i < 2; ++i)
    {
      if (m_selector[i])
      {
        if (const auto value = newHandleDistFaceCoords[i] / curHandleDistUvCoords[i];
            value != 0.0f)
        {
          newScale[i] = value;
        }
      }
    }
    newScale = vm::correct(newScale, 4, 0.0f);

    setBrushFaceAttributes(
      m_map,
      {
        .xScale = mdl::SetValue{newScale.x()},
        .yScale = mdl::SetValue{newScale.y()},
      });

    const auto newOriginInUvCoords =
      vm::correct(originInTexelCoords(m_state, m_adapter), 4, 0.0f);
    const auto originDelta = originHandlePosUvCoords - newOriginInUvCoords;

    setBrushFaceAttributes(
      m_map,
      {
        .xOffset = mdl::AddValue{originDelta.x()},
        .yOffset = mdl::AddValue{originDelta.y()},
      });

    m_lastHitPoint =
      m_lastHitPoint
      + (dragDeltaFaceCoords - newHandlePosFaceCoords + newHandlePosSnapped);
    return true;
  }

  void end(const InputState&) override { m_map.commitTransaction(); }

  void cancel() override { m_map.cancelTransaction(); }

  void render(const InputState&, render::RenderContext&, render::RenderBatch& renderBatch)
    const override
  {
    renderHighlight(m_state, m_adapter, m_handle, m_selector, renderBatch);
  }
};

} // namespace

const mdl::HitType::Type UvScaleTool::XHandleHitType = mdl::HitType::freeType();
const mdl::HitType::Type UvScaleTool::YHandleHitType = mdl::HitType::freeType();

UvScaleTool::UvScaleTool(
  MapDocument& document, const UvViewState& state, const BrushFaceUvAdapter& adapter)
  : ToolController{}
  , Tool{true}
  , m_document{document}
  , m_state{state}
  , m_adapter{adapter}
{
}

Tool& UvScaleTool::tool()
{
  return *this;
}

const Tool& UvScaleTool::tool() const
{
  return *this;
}

void UvScaleTool::pick(const InputState& inputState, mdl::PickResult& pickResult)
{
  static const mdl::HitType::Type HitTypes[] = {XHandleHitType, YHandleHitType};
  if (m_adapter.valid())
  {
    pickUvGrid(m_state, m_adapter, inputState.pickRay(), HitTypes, pickResult);
  }
}

std::unique_ptr<GestureTracker> UvScaleTool::doAcceptMouseDrag(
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

  if (!m_adapter.face()->uvAttributes().valid())
  {
    return nullptr;
  }

  const auto [handle, selector] = getHandleAndSelector(inputState);
  if (!selector.x() && !selector.y())
  {
    return nullptr;
  }

  const auto initialHitPoint = getHitPoint(m_adapter, inputState.pickRay());
  if (!initialHitPoint)
  {
    return nullptr;
  }

  return std::make_unique<UvScaleDragTracker>(
    m_document.map(), m_state, m_adapter, handle, selector, *initialHitPoint);
}

void UvScaleTool::render(
  const InputState& inputState, render::RenderContext&, render::RenderBatch& renderBatch)
{
  using namespace mdl::HitFilters;

  if (
    inputState.anyToolDragging() || !m_adapter.valid()
    || !m_adapter.face()->uvAttributes().valid())
  {
    return;
  }

  const auto& pickResult = inputState.pickResult();

  // don't overdraw the origin handles
  const auto& handleHit =
    pickResult.first(type(UvOriginTool::XHandleHitType | UvOriginTool::YHandleHitType));
  if (handleHit.isMatch())
  {
    return;
  }

  const auto [handle, selector] = getHandleAndSelector(inputState);
  if (!selector.x() && !selector.y())
  {
    return;
  }

  renderHighlight(m_state, m_adapter, handle, selector, renderBatch);
}

bool UvScaleTool::cancel()
{
  return false;
}

} // namespace tb::ui
