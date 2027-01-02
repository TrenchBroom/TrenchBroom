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

#include <QAbstractButton>
#include <QApplication>
#include <QShowEvent>
#include <QSpinBox>

#include "gl/Material.h"
#include "gl/MaterialCollection.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "mdl/AssetManager.h"
#include "mdl/BezierPatch.h"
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
#include "mdl/MaterialManager.h"
#include "mdl/PatchNode.h"
#include "mdl/WorldNode.h"
#include "ui/AppControllerFixture.h"
#include "ui/InputEvent.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/UvEditor.h"
#include "ui/UvView.h"

#include "kd/result.h"
#include "kd/vector_utils.h"

#include <memory>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

void startDrag(UvView& view, const vm::vec2f& start, const vm::vec2f& end)
{
  using Type = MouseEvent::Type;
  const auto button = MouseEvent::Button::Left;

  view.processEvent(MouseEvent{Type::Down, button, start.x(), start.y()});
  view.processEvent(MouseEvent{Type::DragStart, button, start.x(), start.y()});
  view.processEvent(MouseEvent{Type::Drag, button, end.x(), end.y()});
}

} // namespace

TEST_CASE("UvEditor")
{
  auto appControllerFixture = AppControllerFixture{};
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();

  map.assetManager().materialManager().setMaterialCollections(
    kdl::vec_from(gl::MaterialCollection{kdl::vec_from(
      gl::Material{"material", gl::createTextureResource(gl::Texture{64, 64})})}));

  auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
  auto* brushNode = mdl::addNode(
    map,
    *map.editorContext().currentLayer(),
    std::make_unique<mdl::BrushNode>(
      builder.createCuboid(vm::bbox3d{16.0}, "material") | kdl::value()));

  // in texel coordinates, the control points are at 0, 64 and 128 along each axis
  // clang-format off
  auto* patchNode = mdl::addNode(map, *map.editorContext().currentLayer(), std::make_unique<mdl::PatchNode>(mdl::BezierPatch{3, 3, {
    {{0, 0, 0}, {0, 0}}, {{1, 0, 1}, {1, 0}}, {{2, 0, 0}, {2, 0}},
    {{0, 1, 1}, {0, 1}}, {{1, 1, 2}, {1, 1}}, {{2, 1, 1}, {2, 1}},
    {{0, 2, 0}, {0, 2}}, {{1, 2, 1}, {1, 2}}, {{2, 2, 0}, {2, 2}},
  }, "material"}));
  // clang-format on

  const auto centerUvCoords = [&]() {
    return patchNode->patch().controlPoints()[4].uvCoords;
  };

  auto editor = UvEditor{appControllerFixture.appController(), document};

  auto* faceUvView = editor.findChild<UvView*>("UvEditor_FaceUvView");
  auto* patchUvView = editor.findChild<UvView*>("UvEditor_PatchUvView");
  REQUIRE(faceUvView != nullptr);
  REQUIRE(patchUvView != nullptr);

  // The tests never really show the views because that requires OpenGL. The patch is
  // shown at a zoom of 1.5, and its central control point is at the center of the view.
  const auto selectAndShowPatch = [&]() {
    mdl::selectNodes(map, {patchNode});
    patchUvView->resize(320, 240);

    auto event = QShowEvent{};
    QApplication::sendEvent(patchUvView, &event);
  };

  SECTION("shows the view for the selected object")
  {
    CHECK(faceUvView->isVisibleTo(&editor));
    CHECK(!patchUvView->isVisibleTo(&editor));

    mdl::selectNodes(map, {patchNode});
    CHECK(!faceUvView->isVisibleTo(&editor));
    CHECK(patchUvView->isVisibleTo(&editor));

    mdl::deselectAll(map);
    mdl::selectBrushFaces(map, {mdl::BrushFaceHandle{*brushNode, 0}});
    CHECK(faceUvView->isVisibleTo(&editor));
    CHECK(!patchUvView->isVisibleTo(&editor));
  }

  SECTION("the grid controls subdivide the grid of the patch view")
  {
    auto* xSubDivisionEditor = editor.findChild<QSpinBox*>("UvEditor_XSubDivisionEditor");
    REQUIRE(xSubDivisionEditor != nullptr);

    xSubDivisionEditor->setValue(4);
    selectAndShowPatch();

    // the control point moves by 13 1/3 texels and snaps to the grid line at 80 texels
    startDrag(*patchUvView, {160, 120}, {180, 120});
    CHECK(centerUvCoords() == vm::vec2d{1.25, 1});

    REQUIRE(editor.cancelMouseDrag());
  }

  SECTION("buttons")
  {
    auto* resetUvButton = editor.findChild<QAbstractButton*>("UvEditor_ResetUvButton");
    auto* resetUvToWorldButton =
      editor.findChild<QAbstractButton*>("UvEditor_ResetUvToWorldButton");
    auto* flipUAxisButton =
      editor.findChild<QAbstractButton*>("UvEditor_FlipUAxisButton");
    auto* flipVAxisButton =
      editor.findChild<QAbstractButton*>("UvEditor_FlipVAxisButton");
    auto* rotateUvCCWButton =
      editor.findChild<QAbstractButton*>("UvEditor_RotateUvCCWButton");
    auto* rotateUvCWButton =
      editor.findChild<QAbstractButton*>("UvEditor_RotateUvCWButton");
    REQUIRE(resetUvButton != nullptr);
    REQUIRE(resetUvToWorldButton != nullptr);
    REQUIRE(flipUAxisButton != nullptr);
    REQUIRE(flipVAxisButton != nullptr);
    REQUIRE(rotateUvCCWButton != nullptr);
    REQUIRE(rotateUvCWButton != nullptr);

    const auto faceScale = [&]() {
      return brushNode->brush().face(0).uvAttributes().scale;
    };
    const auto topLeftUvCoords = [&]() {
      return patchNode->patch().controlPoints()[0].uvCoords;
    };

    SECTION("are disabled if nothing is selected")
    {
      CHECK(!resetUvButton->isEnabled());
      CHECK(!resetUvToWorldButton->isEnabled());
      CHECK(!flipUAxisButton->isEnabled());
      CHECK(!flipVAxisButton->isEnabled());
      CHECK(!rotateUvCCWButton->isEnabled());
      CHECK(!rotateUvCWButton->isEnabled());
    }

    SECTION("are enabled if a brush face is selected")
    {
      mdl::selectBrushFaces(map, {mdl::BrushFaceHandle{*brushNode, 0}});

      CHECK(resetUvButton->isEnabled());
      CHECK(resetUvToWorldButton->isEnabled());
      CHECK(flipUAxisButton->isEnabled());
      CHECK(flipVAxisButton->isEnabled());
      CHECK(rotateUvCCWButton->isEnabled());
      CHECK(rotateUvCWButton->isEnabled());
    }

    SECTION("only flip and rotate are enabled if a patch is selected")
    {
      mdl::selectNodes(map, {patchNode});

      CHECK(!resetUvButton->isEnabled());
      CHECK(!resetUvToWorldButton->isEnabled());
      CHECK(flipUAxisButton->isEnabled());
      CHECK(flipVAxisButton->isEnabled());
      CHECK(rotateUvCCWButton->isEnabled());
      CHECK(rotateUvCWButton->isEnabled());
    }

    SECTION("flip and rotate the patch about its center")
    {
      mdl::selectNodes(map, {patchNode});
      REQUIRE(topLeftUvCoords() == vm::vec2d{0, 0});

      SECTION("flip U")
      {
        flipUAxisButton->click();
        CHECK(topLeftUvCoords() == vm::vec2d{2, 0});
      }

      SECTION("flip V")
      {
        flipVAxisButton->click();
        CHECK(topLeftUvCoords() == vm::vec2d{0, 2});
      }

      SECTION("rotate counter-clockwise")
      {
        rotateUvCCWButton->click();
        CHECK(topLeftUvCoords() == vm::vec2d{0, 2});
      }

      SECTION("rotate clockwise")
      {
        rotateUvCWButton->click();
        CHECK(topLeftUvCoords() == vm::vec2d{2, 0});
      }
    }

    SECTION("change selected brushes and a selected patch in one step")
    {
      mdl::selectNodes(map, {brushNode, patchNode});
      REQUIRE(faceScale() == vm::vec2f{1, 1});

      flipUAxisButton->click();
      CHECK(faceScale() == vm::vec2f{-1, 1});
      CHECK(topLeftUvCoords() == vm::vec2d{2, 0});

      map.undoCommand();
      CHECK(faceScale() == vm::vec2f{1, 1});
      CHECK(topLeftUvCoords() == vm::vec2d{0, 0});
    }
  }

  SECTION("cancelMouseDrag")
  {
    selectAndShowPatch();
    CHECK(!editor.cancelMouseDrag());

    startDrag(*patchUvView, {160, 120}, {180, 120});
    REQUIRE(centerUvCoords() != vm::vec2d{1, 1});

    CHECK(editor.cancelMouseDrag());
    CHECK(centerUvCoords() == vm::vec2d{1, 1});
  }
}

} // namespace tb::ui
