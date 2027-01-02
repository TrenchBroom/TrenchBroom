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
#include "gl/OrthographicCamera.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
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
#include "mdl/MapFixture.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/PatchNode.h"
#include "mdl/PickResult.h"
#include "mdl/WorldNode.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/PatchUvAdapter.h"
#include "ui/PickRequest.h"
#include "ui/ToolController.h"
#include "ui/UvOriginTool.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/result.h"

#include "vm/approx.h"

#include <memory>
#include <utility>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("UvOriginTool")
{
  // declared before the fixture, so it outlives (is destroyed after) the brush that
  // references it via a raw, non-owning pointer
  auto material =
    gl::Material{"material", gl::createTextureResource(gl::Texture{64, 64})};

  auto fixture = mdl::MapFixture{};
  auto& map = fixture.create();

  auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
  auto brush = builder.createCuboid(vm::bbox3d{16.0}, "material") | kdl::value();
  const auto topFaceIndex = *brush.findFace(vm::vec3d{0, 0, 1});

  auto* brushNode = mdl::addNode(
    map,
    *map.editorContext().currentLayer(),
    std::make_unique<mdl::BrushNode>(std::move(brush)));

  // addNodes resolves materials by name against the (empty, in this fixture) material
  // collection, which would clear a material set before insertion. Set it afterwards,
  // directly via setBrush, which does not touch material resolution.
  auto updatedBrush = brushNode->brush();
  updatedBrush.face(topFaceIndex).setMaterial(&material);
  brushNode->setBrush(std::move(updatedBrush));

  const auto faceHandle = mdl::BrushFaceHandle{*brushNode, topFaceIndex};
  mdl::selectBrushFaces(map, {faceHandle});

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

  auto tool = UvOriginTool{state, adapter};
  auto& controller = static_cast<ToolController&>(tool);

  // a vertical ray hits the (planar, z = 16) face exactly at (x, y, 16)
  const auto rayAt = [](const vm::vec3d& facePoint) {
    return vm::ray3d{{facePoint.x(), facePoint.y(), 100}, {0, 0, -1}};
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
    CHECK(&controller.tool() == &tool);
  }

  SECTION("pick")
  {
    SECTION("with an invalid adapter, nothing is hit")
    {
      auto emptyCamera = gl::OrthographicCamera{};
      auto emptyAdapter = BrushFaceUvAdapter{};
      auto emptyState = UvViewState{.camera = emptyCamera};
      auto emptyTool = UvOriginTool{emptyState, emptyAdapter};
      auto& emptyController = static_cast<ToolController&>(emptyTool);

      auto inputState = InputState{0.0f, 0.0f};
      inputState.setPickRequest(
        PickRequest{vm::ray3d{{0, 0, 100}, {0, 0, -1}}, emptyCamera});
      auto pickResult = mdl::PickResult{};
      emptyController.pick(inputState, pickResult);

      CHECK(pickResult.empty());
    }

    SECTION("hits both handles near the origin point")
    {
      const auto inputState = inputStateFor(rayAt(state.origin));

      CHECK(inputState.pickResult()
              .first(mdl::HitFilters::type(UvOriginTool::XHandleHitType))
              .isMatch());
      CHECK(inputState.pickResult()
              .first(mdl::HitFilters::type(UvOriginTool::YHandleHitType))
              .isMatch());
    }

    SECTION("hits only the X handle away from the origin")
    {
      auto x1 = vm::vec3d{}, x2 = vm::vec3d{}, y1 = vm::vec3d{}, y2 = vm::vec3d{};
      computeOriginHandleVertices(state, adapter, x1, x2, y1, y2);

      const auto inputState = inputStateFor(rayAt(x2));

      CHECK(inputState.pickResult()
              .first(mdl::HitFilters::type(UvOriginTool::XHandleHitType))
              .isMatch());
      CHECK(!inputState.pickResult()
               .first(mdl::HitFilters::type(UvOriginTool::YHandleHitType))
               .isMatch());
    }

    SECTION("hits only the Y handle away from the origin")
    {
      auto x1 = vm::vec3d{}, x2 = vm::vec3d{}, y1 = vm::vec3d{}, y2 = vm::vec3d{};
      computeOriginHandleVertices(state, adapter, x1, x2, y1, y2);

      const auto inputState = inputStateFor(rayAt(y2));

      CHECK(!inputState.pickResult()
               .first(mdl::HitFilters::type(UvOriginTool::XHandleHitType))
               .isMatch());
      CHECK(inputState.pickResult()
              .first(mdl::HitFilters::type(UvOriginTool::YHandleHitType))
              .isMatch());
    }

    SECTION("hits nothing far from both handles")
    {
      const auto inputState = inputStateFor(rayAt(vm::vec3d{5, 5, 16}));

      CHECK(inputState.pickResult().empty());
    }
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

    SECTION("returns nullptr when no handle is hit")
    {
      auto inputState = inputStateFor(rayAt(vm::vec3d{5, 5, 16}));
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("dragging the origin handle moves the origin")
    {
      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      const auto originBefore = originInViewCoords(state, adapter);

      auto x1 = vm::vec3d{}, x2 = vm::vec3d{}, y1 = vm::vec3d{}, y2 = vm::vec3d{};
      computeOriginHandleVertices(state, adapter, x1, x2, y1, y2);

      auto dragInputState = inputStateFor(rayAt(y2));
      dragInputState.setModifierKeys(ModifierKeys::CtrlCmd);
      CHECK(tracker->update(dragInputState));

      CHECK(originBefore == vm::vec2f{-16, 16});
      CHECK(originInViewCoords(state, adapter) == vm::approx{vm::vec2f{170.5f, 16}});

      // the no-op overrides should not crash
      tracker->end(dragInputState);
      tracker->cancel();
    }

    SECTION("dragging without the snapping modifier still moves the origin")
    {
      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      const auto originBefore = originInViewCoords(state, adapter);

      auto x1 = vm::vec3d{}, x2 = vm::vec3d{}, y1 = vm::vec3d{}, y2 = vm::vec3d{};
      computeOriginHandleVertices(state, adapter, x1, x2, y1, y2);

      // no CtrlCmd held, so this exercises the snapDelta() codepath
      const auto dragInputState = inputStateFor(rayAt(y2));
      CHECK(tracker->update(dragInputState));

      // nothing to snap to nearby, so the delta is rounded
      CHECK(originBefore == vm::vec2f{-16, 16});
      CHECK(originInViewCoords(state, adapter) == vm::approx{vm::vec2f{171, 16}});
    }

    SECTION("dragging close to the face center snaps the origin to it")
    {
      auto inputState = inputStateFor(rayAt(state.origin));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      const auto dragInputState = inputStateFor(rayAt(vm::vec3d{1.5, -1, 16}));
      CHECK(tracker->update(dragInputState));

      CHECK(originInViewCoords(state, adapter) == vm::approx{vm::vec2f{0, 0}});
    }

    SECTION("dragging only the X handle")
    {
      const auto originBefore = originInViewCoords(state, adapter);

      // on the X handle, but too far from the origin to hit the Y handle
      auto inputState = inputStateFor(rayAt(state.origin + vm::vec3d{0, -50, 0}));
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      SECTION("along the handle does not move the origin")
      {
        const auto dragInputState =
          inputStateFor(rayAt(state.origin + vm::vec3d{0, -80, 0}));
        CHECK(tracker->update(dragInputState));

        CHECK(originInViewCoords(state, adapter) == originBefore);
      }

      SECTION("across the handle only moves the origin along the X axis")
      {
        auto dragInputState = inputStateFor(rayAt(state.origin + vm::vec3d{20, -80, 0}));
        dragInputState.setModifierKeys(ModifierKeys::CtrlCmd);
        CHECK(tracker->update(dragInputState));

        CHECK(
          originInViewCoords(state, adapter)
          == vm::approx{originBefore + vm::vec2f{20, 0}});
      }
    }

    SECTION("dragging the origin of a patch snaps it to a control point")
    {
      // in texel coordinates, the control points are at 0, 16 and 32
      // clang-format off
      auto* patchNode = mdl::addNode(map, *map.editorContext().currentLayer(), std::make_unique<mdl::PatchNode>(mdl::BezierPatch{3, 3, {
        {{0, 0, 0}, {0, 0   }}, {{1, 0, 0}, {0.25, 0   }}, {{2, 0, 0}, {0.5, 0   }},
        {{0, 1, 0}, {0, 0.25}}, {{1, 1, 0}, {0.25, 0.25}}, {{2, 1, 0}, {0.5, 0.25}},
        {{0, 2, 0}, {0, 0.5 }}, {{1, 2, 0}, {0.25, 0.5 }}, {{2, 2, 0}, {0.5, 0.5 }},
      }, "material"}));
      // clang-format on
      patchNode->setMaterial(&material);

      mdl::deselectAll(map);
      mdl::selectNodes(map, {patchNode});

      auto patchAdapter = PatchUvAdapter{};
      auto patchState = UvViewState{.camera = camera};
      updateUvViewTarget(patchState, patchAdapter, map.selection());
      camera.setZoom(1.0f);

      auto patchTool = UvOriginTool{patchState, patchAdapter};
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

      REQUIRE(patchState.origin == vm::vec3d{16, 16, 0});

      auto inputState = patchInputStateFor(vm::vec2d{16, 16});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = patchController.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      CHECK(tracker->update(patchInputStateFor(vm::vec2d{29, 3})));
      CHECK(patchState.origin == vm::approx{vm::vec3d{32, 0, 0}});
    }
  }
}

} // namespace tb::ui
