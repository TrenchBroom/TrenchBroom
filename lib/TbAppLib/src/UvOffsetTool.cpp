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

#include "mdl/Map.h"
#include "mdl/TransactionScope.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/UvAdapter.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"

#include "vm/vec.h"

namespace tb::ui
{
namespace
{

class UvOffsetDragTracker : public GestureTracker
{
private:
  mdl::Map& m_map;
  const UvViewState& m_state;
  const UvAdapter& m_adapter;
  vm::vec2f m_lastPoint;

public:
  UvOffsetDragTracker(
    mdl::Map& map,
    const UvViewState& state,
    const UvAdapter& adapter,
    const InputState& inputState)
    : m_map{map}
    , m_state{state}
    , m_adapter{adapter}
    , m_lastPoint{*hitPointInViewCoords(m_adapter, inputState.pickRay())}
  {
    m_map.startTransaction("Move UV", mdl::TransactionScope::LongRunning);
  }

  bool update(const InputState& inputState) override
  {
    const auto curPoint = *hitPointInViewCoords(m_adapter, inputState.pickRay());
    const auto snap = !inputState.modifierKeysDown(ModifierKeys::CtrlCmd);

    m_lastPoint =
      m_lastPoint + m_adapter.translate(m_map, m_state, curPoint - m_lastPoint, snap);
    return true;
  }

  void end(const InputState&) override { m_map.commitTransaction(); }

  void cancel() override { m_map.cancelTransaction(); }
};

} // namespace

UvOffsetTool::UvOffsetTool(
  MapDocument& document, const UvViewState& state, const UvAdapter& adapter)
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
