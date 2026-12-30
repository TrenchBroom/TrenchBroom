/*
 Copyright (C) 2026 Kristian Duske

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

#include "ui/PatchUvLassoTool.h"

#include "gl/OrthographicCamera.h"
#include "mdl/PickResult.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/Lasso.h"
#include "ui/PatchUvAdapter.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"

#include "vm/vec.h"

#include <iterator>
#include <memory>
#include <ranges>
#include <utility>
#include <vector>

namespace tb::ui
{
namespace
{

// between the plane of the patch and the far plane of the UV view's camera
constexpr auto LassoDistance = 0.5;

class PatchUvLassoDragTracker : public GestureTracker
{
private:
  PatchUvAdapter& m_adapter;
  Lasso m_lasso;

public:
  PatchUvLassoDragTracker(
    const UvViewState& state, PatchUvAdapter& adapter, const vm::vec3d& initialPoint)
    : m_adapter{adapter}
    , m_lasso{state.camera, LassoDistance, initialPoint}
  {
  }

  bool update(const InputState& inputState) override
  {
    if (const auto point = hitPointInWorldCoords(m_adapter, inputState.pickRay()))
    {
      m_lasso.update(*point);
    }
    return true;
  }

  void end(const InputState& inputState) override
  {
    const auto vertices = m_adapter.vertices();

    auto indices = std::vector<size_t>{};
    m_lasso.selected(
      std::views::iota(size_t(0), vertices.size()),
      std::back_inserter(indices),
      [&](const auto index) { return vertices[index]; });

    auto selection = kdl::flat_set<size_t>{std::move(indices)};
    if (inputState.modifierKeysDown(ModifierKeys::CtrlCmd))
    {
      m_adapter.toggleControlPoints(selection);
    }
    else
    {
      m_adapter.setSelectedControlPoints(std::move(selection));
    }
  }

  void cancel() override {}

  void render(
    const InputState&,
    render::RenderContext& renderContext,
    render::RenderBatch& renderBatch) const override
  {
    m_lasso.render(renderContext, renderBatch);
  }
};

} // namespace

PatchUvLassoTool::PatchUvLassoTool(const UvViewState& state, PatchUvAdapter& adapter)
  : ToolController{}
  , Tool{true}
  , m_state{state}
  , m_adapter{adapter}
{
}

Tool& PatchUvLassoTool::tool()
{
  return *this;
}

const Tool& PatchUvLassoTool::tool() const
{
  return *this;
}

std::unique_ptr<GestureTracker> PatchUvLassoTool::doAcceptMouseDrag(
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

  if (!inputState.pickResult().empty())
  {
    return nullptr;
  }

  const auto initialPoint = hitPointInWorldCoords(m_adapter, inputState.pickRay());
  if (!initialPoint || m_adapter.containsPoint(initialPoint->xy()))
  {
    return nullptr;
  }

  return std::make_unique<PatchUvLassoDragTracker>(m_state, m_adapter, *initialPoint);
}

bool PatchUvLassoTool::cancel()
{
  return false;
}

} // namespace tb::ui
