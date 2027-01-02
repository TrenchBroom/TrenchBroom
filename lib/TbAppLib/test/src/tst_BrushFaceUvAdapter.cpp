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
#include "mdl/MapFormat.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "mdl/WorldNode.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/result.h"
#include "kd/vector_utils.h"

#include "vm/approx.h"
#include "vm/scalar.h"

#include <cmath>
#include <memory>
#include <optional>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("BrushFaceUvAdapter")
{
  auto fixture = mdl::MapFixture{};
  // shearing is only supported for the Valve UV coordinate system
  auto& map = fixture.create({.mapFormat = mdl::MapFormat::Valve});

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

  auto camera = gl::OrthographicCamera{
    1.0f,
    8000.0f,
    gl::Camera::Viewport{0, 0, 1024, 768},
    vm::vec3f{0, 0, 100},
    vm::vec3f{0, 0, -1},
    vm::vec3f{0, 1, 0}};
  auto state = UvViewState{.camera = camera};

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
    mdl::selectBrushFaces(map, {topFaceHandle});
    adapter.update(map.selection());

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

  SECTION("canTransform")
  {
    mdl::selectBrushFaces(map, {topFaceHandle});
    adapter.update(map.selection());

    CHECK(adapter.canTransform());

    setUvAttributes({0, 0}, {0, 1});
    CHECK(!adapter.canTransform());
  }

  SECTION("closestHandleLines")
  {
    mdl::selectBrushFaces(map, {topFaceHandle});
    adapter.update(map.selection());

    SECTION("returns nullopt without a texture")
    {
      REQUIRE(adapter.material() == nullptr);
      CHECK(adapter.closestHandleLines(state, vm::vec2d{0, 0}) == std::nullopt);
    }

    SECTION("returns the closest lines of the UV grid")
    {
      map.assetManager().materialManager().setMaterialCollections(
        kdl::vec_from(gl::MaterialCollection{kdl::vec_from(
          gl::Material{"material", gl::createTextureResource(gl::Texture{64, 64})})}));
      setUvAttributes({10, 20}, {2, 4});
      REQUIRE(adapter.material() != nullptr);

      state.subDivisions = vm::vec2i{2, 1};
      CHECK(adapter.closestHandleLines(state, vm::vec2d{40, 40}) == vm::vec2d{32, 64});
      CHECK(adapter.closestHandleLines(state, vm::vec2d{-20, 30}) == vm::vec2d{-32, 0});
    }
  }

  SECTION("rotate")
  {
    mdl::selectBrushFaces(map, {topFaceHandle});
    adapter.update(map.selection());
    setUvAttributes({8, 4}, {2, 4});

    state.origin = vm::vec3d{4, 8, 16};

    const auto pointAt = [&](const double degrees, const double distance) {
      const auto radians = vm::to_radians(degrees);
      return state.origin + distance * vm::vec3d{std::cos(radians), std::sin(radians), 0};
    };

    const auto oldOrigin = originInTexelCoords(state, adapter);

    SECTION("rotates by the angle between the points if not snapping")
    {
      CHECK(
        adapter.rotate(map, state, pointAt(10, 16), pointAt(40, 8), false)
        == vm::approx{pointAt(40, 16), 0.001});
      CHECK(adapter.face()->uvAttributes().rotation == vm::approx{330.0f, 0.001f});
      CHECK(originInTexelCoords(state, adapter) == vm::approx{oldOrigin, 0.001f});
    }

    SECTION("snaps to the face's edges and returns the snapped point")
    {
      CHECK(
        adapter.rotate(map, state, pointAt(10, 16), pointAt(95, 16), true)
        == vm::approx{pointAt(100, 16), 0.001});
      CHECK(adapter.face()->uvAttributes().rotation == vm::approx{270.0f, 0.001f});
      CHECK(originInTexelCoords(state, adapter) == vm::approx{oldOrigin, 0.001f});
    }

    SECTION("returns the new position of the dragged texel if the UV axes are sheared")
    {
      REQUIRE(mdl::shearUv(map, vm::vec2f{0.6f, 0.0f}));

      const auto from = pointAt(10, 16);
      const auto oldOriginSheared = originInTexelCoords(state, adapter);
      const auto draggedTexel = adapter.worldToTexels() * from;

      const auto newPoint = adapter.rotate(map, state, from, pointAt(70, 16), false);
      REQUIRE(newPoint != vm::approx{from});

      CHECK(adapter.worldToTexels() * newPoint == vm::approx{draggedTexel, 0.001});
      CHECK(originInTexelCoords(state, adapter) == vm::approx{oldOriginSheared, 0.001f});
    }
  }

  SECTION("scale")
  {
    mdl::selectBrushFaces(map, {topFaceHandle});
    adapter.update(map.selection());
    setUvAttributes({8, 4}, {2, 4});

    state.origin = vm::vec3d{-4, 8, 16};

    const auto oldOrigin = originInTexelCoords(state, adapter);
    const auto from = vm::vec3d{4, 0, 16};

    SECTION("scales along the given axes if not snapping")
    {
      // moves the handle from 8 to 16 units along X and from 8 to 24 units along Y
      const auto to = vm::vec3d{12, -16, 16};

      SECTION("X axis")
      {
        CHECK(
          adapter.scale(map, state, from, to, vm::vec2b{true, false}, false)
          == vm::approx{vm::vec3d{12, 0, 16}});
        CHECK(adapter.face()->uvAttributes().scale == vm::approx{vm::vec2f{4, 4}});
      }

      SECTION("Y axis")
      {
        CHECK(
          adapter.scale(map, state, from, to, vm::vec2b{false, true}, false)
          == vm::approx{vm::vec3d{4, -16, 16}});
        CHECK(adapter.face()->uvAttributes().scale == vm::approx{vm::vec2f{2, 12}});
      }

      SECTION("both axes")
      {
        CHECK(
          adapter.scale(map, state, from, to, vm::vec2b{true, true}, false)
          == vm::approx{vm::vec3d{12, -16, 16}});
        CHECK(adapter.face()->uvAttributes().scale == vm::approx{vm::vec2f{4, 12}});
      }

      CHECK(originInTexelCoords(state, adapter) == vm::approx{oldOrigin});
    }

    SECTION("snaps to the face's vertices and returns the snapped position")
    {
      CHECK(
        adapter.scale(
          map, state, from, vm::vec3d{12, 0, 16}, vm::vec2b{true, false}, true)
        == vm::approx{vm::vec3d{16, 0, 16}});
      CHECK(adapter.face()->uvAttributes().scale == vm::approx{vm::vec2f{5, 4}});
      CHECK(originInTexelCoords(state, adapter) == vm::approx{oldOrigin});
    }

    SECTION("does not move the handle to the origin")
    {
      CHECK(
        adapter.scale(map, state, from, state.origin, vm::vec2b{true, true}, false)
        == vm::approx{from});
      CHECK(adapter.face()->uvAttributes().scale == vm::vec2f{2, 4});
      CHECK(adapter.face()->uvAttributes().offset == vm::approx{vm::vec2f{8, 4}});
    }
  }

  SECTION("shear")
  {
    mdl::selectBrushFaces(map, {topFaceHandle});
    adapter.update(map.selection());
    setUvAttributes({8, 4}, {2, 4});

    state.origin = vm::vec3d{-4, 8, 16};

    // 20 units from the origin along both axes
    const auto from = vm::vec3d{16, -12, 16};
    const auto oldOrigin = originInTexelCoords(state, adapter);

    REQUIRE(adapter.face()->uAxis() == vm::vec3d{1, 0, 0});
    REQUIRE(adapter.face()->vAxis() == vm::vec3d{0, -1, 0});

    SECTION("shears in proportion to the distance along the given axes if not snapping")
    {
      const auto to = vm::vec3d{22, -2, 16};

      SECTION("X axis")
      {
        adapter.shear(map, state, from, to, vm::vec2b{true, false}, false);
        CHECK(adapter.face()->uAxis() == vm::approx{vm::vec3d{1, 0, 0}});
        CHECK(adapter.face()->vAxis() == vm::approx{vm::vec3d{0.5, -1, 0}});
      }

      SECTION("Y axis")
      {
        adapter.shear(map, state, from, to, vm::vec2b{false, true}, false);
        CHECK(adapter.face()->uAxis() == vm::approx{vm::vec3d{1, 0.3, 0}});
        CHECK(adapter.face()->vAxis() == vm::approx{vm::vec3d{0, -1, 0}});
      }

      SECTION("both axes")
      {
        adapter.shear(map, state, from, to, vm::vec2b{true, true}, false);
        CHECK(adapter.face()->uAxis() == vm::approx{vm::vec3d{1, 0.3, 0}});
        CHECK(adapter.face()->vAxis() == vm::approx{vm::vec3d{0.5, -1, 0}});
      }

      CHECK(originInTexelCoords(state, adapter) == vm::approx{oldOrigin});
    }

    SECTION("changes nothing if the shear is snapped to the face's edges")
    {
      const auto modificationCount = map.modificationCount();

      adapter.shear(
        map, state, from, vm::vec3d{16, -10, 16}, vm::vec2b{true, false}, true);
      CHECK(adapter.face()->uAxis() == vm::vec3d{1, 0, 0});
      CHECK(adapter.face()->vAxis() == vm::vec3d{0, -1, 0});
      CHECK(map.modificationCount() == modificationCount);
    }
  }
}

} // namespace tb::ui
