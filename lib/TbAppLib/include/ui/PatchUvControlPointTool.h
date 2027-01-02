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

#include "mdl/HitType.h"
#include "ui/Tool.h"
#include "ui/ToolController.h"

#include <memory>

namespace tb::ui
{
class GestureTracker;
class MapDocument;
class PatchUvAdapter;
struct UvViewState;

/**
 * Selects the control points of a patch by clicking on them and moves the selected ones
 * by dragging one of them.
 *
 * The adapter stores the selected control points and renders all of them.
 */
class PatchUvControlPointTool : public ToolController, public Tool
{
public:
  /**
   * The target of a hit is the index of the control point.
   */
  static const mdl::HitType::Type ControlPointHitType;

private:
  MapDocument& m_document;
  const UvViewState& m_state;
  PatchUvAdapter& m_adapter;

public:
  PatchUvControlPointTool(
    MapDocument& document, const UvViewState& state, PatchUvAdapter& adapter);

private:
  Tool& tool() override;
  const Tool& tool() const override;

  void pick(const InputState& inputState, mdl::PickResult& pickResult) override;

  bool mouseClick(const InputState& inputState) override;

  std::unique_ptr<GestureTracker> doAcceptMouseDrag(
    const InputState& inputState) override;

  void render(
    const InputState& inputState,
    render::RenderContext& renderContext,
    render::RenderBatch& renderBatch) override;

  bool cancel() override;
};

} // namespace tb::ui
