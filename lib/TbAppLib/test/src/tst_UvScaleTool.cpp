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
#include "mdl/Hit.h"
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
#include "ui/UvScaleTool.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/result.h"
#include "kd/vector_utils.h"

#include "vm/approx.h"

#include <memory>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("UvScaleTool")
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

  auto tool = UvScaleTool{document, state, adapter};
  auto& controller = static_cast<ToolController&>(tool);

  const auto inputStateFor = [&](const vm::ray3d& ray) {
    auto inputState = InputState{0.0f, 0.0f};
    inputState.setPickRequest(PickRequest{ray, state.camera});
    auto pickResult = mdl::PickResult{};
    controller.pick(inputState, pickResult);
    inputState.setPickResult(std::move(pickResult));
    return inputState;
  };

  SECTION("cancel always returns false")
  {
    CHECK(!controller.cancel());
  }

  SECTION("pick")
  {
    SECTION("with an invalid adapter, nothing is hit")
    {
      auto emptyCamera = gl::OrthographicCamera{};
      auto emptyAdapter = BrushFaceUvAdapter{};
      auto emptyState = UvViewState{.camera = emptyCamera};
      auto emptyTool = UvScaleTool{document, emptyState, emptyAdapter};
      auto& emptyController = static_cast<ToolController&>(emptyTool);

      auto inputState = InputState{0.0f, 0.0f};
      inputState.setPickRequest(
        PickRequest{vm::ray3d{{0, 0, 100}, {0, 0, -1}}, emptyCamera});

      auto pickResult = mdl::PickResult{};
      emptyController.pick(inputState, pickResult);
      CHECK(pickResult.empty());
    }

    SECTION("hits both scale handles at a grid intersection")
    {
      const auto inputState = inputStateFor(vm::ray3d{{0, 0, 100}, {0, 0, -1}});

      CHECK(
        inputState.pickResult()
          .all(mdl::HitFilters::type(UvScaleTool::XHandleHitType))
          .size()
        == 1u);
      CHECK(
        inputState.pickResult()
          .all(mdl::HitFilters::type(UvScaleTool::YHandleHitType))
          .size()
        == 1u);
    }
  }

  SECTION("acceptMouseDrag")
  {
    SECTION("returns nullptr with a modifier key held")
    {
      auto inputState = inputStateFor(vm::ray3d{{0, 0, 100}, {0, 0, -1}});
      inputState.setModifierKeys(ModifierKeys::Shift);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr with the wrong mouse button")
    {
      auto inputState = inputStateFor(vm::ray3d{{0, 0, 100}, {0, 0, -1}});
      inputState.mouseDown(MouseButtons::Right);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr when no handle is hit")
    {
      // far from any grid intersection
      auto inputState = inputStateFor(vm::ray3d{{32, 32, 100}, {0, 0, -1}});
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr when the pick ray does not hit the face's plane")
    {
      // a handle hit is present, but the ray is parallel to the face's boundary
      auto inputState = InputState{0.0f, 0.0f};
      inputState.setPickRequest(
        PickRequest{vm::ray3d{{0, 0, 100}, {1, 0, 0}}, state.camera});
      auto pickResult = mdl::PickResult{};
      pickResult.addHit(mdl::Hit{
        UvScaleTool::XHandleHitType, 0.0, vm::vec3d{0, 0, 100}, vm::vec2d{0, 0}});
      inputState.setPickResult(std::move(pickResult));
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("dragging a handle changes the face's UV scale or offset")
    {
      auto inputState = inputStateFor(vm::ray3d{{0, 0, 100}, {0, 0, -1}});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      REQUIRE(faceHandle.face().uvAttributes().scale == vm::vec2f{1, 1});
      REQUIRE(faceHandle.face().uvAttributes().offset == vm::vec2f{0, 0});

      const auto dragInputState = inputStateFor(vm::ray3d{{32, 0, 100}, {0, 0, -1}});
      CHECK(tracker->update(dragInputState));

      const auto draggedScale = faceHandle.face().uvAttributes().scale;
      const auto draggedOffset = faceHandle.face().uvAttributes().offset;
      // the handle was 16 units from the origin at the face's corner and is now 48 units
      // away; the offset keeps the origin in place
      CHECK(draggedScale == vm::approx{vm::vec2f{3, 1}});
      CHECK(draggedOffset == vm::approx{vm::vec2f{-32.0f / 3.0f, 0}});

      SECTION("ending the drag keeps the change")
      {
        tracker->end(dragInputState);
        CHECK(faceHandle.face().uvAttributes().scale == draggedScale);
        CHECK(faceHandle.face().uvAttributes().offset == draggedOffset);
      }

      SECTION("cancelling the drag reverts the change")
      {
        tracker->cancel();
        CHECK(faceHandle.face().uvAttributes().scale == vm::vec2f{1, 1});
        CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{0, 0});
      }
    }

    SECTION("dragging a handle close to a face vertex")
    {
      auto inputState = inputStateFor(vm::ray3d{{0, 0, 100}, {0, 0, -1}});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      auto dragInputState = inputStateFor(vm::ray3d{{15, 0, 100}, {0, 0, -1}});

      SECTION("snaps the handle to the vertex")
      {
        // the vertex at x = 16 is 32 units from the origin
        CHECK(tracker->update(dragInputState));
        CHECK(faceHandle.face().uvAttributes().scale == vm::approx{vm::vec2f{2, 1}});
      }

      SECTION("does not snap with CtrlCmd")
      {
        dragInputState.setModifierKeys(ModifierKeys::CtrlCmd);
        CHECK(tracker->update(dragInputState));
        CHECK(
          faceHandle.face().uvAttributes().scale == vm::approx{vm::vec2f{1.9375f, 1}});
      }
    }

    SECTION("dragging a handle across the origin")
    {
      // the origin is at x = -16 and the handle at x = 0
      auto inputState = inputStateFor(vm::ray3d{{1, 8, 100}, {0, 0, -1}});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      // the handle would snap to the origin, which would make the scale 0
      CHECK(tracker->update(inputStateFor(vm::ray3d{{-14, 8, 100}, {0, 0, -1}})));
      CHECK(faceHandle.face().uvAttributes().scale == vm::vec2f{1, 1});

      SECTION("the handle follows the mouse when dragging back")
      {
        CHECK(tracker->update(inputStateFor(vm::ray3d{{9, 8, 100}, {0, 0, -1}})));
        CHECK(faceHandle.face().uvAttributes().scale == vm::approx{vm::vec2f{1.5f, 1}});
      }

      SECTION("the handle follows the mouse to the other side")
      {
        CHECK(tracker->update(inputStateFor(vm::ray3d{{-23, 8, 100}, {0, 0, -1}})));
        CHECK(faceHandle.face().uvAttributes().scale == vm::approx{vm::vec2f{-0.5f, 1}});
      }
    }

    SECTION("dragging a handle of a face with a UV offset and scale in several steps")
    {
      REQUIRE(mdl::setBrushFaceAttributes(
        map,
        {
          .xOffset = mdl::SetValue{-2.0f},
          .yOffset = mdl::SetValue{-1.0f},
          .xScale = mdl::SetValue{2.0f},
          .yScale = mdl::SetValue{4.0f},
        }));

      // the grid lines at u = 0 and v = 0 meet at world (4, -4, 16)
      auto inputState = inputStateFor(vm::ray3d{{4, -4, 100}, {0, 0, -1}});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);
      REQUIRE(originInTexelCoords(state, adapter) == vm::approx{vm::vec2f{-10, 3}});

      // the handle is 10 texels from the origin and is now 26 units away
      auto dragInputState = inputStateFor(vm::ray3d{{10, -4, 100}, {0, 0, -1}});
      dragInputState.setModifierKeys(ModifierKeys::CtrlCmd);
      CHECK(tracker->update(dragInputState));
      CHECK(faceHandle.face().uvAttributes().scale == vm::approx{vm::vec2f{2.6f, 4}});
      CHECK(originInTexelCoords(state, adapter) == vm::approx{vm::vec2f{-10, 3}});

      // snaps to the vertex at x = 16, which is 32 units from the origin
      CHECK(tracker->update(inputStateFor(vm::ray3d{{15, -4, 100}, {0, 0, -1}})));
      CHECK(faceHandle.face().uvAttributes().scale == vm::approx{vm::vec2f{3.2f, 4}});
      CHECK(originInTexelCoords(state, adapter) == vm::approx{vm::vec2f{-10, 3}});
      CHECK(faceHandle.face().uvAttributes().offset == vm::approx{vm::vec2f{-5, -1}});
    }

    SECTION("update fails when the pick ray does not hit the face's plane")
    {
      auto inputState = inputStateFor(vm::ray3d{{0, 0, 100}, {0, 0, -1}});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      const auto dragInputState = inputStateFor(vm::ray3d{{0, 0, 100}, {1, 0, 0}});
      CHECK(!tracker->update(dragInputState));
      CHECK(faceHandle.face().uvAttributes().scale == vm::vec2f{1, 1});
    }

    SECTION("returns nullptr when the face's UV scale is zero")
    {
      REQUIRE(mdl::setBrushFaceAttributes(map, {.xScale = mdl::SetValue{0.0f}}));

      auto inputState = inputStateFor(vm::ray3d{{0, 0, 100}, {0, 0, -1}});
      inputState.mouseDown(MouseButtons::Left);

      REQUIRE(inputState.pickResult().all().size() == 2u);
      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("dragging an edge of a patch's bounds scales the patch")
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

      auto patchTool = UvScaleTool{document, patchState, patchAdapter};
      auto& patchController = static_cast<ToolController&>(patchTool);

      const auto patchInputStateFor = [&](const vm::vec2d& texelCoords) {
        auto inputState = InputState{0.0f, 0.0f};
        inputState.setPickRequest(PickRequest{
          vm::ray3d{vm::vec3d{texelCoords, -100}, vm::vec3d{0, 0, 1}}, camera});
        auto pickResult = mdl::PickResult{};
        patchController.pick(inputState, pickResult);
        inputState.setPickResult(std::move(pickResult));
        return inputState;
      };

      const auto uvCoords = [&](const size_t row, const size_t col) {
        return patchNode->patch().controlPoint(row, col).uvCoords;
      };

      REQUIRE(patchState.origin == vm::vec3d{16, 16, 0});

      // two units to the left of the right edge
      auto inputState = patchInputStateFor(vm::vec2d{30, 8});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = patchController.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      // moves the edge to u = 40, which is not close to a grid line
      CHECK(tracker->update(patchInputStateFor(vm::vec2d{38, 20})));
      CHECK(uvCoords(0, 0) == vm::approx{vm::vec2d{-8.0 / 64.0, 0}});
      CHECK(uvCoords(1, 1) == vm::approx{vm::vec2d{0.25, 0.25}});
      CHECK(uvCoords(2, 2) == vm::approx{vm::vec2d{40.0 / 64.0, 0.5}});

      // moves the edge to u = 60, which snaps to the grid line at u = 64
      CHECK(tracker->update(patchInputStateFor(vm::vec2d{58, 20})));
      CHECK(uvCoords(0, 0) == vm::approx{vm::vec2d{-0.5, 0}});
      CHECK(uvCoords(1, 1) == vm::approx{vm::vec2d{0.25, 0.25}});
      CHECK(uvCoords(2, 2) == vm::approx{vm::vec2d{1, 0.5}});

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
