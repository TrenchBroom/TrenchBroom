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
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/LayerNode.h" // IWYU pragma: keep
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/WorldNode.h"
#include "ui/BrushFaceUvAdapter.h"

#include "kd/result.h"

#include <memory>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("BrushFaceUvAdapter")
{
  auto fixture = mdl::MapFixture{};
  auto& map = fixture.create();

  auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
  auto brush = builder.createCuboid(vm::bbox3d{16.0}, "material") | kdl::value();
  const auto topFaceIndex = *brush.findFace(vm::vec3d{0, 0, 1});
  const auto bottomFaceIndex = *brush.findFace(vm::vec3d{0, 0, -1});

  auto* brushNode = mdl::addNode(
    map,
    *map.editorContext().currentLayer(),
    std::make_unique<mdl::BrushNode>(std::move(brush)));

  const auto topFaceHandle = mdl::BrushFaceHandle{*brushNode, topFaceIndex};
  const auto bottomFaceHandle = mdl::BrushFaceHandle{*brushNode, bottomFaceIndex};

  auto adapter = BrushFaceUvAdapter{};

  SECTION("update")
  {
    REQUIRE(!adapter.valid());

    SECTION("does nothing if no face is selected")
    {
      CHECK(!adapter.update(map.selection()));
      CHECK(!adapter.valid());
      CHECK(adapter.face() == nullptr);
    }

    SECTION("does nothing if several faces are selected")
    {
      mdl::selectBrushFaces(map, {topFaceHandle, bottomFaceHandle});

      CHECK(!adapter.update(map.selection()));
      CHECK(!adapter.valid());
      CHECK(adapter.face() == nullptr);
    }

    SECTION("takes the face if exactly one face is selected")
    {
      mdl::selectBrushFaces(map, {topFaceHandle});

      CHECK(adapter.update(map.selection()));
      CHECK(adapter.valid());
      CHECK(adapter.face() == &topFaceHandle.face());

      SECTION("updating with the same face again changes nothing")
      {
        CHECK(!adapter.update(map.selection()));
        CHECK(adapter.face() == &topFaceHandle.face());
      }

      SECTION("selecting another face takes that face")
      {
        mdl::deselectAll(map);
        mdl::selectBrushFaces(map, {bottomFaceHandle});

        CHECK(adapter.update(map.selection()));
        CHECK(adapter.face() == &bottomFaceHandle.face());
      }

      SECTION("selecting a second face clears the face")
      {
        mdl::selectBrushFaces(map, {bottomFaceHandle});

        CHECK(adapter.update(map.selection()));
        CHECK(!adapter.valid());
        CHECK(adapter.face() == nullptr);
      }

      SECTION("deselecting the face clears the face")
      {
        mdl::deselectAll(map);

        CHECK(adapter.update(map.selection()));
        CHECK(!adapter.valid());
        CHECK(adapter.face() == nullptr);
      }
    }
  }
}

} // namespace tb::ui
