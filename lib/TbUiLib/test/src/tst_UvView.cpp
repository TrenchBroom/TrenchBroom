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

#include <QApplication>
#include <QShowEvent>

#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/LayerNode.h" // IWYU pragma: keep
#include "mdl/Map.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/WorldNode.h"
#include "ui/AppControllerFixture.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/InputEvent.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/UvView.h"

#include "kd/result.h"

#include <memory>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

// The tests never really show the view because that requires OpenGL.
void sendShowEvent(QWidget& widget)
{
  auto event = QShowEvent{};
  QApplication::sendEvent(&widget, &event);
}

void drag(UvView& view, const vm::vec2f& start, const vm::vec2f& end)
{
  using Type = MouseEvent::Type;
  const auto button = MouseEvent::Button::Left;

  view.processEvent(MouseEvent{Type::Down, button, start.x(), start.y()});
  view.processEvent(MouseEvent{Type::DragStart, button, start.x(), start.y()});
  view.processEvent(MouseEvent{Type::Drag, button, end.x(), end.y()});
  view.processEvent(MouseEvent{Type::DragEnd, button, end.x(), end.y()});
  view.processEvent(MouseEvent{Type::Up, button, end.x(), end.y()});
}

} // namespace

TEST_CASE("UvView")
{
  auto appControllerFixture = AppControllerFixture{};
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();

  auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
  auto brush = builder.createCuboid(vm::bbox3d{256.0}, "material") | kdl::value();
  const auto topFaceIndex = *brush.findFace(vm::vec3d{0, 0, 1});

  auto* brushNode = mdl::addNode(
    map,
    *map.editorContext().currentLayer(),
    std::make_unique<mdl::BrushNode>(std::move(brush)));
  const auto faceHandle = mdl::BrushFaceHandle{*brushNode, topFaceIndex};

  auto view = UvView{
    appControllerFixture.appController(),
    document,
    std::make_unique<BrushFaceUvAdapter>()};

  SECTION("fits the zoom when it is shown if the target changed while it was hidden")
  {
    view.resize(320, 240);
    mdl::selectBrushFaces(map, {faceHandle});
    sendShowEvent(view);

    // the 512x512 face fits into the 240 points high view minus its margins of 24 points
    // at a zoom of 0.375, so 30 points are 80 units
    drag(view, {160, 120}, {190, 120});
    CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{-80, 0});
  }

  SECTION("keeps the zoom when it is shown again with the same target")
  {
    view.resize(320, 240);
    mdl::selectBrushFaces(map, {faceHandle});
    sendShowEvent(view);

    view.resize(640, 480);
    sendShowEvent(view);

    drag(view, {320, 240}, {350, 240});
    CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{-80, 0});
  }
}

} // namespace tb::ui
