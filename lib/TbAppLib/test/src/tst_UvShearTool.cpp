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
#include "mdl/MapFixture.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/PatchNode.h"
#include "mdl/PickResult.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "mdl/WorldNode.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/PatchUvAdapter.h"
#include "ui/PickRequest.h"
#include "ui/ToolController.h"
#include "ui/UvShearTool.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/result.h"
#include "kd/vector_utils.h"

#include "vm/approx.h"

#include <memory>
#include <utility>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("UvShearTool")
{
  // shearing is only supported for the Valve UV coordinate system (ParaxialUvCoordSystem,
  // used by the default Standard format, treats shear as a no-op), so use the Quake
  // fixture config, which maps to MapFormat::Valve
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create(mdl::QuakeFixtureConfig);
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

  auto tool = UvShearTool{document, state, adapter};
  auto& controller = static_cast<ToolController&>(tool);

  const auto inputStateFor = [&](const vm::ray3d& ray) {
    auto inputState = InputState{0.0f, 0.0f};
    inputState.setPickRequest(PickRequest{ray, state.camera});
    auto pickResult = mdl::PickResult{};
    controller.pick(inputState, pickResult);
    inputState.setPickResult(std::move(pickResult));
    return inputState;
  };

  // the UV coordinate system's own origin (offset 0, scale 1) is at world (0, 0, 16)
  // here, which is at least 16 units from any corner of the face, i.e. far enough from
  // the (corner) pivot origin to be accepted as a shear handle
  const auto gridOriginRay = vm::ray3d{{0, 0, 100}, {0, 0, -1}};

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
      auto emptyTool = UvShearTool{document, emptyState, emptyAdapter};
      auto& emptyController = static_cast<ToolController&>(emptyTool);

      auto inputState = InputState{0.0f, 0.0f};
      inputState.setPickRequest(PickRequest{gridOriginRay, emptyCamera});
      auto pickResult = mdl::PickResult{};
      emptyController.pick(inputState, pickResult);

      CHECK(pickResult.empty());
    }

    SECTION("hits both shear handles at a grid intersection")
    {
      const auto inputState = inputStateFor(gridOriginRay);
      CHECK(inputState.pickResult().all().size() == 2u);
    }

    SECTION("hits nothing away from any grid intersection")
    {
      const auto inputState = inputStateFor(vm::ray3d{{5, 5, 100}, {0, 0, -1}});
      CHECK(inputState.pickResult().empty());
    }
  }

  SECTION("acceptMouseDrag")
  {
    SECTION("returns nullptr without the Alt modifier")
    {
      auto inputState = inputStateFor(gridOriginRay);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr with the wrong mouse button")
    {
      auto inputState = inputStateFor(gridOriginRay);
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Right);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr when no handle is hit")
    {
      auto inputState = inputStateFor(vm::ray3d{{5, 5, 100}, {0, 0, -1}});
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("starts a drag with Alt and a handle hit")
    {
      auto inputState = inputStateFor(gridOriginRay);
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) != nullptr);
    }

    SECTION("starts a drag with Alt+CtrlCmd and a handle hit")
    {
      auto inputState = inputStateFor(gridOriginRay);
      inputState.setModifierKeys(ModifierKeys::Alt | ModifierKeys::CtrlCmd);
      inputState.mouseDown(MouseButtons::Left);

      CHECK(controller.acceptMouseDrag(inputState) != nullptr);
    }

    SECTION("shearing changes the face's UV axes")
    {
      auto inputState = inputStateFor(gridOriginRay);
      inputState.setModifierKeys(ModifierKeys::Alt | ModifierKeys::CtrlCmd);
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      const auto uAxisBefore = faceHandle.face().uAxis();
      const auto vAxisBefore = faceHandle.face().vAxis();

      auto dragInputState = inputStateFor(vm::ray3d{{0, 10, 100}, {0, 0, -1}});
      dragInputState.setModifierKeys(ModifierKeys::Alt | ModifierKeys::CtrlCmd);
      CHECK(tracker->update(dragInputState));

      const auto uAxisAfterDrag = faceHandle.face().uAxis();
      const auto vAxisAfterDrag = faceHandle.face().vAxis();
      // dragging 10 units at 16 units from the origin shears by a factor of 10 / 16, and
      // the offset keeps the origin in place
      CHECK(uAxisBefore == vm::approx{vm::vec3d{1, 0, 0}});
      CHECK(vAxisBefore == vm::approx{vm::vec3d{0, -1, 0}});
      CHECK(uAxisAfterDrag == vm::approx{vm::vec3d{1, 0, 0}});
      CHECK(vAxisAfterDrag == vm::approx{vm::vec3d{0.625, -1, 0}});
      CHECK(faceHandle.face().uvAttributes().offset == vm::approx{vm::vec2f{0, 10}});

      SECTION("ending the drag keeps the change")
      {
        tracker->end(dragInputState);
        CHECK(faceHandle.face().uAxis() == uAxisAfterDrag);
        CHECK(faceHandle.face().vAxis() == vAxisAfterDrag);
      }

      SECTION("cancelling the drag reverts the change")
      {
        tracker->cancel();
        CHECK(faceHandle.face().uAxis() == uAxisBefore);
        CHECK(faceHandle.face().vAxis() == vAxisBefore);
      }
    }

    SECTION("shearing a face with a UV offset and scale in several steps")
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
      inputState.setModifierKeys(ModifierKeys::Alt | ModifierKeys::CtrlCmd);
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);
      REQUIRE(originInTexelCoords(state, adapter) == vm::approx{vm::vec2f{-10, 3}});

      // the handle is 20 units from the origin; each step shears the original axes
      for (const auto& [y, factor] : {std::pair{1.0, 0.25}, std::pair{6.0, 0.5}})
      {
        auto dragInputState = inputStateFor(vm::ray3d{{4, y, 100}, {0, 0, -1}});
        dragInputState.setModifierKeys(ModifierKeys::Alt | ModifierKeys::CtrlCmd);
        CHECK(tracker->update(dragInputState));

        CHECK(faceHandle.face().uAxis() == vm::approx{vm::vec3d{1, 0, 0}});
        CHECK(faceHandle.face().vAxis() == vm::approx{vm::vec3d{factor, -1, 0}});
        CHECK(originInTexelCoords(state, adapter) == vm::approx{vm::vec2f{-10, 3}});
      }

      CHECK(faceHandle.face().uvAttributes().offset == vm::approx{vm::vec2f{-2, 1}});
      CHECK(faceHandle.face().uvAttributes().scale == vm::vec2f{2, 4});
    }

    SECTION("shearing without CtrlCmd snaps to the face's edges")
    {
      auto inputState = inputStateFor(gridOriginRay);
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      const auto uAxisBefore = faceHandle.face().uAxis();
      const auto vAxisBefore = faceHandle.face().vAxis();

      SECTION("a small shear snaps back to the face's axis-aligned edges")
      {
        auto dragInputState = inputStateFor(vm::ray3d{{0, 2, 100}, {0, 0, -1}});
        dragInputState.setModifierKeys(ModifierKeys::Alt);
        CHECK(tracker->update(dragInputState));

        CHECK(faceHandle.face().uAxis() == uAxisBefore);
        CHECK(faceHandle.face().vAxis() == vAxisBefore);
      }

      SECTION("a larger shear is not snapped")
      {
        auto dragInputState = inputStateFor(vm::ray3d{{0, 10, 100}, {0, 0, -1}});
        dragInputState.setModifierKeys(ModifierKeys::Alt);
        CHECK(tracker->update(dragInputState));

        CHECK(faceHandle.face().uAxis() == vm::approx{vm::vec3d{1, 0, 0}});
        CHECK(faceHandle.face().vAxis() == vm::approx{vm::vec3d{0.625, -1, 0}});
      }
    }

    SECTION("update fails when the pick ray does not hit the face's plane")
    {
      auto inputState = inputStateFor(gridOriginRay);
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      const auto uAxisBefore = faceHandle.face().uAxis();

      auto dragInputState = inputStateFor(vm::ray3d{{0, 0, 100}, {1, 0, 0}});
      dragInputState.setModifierKeys(ModifierKeys::Alt);
      CHECK(!tracker->update(dragInputState));
      CHECK(faceHandle.face().uAxis() == uAxisBefore);
    }

    SECTION("returns nullptr when the face's UV scale is zero")
    {
      REQUIRE(mdl::setBrushFaceAttributes(map, {.xScale = mdl::SetValue{0.0f}}));

      auto inputState = inputStateFor(gridOriginRay);
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);

      REQUIRE(inputState.pickResult().all().size() == 2u);
      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("returns nullptr when the handle is close to a UV axis through the origin")
    {
      // #1350: shearing there would result in very large changes
      setOriginInViewCoords(state, adapter, vm::vec2f{2, 20});

      auto inputState = inputStateFor(gridOriginRay);
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);

      REQUIRE(inputState.pickResult().all().size() == 2u);
      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("dragging an edge of a patch's bounds shears the patch")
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

      auto patchTool = UvShearTool{document, patchState, patchAdapter};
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

      auto inputState = patchInputStateFor(vm::vec2d{32, 8});
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);

      auto tracker = patchController.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      // the right edge follows the mouse, and the left edge moves in the opposite
      // direction
      CHECK(tracker->update(patchInputStateFor(vm::vec2d{40, 24})));
      CHECK(uvCoords(0, 0) == vm::approx{vm::vec2d{0, -0.25}});
      CHECK(uvCoords(1, 1) == vm::approx{vm::vec2d{0.25, 0.25}});
      CHECK(uvCoords(2, 2) == vm::approx{vm::vec2d{0.5, 0.75}});

      SECTION("dragging back snaps to the axes")
      {
        CHECK(tracker->update(patchInputStateFor(vm::vec2d{40, 12})));
        CHECK(uvCoords(0, 0) == vm::vec2d{0, 0});
        CHECK(uvCoords(2, 2) == vm::vec2d{0.5, 0.5});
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
