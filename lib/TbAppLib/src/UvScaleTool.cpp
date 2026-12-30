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
#include "mdl/Hit.h"
#include "mdl/HitFilter.h"
#include "mdl/Map.h"
#include "mdl/PickResult.h"
#include "mdl/TransactionScope.h"
#include "render/EdgeRenderer.h"
#include "render/RenderBatch.h"
#include "render/RenderContext.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/UvAdapter.h"
#include "ui/UvOriginTool.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"

#include "vm/mat_ext.h"
#include "vm/vec.h"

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

vm::vec3d getHandlePosition(
  const UvViewState& state, const UvAdapter& adapter, const vm::vec2i& handle)
{
  const auto positionInTexelCoords = vm::vec2d{handle} * stripeSize(state, adapter);
  return adapter.texelsToWorld() * vm::vec3d{positionInTexelCoords, 0.0};
}

using EdgeVertex = gl::VertexTypes::P3::Vertex;

std::vector<EdgeVertex> getHandleVertices(
  const UvViewState& state,
  const UvAdapter& adapter,
  const vm::vec3d& handlePosition,
  const vm::vec2b& selector)
{
  const auto positionInTexelCoords = vm::vec2d{adapter.worldToTexels() * handlePosition};

  vm::vec3d h1, h2, v1, v2;
  computeScaleHandleVertices(state, adapter, positionInTexelCoords, v1, v2, h1, h2);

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
  const UvAdapter& adapter,
  const vm::vec3d& handlePosition,
  const vm::vec2b& selector,
  render::RenderBatch& renderBatch)
{
  static const auto color = RgbaF{1.0f, 0.0f, 0.0f, 1.0f};

  auto handleRenderer = render::DirectEdgeRenderer{
    gl::VertexArray::move(getHandleVertices(state, adapter, handlePosition, selector)),
    gl::PrimType::Lines};
  handleRenderer.render(renderBatch, color, 1.0f);
}

class UvScaleDragTracker : public GestureTracker
{
private:
  mdl::Map& m_map;
  const UvViewState& m_state;
  const UvAdapter& m_adapter;
  vm::vec2b m_selector;
  vm::vec3d m_handlePosition;
  vm::vec3d m_handleOffset; // from the mouse

public:
  UvScaleDragTracker(
    mdl::Map& map,
    const UvViewState& state,
    const UvAdapter& adapter,
    const vm::vec2b& selector,
    const vm::vec3d& handlePosition,
    const vm::vec3d& initialHitPoint)
    : m_map{map}
    , m_state{state}
    , m_adapter{adapter}
    , m_selector{selector}
    , m_handlePosition{handlePosition}
    , m_handleOffset{handlePosition - initialHitPoint}
  {
    m_map.startTransaction("Scale UV", mdl::TransactionScope::LongRunning);
  }

  bool update(const InputState& inputState) override
  {
    const auto hitPoint = hitPointInWorldCoords(m_adapter, inputState.pickRay());
    if (!hitPoint)
    {
      return false;
    }

    const auto snap = !inputState.modifierKeysDown(ModifierKeys::CtrlCmd);
    m_handlePosition = m_adapter.scale(
      m_map, m_state, m_handlePosition, *hitPoint + m_handleOffset, m_selector, snap);
    return true;
  }

  void end(const InputState&) override { m_map.commitTransaction(); }

  void cancel() override { m_map.cancelTransaction(); }

  void render(const InputState&, render::RenderContext&, render::RenderBatch& renderBatch)
    const override
  {
    renderHighlight(m_state, m_adapter, m_handlePosition, m_selector, renderBatch);
  }
};

} // namespace

const mdl::HitType::Type UvScaleTool::XHandleHitType = mdl::HitType::freeType();
const mdl::HitType::Type UvScaleTool::YHandleHitType = mdl::HitType::freeType();

UvScaleTool::UvScaleTool(
  MapDocument& document, const UvViewState& state, const UvAdapter& adapter)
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

  if (!m_adapter.canTransform())
  {
    return nullptr;
  }

  const auto [handle, selector] = getHandleAndSelector(inputState);
  if (!selector.x() && !selector.y())
  {
    return nullptr;
  }

  const auto initialHitPoint = hitPointInWorldCoords(m_adapter, inputState.pickRay());
  if (!initialHitPoint)
  {
    return nullptr;
  }

  return std::make_unique<UvScaleDragTracker>(
    m_document.map(),
    m_state,
    m_adapter,
    selector,
    getHandlePosition(m_state, m_adapter, handle),
    *initialHitPoint);
}

void UvScaleTool::render(
  const InputState& inputState, render::RenderContext&, render::RenderBatch& renderBatch)
{
  using namespace mdl::HitFilters;

  if (inputState.anyToolDragging() || !m_adapter.valid() || !m_adapter.canTransform())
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

  renderHighlight(
    m_state,
    m_adapter,
    getHandlePosition(m_state, m_adapter, handle),
    selector,
    renderBatch);
}

bool UvScaleTool::cancel()
{
  return false;
}

} // namespace tb::ui
