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
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/GroupNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Groups.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Patches.h"
#include "mdl/Map_Selection.h"
#include "mdl/PatchNode.h"
#include "mdl/PatchUtils.h"
#include "mdl/TestFactory.h"
#include "mdl/Transaction.h"
#include "mdl/WorldNode.h"

#include "kd/ranges/concat_view.h"
#include "kd/ranges/to.h"
#include "kd/result.h"
#include "kd/vector_utils.h"

#include "vm/mat_ext.h"

#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>

namespace tb::mdl
{

TEST_CASE("Map_Patches")
{
  using namespace Catch::Matchers;

  auto fixture = MapFixture{};

  SECTION("convertSelectionToPatches")
  {
    auto& map = fixture.create();

    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
    auto* brushNode = addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(builder.createCube(64.0, "material") | kdl::value()));

    const auto firstFaceIndex = brushNode->brush().findFace(vm::vec3d{0, 0, 1});
    const auto secondFaceIndex = brushNode->brush().findFace(vm::vec3d{1, 0, 0});
    REQUIRE(firstFaceIndex);
    REQUIRE(secondFaceIndex);

    const auto firstFaceHandle = BrushFaceHandle{*brushNode, *firstFaceIndex};
    const auto secondFaceHandle = BrushFaceHandle{*brushNode, *secondFaceIndex};
    selectBrushFaces(map, {firstFaceHandle, secondFaceHandle});

    const auto expectedPatches = kdl::views::concat(
                                   createPatch(firstFaceHandle.face(), 3, 3),
                                   createPatch(secondFaceHandle.face(), 3, 3))
                                 | kdl::ranges::to<std::vector>();

    convertSelectionToPatches(map, 3, 3);

    CHECK(brushNode->parent() == nullptr);

    const auto& selection = map.selection();
    CHECK(selection.hasOnlyPatches());

    const auto actualPatches =
      selection.patches
      | std::views::transform([](const auto* patchNode) { return patchNode->patch(); });

    CHECK_THAT(actualPatches, UnorderedRangeEquals(expectedPatches));
  }

  SECTION("resamplePatches")
  {
    auto& map = fixture.create();

    GIVEN("No patches are selected")
    {
      auto* patchNode = addNode(map, parentForNodes(map), createPatchNode());

      const auto originalControlPoints = patchNode->patch().controlPoints();

      WHEN("The patches are resampled")
      {
        CHECK(resamplePatches(map, 3, 5));

        THEN("The patch is not changed")
        {
          CHECK(patchNode->patch().controlPoints() == originalControlPoints);
        }
      }
    }

    GIVEN("One selected and one unselected patch")
    {
      auto patchNode1Ptr = createPatchNode();
      auto* patchNode1 = patchNode1Ptr.get();
      auto patchNode2Ptr = createPatchNode();
      auto* patchNode2 = patchNode2Ptr.get();
      addNodes(
        map,
        parentForNodes(map),
        kdl::vec_from<std::unique_ptr<Node>>(
          std::move(patchNode1Ptr), std::move(patchNode2Ptr)));
      selectNodes(map, {patchNode1});

      const auto patch2OriginalControlPoints = patchNode2->patch().controlPoints();

      WHEN("The patches are resampled")
      {
        CHECK(resamplePatches(map, 3, 5));

        THEN("Only the selected patch is resampled")
        {
          CHECK(patchNode1->patch().pointRowCount() == 3);
          CHECK(patchNode1->patch().pointColumnCount() == 5);

          CHECK(patchNode2->patch().controlPoints() == patch2OriginalControlPoints);
        }
      }
    }

    GIVEN("Two selected patches")
    {
      auto patchNode1Ptr = createPatchNode();
      auto* patchNode1 = patchNode1Ptr.get();
      auto patchNode2Ptr = createPatchNode();
      auto* patchNode2 = patchNode2Ptr.get();
      addNodes(
        map,
        parentForNodes(map),
        kdl::vec_from<std::unique_ptr<Node>>(
          std::move(patchNode1Ptr), std::move(patchNode2Ptr)));
      selectNodes(map, {patchNode1, patchNode2});

      WHEN("The patches are resampled")
      {
        CHECK(resamplePatches(map, 3, 5));

        THEN("Both patches are resampled to the new point counts")
        {
          CHECK(patchNode1->patch().pointRowCount() == 3);
          CHECK(patchNode1->patch().pointColumnCount() == 5);
          CHECK(patchNode2->patch().pointRowCount() == 3);
          CHECK(patchNode2->patch().pointColumnCount() == 5);
        }

        AND_WHEN("The resampling is undone")
        {
          map.undoCommand();

          THEN("Both patches are restored to their original point counts")
          {
            CHECK(patchNode1->patch().pointRowCount() == 3);
            CHECK(patchNode1->patch().pointColumnCount() == 3);
            CHECK(patchNode2->patch().pointRowCount() == 3);
            CHECK(patchNode2->patch().pointColumnCount() == 3);
          }

          AND_WHEN("The resampling is redone")
          {
            map.redoCommand();

            THEN("Both patches are resampled again")
            {
              CHECK(patchNode1->patch().pointRowCount() == 3);
              CHECK(patchNode1->patch().pointColumnCount() == 5);
              CHECK(patchNode2->patch().pointRowCount() == 3);
              CHECK(patchNode2->patch().pointColumnCount() == 5);
            }
          }
        }
      }
    }
  }

