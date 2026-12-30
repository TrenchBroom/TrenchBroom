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

#include "ui/UvOffsetTool.h"

#include "gl/Material.h"
#include "mdl/BrushFace.h"
#include "mdl/Map.h"
#include "mdl/Map_Brushes.h"
#include "mdl/TransactionScope.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"
#include "kd/ranges/fold.h"

#include "vm/intersection.h"
#include "vm/vec.h"

#include <ranges>

namespace tb::ui
{
namespace
{

vm::vec2f computeHitPoint(const BrushFaceUvAdapter& adapter, const vm::ray3d& ray)
{
  const auto& boundary = adapter.face()->boundary();

  const auto distance = *vm::intersect_ray_plane(ray, boundary);
  const auto hitPoint = vm::point_at_distance(ray, distance);
  const auto transform = adapter.face()->toUvCoordSystemMatrix(
    vm::vec2f{0, 0}, adapter.face()->uvAttributes().scale);
  return vm::vec2f{transform * hitPoint};
}

vm::vec2f snapDelta(
  const UvViewState& state, const BrushFaceUvAdapter& adapter, const vm::vec2f& delta)
{
  contract_pre(adapter.valid());

  if (gl::getTexture(adapter.material()))
  {
    const auto transform = adapter.face()->toUvCoordSystemMatrix(
      adapter.face()->uvAttributes().offset - delta,
      adapter.face()->uvAttributes().scale);

    // a face always has vertices, so the fold always has a result
    const auto distance = *kdl::ranges::fold_left_first(
      adapter.face()->vertices() | std::views::transform([&](const auto& vertex) {
        return computeDistanceFromUvGrid(state, adapter, transform * vertex->position());
      }),
      [&](const auto lhs, const auto rhs) { return vm::abs_min(lhs, rhs); });

    return snapDelta(state, delta, -distance);
  }

  return vm::round(delta);
}

class UvOffsetDragTracker : public GestureTracker
{
private:
  mdl::Map& m_map;
  const UvViewState& m_state;
  const BrushFaceUvAdapter& m_adapter;
  vm::vec2f m_lastPoint;

public:
  UvOffsetDragTracker(
    mdl::Map& map,
    const UvViewState& state,
    const BrushFaceUvAdapter& adapter,
    const InputState& inputState)
    : m_map{map}
    , m_state{state}
    , m_adapter{adapter}
    , m_lastPoint{computeHitPoint(m_adapter, inputState.pickRay())}
  {
    m_map.startTransaction("Move UV", mdl::TransactionScope::LongRunning);
  }

  bool update(const InputState& inputState) override
  {
    contract_pre(m_adapter.valid());

    const auto curPoint = computeHitPoint(m_adapter, inputState.pickRay());
    const auto delta = curPoint - m_lastPoint;
    const auto snapped = !inputState.modifierKeysDown(ModifierKeys::CtrlCmd)
                           ? snapDelta(m_state, m_adapter, delta)
                           : delta;

    const auto corrected =
      vm::correct(m_adapter.face()->uvAttributes().offset - snapped, 4, 0.0f);

    if (corrected == m_adapter.face()->uvAttributes().offset)
    {
      return true;
    }

    setBrushFaceAttributes(
      m_map,
      {
        .xOffset = mdl::SetValue{corrected.x()},
        .yOffset = mdl::SetValue{corrected.y()},
      });

    m_lastPoint = m_lastPoint + snapped;
    return true;
  }

  void end(const InputState&) override { m_map.commitTransaction(); }

  void cancel() override { m_map.cancelTransaction(); }
};

} // namespace

UvOffsetTool::UvOffsetTool(
  MapDocument& document, const UvViewState& state, const BrushFaceUvAdapter& adapter)
  : ToolController{}
  , Tool{true}
  , m_document{document}
  , m_state{state}
  , m_adapter{adapter}
{
}

Tool& UvOffsetTool::tool()
{
  return *this;
}

const Tool& UvOffsetTool::tool() const
{
  return *this;
}

std::unique_ptr<GestureTracker> UvOffsetTool::doAcceptMouseDrag(
  const InputState& inputState)
{
  contract_pre(m_adapter.valid());

  if (
    !inputState.modifierKeysPressed(ModifierKeys::None)
    || !inputState.mouseButtonsPressed(MouseButtons::Left))
  {
    return nullptr;
  }

  return std::make_unique<UvOffsetDragTracker>(
    m_document.map(), m_state, m_adapter, inputState);
}

bool UvOffsetTool::cancel()
{
  return false;
}

} // namespace tb::ui
