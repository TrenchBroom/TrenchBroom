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
#include "mdl/UpdateBrushFaceAttributes.h"
#include "mdl/WorldNode.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/UvViewState.h"

#include "kd/result.h"
#include "kd/vector_utils.h"

#include "vm/approx.h"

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

  SECTION("translate")
  {
    auto camera = gl::OrthographicCamera{
      1.0f,
      8000.0f,
      gl::Camera::Viewport{0, 0, 1024, 768},
      vm::vec3f{0, 0, 100},
      vm::vec3f{0, 0, -1},
      vm::vec3f{0, 1, 0}};
    const auto state = UvViewState{.camera = camera};

    mdl::selectBrushFaces(map, {topFaceHandle});
    adapter.update(map.selection());

    const auto setUvAttributes = [&](const vm::vec2f& offset, const vm::vec2f& scale) {
      mdl::setBrushFaceAttributes(
        map,
        {
          .xOffset = mdl::SetValue{offset.x()},
          .yOffset = mdl::SetValue{offset.y()},
          .xScale = mdl::SetValue{scale.x()},
          .yScale = mdl::SetValue{scale.y()},
        });
    };

    SECTION("without a texture")
    {
      setUvAttributes({10, 20}, {2, 4});
      REQUIRE(adapter.material() == nullptr);

      SECTION("applies the given delta if not snapping")
      {
        CHECK(
          adapter.translate(map, state, vm::vec2f{3, 6}, false)
          == vm::approx{vm::vec2f{3, 6}});
        CHECK(
          adapter.face()->uvAttributes().offset == vm::approx{vm::vec2f{8.5f, 18.5f}});
      }

      SECTION("snaps to whole texels and returns the snapped delta")
      {
        CHECK(
          adapter.translate(map, state, vm::vec2f{3.5f, 7}, true)
          == vm::approx{vm::vec2f{4, 8}});
        CHECK(adapter.face()->uvAttributes().offset == vm::approx{vm::vec2f{8, 18}});
      }

      SECTION("returns zero and changes nothing if the delta is snapped to zero")
      {
        const auto modificationCount = map.modificationCount();

        CHECK(
          adapter.translate(map, state, vm::vec2f{0.5f, 0.5f}, true) == vm::vec2f{0, 0});
        CHECK(adapter.face()->uvAttributes().offset == vm::vec2f{10, 20});
        CHECK(map.modificationCount() == modificationCount);
      }
    }

    SECTION("snaps a vertex to the UV grid")
    {
      map.assetManager().materialManager().setMaterialCollections(
        kdl::vec_from(gl::MaterialCollection{kdl::vec_from(
          gl::Material{"material", gl::createTextureResource(gl::Texture{64, 64})})}));

      // the face's left edge is at u = 10.25 - 16 / 2 = 2.25
      setUvAttributes({10.25f, 20.25f}, {2, 4});
      REQUIRE(adapter.material() != nullptr);

      CHECK(
        adapter.translate(map, state, vm::vec2f{4, 0}, true)
        == vm::approx{vm::vec2f{4.5f, 0}});
      CHECK(adapter.face()->uvAttributes().offset == vm::approx{vm::vec2f{8, 20.25f}});
    }
  }
}

} // namespace tb::ui