  SECTION("transformControlPointPositions")
  {
    auto& map = fixture.create();

    GIVEN("Two selected patches and no patch has any of the given control points")
    {
      auto patchNode1Ptr = createPatchNode();
      auto* patchNode1 = patchNode1Ptr.get();
      auto patchNode2Ptr = createPatchNode();
      auto* patchNode2 = patchNode2Ptr.get();
      addNodes(
        map,
        parentForNodes(map),
        kdl::vec_from<std::unique_ptr<Node>>(
          std::move(patchNode1Ptr), std::move(patchNode2Ptr)));
      selectNodes(map, {patchNode1, patchNode2});

      const auto patch1OriginalControlPoints = patchNode1->patch().controlPoints();
      const auto patch2OriginalControlPoints = patchNode2->patch().controlPoints();
      const auto patch1OriginalBounds = patchNode1->patch().bounds();
      const auto patch2OriginalBounds = patchNode2->patch().bounds();

      WHEN("Control points are transformed")
      {
        CHECK(transformControlPointPositions(
          map, {{100, 100, 100}}, vm::translation_matrix(vm::vec3d{2, 0, 0})));

        THEN("Neither patch changes and bounds stay the same")
        {
          CHECK(patchNode1->patch().controlPoints() == patch1OriginalControlPoints);
          CHECK(patchNode2->patch().controlPoints() == patch2OriginalControlPoints);
          CHECK(patchNode1->patch().bounds() == patch1OriginalBounds);
          CHECK(patchNode2->patch().bounds() == patch2OriginalBounds);
        }
      }
    }

    GIVEN("Two selected patches and only one patch has one of the given control points")
    {
      auto patchNode1Ptr = createPatchNode();
      auto* patchNode1 = patchNode1Ptr.get();

      // clang-format off
      auto patchNode2Ptr = std::make_unique<PatchNode>(BezierPatch{3, 3, {
        {{10, 0, 0}}, {{11, 0, 1}}, {{12, 0, 0}},
        {{10, 1, 1}}, {{11, 1, 2}}, {{12, 1, 1}},
        {{10, 2, 0}}, {{11, 2, 1}}, {{12, 2, 0}},
      }, "material"});
      auto* patchNode2 = patchNode2Ptr.get();
      // clang-format on

      addNodes(
        map,
        parentForNodes(map),
        kdl::vec_from<std::unique_ptr<Node>>(
          std::move(patchNode1Ptr), std::move(patchNode2Ptr)));
      selectNodes(map, {patchNode1, patchNode2});

      const auto patch2OriginalControlPoints = patchNode2->patch().controlPoints();
      const auto patch2OriginalBounds = patchNode2->patch().bounds();

      WHEN("Control points are transformed")
      {
        CHECK(transformControlPointPositions(
          map, {{1, 1, 2}}, vm::translation_matrix(vm::vec3d{2, 0, 0})));

        THEN("Only the matching patch is updated and its bounds are updated")
        {
          CHECK(patchNode1->patch().controlPoint(1, 1).position == vm::vec3d{3, 1, 2});
          CHECK(patchNode1->patch().bounds() == vm::bbox3d{{0, 0, 0}, {3, 2, 2}});

          CHECK(patchNode2->patch().controlPoints() == patch2OriginalControlPoints);
          CHECK(patchNode2->patch().bounds() == patch2OriginalBounds);
        }
      }
    }

    GIVEN("Two selected patches sharing the same control point")
    {
      auto patchNode1Ptr = createPatchNode();
      auto* patchNode1 = patchNode1Ptr.get();
      auto patchNode2Ptr = createPatchNode();
      auto* patchNode2 = patchNode2Ptr.get();
      addNodes(
        map,
        parentForNodes(map),
        kdl::vec_from<std::unique_ptr<Node>>(
          std::move(patchNode1Ptr), std::move(patchNode2Ptr)));
      selectNodes(map, {patchNode1, patchNode2});

      WHEN("Control points are transformed")
      {
        CHECK(transformControlPointPositions(
          map, {{1, 1, 2}}, vm::translation_matrix(vm::vec3d{2, 0, 0})));

        THEN("Both patches are updated and bounds are updated")
        {
          CHECK(patchNode1->patch().controlPoint(1, 1).position == vm::vec3d{3, 1, 2});
          CHECK(patchNode2->patch().controlPoint(1, 1).position == vm::vec3d{3, 1, 2});
          CHECK(patchNode1->patch().bounds() == vm::bbox3d{{0, 0, 0}, {3, 2, 2}});
          CHECK(patchNode2->patch().bounds() == vm::bbox3d{{0, 0, 0}, {3, 2, 2}});
        }

        AND_WHEN("The transformation is undone")
        {
          map.undoCommand();

          THEN("Both patches are restored")
          {
            CHECK(patchNode1->patch().controlPoint(1, 1).position == vm::vec3d{1, 1, 2});
            CHECK(patchNode2->patch().controlPoint(1, 1).position == vm::vec3d{1, 1, 2});
            CHECK(patchNode1->patch().bounds() == vm::bbox3d{{0, 0, 0}, {2, 2, 2}});
            CHECK(patchNode2->patch().bounds() == vm::bbox3d{{0, 0, 0}, {2, 2, 2}});
          }

          AND_WHEN("The transformation is redone")
          {
            map.redoCommand();

            THEN("Both patches are transformed again")
            {
              CHECK(
                patchNode1->patch().controlPoint(1, 1).position == vm::vec3d{3, 1, 2});
              CHECK(
                patchNode2->patch().controlPoint(1, 1).position == vm::vec3d{3, 1, 2});
              CHECK(patchNode1->patch().bounds() == vm::bbox3d{{0, 0, 0}, {3, 2, 2}});
              CHECK(patchNode2->patch().bounds() == vm::bbox3d{{0, 0, 0}, {3, 2, 2}});
            }
          }
        }
      }
    }
  }

