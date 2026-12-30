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

#include "gl/Material.h"
#include "gl/MaterialCollection.h"
#include "gl/OrthographicCamera.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "mdl/AssetManager.h"
#include "mdl/BezierPatch.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/HitFilter.h"
#include "mdl/LayerNode.h" // IWYU pragma: keep
#include "mdl/Map.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/PatchNode.h"
#include "mdl/PickResult.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/PatchUvAdapter.h"
#include "ui/PatchUvControlPointTool.h"
#include "ui/PickRequest.h"
#include "ui/ToolController.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/vector_utils.h"

#include "vm/approx.h"

#include <memory>
#include <utility>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("PatchUvControlPointTool")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();

  map.assetManager().materialManager().setMaterialCollections(
    kdl::vec_from(gl::MaterialCollection{kdl::vec_from(
      gl::Material{"material", gl::createTextureResource(gl::Texture{64, 64})})}));

  // in texel coordinates, the control points are at 0, 16 and 32
  // clang-format off
  auto* patchNode = mdl::addNode(map, *map.editorContext().currentLayer(), std::make_unique<mdl::PatchNode>(mdl::BezierPatch{3, 3, {
    {{0, 0, 0}, {0, 0   }}, {{1, 0, 0}, {0.25, 0   }}, {{2, 0, 0}, {0.5, 0   }},
    {{0, 1, 0}, {0, 0.25}}, {{1, 1, 0}, {0.25, 0.25}}, {{2, 1, 0}, {0.5, 0.25}},
    {{0, 2, 0}, {0, 0.5 }}, {{1, 2, 0}, {0.25, 0.5 }}, {{2, 2, 0}, {0.5, 0.5 }},
  }, "material"}));
  // clang-format on
  REQUIRE(patchNode->patch().material() != nullptr);

  mdl::selectNodes(map, {patchNode});

  auto camera = gl::OrthographicCamera{};
  camera.setViewport({0, 0, 1024, 768});

  auto adapter = PatchUvAdapter{};
  auto state = UvViewState{.camera = camera};
  updateUvViewTarget(state, adapter, map.selection());
  camera.setZoom(1.0f);

  auto tool = PatchUvControlPointTool{document, state, adapter};
  auto& controller = static_cast<ToolController&>(tool);

  const auto inputStateFor = [&](const vm::vec2f& texelCoords) {
    auto inputState = InputState{0.0f, 0.0f};
    inputState.setPickRequest(
      PickRequest{vm::ray3d{camera.pickRay(vm::vec3f{texelCoords, 0})}, camera});
    auto pickResult = mdl::PickResult::byDistance();
    controller.pick(inputState, pickResult);
    inputState.setPickResult(std::move(pickResult));
    return inputState;
  };

  const auto uvCoords = [&](const size_t index) {
    return patchNode->patch().controlPoints()[index].uvCoords;
  };

  using IndexSet = kdl::flat_set<size_t>;

  SECTION("tool returns itself")
  {
    CHECK(&controller.tool() == static_cast<Tool*>(&tool));
  }

  SECTION("cancel deselects all control points")
  {
    CHECK(!controller.cancel());

    adapter.setSelectedControlPoints({1, 2});
    CHECK(controller.cancel());
    CHECK(adapter.selectedControlPoints().empty());
  }

  SECTION("pick")
  {
    using namespace mdl::HitFilters;

    const auto isControlPoint = type(PatchUvControlPointTool::ControlPointHitType);

    SECTION("hits nothing if there is no patch")
    {
      mdl::deselectAll(map);
      updateUvViewTarget(state, adapter, map.selection());

      CHECK(inputStateFor({0, 0}).pickResult().empty());
    }

    SECTION("hits a control point close to the mouse")
    {
      // the maximum distance is twice the default handle radius of 3
      const auto inputState = inputStateFor({20, 28});
      REQUIRE(inputState.pickResult().size() == 1);
      CHECK(inputState.pickResult().first(isControlPoint).target<size_t>() == 7);

      CHECK(inputStateFor({24, 24}).pickResult().empty());
    }

    SECTION("the maximum distance doesn't depend on the zoom")
    {
      camera.setZoom(4.0f);
      CHECK(inputStateFor({20, 28}).pickResult().empty());
      CHECK(inputStateFor({17, 31}).pickResult().size() == 1);
    }

    SECTION("the closest control point is the first hit")
    {
      camera.setZoom(0.25f);

      const auto inputState = inputStateFor({14, 5});
      REQUIRE(inputState.pickResult().size() > 1);
      CHECK(inputState.pickResult().first(isControlPoint).target<size_t>() == 1);
    }
  }

  SECTION("mouseClick")
  {
    adapter.setSelectedControlPoints({1, 2});

    SECTION("selects only the clicked control point")
    {
      auto inputState = inputStateFor({16, 32});
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.mouseClick(inputState));
      CHECK(adapter.selectedControlPoints() == IndexSet{7});
    }

    SECTION("with CtrlCmd, adds an unselected control point to the selection")
    {
      auto inputState = inputStateFor({16, 32});
      inputState.setModifierKeys(ModifierKeys::CtrlCmd);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.mouseClick(inputState));
      CHECK(adapter.selectedControlPoints() == IndexSet{1, 2, 7});
    }

    SECTION("with CtrlCmd, removes a selected control point from the selection")
    {
      auto inputState = inputStateFor({16, 0});
      inputState.setModifierKeys(ModifierKeys::CtrlCmd);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.mouseClick(inputState));
      CHECK(adapter.selectedControlPoints() == IndexSet{2});
    }

    SECTION("away from the control points")
    {
      auto inputState = inputStateFor({24, 24});
      inputState.mouseDown(MouseButtons::Left);

      SECTION("deselects all control points")
      {
        CHECK(controller.mouseClick(inputState));
        CHECK(adapter.selectedControlPoints().empty());

        CHECK(!controller.mouseClick(inputState));
      }

      SECTION("with CtrlCmd, keeps the selection")
      {
        inputState.setModifierKeys(ModifierKeys::CtrlCmd);

        CHECK(!controller.mouseClick(inputState));
        CHECK(adapter.selectedControlPoints() == IndexSet{1, 2});
      }
    }

    SECTION("does nothing with another mouse button or modifier key")
    {
      auto rightClickInputState = inputStateFor({16, 32});
      rightClickInputState.mouseDown(MouseButtons::Right);
      CHECK(!controller.mouseClick(rightClickInputState));

      auto altClickInputState = inputStateFor({16, 32});
      altClickInputState.setModifierKeys(ModifierKeys::Alt);
      altClickInputState.mouseDown(MouseButtons::Left);
      CHECK(!controller.mouseClick(altClickInputState));

      CHECK(adapter.selectedControlPoints() == IndexSet{1, 2});
    }
  }

  SECTION("acceptMouseDrag")
  {
    adapter.setSelectedControlPoints({1, 2});

    SECTION("returns nullptr with another mouse button")
    {
      auto inputState = inputStateFor({16, 32});
      inputState.mouseDown(MouseButtons::Right);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr with an unsupported modifier key held")
    {
      auto inputState = inputStateFor({16, 32});
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr away from the control points")
    {
      auto inputState = inputStateFor({24, 24});
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
      CHECK(adapter.selectedControlPoints() == IndexSet{1, 2});
    }

    SECTION("dragging an unselected control point selects and moves only that one")
    {
      auto inputState = inputStateFor({16, 32});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);
      CHECK(adapter.selectedControlPoints() == IndexSet{7});

      CHECK(tracker->update(inputStateFor({26.4f, 44.4f})));
      CHECK(uvCoords(7) == vm::approx{vm::vec2d{26.0 / 64.0, 44.0 / 64.0}});
      CHECK(uvCoords(1) == vm::vec2d{0.25, 0});
      CHECK(uvCoords(8) == vm::vec2d{0.5, 0.5});
    }

    SECTION("dragging a selected control point moves all selected control points")
    {
      // two texels off the control point
      auto inputState = inputStateFor({18, 0});
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);
      CHECK(adapter.selectedControlPoints() == IndexSet{1, 2});

      // no selected control point is close to a vertical grid line, but both stay on the
      // horizontal one
      CHECK(tracker->update(inputStateFor({28.4f, 1})));
      CHECK(uvCoords(1) == vm::approx{vm::vec2d{26.0 / 64.0, 0}});
      CHECK(uvCoords(2) == vm::approx{vm::vec2d{42.0 / 64.0, 0}});

      // the second control point ends up at u = 62 and snaps to the grid line at u = 64
      CHECK(tracker->update(inputStateFor({48, 1})));
      CHECK(uvCoords(1) == vm::approx{vm::vec2d{0.75, 0}});
      CHECK(uvCoords(2) == vm::approx{vm::vec2d{1, 0}});

      CHECK(uvCoords(0) == vm::vec2d{0, 0});
      CHECK(uvCoords(4) == vm::vec2d{0.25, 0.25});

      SECTION("ending the drag keeps the change")
      {
        tracker->end(inputState);
        CHECK(uvCoords(2) == vm::approx{vm::vec2d{1, 0}});

        map.undoCommand();
        CHECK(uvCoords(1) == vm::vec2d{0.25, 0});
        CHECK(uvCoords(2) == vm::vec2d{0.5, 0});
      }

      SECTION("cancelling the drag reverts the change")
      {
        tracker->cancel();
        CHECK(uvCoords(1) == vm::vec2d{0.25, 0});
        CHECK(uvCoords(2) == vm::vec2d{0.5, 0});
        CHECK(adapter.selectedControlPoints() == IndexSet{1, 2});
      }
    }

    SECTION("with CtrlCmd, does not snap")
    {
      auto inputState = inputStateFor({16, 32});
      inputState.setModifierKeys(ModifierKeys::CtrlCmd);
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      auto dragInputState = inputStateFor({26.5f, 62.25f});
      dragInputState.setModifierKeys(ModifierKeys::CtrlCmd);
      CHECK(tracker->update(dragInputState));
      CHECK(uvCoords(7) == vm::approx{vm::vec2d{26.5 / 64.0, 62.25 / 64.0}});
    }
  }
}

} // namespace tb::ui
