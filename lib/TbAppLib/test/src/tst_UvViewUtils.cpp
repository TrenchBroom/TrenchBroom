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
#include "gl/OrthographicCamera.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/HitType.h"
#include "mdl/LayerNode.h" // IWYU pragma: keep
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/PickResult.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "mdl/WorldNode.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/result.h"

#include "vm/approx.h"

#include <memory>
#include <optional>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("UvViewUtils")
{
  // declared before the fixture, so it outlives (is destroyed after) the brush that
  // references it via a raw, non-owning pointer
  auto material =
    gl::Material{"material", gl::createTextureResource(gl::Texture{64, 64})};

  auto fixture = mdl::MapFixture{};
  auto& map = fixture.create();

  auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
  auto brush = builder.createCuboid(vm::bbox3d{16.0}, "material") | kdl::value();
  const auto topFaceIndex = *brush.findFace(vm::vec3d{0, 0, 1});
  auto untexturedBrush = brush;

  auto* brushNode = mdl::addNode(
    map,
    *map.editorContext().currentLayer(),
    std::make_unique<mdl::BrushNode>(std::move(brush)));

  // addNodes resolves materials by name against the (empty, in this fixture) material
  // collection, which clears the material of both brushes. Set it afterwards, directly
  // via setBrush, which does not touch material resolution.
  auto texturedBrush = brushNode->brush();
  texturedBrush.face(topFaceIndex).setMaterial(&material);
  brushNode->setBrush(std::move(texturedBrush));

  const auto faceHandle = mdl::BrushFaceHandle{*brushNode, topFaceIndex};

  auto* untexturedBrushNode = mdl::addNode(
    map,
    *map.editorContext().currentLayer(),
    std::make_unique<mdl::BrushNode>(std::move(untexturedBrush)));
  const auto untexturedFaceHandle =
    mdl::BrushFaceHandle{*untexturedBrushNode, topFaceIndex};

  auto camera = gl::OrthographicCamera{
    1.0f,
    8000.0f,
    gl::Camera::Viewport{0, 0, 1024, 768},
    vm::vec3f{0, 0, 100},
    vm::vec3f{0, 0, -1},
    vm::vec3f{0, 1, 0}};

  auto adapter = BrushFaceUvAdapter{};
  auto state = UvViewState{.camera = camera};

  const auto selectFace = [&](const auto& handle) {
    mdl::deselectAll(map);
    mdl::selectBrushFaces(map, {handle});
    updateUvViewTarget(state, adapter, map.selection());
  };

  SECTION("updateUvViewTarget")
  {
    selectFace(faceHandle);

    CHECK(adapter.face() == &faceHandle.face());

    SECTION("resets the camera to look along the face's normal")
    {
      CHECK(camera.direction() == vm::vec3f{0, 0, -1});
      CHECK(camera.up() == vm::vec3f{0, 1, 0});
      CHECK(camera.position() == vm::vec3f{0, 0, 16});
    }

    SECTION("resets the origin to one of the face's corners")
    {
      const auto origin = state.origin;
      const auto isCorner =
        origin == vm::vec3d{-16, -16, 16} || origin == vm::vec3d{16, -16, 16}
        || origin == vm::vec3d{-16, 16, 16} || origin == vm::vec3d{16, 16, 16};
      CHECK(isCorner);
    }

    SECTION("updating with the same face again is a no-op")
    {
      const auto originBefore = state.origin;
      camera.moveTo(vm::vec3f{0, 0, 200});

      updateUvViewTarget(state, adapter, map.selection());

      // the camera was not reset again, so the manual move is still in effect
      CHECK(camera.position() == vm::vec3f{0, 0, 200});
      CHECK(state.origin == originBefore);
    }

    SECTION("deselecting the face clears the target without resetting the view")
    {
      const auto originBefore = state.origin;
      camera.moveTo(vm::vec3f{0, 0, 200});

      mdl::deselectAll(map);
      updateUvViewTarget(state, adapter, map.selection());

      CHECK(!adapter.valid());
      CHECK(camera.position() == vm::vec3f{0, 0, 200});
      CHECK(state.origin == originBefore);
    }
  }

  SECTION("stripeSize is the texture size divided by the subdivisions")
  {
    selectFace(faceHandle);

    CHECK(stripeSize(state, adapter) == vm::vec2d{64, 64});

    state.subDivisions = vm::vec2i{2, 4};
    CHECK(stripeSize(state, adapter) == vm::vec2d{32, 16});
  }

  SECTION("stripeSize is zero without a texture")
  {
    selectFace(untexturedFaceHandle);

    CHECK(stripeSize(state, adapter) == vm::vec2d{0, 0});
  }

  SECTION("originInViewCoords round-trips through setOriginInViewCoords")
  {
    selectFace(faceHandle);

    setOriginInViewCoords(state, adapter, vm::vec2f{10, 20});
    CHECK(originInViewCoords(state, adapter) == vm::vec2f{10, 20});
  }

  SECTION("texelSizeInViewCoords")
  {
    selectFace(faceHandle);
    CHECK(texelSizeInViewCoords(adapter) == vm::approx{vm::vec2f{1, 1}});

    REQUIRE(mdl::setBrushFaceAttributes(
      map,
      {
        .xOffset = mdl::SetValue{8.0f},
        .rotation = mdl::SetValue{30.0f},
        .xScale = mdl::SetValue{2.0f},
        .yScale = mdl::SetValue{-0.5f},
      }));
    CHECK(texelSizeInViewCoords(adapter) == vm::approx{vm::vec2f{2, -0.5f}});
  }

  SECTION("hitPointInWorldCoords")
  {
    selectFace(faceHandle);

    SECTION("returns nullopt when the ray misses the face's plane")
    {
      // parallel to the face's boundary plane (z = 16), so it never intersects
      const auto ray = vm::ray3d{{0, 0, 100}, {1, 0, 0}};
      CHECK(hitPointInWorldCoords(adapter, ray) == std::nullopt);
    }

    SECTION("returns the hit point, even outside of the face")
    {
      const auto ray = vm::ray3d{{30, 5, 100}, {0, 0, -1}};
      CHECK(hitPointInWorldCoords(adapter, ray) == vm::vec3d{30, 5, 16});
    }
  }

  SECTION("hitPointInViewCoords")
  {
    selectFace(faceHandle);

    SECTION("returns nullopt when the ray misses the face's plane")
    {
      // parallel to the face's boundary plane (z = 16), so it never intersects
      const auto ray = vm::ray3d{{0, 0, 100}, {1, 0, 0}};
      CHECK(hitPointInViewCoords(adapter, ray) == std::nullopt);
    }

    SECTION("returns the hit point, even outside of the face")
    {
      const auto ray = vm::ray3d{{30, 5, 100}, {0, 0, -1}};
      CHECK(hitPointInViewCoords(adapter, ray) == vm::vec2f{30, -5});
    }
  }

  SECTION("computeDistanceFromUvGrid snaps to the nearest stripe corner")
  {
    selectFace(faceHandle);
    // stripe size is 64x64 (subDivisions defaults to {1, 1})

    CHECK(
      computeDistanceFromUvGrid(state, adapter, vm::vec3d{70, 70, 0})
      == vm::vec2f{-6, -6});
    CHECK(
      computeDistanceFromUvGrid(state, adapter, vm::vec3d{58, 58, 0}) == vm::vec2f{6, 6});
    CHECK(
      computeDistanceFromUvGrid(state, adapter, vm::vec3d{64, 64, 0}) == vm::vec2f{0, 0});
  }

  SECTION("snapDelta")
  {
    selectFace(faceHandle);
    camera.setZoom(1.0f);

    SECTION("snaps to the grid when close enough")
    {
      // 8.0f / zoom == 8.0f, so a distance under that snaps
      CHECK(
        snapDelta(state, vm::vec2f{3.4f, -2.1f}, vm::vec2f{0.5f, 1.5f})
        == vm::approx{vm::vec2f{3.9f, -0.6f}});
    }

    SECTION("rounds the delta when too far from the grid")
    {
      CHECK(
        snapDelta(state, vm::vec2f{3.4f, -2.6f}, vm::vec2f{10.0f, 10.0f})
        == vm::vec2f{3.0f, -3.0f});
    }
  }

  SECTION("pickHandleLines")
  {
    selectFace(faceHandle);

    const mdl::HitType::Type hitTypes[2] = {
      mdl::HitType::freeType(), mdl::HitType::freeType()};

    SECTION("no hit when the ray misses the face's plane")
    {
      // parallel to the face's boundary plane (z = 16), so it never intersects
      const auto ray = vm::ray3d{{0, 0, 100}, {1, 0, 0}};
      auto pickResult = mdl::PickResult{};
      pickHandleLines(state, adapter, ray, hitTypes, pickResult);

      CHECK(pickResult.empty());
    }

    SECTION("hits both gridlines at a grid intersection")
    {
      // the face's UV coordinate system maps world (x, y) directly to UV space here
      // (offset 0, scale 1), and the stripe size is 64x64, so world (0, 0, 16) is
      // exactly on both the vertical and horizontal gridlines through the origin
      const auto ray = vm::ray3d{{0, 0, 100}, {0, 0, -1}};
      auto pickResult = mdl::PickResult{};
      pickHandleLines(state, adapter, ray, hitTypes, pickResult);

      REQUIRE(pickResult.all().size() == 2u);
      CHECK(pickResult.all()[0].target<vm::vec2d>() == vm::vec2d{0, 0});
      CHECK(pickResult.all()[1].target<vm::vec2d>() == vm::vec2d{0, 0});
    }

    SECTION("hits a single gridline away from an intersection")
    {
      const auto ray = vm::ray3d{{1, 30, 100}, {0, 0, -1}};
      auto pickResult = mdl::PickResult{};
      pickHandleLines(state, adapter, ray, hitTypes, pickResult);

      REQUIRE(pickResult.all().size() == 1u);
      CHECK(pickResult.all()[0].type() == hitTypes[0]);
      CHECK(pickResult.all()[0].target<vm::vec2d>() == vm::vec2d{0, 0});
    }

    SECTION("no hit without a texture")
    {
      selectFace(untexturedFaceHandle);

      const auto ray = vm::ray3d{{0, 0, 100}, {0, 0, -1}};
      auto pickResult = mdl::PickResult{};
      pickHandleLines(state, adapter, ray, hitTypes, pickResult);

      CHECK(pickResult.empty());
    }
  }

  SECTION("originInTexelCoords")
  {
    auto updatedBrush = brushNode->brush();
    REQUIRE(updatedBrush.face(topFaceIndex)
              .setUvAttributes({.offset = {8, 4}, .scale = {2, 4}})
              .is_success());
    brushNode->setBrush(std::move(updatedBrush));

    selectFace(faceHandle);
    setOriginInViewCoords(state, adapter, vm::vec2f{10, 20});

    // (10, 20) / (2, 4) + (8, 4)
    CHECK(originInTexelCoords(state, adapter) == vm::approx{vm::vec2f{13, 9}});
  }

  SECTION("computeOriginHandleVertices and computeScaleHandleVertices")
  {
    selectFace(faceHandle);
    setOriginInViewCoords(state, adapter, vm::vec2f{10, 20});

    auto x1 = vm::vec3d{}, x2 = vm::vec3d{}, y1 = vm::vec3d{}, y2 = vm::vec3d{};

    // the handles are lines through the origin at world (10, -20, 16) that span the view
    computeOriginHandleVertices(state, adapter, x1, x2, y1, y2);
    CHECK(x1 == vm::approx{vm::vec3d{10, 128, 16}});
    CHECK(x2 == vm::approx{vm::vec3d{10, -128, 16}});
    CHECK(y1 == vm::approx{vm::vec3d{-170.5, -20, 16}});
    CHECK(y2 == vm::approx{vm::vec3d{170.5, -20, 16}});

    // with offset 0 and scale 1, UV coordinates (30, 40) are at world (30, -40, 16)
    computeScaleHandleVertices(state, adapter, vm::vec2d{30, 40}, x1, x2, y1, y2);
    CHECK(x1 == vm::approx{vm::vec3d{30, 128, 16}});
    CHECK(x2 == vm::approx{vm::vec3d{30, -128, 16}});
    CHECK(y1 == vm::approx{vm::vec3d{-170.5, -40, 16}});
    CHECK(y2 == vm::approx{vm::vec3d{170.5, -40, 16}});
  }

  SECTION("resetZoomIfInvalid resets the zoom once the viewport is large enough")
  {
    // a viewport too small to compute a zoom factor from
    camera.setViewport(gl::Camera::Viewport{0, 0, 10, 10});
    selectFace(faceHandle);

    resetZoomIfInvalid(state, adapter);
    CHECK(camera.zoom() == 1.0f);

    camera.setViewport(gl::Camera::Viewport{0, 0, 1024, 768});
    resetZoomIfInvalid(state, adapter);

    // the 32x32 face fits into the viewport minus its margins at the maximum zoom of 3
    CHECK(camera.zoom() == 3.0f);

    SECTION("does not reset the zoom once it is valid")
    {
      camera.setZoom(5.0f);
      resetZoomIfInvalid(state, adapter);

      CHECK(camera.zoom() == 5.0f);
    }
  }
}

} // namespace tb::ui
