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

#include "mdl/BezierPatch.h"
#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Map_Geometry.h"
#include "mdl/Map_Groups.h"
#include "mdl/Map_NodeLocking.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Picking.h"
#include "mdl/Map_Selection.h"
#include "mdl/PatchNode.h"
#include "mdl/PatchUtils.h"
#include "mdl/PickResult.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "mdl/WorldNode.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/SetMaterialTool.h"
#include "ui/ToolController.h"

#include "kd/result.h"
#include "kd/vector_utils.h"

#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{
namespace
{

mdl::PickResult pickAlongRay(mdl::Map& map, const vm::ray3d& pickRay)
{
  auto pickResult = mdl::PickResult{};
  mdl::pick(map, pickRay, pickResult);
  return pickResult;
}

mdl::PickResult pickFaceCenter(mdl::Map& map, const vm::vec3d& faceCenter)
{
  return pickAlongRay(map, vm::ray3d{faceCenter + vm::vec3d{0, 0, 500}, {0, 0, -1}});
}

std::unique_ptr<mdl::PatchNode> createFlatPatchNode(
  const vm::vec3d& center, std::string materialName)
{
  auto controlPoints = std::vector<mdl::BezierPatch::Point>{};
  for (const auto y : {-16.0, 0.0, 16.0})
  {
    for (const auto x : {-16.0, 0.0, 16.0})
    {
      controlPoints.push_back(
        {center.x() + x, center.y() + y, center.z(), x / 32.0, y / 32.0});
    }
  }
  return std::make_unique<mdl::PatchNode>(
    mdl::BezierPatch{3, 3, std::move(controlPoints), std::move(materialName)});
}

} // namespace

