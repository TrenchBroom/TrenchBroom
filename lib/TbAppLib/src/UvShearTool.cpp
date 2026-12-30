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

#include "ui/UvShearTool.h"

#include "mdl/Hit.h"
#include "mdl/HitFilter.h"
#include "mdl/Map.h"
#include "mdl/PickResult.h"
#include "mdl/TransactionScope.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/UvAdapter.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"

#include "vm/mat_ext.h"
#include "vm/vec.h"

namespace tb::ui
{
namespace
{

class UvShearDragTracker : public GestureTracker
{
private:
  mdl::Map& m_map;
  const UvViewState& m_state;
  const UvAdapter& m_adapter;
  vm::vec2b m_selector;
  vm::vec3d m_initialPoint;

public:
  UvShearDragTracker(
    mdl::Map& map,
    const UvViewState& state,
    const UvAdapter& adapter,
    const vm::vec2b& selector,
    const vm::vec3d& initialPoint)
    : m_map{map}
    , m_state{state}
    , m_adapter{adapter}
    , m_selector{selector}
    , m_initialPoint{initialPoint}
  {
    m_map.startTransaction("Shear UV", mdl::TransactionScope::LongRunning);
  }

  bool update(const InputState& inputState) override
  {
    m_map.rollbackTransaction();

    const auto hitPoint = hitPointInWorldCoords(m_adapter, inputState.pickRay());
    if (!hitPoint)
    {
      return false;
    }

    const auto snap = !inputState.modifierKeysDown(ModifierKeys::CtrlCmd);
    m_adapter.shear(m_map, m_state, m_initialPoint, *hitPoint, m_selector, snap);
    return true;
  }

  void end(const InputState&) override { m_map.commitTransaction(); }

  void cancel() override { m_map.cancelTransaction(); }
};

} // namespace

const mdl::HitType::Type UvShearTool::XHandleHitType = mdl::HitType::freeType();
const mdl::HitType::Type UvShearTool::YHandleHitType = mdl::HitType::freeType();

UvShearTool::UvShearTool(
  MapDocument& document, const UvViewState& state, const UvAdapter& adapter)
  : ToolController{}
  , Tool{true}
  , m_document{document}
  , m_state{state}
  , m_adapter{adapter}
{
}

Tool& UvShearTool::tool()
{
  return *this;
}

const Tool& UvShearTool::tool() const
{
  return *this;
}

void UvShearTool::pick(const InputState& inputState, mdl::PickResult& pickResult)
{
  static const mdl::HitType::Type HitTypes[] = {XHandleHitType, YHandleHitType};
  if (m_adapter.valid())
  {
    pickHandleLines(m_state, m_adapter, inputState.pickRay(), HitTypes, pickResult);
  }
}

std::unique_ptr<GestureTracker> UvShearTool::doAcceptMouseDrag(
  const InputState& inputState)
{
  using namespace mdl::HitFilters;

  contract_pre(m_adapter.valid());

  if (
    !(inputState.modifierKeysPressed(ModifierKeys::Alt)
      || inputState.modifierKeysPressed(ModifierKeys::Alt | ModifierKeys::CtrlCmd))
    || !inputState.mouseButtonsPressed(MouseButtons::Left))
  {
    return nullptr;
  }

  if (!m_adapter.canTransform())
  {
    return nullptr;
  }

  const auto& xHit = inputState.pickResult().first(type(XHandleHitType));
  const auto& yHit = inputState.pickResult().first(type(YHandleHitType));

  if (!xHit.isMatch() && !yHit.isMatch())
  {
    return nullptr;
  }

  const auto selector = vm::vec2b{xHit.isMatch(), yHit.isMatch()};

  const auto initialPoint = hitPointInWorldCoords(m_adapter, inputState.pickRay());
  if (!initialPoint)
  {
    return nullptr;
  }

  // #1350: Don't allow shearing if the shear would result in very large changes. This
  // happens if the shear handle to be dragged is very close to one of the UV axes.
  const auto distToOrigin = vm::vec2f{m_adapter.worldToView() * *initialPoint}
                            - originInViewCoords(m_state, m_adapter);
  if (vm::is_zero(distToOrigin.x(), 6.0f) || vm::is_zero(distToOrigin.y(), 6.0f))
  {
    return nullptr;
  }

  return std::make_unique<UvShearDragTracker>(
    m_document.map(), m_state, m_adapter, selector, *initialPoint);
}

bool UvShearTool::cancel()
{
  return false;
}

} // namespace tb::ui
