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

#include "gl/OrthographicCamera.h"
#include "mdl/BezierPatch.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/Hit.h"
#include "mdl/HitType.h"
#include "mdl/LayerNode.h" // IWYU pragma: keep
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/PatchNode.h"
#include "mdl/PickResult.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/PatchUvAdapter.h"
#include "ui/PatchUvLassoTool.h"
#include "ui/PickRequest.h"
#include "ui/ToolController.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include <memory>
#include <utility>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("PatchUvLassoTool")
{
  auto fixture = mdl::MapFixture{};
  auto& map = fixture.create();

  // in texel coordinates, the control points are at 0, 16 and 32
  // clang-format off
  auto* patchNode = mdl::addNode(map, *map.editorContext().currentLayer(), std::make_unique<mdl::PatchNode>(mdl::BezierPatch{3, 3, {
    {{0, 0, 0}, {0, 0   }}, {{1, 0, 0}, {0.25, 0   }}, {{2, 0, 0}, {0.5, 0   }},
    {{0, 1, 0}, {0, 0.25}}, {{1, 1, 0}, {0.25, 0.25}}, {{2, 1, 0}, {0.5, 0.25}},
    {{0, 2, 0}, {0, 0.5 }}, {{1, 2, 0}, {0.25, 0.5 }}, {{2, 2, 0}, {0.5, 0.5 }},
  }, "material"}));
  // clang-format on

  mdl::selectNodes(map, {patchNode});

  auto camera = gl::OrthographicCamera{};
  camera.setViewport({0, 0, 1024, 768});

  auto adapter = PatchUvAdapter{};
  auto state = UvViewState{.camera = camera};
  updateUvViewTarget(state, adapter, map.selection());
  camera.setZoom(1.0f);

  auto tool = PatchUvLassoTool{state, adapter};
  auto& controller = static_cast<ToolController&>(tool);

  const auto inputStateFor = [&](const vm::vec2f& texelCoords) {
    auto inputState = InputState{0.0f, 0.0f};
    inputState.setPickRequest(
      PickRequest{vm::ray3d{camera.pickRay(vm::vec3f{texelCoords, 0})}, camera});
    return inputState;
  };

  using IndexSet = kdl::flat_set<size_t>;

  SECTION("tool returns itself")
  {
    CHECK(&controller.tool() == static_cast<Tool*>(&tool));
  }

  SECTION("cancel always returns false")
  {
    CHECK(!controller.cancel());
  }

  SECTION("acceptMouseDrag")
  {
    adapter.setSelectedControlPoints({0, 2});

    SECTION("returns nullptr with another mouse button")
    {
      auto inputState = inputStateFor({-8, 8});
      inputState.mouseDown(MouseButtons::Right);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr with an unsupported modifier key held")
    {
      auto inputState = inputStateFor({-8, 8});
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr if the drag starts on the patch")
    {
      auto inputState = inputStateFor({8, 8});
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr if the drag starts on a handle")
    {
      auto pickResult = mdl::PickResult{};
      pickResult.addHit(
        mdl::Hit{mdl::HitType::freeType(), 0.0, vm::vec3d{-8, 8, 0}, size_t(0)});

      auto inputState = inputStateFor({-8, 8});
      inputState.setPickResult(std::move(pickResult));
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("dragging a lasso")
    {
      auto inputState = inputStateFor({-8, 8});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      auto dragInputState = inputStateFor({20, -8});
      CHECK(tracker->update(dragInputState));
      CHECK(adapter.selectedControlPoints() == IndexSet{0, 2});

      SECTION("selects the control points inside the lasso")
      {
        tracker->end(dragInputState);
        CHECK(adapter.selectedControlPoints() == IndexSet{0, 1});
      }

      SECTION("with CtrlCmd, toggles the control points inside the lasso")
      {
        dragInputState.setModifierKeys(ModifierKeys::CtrlCmd);
        tracker->end(dragInputState);
        CHECK(adapter.selectedControlPoints() == IndexSet{1, 2});
      }

      SECTION("deselects all control points if there are none inside the lasso")
      {
        CHECK(tracker->update(inputStateFor({-4, 20})));
        tracker->end(dragInputState);
        CHECK(adapter.selectedControlPoints().empty());
      }

      SECTION("cancelling the drag keeps the selection")
      {
        tracker->cancel();
        CHECK(adapter.selectedControlPoints() == IndexSet{0, 2});
      }
    }

    SECTION("with CtrlCmd, starts a lasso")
    {
      auto inputState = inputStateFor({-8, 8});
      inputState.setModifierKeys(ModifierKeys::CtrlCmd);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) != nullptr);
    }

    SECTION("dragging a lasso after panning and zooming the view")
    {
      camera.moveBy(vm::vec3f{13, -7, 0});
      camera.setZoom(3.0f);

      auto inputState = inputStateFor({40, 40});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      const auto dragInputState = inputStateFor({8, 8});
      CHECK(tracker->update(dragInputState));
      tracker->end(dragInputState);
      CHECK(adapter.selectedControlPoints() == IndexSet{4, 5, 7, 8});
    }
  }
}

} // namespace tb::ui
