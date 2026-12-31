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
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/GroupNode.h"
#include "mdl/Map.h"
#include "mdl/Map_Groups.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/PatchNode.h"
#include "mdl/TestFactory.h"
#include "ui/AppControllerFixture.h"
#include "ui/FaceInspector.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/MaterialBrowser.h"

#include "kd/vector_utils.h"

#include <algorithm>
#include <ranges>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>

namespace tb::ui
{
namespace
{

bool allFacesHaveMaterial(
  const mdl::BrushNode& brushNode, const std::string& materialName)
{
  return std::ranges::all_of(brushNode.brush().faces(), [&](const auto& face) {
    return face.materialName() == materialName;
  });
}

} // namespace

TEST_CASE("FaceInspector")
{
  using Catch::Matchers::RangeEquals;

  auto appControllerFixture = AppControllerFixture{};

  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();

  auto& materialManager = map.assetManager().materialManager();
  materialManager.setMaterialCollections(kdl::vec_from(gl::MaterialCollection{
    kdl::vec_from(
      gl::Material{"old", gl::createTextureResource(gl::Texture{16, 16})},
      gl::Material{"new", gl::createTextureResource(gl::Texture{16, 16})}),
  }));

  const auto* newMaterial = materialManager.material("new");
  REQUIRE(newMaterial != nullptr);

  auto inspector = FaceInspector{appControllerFixture.appController(), document};
  auto* materialBrowser =
    inspector.findChild<MaterialBrowser*>("FaceInspector_MaterialBrowser");
  REQUIRE(materialBrowser != nullptr);

  auto* brushNode =
    mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "old"));
  auto* patchNode =
    mdl::addNode(map, mdl::parentForNodes(map), mdl::createPatchNode("old"));

  SECTION("selecting a material")
  {
    SECTION("nothing is selected")
    {
      emit materialBrowser->materialSelected(newMaterial);

      CHECK(map.currentMaterialName() == "new");
      CHECK(allFacesHaveMaterial(*brushNode, "old"));
      CHECK(patchNode->patch().materialName() == "old");
    }

    SECTION("a brush face is selected")
    {
      const auto& brush = brushNode->brush();

      mdl::selectBrushFaces(map, {{*brushNode, 0}});
      emit materialBrowser->materialSelected(newMaterial);

      CHECK(map.currentMaterialName() == "new");
      CHECK_THAT(
        brush.faces() | std::views::transform(&mdl::BrushFace::materialName),
        RangeEquals(std::vector<std::string>{"new", "old", "old", "old", "old", "old"}));
      CHECK(patchNode->patch().materialName() == "old");

      SECTION("the change is undone and redone")
      {
        map.undoCommand();
        CHECK(allFacesHaveMaterial(*brushNode, "old"));

        map.redoCommand();
        CHECK_THAT(
          brush.faces() | std::views::transform(&mdl::BrushFace::materialName),
          RangeEquals(
            std::vector<std::string>{"new", "old", "old", "old", "old", "old"}));
      }

      SECTION("selecting the same material again removes it")
      {
        emit materialBrowser->materialSelected(newMaterial);

        CHECK(map.currentMaterialName() == mdl::BrushFace::NoMaterialName);
        CHECK_THAT(
          brush.faces() | std::views::transform(&mdl::BrushFace::materialName),
          RangeEquals(std::vector<std::string>{
            mdl::BrushFace::NoMaterialName, "old", "old", "old", "old", "old"}));
      }
    }

    SECTION("a brush is selected")
    {
      mdl::selectNodes(map, {brushNode});
      emit materialBrowser->materialSelected(newMaterial);

      CHECK(map.currentMaterialName() == "new");
      CHECK(allFacesHaveMaterial(*brushNode, "new"));
      CHECK(patchNode->patch().materialName() == "old");
    }

    SECTION("a patch is selected")
    {
      mdl::selectNodes(map, {patchNode});
      emit materialBrowser->materialSelected(newMaterial);

      CHECK(map.currentMaterialName() == "new");
      CHECK(patchNode->patch().materialName() == "new");
      CHECK(patchNode->patch().material() == newMaterial);
      CHECK(allFacesHaveMaterial(*brushNode, "old"));

      SECTION("selecting the same material again removes it")
      {
        emit materialBrowser->materialSelected(newMaterial);

        CHECK(map.currentMaterialName() == mdl::BrushFace::NoMaterialName);
        CHECK(patchNode->patch().materialName() == mdl::BrushFace::NoMaterialName);
      }
    }

    SECTION("a brush and a patch are selected")
    {
      mdl::selectNodes(map, {brushNode, patchNode});
      emit materialBrowser->materialSelected(newMaterial);

      CHECK(map.currentMaterialName() == "new");
      CHECK(allFacesHaveMaterial(*brushNode, "new"));
      CHECK(patchNode->patch().materialName() == "new");

      SECTION("both changes are undone and redone together")
      {
        map.undoCommand();
        CHECK(allFacesHaveMaterial(*brushNode, "old"));
        CHECK(patchNode->patch().materialName() == "old");

        map.redoCommand();
        CHECK(allFacesHaveMaterial(*brushNode, "new"));
        CHECK(patchNode->patch().materialName() == "new");
      }

      SECTION("selecting the same material again removes it")
      {
        emit materialBrowser->materialSelected(newMaterial);

        CHECK(map.currentMaterialName() == mdl::BrushFace::NoMaterialName);
        CHECK(allFacesHaveMaterial(*brushNode, mdl::BrushFace::NoMaterialName));
        CHECK(patchNode->patch().materialName() == mdl::BrushFace::NoMaterialName);
      }
    }

    SECTION("only the brush of a selected brush and patch already has the material")
    {
      mdl::selectNodes(map, {brushNode});
      emit materialBrowser->materialSelected(newMaterial);
      REQUIRE(allFacesHaveMaterial(*brushNode, "new"));

      mdl::selectNodes(map, {patchNode});
      emit materialBrowser->materialSelected(newMaterial);

      CHECK(map.currentMaterialName() == "new");
      CHECK(allFacesHaveMaterial(*brushNode, "new"));
      CHECK(patchNode->patch().materialName() == "new");
    }

    SECTION("linked groups containing a brush and a patch are selected")
    {
      mdl::selectNodes(map, {brushNode, patchNode});
      auto* groupNode = mdl::groupSelectedNodes(map, "group");
      REQUIRE(groupNode != nullptr);

      auto* linkedGroupNode = mdl::createLinkedDuplicate(map);
      REQUIRE(linkedGroupNode != nullptr);

      mdl::deselectAll(map);
      mdl::selectNodes(map, {groupNode, linkedGroupNode});
      emit materialBrowser->materialSelected(newMaterial);

      for (const auto* g : std::vector<mdl::GroupNode*>{groupNode, linkedGroupNode})
      {
        REQUIRE(g->childCount() == 2);

        const auto* childBrushNode =
          dynamic_cast<const mdl::BrushNode*>(g->children().front());
        REQUIRE(childBrushNode != nullptr);
        CHECK(allFacesHaveMaterial(*childBrushNode, "new"));

        const auto* childPatchNode =
          dynamic_cast<const mdl::PatchNode*>(g->children().back());
        REQUIRE(childPatchNode != nullptr);
        CHECK(childPatchNode->patch().materialName() == "new");
      }
    }
  }
}

} // namespace tb::ui