  SECTION("transformControlPointUvs")
  {
    auto& map = fixture.create();

    // clang-format off
    auto* patchNode = addNode(map, parentForNodes(map), std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}, {0, 0  }}, {{1, 0, 1}, {0.5, 0  }}, {{2, 0, 0}, {1, 0  }},
      {{0, 1, 1}, {0, 0.5}}, {{1, 1, 2}, {0.5, 0.5}}, {{2, 1, 1}, {1, 0.5}},
      {{0, 2, 0}, {0, 1  }}, {{1, 2, 1}, {0.5, 1  }}, {{2, 2, 0}, {1, 1  }},
    }, "material"}));
    // clang-format on

    const auto originalControlPoints = patchNode->patch().controlPoints();

    GIVEN("A selected patch")
    {
      selectNodes(map, {patchNode});

      WHEN("The UVs of some control points are transformed")
      {
        CHECK(transformControlPointUvs(
          map, {0, 4}, vm::translation_matrix(vm::vec3d{0.25, 0.5, 0})));

        // clang-format off
        const auto expectedControlPoints = std::vector<BezierPatch::Point>{
          {{0, 0, 0}, {0.25, 0.5}}, {{1, 0, 1}, {0.5,  0  }}, {{2, 0, 0}, {1, 0  }},
          {{0, 1, 1}, {0,    0.5}}, {{1, 1, 2}, {0.75, 1  }}, {{2, 1, 1}, {1, 0.5}},
          {{0, 2, 0}, {0,    1  }}, {{1, 2, 1}, {0.5,  1  }}, {{2, 2, 0}, {1, 1  }},
        };
        // clang-format on

        THEN("Only the UVs of those control points change")
        {
          CHECK(patchNode->patch().controlPoints() == expectedControlPoints);
        }

        AND_WHEN("The transformation is undone")
        {
          map.undoCommand();

          THEN("The UVs are restored")
          {
            CHECK(patchNode->patch().controlPoints() == originalControlPoints);
          }

          AND_WHEN("The transformation is redone")
          {
            map.redoCommand();

            THEN("The UVs are transformed again")
            {
              CHECK(patchNode->patch().controlPoints() == expectedControlPoints);
            }
          }
        }
      }

      WHEN("The UVs are transformed repeatedly in one transaction")
      {
        auto transaction = Transaction{map, "Move UVs"};
        CHECK(transformControlPointUvs(
          map, {0}, vm::translation_matrix(vm::vec3d{0.25, 0, 0})));
        CHECK(transformControlPointUvs(
          map, {0}, vm::translation_matrix(vm::vec3d{0.25, 0, 0})));
        transaction.commit();

        THEN("The UVs reflect both transformations")
        {
          CHECK(patchNode->patch().controlPoint(0, 0).uvCoords == vm::vec2d{0.5, 0});
        }

        AND_WHEN("The transformations are undone")
        {
          map.undoCommand();

          THEN("The UVs are restored")
          {
            CHECK(patchNode->patch().controlPoints() == originalControlPoints);
          }

          AND_WHEN("The transformations are redone")
          {
            map.redoCommand();

            THEN("The UVs reflect both transformations again")
            {
              CHECK(patchNode->patch().controlPoint(0, 0).uvCoords == vm::vec2d{0.5, 0});
            }
          }
        }
      }
    }

    GIVEN("A selected patch in a linked group")
    {
      selectNodes(map, {patchNode});
      auto* groupNode = groupSelectedNodes(map, "group");
      REQUIRE(groupNode != nullptr);

      auto* linkedGroupNode = createLinkedDuplicate(map);
      REQUIRE(linkedGroupNode != nullptr);

      deselectAll(map);
      openGroup(map, *groupNode);
      selectNodes(map, {patchNode});

      WHEN("The UVs of a control point are transformed")
      {
        CHECK(transformControlPointUvs(
          map, {0}, vm::translation_matrix(vm::vec3d{0.25, 0.5, 0})));

        THEN("The linked patch is updated too")
        {
          // updating the linked group replaces its children
          auto* linkedPatchNode =
            dynamic_cast<PatchNode*>(linkedGroupNode->children().front());
          REQUIRE(linkedPatchNode != nullptr);

          CHECK(
            linkedPatchNode->patch().controlPoint(0, 0).uvCoords == vm::vec2d{0.25, 0.5});
        }
      }
    }
  }

  SECTION("setPatchMaterial")
  {
    auto& map = fixture.create();

    SECTION("Sets the material of a selected patch")
    {
      auto* patchNode =
        addNode(map, parentForNodes(map), createPatchNode("some_material"));
      selectNodes(map, {patchNode});

      CHECK(setPatchMaterial(map, "new_material"));
      CHECK(patchNode->patch().materialName() == "new_material");

      SECTION("Undo and redo")
      {
        map.undoCommand();
        CHECK(patchNode->patch().materialName() == "some_material");

        map.redoCommand();
        CHECK(patchNode->patch().materialName() == "new_material");
      }
    }

    SECTION("Sets the material of patches in selected groups")
    {
      auto* patchNode =
        addNode(map, parentForNodes(map), createPatchNode("some_material"));
      selectNodes(map, {patchNode});

      auto* groupNode = groupSelectedNodes(map, "test");
      REQUIRE(groupNode != nullptr);

      SECTION("One group")
      {
        CHECK(setPatchMaterial(map, "new_material"));
        CHECK(patchNode->patch().materialName() == "new_material");
      }

      SECTION("Two linked groups")
      {
        auto* linkedGroupNode = createLinkedDuplicate(map);
        REQUIRE(linkedGroupNode != nullptr);

        deselectAll(map);
        selectNodes(map, {groupNode, linkedGroupNode});

        CHECK(setPatchMaterial(map, "new_material"));

        for (const auto* g : std::vector<GroupNode*>{groupNode, linkedGroupNode})
        {
          REQUIRE(g->childCount() == 1);
          const auto* child = dynamic_cast<const PatchNode*>(g->children().front());
          REQUIRE(child != nullptr);
          CHECK(child->patch().materialName() == "new_material");
        }
      }
    }

    SECTION("Does nothing when nothing is selected")
    {
      auto* patchNode =
        addNode(map, parentForNodes(map), createPatchNode("some_material"));

      CHECK(setPatchMaterial(map, "new_material"));
      CHECK(patchNode->patch().materialName() == "some_material");
    }
  }

  SECTION("copyUvToPatches")
  {
    auto& map = fixture.create();

    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
    const auto* brushNode = addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(builder.createCube(64.0, "material") | kdl::value()));

    const auto faceIndex = brushNode->brush().findFace(vm::vec3d{0, 0, 1});
    REQUIRE(faceIndex);
    const auto& face = brushNode->brush().face(*faceIndex);

    auto* patchNode = addNode(map, parentForNodes(map), createPatchNode("some_material"));

    const auto originalPatch = patchNode->patch();
    const auto wrappedPatch = wrapUv(face, originalPatch);
    REQUIRE(wrappedPatch != originalPatch);

    SECTION("Wraps the material around a selected patch")
    {
      selectNodes(map, {patchNode});

      CHECK(copyUvToPatches(map, face));
      CHECK(patchNode->patch() == wrappedPatch);

      SECTION("Undo and redo")
      {
        map.undoCommand();
        CHECK(patchNode->patch() == originalPatch);

        map.redoCommand();
        CHECK(patchNode->patch() == wrappedPatch);
      }
    }

    SECTION("Wraps the material around patches in linked groups")
    {
      selectNodes(map, {patchNode});

      auto* groupNode = groupSelectedNodes(map, "test");
      REQUIRE(groupNode != nullptr);

      auto* linkedGroupNode = createLinkedDuplicate(map);
      REQUIRE(linkedGroupNode != nullptr);

      deselectAll(map);
      selectNodes(map, {groupNode});

      CHECK(copyUvToPatches(map, face));

      for (const auto* g : std::vector<GroupNode*>{groupNode, linkedGroupNode})
      {
        REQUIRE(g->childCount() == 1);
        const auto* child = dynamic_cast<const PatchNode*>(g->children().front());
        REQUIRE(child != nullptr);
        CHECK(child->patch() == wrappedPatch);
      }
    }

    SECTION("Does nothing when nothing is selected")
    {
      CHECK(copyUvToPatches(map, face));
      CHECK(patchNode->patch() == originalPatch);
    }

    SECTION("Wraps the material of another patch")
    {
      const auto sourcePatch = createPatch(face, 3, 3).front();
      const auto expectedPatch = wrapUv(sourcePatch, originalPatch) | kdl::value();
      REQUIRE(expectedPatch != originalPatch);

      selectNodes(map, {patchNode});

      CHECK(copyUvToPatches(map, sourcePatch));
      CHECK(patchNode->patch() == expectedPatch);

      map.undoCommand();
      CHECK(patchNode->patch() == originalPatch);
    }

    SECTION("Does nothing if the other patch has no valid UV alignment")
    {
      auto sourcePatch = createPatch(face, 3, 3).front();
      for (size_t row = 0; row < sourcePatch.pointRowCount(); ++row)
      {
        for (size_t col = 0; col < sourcePatch.pointColumnCount(); ++col)
        {
          sourcePatch.controlPoint(row, col).uvCoords[0] = 0.0;
        }
      }

      selectNodes(map, {patchNode});

      CHECK(!copyUvToPatches(map, sourcePatch));
      CHECK(patchNode->patch() == originalPatch);
    }
  }
}

} // namespace tb::mdl
