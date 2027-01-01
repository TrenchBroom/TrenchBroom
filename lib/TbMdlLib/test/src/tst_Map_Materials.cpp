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
#include "mdl/GroupNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Groups.h"
#include "mdl/Map_Materials.h"
#include "mdl/Map_NodeLocking.h"
#include "mdl/Map_NodeVisibility.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/PatchNode.h"
#include "mdl/TestFactory.h"
#include "mdl/WorldNode.h"

#include "kd/result.h"
#include "kd/vector_utils.h"

#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>

namespace tb::mdl
{

TEST_CASE("Map_Materials")
{
  using namespace Catch::Matchers;

  auto fixture = MapFixture{};
  auto& map = fixture.create();

  SECTION("collectFacesWithMaterial and collectPatchesWithMaterial")
  {
    auto& materialManager = map.assetManager().materialManager();
    materialManager.setMaterialCollections(kdl::vec_from(gl::MaterialCollection{
      kdl::vec_from(
        gl::Material{"material_1", gl::createTextureResource(gl::Texture{16, 16})},
        gl::Material{"material_2", gl::createTextureResource(gl::Texture{16, 16})}),
    }));

    const auto* material1 = materialManager.material("material_1");
    REQUIRE(material1 != nullptr);

    auto* brushNode1 =
      addNode(map, parentForNodes(map), createBrushNode(map, "material_1"));
    auto* brushNode2 =
      addNode(map, parentForNodes(map), createBrushNode(map, "material_2"));
    auto* patchNode1 = addNode(map, parentForNodes(map), createPatchNode("material_1"));
    auto* patchNode2 = addNode(map, parentForNodes(map), createPatchNode("material_1"));
    auto* patchNode3 = addNode(map, parentForNodes(map), createPatchNode("material_2"));

    SECTION("Nothing is selected")
    {
      CHECK_THAT(
        collectFacesWithMaterial(map, *material1),
        UnorderedRangeEquals(toHandles(*brushNode1)));
      CHECK_THAT(
        collectPatchesWithMaterial(map, *material1),
        UnorderedRangeEquals(std::vector<PatchNode*>{patchNode1, patchNode2}));
    }

    SECTION("Brush faces are selected")
    {
      const auto face1 = BrushFaceHandle{*brushNode1, 0};
      const auto face2 = BrushFaceHandle{*brushNode2, 0};
      selectBrushFaces(map, {face1, face2});

      CHECK(
        collectFacesWithMaterial(map, *material1) == std::vector<BrushFaceHandle>{face1});
      CHECK(collectPatchesWithMaterial(map, *material1).empty());
    }

    SECTION("Patches are selected")
    {
      selectNodes(map, {patchNode1, patchNode3});

      CHECK(collectFacesWithMaterial(map, *material1).empty());
      CHECK(
        collectPatchesWithMaterial(map, *material1)
        == std::vector<PatchNode*>{patchNode1});
    }

    SECTION("A group with a brush and a patch is selected")
    {
      selectNodes(map, {brushNode1, patchNode2});
      REQUIRE(groupSelectedNodes(map, "test") != nullptr);

      CHECK_THAT(
        collectFacesWithMaterial(map, *material1),
        UnorderedRangeEquals(toHandles(*brushNode1)));
      CHECK(
        collectPatchesWithMaterial(map, *material1)
        == std::vector<PatchNode*>{patchNode2});
    }

    SECTION("Skips hidden and locked faces and patches")
    {
      auto* brushNode3 =
        addNode(map, parentForNodes(map), createBrushNode(map, "material_1"));

      hideNodes(map, {brushNode1, patchNode1});
      lockNodes(map, {brushNode3, patchNode2});

      CHECK(collectFacesWithMaterial(map, *material1).empty());
      CHECK(collectPatchesWithMaterial(map, *material1).empty());
    }

    SECTION("One of two linked groups is open")
    {
      selectNodes(map, {brushNode1, patchNode1});
      auto* groupNode = groupSelectedNodes(map, "test");
      REQUIRE(groupNode != nullptr);

      auto* linkedGroupNode = createLinkedDuplicate(map);
      REQUIRE(linkedGroupNode != nullptr);
      deselectAll(map);

      auto& openedGroupNode = GENERATE(true, false) ? *groupNode : *linkedGroupNode;
      openGroup(map, openedGroupNode);

      auto* openedBrushNode =
        dynamic_cast<BrushNode*>(openedGroupNode.children().front());
      auto* openedPatchNode = dynamic_cast<PatchNode*>(openedGroupNode.children().back());
      REQUIRE(openedBrushNode != nullptr);
      REQUIRE(openedPatchNode != nullptr);

      // Everything outside of the opened group is locked
      const auto faces = collectFacesWithMaterial(map, *material1);
      const auto patchNodes = collectPatchesWithMaterial(map, *material1);
      CHECK_THAT(faces, UnorderedRangeEquals(toHandles(*openedBrushNode)));
      CHECK(patchNodes == std::vector<PatchNode*>{openedPatchNode});

      CHECK(replaceMaterials(map, faces, patchNodes, "material_2"));

      for (const auto* g : std::vector<GroupNode*>{groupNode, linkedGroupNode})
      {
        const auto& b = dynamic_cast<const BrushNode&>(*g->children().front());
        const auto& p = dynamic_cast<const PatchNode&>(*g->children().back());
        CHECK(b.brush().face(0).materialName() == "material_2");
        CHECK(p.patch().materialName() == "material_2");
      }
    }
  }

  SECTION("replaceMaterials")
  {
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
    auto* brushNode = addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(
        builder.createCube(64.0, "some_material") | kdl::value()));

    const auto face0 = BrushFaceHandle{*brushNode, 0};
    const auto face1 = BrushFaceHandle{*brushNode, 1};
    const auto face2 = BrushFaceHandle{*brushNode, 2};

    SECTION("Nothing is selected")
    {
      CHECK(replaceMaterials(map, {face0, face1}, {}, "new_material"));

      CHECK(face0.face().materialName() == "new_material");
      CHECK(face1.face().materialName() == "new_material");
      CHECK(face2.face().materialName() == "some_material");
      CHECK(!map.selection().hasAny());
    }

    SECTION("Restores the selected faces")
    {
      selectBrushFaces(map, {face0});

      CHECK(replaceMaterials(map, {face0, face1}, {}, "new_material"));

      CHECK(face0.face().materialName() == "new_material");
      CHECK(face1.face().materialName() == "new_material");
      CHECK(face2.face().materialName() == "some_material");
      CHECK(map.selection().brushFaces == std::vector<BrushFaceHandle>{face0});

      map.undoCommand();
      CHECK(face0.face().materialName() == "some_material");
      CHECK(face1.face().materialName() == "some_material");
      CHECK(map.selection().brushFaces == std::vector<BrushFaceHandle>{face0});
    }

    SECTION("Doesn't change other selected faces")
    {
      selectBrushFaces(map, {face0, face2});

      CHECK(replaceMaterials(map, {face0, face1}, {}, "new_material"));

      CHECK(face0.face().materialName() == "new_material");
      CHECK(face1.face().materialName() == "new_material");
      CHECK(face2.face().materialName() == "some_material");
      CHECK(map.selection().brushFaces == std::vector<BrushFaceHandle>{face0, face2});
    }

    SECTION("Doesn't change other faces of a selected brush")
    {
      selectNodes(map, {brushNode});

      CHECK(replaceMaterials(map, {face0, face1}, {}, "new_material"));

      CHECK(face0.face().materialName() == "new_material");
      CHECK(face1.face().materialName() == "new_material");
      CHECK(face2.face().materialName() == "some_material");
      CHECK(map.selection().nodes == std::vector<Node*>{brushNode});
    }

    SECTION("Brush faces and patches")
    {
      auto* patchNode1 =
        addNode(map, parentForNodes(map), createPatchNode("some_material"));
      auto* patchNode2 =
        addNode(map, parentForNodes(map), createPatchNode("some_material"));

      CHECK(replaceMaterials(map, {face0}, {patchNode1}, "new_material"));

      CHECK(face0.face().materialName() == "new_material");
      CHECK(face1.face().materialName() == "some_material");
      CHECK(patchNode1->patch().materialName() == "new_material");
      CHECK(patchNode2->patch().materialName() == "some_material");
      CHECK(!map.selection().hasAny());

      map.undoCommand();
      CHECK(face0.face().materialName() == "some_material");
      CHECK(patchNode1->patch().materialName() == "some_material");
    }

    SECTION("Doesn't change other selected patches")
    {
      auto* patchNode1 =
        addNode(map, parentForNodes(map), createPatchNode("some_material"));
      auto* patchNode2 =
        addNode(map, parentForNodes(map), createPatchNode("other_material"));
      selectNodes(map, {patchNode1, patchNode2});

      CHECK(replaceMaterials(map, {}, {patchNode1}, "new_material"));

      CHECK(patchNode1->patch().materialName() == "new_material");
      CHECK(patchNode2->patch().materialName() == "other_material");
      CHECK(map.selection().patches == std::vector<PatchNode*>{patchNode1, patchNode2});
    }

    SECTION("Brush faces and patches in linked groups")
    {
      auto* patchNode =
        addNode(map, parentForNodes(map), createPatchNode("some_material"));

      selectNodes(map, {brushNode, patchNode});
      auto* groupNode = groupSelectedNodes(map, "test");
      REQUIRE(groupNode != nullptr);

      auto* linkedGroupNode = createLinkedDuplicate(map);
      REQUIRE(linkedGroupNode != nullptr);
      deselectAll(map);

      auto* linkedBrushNode =
        dynamic_cast<BrushNode*>(linkedGroupNode->children().front());
      auto* linkedPatchNode =
        dynamic_cast<PatchNode*>(linkedGroupNode->children().back());
      REQUIRE(linkedBrushNode != nullptr);
      REQUIRE(linkedPatchNode != nullptr);

      // The faces and the patches list the groups in a different order
      CHECK(replaceMaterials(
        map,
        {face0, BrushFaceHandle{*linkedBrushNode, 0}},
        {linkedPatchNode, patchNode},
        "new_material"));

      for (const auto* g : std::vector<GroupNode*>{groupNode, linkedGroupNode})
      {
        const auto& b = dynamic_cast<const BrushNode&>(*g->children().front());
        const auto& p = dynamic_cast<const PatchNode&>(*g->children().back());
        CHECK(b.brush().face(0).materialName() == "new_material");
        CHECK(b.brush().face(1).materialName() == "some_material");
        CHECK(p.patch().materialName() == "new_material");
      }
    }
  }
}

} // namespace tb::mdl
