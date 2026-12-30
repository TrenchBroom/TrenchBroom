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
#include "mdl/HitFilter.h"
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
#include "ui/UvRotateTool.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/result.h"
#include "kd/vector_utils.h"

#include "vm/approx.h"
#include "vm/scalar.h"

#include <cmath>
#include <memory>
#include <tuple>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{

TEST_CASE("UvRotateTool")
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

  auto tool = UvRotateTool{document, state, adapter};
  auto& controller = static_cast<ToolController&>(tool);

  // matches the private RotateHandleRadius / RotateHandleWidth constants in
  // UvRotateTool.cpp
  constexpr auto RotateHandleRadius = 32.0;

  // a vertical ray hits the (planar, z = 16) face exactly at (x, y, 16)
  const auto rayAt = [](const vm::vec3d& facePoint) {
    return vm::ray3d{{facePoint.x(), facePoint.y(), 100}, {0, 0, -1}};
  };

  const auto pointOnRing = [&] {
    const auto zoom = double(state.camera.zoom());
    return state.origin + vm::vec3d{RotateHandleRadius / zoom, 0, 0};
  };

  const auto pointOnRingAt = [&](const double degrees) {
    const auto zoom = double(state.camera.zoom());
    const auto radians = vm::to_radians(degrees);
    return state.origin
           + RotateHandleRadius / zoom
               * vm::vec3d{std::cos(radians), std::sin(radians), 0};
  };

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

  SECTION("tool returns itself")
  {
    CHECK(&controller.tool() == static_cast<Tool*>(&tool));
  }

  SECTION("pick")
  {
    SECTION("with an invalid adapter, nothing is hit")
    {
      auto emptyCamera = gl::OrthographicCamera{};
      auto emptyAdapter = BrushFaceUvAdapter{};
      auto emptyState = UvViewState{.camera = emptyCamera};
      auto emptyTool = UvRotateTool{document, emptyState, emptyAdapter};
      auto& emptyController = static_cast<ToolController&>(emptyTool);

      auto inputState = InputState{0.0f, 0.0f};
      inputState.setPickRequest(
        PickRequest{vm::ray3d{{0, 0, 100}, {0, 0, -1}}, emptyCamera});
      auto pickResult = mdl::PickResult{};
      emptyController.pick(inputState, pickResult);

      CHECK(pickResult.empty());
    }

    SECTION("hits the rotate ring")
    {
      const auto inputState = inputStateFor(rayAt(pointOnRing()));

      CHECK(inputState.pickResult()
              .first(mdl::HitFilters::type(UvRotateTool::AngleHandleHitType))
              .isMatch());
    }

    SECTION("does not hit at the origin, far from the ring")
    {
      const auto inputState = inputStateFor(rayAt(state.origin));

      CHECK(!inputState.pickResult()
               .first(mdl::HitFilters::type(UvRotateTool::AngleHandleHitType))
               .isMatch());
    }

    SECTION("does not hit when the ray misses the face's plane")
    {
      auto inputState = InputState{0.0f, 0.0f};
      inputState.setPickRequest(
        PickRequest{vm::ray3d{{0, 0, 100}, {1, 0, 0}}, state.camera});
      auto pickResult = mdl::PickResult{};
      controller.pick(inputState, pickResult);

      CHECK(pickResult.empty());
    }
  }

  SECTION("acceptMouseDrag")
  {
    SECTION("returns nullptr with an unsupported modifier key held")
    {
      auto inputState = inputStateFor(rayAt(pointOnRing()));
      inputState.setModifierKeys(ModifierKeys::Shift);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr with the wrong mouse button")
    {
      auto inputState = inputStateFor(rayAt(pointOnRing()));
      inputState.mouseDown(MouseButtons::Right);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr without a ring hit and without CtrlCmd")
    {
      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("starts a drag on a ring hit")
    {
      auto inputState = inputStateFor(rayAt(pointOnRing()));
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) != nullptr);
    }

    SECTION("with CtrlCmd, starts a drag anywhere on the face")
    {
      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.setModifierKeys(ModifierKeys::CtrlCmd);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) != nullptr);
    }

    SECTION("dragging the ring changes the face's UV rotation")
    {
      auto inputState = inputStateFor(rayAt(pointOnRing()));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);
      REQUIRE(faceHandle.face().uvAttributes().rotation == 0.0f);

      // rotate a quarter turn around the origin
      const auto zoom = double(state.camera.zoom());
      const auto quarterTurnPoint =
        state.origin + vm::vec3d{0, RotateHandleRadius / zoom, 0};
      auto dragInputState = inputStateFor(rayAt(quarterTurnPoint));
      dragInputState.setModifierKeys(ModifierKeys::CtrlCmd);

      CHECK(tracker->update(dragInputState));
      CHECK(faceHandle.face().uvAttributes().rotation == vm::approx{90.0f});
      // the offset keeps the origin, a corner of the face, in place
      CHECK(faceHandle.face().uvAttributes().offset == vm::approx{vm::vec2f{0, 32}});

      SECTION("ending the drag keeps the change")
      {
        const auto rotationAfterDrag = faceHandle.face().uvAttributes().rotation;
        tracker->end(dragInputState);
        CHECK(faceHandle.face().uvAttributes().rotation == rotationAfterDrag);
      }

      SECTION("cancelling the drag reverts the change")
      {
        tracker->cancel();
        CHECK(faceHandle.face().uvAttributes().rotation == 0.0f);
      }
    }

    SECTION("dragging the ring without CtrlCmd snaps the rotation to the face's edges")
    {
      auto inputState = inputStateFor(rayAt(pointOnRing()));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      SECTION("close to an edge, the rotation snaps")
      {
        CHECK(tracker->update(inputStateFor(rayAt(pointOnRingAt(85)))));
        CHECK(faceHandle.face().uvAttributes().rotation == vm::approx{90.0f});
      }

      SECTION("far from an edge, the rotation does not snap")
      {
        CHECK(tracker->update(inputStateFor(rayAt(pointOnRingAt(70)))));
        CHECK(faceHandle.face().uvAttributes().rotation == vm::approx{70.0f});
      }
    }

    SECTION("dragging the ring in either direction snaps the rotation to a slanted edge")
    {
      // the top face is a triangle with edges at 0, 90 and 120 degrees
      auto* prismNode = mdl::addNode(
        map,
        *map.editorContext().currentLayer(),
        std::make_unique<mdl::BrushNode>(
          builder.createBrush(
            std::vector<vm::vec3d>{
              {0, 0, 0},
              {16, 0, 0},
              {0, 16.0 * std::sqrt(3.0), 0},
              {0, 0, 16},
              {16, 0, 16},
              {0, 16.0 * std::sqrt(3.0), 16},
            },
            "material")
          | kdl::value()));
      const auto prismFaceHandle = mdl::BrushFaceHandle{
        *prismNode, *prismNode->brush().findFace(vm::vec3d{0, 0, 1})};

      mdl::deselectAll(map);
      mdl::selectBrushFaces(map, {prismFaceHandle});
      updateUvViewTarget(state, adapter, map.selection());

      const auto [draggedAngle, expectedRotation] =
        GENERATE(values<std::tuple<double, float>>({
          {-237.0, 120.0f},
          {-147.0, 210.0f},
          {-57.0, 300.0f},
          {33.0, 30.0f},
        }));
      CAPTURE(draggedAngle);

      auto inputState = inputStateFor(rayAt(pointOnRingAt(270)));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      CHECK(tracker->update(inputStateFor(rayAt(pointOnRingAt(270 + draggedAngle)))));
      CHECK(
        prismFaceHandle.face().uvAttributes().rotation == vm::approx{expectedRotation});
    }

    SECTION("dragging the ring of a face with a UV offset and scale in several steps")
    {
      REQUIRE(mdl::setBrushFaceAttributes(
        map,
        {
          .xOffset = mdl::SetValue{8.0f},
          .yOffset = mdl::SetValue{4.0f},
          .xScale = mdl::SetValue{2.0f},
          .yScale = mdl::SetValue{4.0f},
        }));

      auto inputState = inputStateFor(rayAt(pointOnRingAt(0)));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      auto dragInputState = inputStateFor(rayAt(pointOnRingAt(30)));
      dragInputState.setModifierKeys(ModifierKeys::CtrlCmd);
      CHECK(tracker->update(dragInputState));
      CHECK(faceHandle.face().uvAttributes().rotation == vm::approx{30.0f});
      CHECK(originInTexelCoords(state, adapter) == vm::approx{vm::vec2f{0, 8}});

      CHECK(tracker->update(inputStateFor(rayAt(pointOnRingAt(85)))));
      CHECK(faceHandle.face().uvAttributes().rotation == vm::approx{90.0f});
      CHECK(originInTexelCoords(state, adapter) == vm::approx{vm::vec2f{0, 8}});
      CHECK(faceHandle.face().uvAttributes().offset == vm::approx{vm::vec2f{8, 12}});
      CHECK(faceHandle.face().uvAttributes().scale == vm::vec2f{2, 4});
    }

    SECTION("returns nullptr when the face's UV scale is zero")
    {
      REQUIRE(mdl::setBrushFaceAttributes(map, {.xScale = mdl::SetValue{0.0f}}));

      auto inputState = inputStateFor(rayAt(pointOnRing()));
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("dragging the ring rotates a patch about the origin")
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

      auto patchTool = UvRotateTool{document, patchState, patchAdapter};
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

      auto inputState = patchInputStateFor(vm::vec2d{48, 16});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = patchController.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      // not close enough to a quarter turn to snap
      CHECK(tracker->update(patchInputStateFor(vm::vec2d{36, 36})));
      CHECK(uvCoords(0, 0) == vm::approx{vm::vec2d{0.25, 0.25 - std::sqrt(0.125)}});
      CHECK(uvCoords(1, 1) == vm::approx{vm::vec2d{0.25, 0.25}});

      CHECK(tracker->update(patchInputStateFor(vm::vec2d{18, 48})));
      CHECK(uvCoords(0, 0) == vm::approx{vm::vec2d{0.5, 0}});
      CHECK(uvCoords(1, 1) == vm::approx{vm::vec2d{0.25, 0.25}});
      CHECK(uvCoords(2, 2) == vm::approx{vm::vec2d{0, 0.5}});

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
