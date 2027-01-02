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

#include "gl/Camera.h"
#include "gl/Material.h"
#include "gl/MaterialCollection.h"
#include "gl/OrthographicCamera.h"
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
#include "mdl/Map_Brushes.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/PatchNode.h"
#include "mdl/PickResult.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "mdl/UvAttributes.h"
#include "mdl/WorldNode.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/PatchUvAdapter.h"
#include "ui/PickRequest.h"
#include "ui/ToolController.h"
#include "ui/UvOffsetTool.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/result.h"
#include "kd/vector_utils.h"

#include "vm/approx.h"

#include <memory>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("UvOffsetTool")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();

  map.assetManager().materialManager().setMaterialCollections(
    kdl::vec_from(gl::MaterialCollection{kdl::vec_from(
      gl::Material{"material", gl::createTextureResource(gl::Texture{64, 64})})}));

  auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
  auto brush = builder.createCuboid(vm::bbox3d{16.0}, "material") | kdl::value();
  const auto topFaceIndex = *brush.findFace(vm::vec3d{0, 0, 1});

  auto* brushNode = mdl::addNode(
    map,
    *map.editorContext().currentLayer(),
    std::make_unique<mdl::BrushNode>(std::move(brush)));

  const auto faceHandle = mdl::BrushFaceHandle{*brushNode, topFaceIndex};
  mdl::selectBrushFaces(map, {faceHandle});
  REQUIRE(faceHandle.face().material() != nullptr);

  auto camera = gl::OrthographicCamera{
    1.0f,
    8000.0f,
    gl::Camera::Viewport{0, 0, 1024, 768},
    vm::vec3f{0, 0, 100},
    vm::vec3f{0, 0, -1},
    vm::vec3f{0, 1, 0}};
  auto adapter = BrushFaceUvAdapter{};
  auto state = UvViewState{.camera = camera};
  updateUvViewTarget(state, adapter, map.selection());

  auto tool = UvOffsetTool{document, state, adapter};
  auto& controller = static_cast<ToolController&>(tool);

  // a vertical ray hits the (planar, z = 16) face exactly at (x, y, 16)
  const auto rayAt = [](const vm::vec3d& facePoint) {
    return vm::ray3d{{facePoint.x(), facePoint.y(), 100}, {0, 0, -1}};
  };

  const auto inputStateFor = [&](const vm::ray3d& ray) {
    auto inputState = InputState{0.0f, 0.0f};
    inputState.setPickRequest(PickRequest{ray, state.camera});
    return inputState;
  };

  SECTION("cancel always returns false")
  {
    CHECK(!controller.cancel());
  }

  SECTION("tool returns itself")
  {
    CHECK(&controller.tool() == static_cast<Tool*>(&tool));
  }

  SECTION("acceptMouseDrag")
  {
    SECTION("returns nullptr with a modifier key held")
    {
      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.setModifierKeys(ModifierKeys::Shift);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr with the wrong mouse button")
    {
      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.mouseDown(MouseButtons::Right);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("starts a drag anywhere on the face")
    {
      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) != nullptr);
    }

    SECTION("dragging the face pans the UV offset")
    {
      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);
      REQUIRE(faceHandle.face().uvAttributes().offset == vm::vec2f{0, 0});

      auto dragInputState = inputStateFor(rayAt(state.origin + vm::vec3d{17, 0, 0}));
      dragInputState.setModifierKeys(ModifierKeys::CtrlCmd);
      CHECK(tracker->update(dragInputState));

      const auto offsetAfterDrag = faceHandle.face().uvAttributes().offset;
      CHECK(offsetAfterDrag == vm::vec2f{-17, 0});

      SECTION("ending the drag keeps the change")
      {
        tracker->end(dragInputState);
        CHECK(faceHandle.face().uvAttributes().offset == offsetAfterDrag);
      }

      SECTION("cancelling the drag reverts the change")
      {
        tracker->cancel();
        CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{0, 0});
      }
    }

    SECTION("dragging without the snapping modifier still pans the offset")
    {
      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      // no CtrlCmd held, so this exercises the snapDelta() codepath: the face's vertices
      // at x = -16 and x = 16 end up at u = -33 and u = -1, and the latter is close
      // enough to the grid line at u = 0 to snap the offset by another texel
      const auto dragInputState =
        inputStateFor(rayAt(state.origin + vm::vec3d{17, 0, 0}));
      CHECK(tracker->update(dragInputState));

      CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{-16, 0});
    }

    SECTION("dragging a face with a UV offset and scale")
    {
      REQUIRE(mdl::setBrushFaceAttributes(
        map,
        {
          .xOffset = mdl::SetValue{8.0f},
          .yOffset = mdl::SetValue{4.0f},
          .xScale = mdl::SetValue{2.0f},
          .yScale = mdl::SetValue{4.0f},
        }));

      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      SECTION("with CtrlCmd, moves the offset by the scaled distance")
      {
        auto dragInputState = inputStateFor(rayAt(state.origin + vm::vec3d{17, -12, 0}));
        dragInputState.setModifierKeys(ModifierKeys::CtrlCmd);
        CHECK(tracker->update(dragInputState));

        // (8, 4) - (17, 12) / (2, 4)
        CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{-0.5f, 1});
      }

      SECTION("in several steps, snaps each step")
      {
        // moves by 5.2 texels, but nothing is close to the grid, so this is rounded to 5
        CHECK(
          tracker->update(inputStateFor(rayAt(state.origin + vm::vec3d{10.4, 0, 0}))));
        CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{3, 4});

        // moves by 9 more texels, so the face's vertices at x = -16 and x = 16 end up at
        // u = -14 and u = 2, and the latter snaps to the grid line at u = 0
        CHECK(tracker->update(inputStateFor(rayAt(state.origin + vm::vec3d{28, 0, 0}))));
        CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{-8, 4});
      }
    }

    SECTION("dragging without a texture rounds the offset delta")
    {
      auto untexturedBrush = brushNode->brush();
      untexturedBrush.face(topFaceIndex).setMaterial(nullptr);
      brushNode->setBrush(std::move(untexturedBrush));

      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      const auto dragInputState =
        inputStateFor(rayAt(state.origin + vm::vec3d{20.4, 0, 0}));
      CHECK(tracker->update(dragInputState));

      CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{-20, 0});
    }

    SECTION("dragging a patch moves its control points in several steps")
    {
      // in texel coordinates, the control points are at 0, 16 and 32
      // clang-format off
      auto* patchNode = mdl::addNode(map, *map.editorContext().currentLayer(), std::make_unique<mdl::PatchNode>(mdl::BezierPatch{3, 3, {
        {{0, 0, 0}, {0, 0   }}, {{1, 0, 0}, {0.25, 0   }}, {{2, 0, 0}, {0.5, 0   }},
        {{0, 1, 0}, {0, 0.25}}, {{1, 1, 0}, {0.25, 0.25}}, {{2, 1, 0}, {0.5, 0.25}},
        {{0, 2, 0}, {0, 0.5 }}, {{1, 2, 0}, {0.25, 0.5 }}, {{2, 2, 0}, {0.5, 0.5 }},
      }, "material"}));
      // clang-format on
      REQUIRE(patchNode->patch().material() != nullptr);

      mdl::deselectAll(map);
      mdl::selectNodes(map, {patchNode});

      auto patchAdapter = PatchUvAdapter{};
      auto patchState = UvViewState{.camera = camera};
      updateUvViewTarget(patchState, patchAdapter, map.selection());
      camera.setZoom(1.0f);

      auto patchTool = UvOffsetTool{document, patchState, patchAdapter};
      auto& patchController = static_cast<ToolController&>(patchTool);

      const auto patchInputStateFor = [&](const vm::vec2d& texelCoords) {
        auto inputState = InputState{0.0f, 0.0f};
        inputState.setPickRequest(PickRequest{
          vm::ray3d{vm::vec3d{texelCoords, -100}, vm::vec3d{0, 0, 1}}, camera});
        return inputState;
      };

      const auto uvCoords = [&](const size_t row, const size_t col) {
        return patchNode->patch().controlPoint(row, col).uvCoords;
      };

      auto inputState = patchInputStateFor(vm::vec2d{20, 10});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = patchController.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      // nothing is close to a vertical grid line, so this is rounded to 10 texels, but
      // the first row stays on the horizontal grid line at v = 0
      CHECK(tracker->update(patchInputStateFor(vm::vec2d{30.4, 11})));
      CHECK(uvCoords(0, 0) == vm::approx{vm::vec2d{10.0 / 64.0, 0}});
      CHECK(uvCoords(2, 2) == vm::approx{vm::vec2d{42.0 / 64.0, 0.5}});

      // the last column ends up at u = 62 and snaps to the grid line at u = 64
      CHECK(tracker->update(patchInputStateFor(vm::vec2d{50, 11})));
      CHECK(uvCoords(0, 0) == vm::approx{vm::vec2d{0.5, 0}});
      CHECK(uvCoords(2, 2) == vm::approx{vm::vec2d{1, 0.5}});

      SECTION("ending the drag keeps the change")
      {
        tracker->end(inputState);
        CHECK(uvCoords(2, 2) == vm::approx{vm::vec2d{1, 0.5}});
      }

      SECTION("cancelling the drag reverts the change")
      {
        tracker->cancel();
        CHECK(uvCoords(0, 0) == vm::vec2d{0, 0});
        CHECK(uvCoords(2, 2) == vm::vec2d{0.5, 0.5});
      }
    }
  }
}

} // namespace tb::ui
