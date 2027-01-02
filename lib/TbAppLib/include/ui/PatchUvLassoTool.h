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

#pragma once

#include "ui/Tool.h"
#include "ui/ToolController.h"

#include <memory>

namespace tb::ui
{
class GestureTracker;
class PatchUvAdapter;
struct UvViewState;

/**
 * Selects the control points of a patch by dragging a lasso around them.
 *
 * A lasso must start outside of the patch because dragging the patch moves it. It must
 * not start at a handle of any other tool either.
 */
class PatchUvLassoTool : public ToolController, public Tool
{
private:
  const UvViewState& m_state;
  PatchUvAdapter& m_adapter;

public:
  PatchUvLassoTool(const UvViewState& state, PatchUvAdapter& adapter);

private:
  Tool& tool() override;
  const Tool& tool() const override;

  std::unique_ptr<GestureTracker> doAcceptMouseDrag(
    const InputState& inputState) override;

  bool cancel() override;
};

} // namespace tb::ui
