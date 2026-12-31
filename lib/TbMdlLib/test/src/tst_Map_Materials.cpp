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

#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Materials.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/WorldNode.h"

#include "kd/result.h"

#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("Map_Materials")
{
  auto fixture = MapFixture{};
  auto& map = fixture.create();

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
      CHECK(replaceMaterials(map, {face0, face1}, "new_material"));

      CHECK(face0.face().materialName() == "new_material");
      CHECK(face1.face().materialName() == "new_material");
      CHECK(face2.face().materialName() == "some_material");
      CHECK(!map.selection().hasAny());
    }

    SECTION("Restores the selected faces")
    {
      selectBrushFaces(map, {face0});

      CHECK(replaceMaterials(map, {face0, face1}, "new_material"));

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

      CHECK(replaceMaterials(map, {face0, face1}, "new_material"));

      CHECK(face0.face().materialName() == "new_material");
      CHECK(face1.face().materialName() == "new_material");
      CHECK(face2.face().materialName() == "some_material");
      CHECK(map.selection().brushFaces == std::vector<BrushFaceHandle>{face0, face2});
    }

    SECTION("Doesn't change other faces of a selected brush")
    {
      selectNodes(map, {brushNode});

      CHECK(replaceMaterials(map, {face0, face1}, "new_material"));

      CHECK(face0.face().materialName() == "new_material");
      CHECK(face1.face().materialName() == "new_material");
      CHECK(face2.face().materialName() == "some_material");
      CHECK(map.selection().nodes == std::vector<Node*>{brushNode});
    }
  }
}

} // namespace tb::mdl