TEST_CASE("SetMaterialTool")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();

  auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

  auto brushAPtr = std::make_unique<mdl::BrushNode>(
    builder.createCuboid(vm::bbox3d{16.0}, "material_a") | kdl::value());
  auto* brushA = brushAPtr.get();
  auto brushBPtr = std::make_unique<mdl::BrushNode>(
    builder.createCuboid(vm::bbox3d{{100, -16, -16}, {132, 16, 16}}, "material_b")
    | kdl::value());
  auto* brushB = brushBPtr.get();

  mdl::addNodes(
    map,
    *map.editorContext().currentLayer(),
    kdl::vec_from<std::unique_ptr<mdl::Node>>(
      std::move(brushAPtr), std::move(brushBPtr)));
  mdl::selectBrushFaces(
    map, {mdl::BrushFaceHandle{*brushA, *brushA->brush().findFace(vm::vec3d{0, 0, 1})}});

  const auto brushBTopFaceIndex = *brushB->brush().findFace(vm::vec3d{0, 0, 1});
  const auto brushBSideFaceIndex = *brushB->brush().findFace(vm::vec3d{1, 0, 0});

  auto tool = SetMaterialTool{document};
  // mouseClick, mouseDoubleClick and cancel are private overrides of the public
  // ToolController interface, so they must be called through the base class, just like
  // the real dispatcher (ToolBoxConnector/ToolChain) does.
  auto& controller = static_cast<ToolController&>(tool);

  SECTION("cancel always returns false")
  {
    CHECK(!controller.cancel());
  }

  SECTION("tool returns itself")
  {
    CHECK(&controller.tool() == static_cast<Tool*>(&tool));
  }

  SECTION("mouseClick requires the copy modifier, a selected face and a brush hit")
  {
    SECTION("false without the copy modifier")
    {
      auto inputState = InputState{0.0f, 0.0f};
      inputState.mouseDown(MouseButtons::Left);
      inputState.setPickResult(pickFaceCenter(map, vm::vec3d{116, 0, 16}));
      CHECK(!controller.mouseClick(inputState));
    }

    SECTION("false without exactly one selected face")
    {
      mdl::deselectAll(map);

      auto inputState = InputState{0.0f, 0.0f};
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);
      inputState.setPickResult(pickFaceCenter(map, vm::vec3d{116, 0, 16}));
      CHECK(!controller.mouseClick(inputState));
    }

    SECTION("false without a brush hit")
    {
      auto inputState = InputState{0.0f, 0.0f};
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);
      CHECK(!controller.mouseClick(inputState));
    }
  }

  SECTION("mouseClick copies attributes to only the clicked face")
  {
    auto inputState = InputState{0.0f, 0.0f};
    inputState.setModifierKeys(ModifierKeys::Alt);
    inputState.mouseDown(MouseButtons::Left);
    inputState.setPickResult(pickFaceCenter(map, vm::vec3d{116, 0, 16}));

    CHECK(controller.mouseClick(inputState));

    CHECK(brushB->brush().face(brushBTopFaceIndex).materialName() == "material_a");
    CHECK(brushB->brush().face(brushBSideFaceIndex).materialName() == "material_b");
  }

  SECTION(
    "mouseDoubleClick undoes the single-face transfer and applies to the whole brush")
  {
    auto inputState = InputState{0.0f, 0.0f};
    inputState.setModifierKeys(ModifierKeys::Alt);
    inputState.mouseDown(MouseButtons::Left);
    inputState.setPickResult(pickFaceCenter(map, vm::vec3d{116, 0, 16}));

    REQUIRE(controller.mouseClick(inputState));
    REQUIRE(brushB->brush().face(brushBSideFaceIndex).materialName() == "material_b");

    inputState.setPickResult(pickFaceCenter(map, vm::vec3d{116, 0, 16}));
    CHECK(controller.mouseDoubleClick(inputState));

    for (size_t i = 0; i < brushB->brush().faceCount(); ++i)
    {
      CHECK(brushB->brush().face(i).materialName() == "material_a");
    }
  }

  SECTION("mouseDoubleClick does nothing if the last command was not a face transfer")
  {
    auto inputState = InputState{0.0f, 0.0f};
    inputState.setModifierKeys(ModifierKeys::Alt);
    inputState.mouseDown(MouseButtons::Left);
    inputState.setPickResult(pickFaceCenter(map, vm::vec3d{116, 0, 16}));

    CHECK(!controller.mouseDoubleClick(inputState));
    CHECK(brushB->brush().face(brushBTopFaceIndex).materialName() == "material_b");
  }

  SECTION("acceptMouseDrag")
  {
    auto inputState = InputState{0.0f, 0.0f};
    inputState.setModifierKeys(ModifierKeys::Alt);
    inputState.mouseDown(MouseButtons::Left);

    SECTION("returns nullptr if the drag modifiers don't apply")
    {
      auto plainInputState = InputState{0.0f, 0.0f};
      plainInputState.mouseDown(MouseButtons::Left);
      CHECK(controller.acceptMouseDrag(plainInputState) == nullptr);
    }

    SECTION("returns nullptr without exactly one selected face")
    {
      mdl::deselectAll(map);
      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("dragging across faces transfers attributes along the drag path")
    {
      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      auto topHitState = InputState{0.0f, 0.0f};
      topHitState.setModifierKeys(ModifierKeys::Alt);
      topHitState.mouseDown(MouseButtons::Left);
      topHitState.setPickResult(pickFaceCenter(map, vm::vec3d{116, 0, 16}));
      CHECK(tracker->update(topHitState));
      CHECK(brushB->brush().face(brushBTopFaceIndex).materialName() == "material_a");
      CHECK(brushB->brush().face(brushBSideFaceIndex).materialName() == "material_b");

      auto sideHitState = InputState{0.0f, 0.0f};
      sideHitState.setModifierKeys(ModifierKeys::Alt);
      sideHitState.mouseDown(MouseButtons::Left);
      sideHitState.setPickResult(pickAlongRay(map, vm::ray3d{{200, 0, 0}, {-1, 0, 0}}));
      CHECK(tracker->update(sideHitState));
      CHECK(brushB->brush().face(brushBSideFaceIndex).materialName() == "material_a");

      tracker->end(sideHitState);
      CHECK(brushB->brush().face(brushBSideFaceIndex).materialName() == "material_a");
    }

    SECTION("dragging across a locked brush")
    {
      auto* brushC = mdl::addNode(
        map,
        *map.editorContext().currentLayer(),
        std::make_unique<mdl::BrushNode>(
          builder.createCuboid(vm::bbox3d{{200, -16, -16}, {232, 16, 16}}, "material_c")
          | kdl::value()));
      const auto brushCTopFaceIndex = *brushC->brush().findFace(vm::vec3d{0, 0, 1});

      mdl::lockNodes(map, {brushB});

      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      inputState.setPickResult(pickFaceCenter(map, vm::vec3d{116, 0, 16}));
      CHECK(tracker->update(inputState));
      CHECK(brushB->brush().face(brushBTopFaceIndex).materialName() == "material_b");

      inputState.setPickResult(pickFaceCenter(map, vm::vec3d{216, 0, 16}));
      CHECK(tracker->update(inputState));
      CHECK(brushC->brush().face(brushCTopFaceIndex).materialName() == "material_a");

      tracker->end(inputState);
    }

    SECTION("cancelling the drag reverts the changes")
    {
      auto tracker = controller.acceptMouseDrag(inputState);
      REQUIRE(tracker != nullptr);

      auto topHitState = InputState{0.0f, 0.0f};
      topHitState.setModifierKeys(ModifierKeys::Alt);
      topHitState.mouseDown(MouseButtons::Left);
      topHitState.setPickResult(pickFaceCenter(map, vm::vec3d{116, 0, 16}));
      CHECK(tracker->update(topHitState));
      REQUIRE(brushB->brush().face(brushBTopFaceIndex).materialName() == "material_a");

      tracker->cancel();
      CHECK(brushB->brush().face(brushBTopFaceIndex).materialName() == "material_b");
    }
  }

  SECTION("linked groups")
  {
    auto* brushC = mdl::addNode(
      map,
      *map.editorContext().currentLayer(),
      std::make_unique<mdl::BrushNode>(
        builder.createCuboid(vm::bbox3d{{200, -16, -16}, {232, 16, 16}}, "material_c")
        | kdl::value()));
    const auto brushCTopFaceIndex = *brushC->brush().findFace(vm::vec3d{0, 0, 1});

    mdl::deselectAll(map);
    mdl::selectNodes(map, {brushA, brushB});
    auto* groupNode = mdl::groupSelectedNodes(map, "group");
    REQUIRE(groupNode != nullptr);

    auto* linkedGroupNode = mdl::createLinkedDuplicate(map);
    REQUIRE(linkedGroupNode != nullptr);

    mdl::deselectAll(map);
    mdl::selectNodes(map, {linkedGroupNode});
    REQUIRE(mdl::translateSelection(map, vm::vec3d{0, 256, 0}));

    const auto selectedFace =
      mdl::BrushFaceHandle{*brushA, *brushA->brush().findFace(vm::vec3d{0, 0, 1})};
    mdl::deselectAll(map);
    mdl::selectBrushFaces(map, {selectedFace});

    // Updating linked groups replaces their children, so always look up the brush again.
    const auto topMaterialOfBrushB = [&](const mdl::GroupNode& group) {
      const auto& brushNode = dynamic_cast<mdl::BrushNode&>(*group.children().back());
      return brushNode.brush().face(brushBTopFaceIndex).materialName();
    };

    const auto makeInputState = [&](const vm::vec3d& faceCenter) {
      auto inputState = InputState{0.0f, 0.0f};
      inputState.setModifierKeys(ModifierKeys::Alt);
      inputState.mouseDown(MouseButtons::Left);
      inputState.setPickResult(pickFaceCenter(map, faceCenter));
      return inputState;
    };

    const auto linkedFaceACenter = vm::vec3d{0, 256, 16};
    const auto linkedFaceBCenter = vm::vec3d{116, 256, 16};
    const auto faceCCenter = vm::vec3d{216, 0, 16};

    SECTION("clicking a face in the other linked group")
    {
      CHECK(controller.mouseClick(makeInputState(linkedFaceBCenter)));
      CHECK(topMaterialOfBrushB(*groupNode) == "material_a");
      CHECK(topMaterialOfBrushB(*linkedGroupNode) == "material_a");
    }

    SECTION("clicking the linked copy of the selected face")
    {
      CHECK(controller.mouseClick(makeInputState(linkedFaceACenter)));
      CHECK(topMaterialOfBrushB(*groupNode) == "material_b");
      CHECK(topMaterialOfBrushB(*linkedGroupNode) == "material_b");
    }

    SECTION("dragging over a face in the other linked group")
    {
      auto tracker = controller.acceptMouseDrag(makeInputState(linkedFaceBCenter));
      REQUIRE(tracker != nullptr);

      CHECK(tracker->update(makeInputState(linkedFaceBCenter)));
      CHECK(topMaterialOfBrushB(*groupNode) == "material_a");
      CHECK(topMaterialOfBrushB(*linkedGroupNode) == "material_a");

      SECTION("dragging over the same face again changes nothing")
      {
        CHECK(tracker->update(makeInputState(linkedFaceBCenter)));
        CHECK(topMaterialOfBrushB(*groupNode) == "material_a");
        CHECK(topMaterialOfBrushB(*linkedGroupNode) == "material_a");
      }

      SECTION("the changed material is transferred to the next face")
      {
        CHECK(tracker->update(makeInputState(faceCCenter)));
        CHECK(brushC->brush().face(brushCTopFaceIndex).materialName() == "material_a");
      }

      tracker->end(makeInputState(linkedFaceBCenter));
    }

    // the selected face must not have been replaced
    CHECK(brushA->parent() == groupNode);
    CHECK(map.selection().brushFaces == std::vector<mdl::BrushFaceHandle>{selectedFace});
  }

  SECTION("nested linked groups")
  {
    /*
     outerGroupNode         linkedOuterGroupNode
       innerGroupNode         (copy of innerGroupNode)
         brushA                 (copy of brushA)
       brushB                 (copy of brushB)
    */
    mdl::deselectAll(map);
    mdl::selectNodes(map, {brushA});
    auto* innerGroupNode = mdl::groupSelectedNodes(map, "inner");
    REQUIRE(innerGroupNode != nullptr);

    mdl::deselectAll(map);
    mdl::selectNodes(map, {innerGroupNode, brushB});
    auto* outerGroupNode = mdl::groupSelectedNodes(map, "outer");
    REQUIRE(outerGroupNode != nullptr);

    auto* linkedOuterGroupNode = mdl::createLinkedDuplicate(map);
    REQUIRE(linkedOuterGroupNode != nullptr);

    mdl::deselectAll(map);
    mdl::selectNodes(map, {linkedOuterGroupNode});
    REQUIRE(mdl::translateSelection(map, vm::vec3d{0, 256, 0}));

    const auto selectedFace =
      mdl::BrushFaceHandle{*brushA, *brushA->brush().findFace(vm::vec3d{0, 0, 1})};
    mdl::deselectAll(map);
    mdl::selectBrushFaces(map, {selectedFace});

    const auto topMaterialOfBrushB = [&](const mdl::GroupNode& group) {
      const auto& brushNode = dynamic_cast<mdl::BrushNode&>(*group.children().back());
      return brushNode.brush().face(brushBTopFaceIndex).materialName();
    };

    // brushB is only contained in the outer group, or in its linked copy
    const auto faceCenter = GENERATE(vm::vec3d{116, 0, 16}, vm::vec3d{116, 256, 16});

    auto inputState = InputState{0.0f, 0.0f};
    inputState.setModifierKeys(ModifierKeys::Alt);
    inputState.mouseDown(MouseButtons::Left);
    inputState.setPickResult(pickFaceCenter(map, faceCenter));

    CHECK(controller.mouseClick(inputState));
    CHECK(topMaterialOfBrushB(*outerGroupNode) == "material_a");
    CHECK(topMaterialOfBrushB(*linkedOuterGroupNode) == "material_a");

    // the selected face must not have been replaced
    CHECK(innerGroupNode->parent() == outerGroupNode);
    CHECK(brushA->parent() == innerGroupNode);
    CHECK(map.selection().brushFaces == std::vector<mdl::BrushFaceHandle>{selectedFace});
  }

  SECTION("patches")
  {
    const auto patchCCenter = vm::vec3d{216, 0, 16};
    const auto patchDCenter = vm::vec3d{316, 0, 16};

    auto* patchC = mdl::addNode(
      map,
      *map.editorContext().currentLayer(),
      createFlatPatchNode(patchCCenter, "material_c"));
    auto* patchD = mdl::addNode(
      map,
      *map.editorContext().currentLayer(),
      createFlatPatchNode(patchDCenter, "material_d"));

    const auto faceA =
      mdl::BrushFaceHandle{*brushA, *brushA->brush().findFace(vm::vec3d{0, 0, 1})};
    const auto faceBCenter = vm::vec3d{116, 0, 16};

    const auto originalControlPoints = patchC->patch().controlPoints();
    const auto wrappedControlPoints =
      mdl::wrapUv(faceA.face(), patchC->patch()).controlPoints();
    REQUIRE(wrappedControlPoints != originalControlPoints);

    const auto originalUvAttributes =
      brushB->brush().face(brushBTopFaceIndex).uvAttributes();

    const auto makeInputState =
      [&](const vm::vec3d& center, const ModifierKeyState modifierKeys) {
        auto inputState = InputState{0.0f, 0.0f};
        inputState.setModifierKeys(modifierKeys);
        inputState.mouseDown(MouseButtons::Left);
        inputState.setPickResult(pickFaceCenter(map, center));
        return inputState;
      };

    // Without a texture, the offsets of a face wrap around at 1
    const auto isSameUv = [](const vm::vec2d& lhs, const vm::vec2d& rhs) {
      const auto delta = lhs - rhs;
      return vm::is_zero(delta - vm::round(delta), 0.001);
    };

    const auto selectPatch = [&](mdl::PatchNode& patchNode) {
      mdl::deselectAll(map);
      mdl::selectNodes(map, {&patchNode});
    };

    SECTION("every modifier combination")
    {
      const auto modifierKeys = GENERATE(
        ModifierKeyState{ModifierKeys::Alt},
        ModifierKeyState{ModifierKeys::Alt | ModifierKeys::Shift},
        ModifierKeyState{ModifierKeys::Alt | ModifierKeys::CtrlCmd});
      CAPTURE(modifierKeys);

      const auto materialOnly =
        modifierKeys == (ModifierKeys::Alt | ModifierKeys::CtrlCmd);

      SECTION("clicking a patch with a selected face")
      {
        CHECK(controller.mouseClick(makeInputState(patchCCenter, modifierKeys)));
        CHECK(patchC->patch().materialName() == "material_a");
        CHECK(
          patchC->patch().controlPoints()
          == (materialOnly ? originalControlPoints : wrappedControlPoints));
        CHECK(patchD->patch().materialName() == "material_d");
        CHECK(map.selection().brushFaces == std::vector<mdl::BrushFaceHandle>{faceA});
        CHECK(map.currentMaterialName() == "material_a");

        map.undoCommand();
        CHECK(patchC->patch().materialName() == "material_c");
        CHECK(patchC->patch().controlPoints() == originalControlPoints);
      }

      SECTION("clicking a patch with a selected patch")
      {
        selectPatch(*patchD);

        const auto controlPointsWrappedFromPatchD =
          (mdl::wrapUv(patchD->patch(), patchC->patch()) | kdl::value()).controlPoints();
        REQUIRE(controlPointsWrappedFromPatchD != originalControlPoints);

        CHECK(controller.mouseClick(makeInputState(patchCCenter, modifierKeys)));
        CHECK(patchC->patch().materialName() == "material_d");
        CHECK(
          patchC->patch().controlPoints()
          == (materialOnly ? originalControlPoints : controlPointsWrappedFromPatchD));
        CHECK(map.selection().nodes == std::vector<mdl::Node*>{patchD});
        CHECK(map.currentMaterialName() == "material_d");
      }

      SECTION("clicking a face with a selected patch")
      {
        selectPatch(*patchC);

        CHECK(controller.mouseClick(makeInputState(faceBCenter, modifierKeys)));

        const auto& brush = brushB->brush();
        CHECK(brush.face(brushBTopFaceIndex).materialName() == "material_c");

        CHECK(
          (brush.face(brushBTopFaceIndex).uvAttributes() == originalUvAttributes)
          == materialOnly);

        if (!materialOnly)
        {
          // The UV coordinates of the patch change by 1 every 32 units
          const auto position = vm::vec3d{100, 16, 16};
          CHECK(isSameUv(
            vm::vec2d{brush.face(brushBTopFaceIndex).uvCoords(position)},
            (position - patchCCenter).xy() / 32.0));
        }
        CHECK(brush.face(brushBSideFaceIndex).materialName() == "material_b");
        CHECK(map.selection().nodes == std::vector<mdl::Node*>{patchC});
      }
    }

    SECTION("double clicking a brush with a selected patch applies to the whole brush")
    {
      selectPatch(*patchC);

      REQUIRE(controller.mouseClick(makeInputState(faceBCenter, ModifierKeys::Alt)));
      CHECK(controller.mouseDoubleClick(makeInputState(faceBCenter, ModifierKeys::Alt)));

      for (const auto& face : brushB->brush().faces())
      {
        CHECK(face.materialName() == "material_c");
      }
    }

    SECTION("double clicking a patch is the same as clicking it")
    {
      REQUIRE(controller.mouseClick(makeInputState(patchCCenter, ModifierKeys::Alt)));
      CHECK(controller.mouseDoubleClick(makeInputState(patchCCenter, ModifierKeys::Alt)));
      CHECK(patchC->patch().materialName() == "material_a");

      map.undoCommand();
      CHECK(patchC->patch().materialName() == "material_c");
    }

    SECTION("clicking requires that only one patch is selected")
    {
      mdl::deselectAll(map);

      SECTION("two patches")
      {
        mdl::selectNodes(map, {patchC, patchD});
      }

      SECTION("a patch and a brush")
      {
        mdl::selectNodes(map, {patchC, brushA});
      }

      const auto inputState = makeInputState(faceBCenter, ModifierKeys::Alt);
      CHECK(!controller.mouseClick(inputState));
      CHECK(controller.acceptMouseDrag(inputState) == nullptr);
    }

    SECTION("clicking a patch in front of a brush")
    {
      auto* patchE = mdl::addNode(
        map,
        *map.editorContext().currentLayer(),
        createFlatPatchNode(faceBCenter + vm::vec3d{0, 0, 8}, "material_e"));

      CHECK(controller.mouseClick(makeInputState(faceBCenter, ModifierKeys::Alt)));
      CHECK(patchE->patch().materialName() == "material_a");
      CHECK(brushB->brush().face(brushBTopFaceIndex).materialName() == "material_b");
    }

    SECTION("clicking a locked patch")
    {
      mdl::lockNodes(map, {patchC});

      CHECK(controller.mouseClick(makeInputState(patchCCenter, ModifierKeys::Alt)));
      CHECK(patchC->patch().materialName() == "material_c");
      CHECK(map.selection().brushFaces == std::vector<mdl::BrushFaceHandle>{faceA});
    }

    SECTION("dragging from a face over a patch to another face")
    {
      auto tracker =
        controller.acceptMouseDrag(makeInputState(patchCCenter, ModifierKeys::Alt));
      REQUIRE(tracker != nullptr);

      CHECK(tracker->update(makeInputState(patchCCenter, ModifierKeys::Alt)));
      CHECK(patchC->patch().materialName() == "material_a");
      CHECK(patchC->patch().controlPoints() == wrappedControlPoints);
      CHECK(brushB->brush().face(brushBTopFaceIndex).materialName() == "material_b");

      CHECK(tracker->update(makeInputState(faceBCenter, ModifierKeys::Alt)));
      CHECK(brushB->brush().face(brushBTopFaceIndex).materialName() == "material_a");

      SECTION("ending the drag")
      {
        tracker->end(makeInputState(faceBCenter, ModifierKeys::Alt));
        CHECK(map.selection().brushFaces == std::vector<mdl::BrushFaceHandle>{faceA});

        map.undoCommand();
      }

      SECTION("cancelling the drag")
      {
        tracker->cancel();
      }

      CHECK(patchC->patch().materialName() == "material_c");
      CHECK(patchC->patch().controlPoints() == originalControlPoints);
      CHECK(brushB->brush().face(brushBTopFaceIndex).materialName() == "material_b");
    }

    SECTION("dragging across faces and patches keeps the material aligned")
    {
      // All faces and patches are in the same plane, so the alignment of the first face
      // must apply to all of them
      REQUIRE(mdl::setBrushFaceAttributes(
        map,
        {
          .xOffset = mdl::SetValue{0.25f},
          .rotation = mdl::SetValue{30.0f},
          .xScale = mdl::SetValue{3.0f},
          .yScale = mdl::SetValue{5.0f},
        }));

      auto tracker =
        controller.acceptMouseDrag(makeInputState(patchCCenter, ModifierKeys::Alt));
      REQUIRE(tracker != nullptr);

      for (const auto& center : {patchCCenter, faceBCenter, patchDCenter})
      {
        CHECK(tracker->update(makeInputState(center, ModifierKeys::Alt)));
      }
      tracker->end(makeInputState(patchDCenter, ModifierKeys::Alt));

      const auto& faceB = brushB->brush().face(brushBTopFaceIndex);
      CHECK(faceB.materialName() == "material_a");
      for (const auto& position : faceB.vertexPositions())
      {
        CAPTURE(position);
        CHECK(isSameUv(
          vm::vec2d{faceB.uvCoords(position)},
          vm::vec2d{faceA.face().uvCoords(position)}));
      }

      CHECK(patchD->patch().materialName() == "material_a");
      for (const auto& point : patchD->patch().controlPoints())
      {
        CAPTURE(point);
        CHECK(isSameUv(
          vm::slice<2>(point, 3), vm::vec2d{faceA.face().uvCoords(point.xyz())}));
      }
    }

    SECTION("dragging across the selected patch doesn't change it")
    {
      selectPatch(*patchC);

      auto tracker =
        controller.acceptMouseDrag(makeInputState(patchCCenter, ModifierKeys::Alt));
      REQUIRE(tracker != nullptr);

      CHECK(tracker->update(makeInputState(patchCCenter, ModifierKeys::Alt)));
      tracker->end(makeInputState(patchCCenter, ModifierKeys::Alt));

      CHECK(patchC->patch().controlPoints() == originalControlPoints);
    }

    SECTION("dragging across a locked patch")
    {
      mdl::lockNodes(map, {patchC});

      auto tracker =
        controller.acceptMouseDrag(makeInputState(patchCCenter, ModifierKeys::Alt));
      REQUIRE(tracker != nullptr);

      CHECK(tracker->update(makeInputState(patchCCenter, ModifierKeys::Alt)));
      CHECK(patchC->patch().materialName() == "material_c");

      CHECK(tracker->update(makeInputState(patchDCenter, ModifierKeys::Alt)));
      CHECK(patchD->patch().materialName() == "material_a");

      tracker->end(makeInputState(patchDCenter, ModifierKeys::Alt));
    }

    SECTION("dragging from a patch over another patch")
    {
      selectPatch(*patchD);

      auto tracker =
        controller.acceptMouseDrag(makeInputState(patchCCenter, ModifierKeys::Alt));
      REQUIRE(tracker != nullptr);

      CHECK(tracker->update(makeInputState(patchCCenter, ModifierKeys::Alt)));
      CHECK(patchC->patch().materialName() == "material_d");

      tracker->end(makeInputState(patchCCenter, ModifierKeys::Alt));
      CHECK(map.selection().nodes == std::vector<mdl::Node*>{patchD});
    }

    SECTION("linked groups")
    {
      mdl::deselectAll(map);
      mdl::selectNodes(map, {brushA, patchD, patchC});
      auto* groupNode = mdl::groupSelectedNodes(map, "group");
      REQUIRE(groupNode != nullptr);

      auto* linkedGroupNode = mdl::createLinkedDuplicate(map);
      REQUIRE(linkedGroupNode != nullptr);

      mdl::deselectAll(map);
      mdl::selectNodes(map, {linkedGroupNode});
      REQUIRE(mdl::translateSelection(map, vm::vec3d{0, 256, 0}));
      mdl::deselectAll(map);

      const auto materialOfPatchC = [](const mdl::GroupNode& group) {
        return dynamic_cast<mdl::PatchNode&>(*group.children().back())
          .patch()
          .materialName();
      };

      const auto linkedPatchCCenter = patchCCenter + vm::vec3d{0, 256, 0};
      const auto inputState = makeInputState(linkedPatchCCenter, ModifierKeys::Alt);

      SECTION("clicking a patch in the other linked group with a selected face")
      {
        mdl::selectBrushFaces(map, {faceA});

        CHECK(controller.mouseClick(inputState));
        CHECK(materialOfPatchC(*groupNode) == "material_a");
        CHECK(materialOfPatchC(*linkedGroupNode) == "material_a");
        CHECK(patchC->patch().controlPoints() == wrappedControlPoints);
        CHECK(brushA->parent() == groupNode);
        CHECK(map.selection().brushFaces == std::vector<mdl::BrushFaceHandle>{faceA});
      }

      SECTION("clicking a patch in the other linked group with a selected patch")
      {
        mdl::openGroup(map, *groupNode);
        mdl::selectNodes(map, {patchD});

        CHECK(controller.mouseClick(inputState));
        CHECK(materialOfPatchC(*groupNode) == "material_d");
        CHECK(materialOfPatchC(*linkedGroupNode) == "material_d");
        CHECK(patchD->parent() == groupNode);
        CHECK(map.selection().nodes == std::vector<mdl::Node*>{patchD});
      }

      SECTION("clicking the linked copy of the selected patch")
      {
        mdl::openGroup(map, *groupNode);
        mdl::selectNodes(map, {patchC});

        CHECK(controller.mouseClick(inputState));
        CHECK(materialOfPatchC(*groupNode) == "material_c");
        CHECK(patchC->parent() == groupNode);
        CHECK(map.selection().nodes == std::vector<mdl::Node*>{patchC});
      }
    }
  }
}

} // namespace tb::ui
