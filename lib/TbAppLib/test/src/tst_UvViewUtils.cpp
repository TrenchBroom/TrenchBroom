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
#include <vector>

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

    SECTION("updating with another face resets the view")
    {
      mdl::deselectAll(map);
      mdl::selectBrushFaces(map, {untexturedFaceHandle});
      CHECK(updateUvViewTarget(state, adapter, map.selection()));

      CHECK(adapter.face() == &untexturedFaceHandle.face());
    }

    SECTION("updating with the same face again is a no-op")
    {
      const auto originBefore = state.origin;
      camera.moveTo(vm::vec3f{0, 0, 200});

      CHECK(!updateUvViewTarget(state, adapter, map.selection()));

      // the camera was not reset again, so the manual move is still in effect
      CHECK(camera.position() == vm::vec3f{0, 0, 200});
      CHECK(state.origin == originBefore);
    }

    SECTION("deselecting the face clears the target without resetting the view")
    {
      const auto originBefore = state.origin;
      camera.moveTo(vm::vec3f{0, 0, 200});

      mdl::deselectAll(map);
      CHECK(!updateUvViewTarget(state, adapter, map.selection()));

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
      computeDistanceFromUvGrid(state, adapter, vm::vec2d{70, 70}) == vm::vec2d{-6, -6});
    CHECK(
      computeDistanceFromUvGrid(state, adapter, vm::vec2d{58, 58}) == vm::vec2d{6, 6});
    CHECK(
      computeDistanceFromUvGrid(state, adapter, vm::vec2d{64, 64}) == vm::vec2d{0, 0});
  }

  SECTION("snapDelta")
  {
    selectFace(faceHandle);
    camera.setZoom(1.0f);

    SECTION("snaps to the grid when close enough")
    {
      // 8.0 / zoom == 8.0, so a distance under that snaps
      CHECK(
        snapDelta(state, vm::vec2d{3.4, -2.1}, vm::vec2d{0.5, 1.5})
        == vm::approx{vm::vec2d{3.9, -0.6}});
    }

    SECTION("rounds the delta when too far from the grid")
    {
      CHECK(
        snapDelta(state, vm::vec2d{3.4, -2.6}, vm::vec2d{10.0, 10.0})
        == vm::vec2d{3.0, -3.0});
    }
  }

  SECTION("snapDeltaToUvGrid")
  {
    // the grid lines are 64 texels apart
    const auto points = std::vector{vm::vec2d{10.25, 20.25}, vm::vec2d{50.25, 40.25}};

    SECTION("snaps the closest point to the grid when close enough")
    {
      selectFace(faceHandle);
      camera.setZoom(1.0f);

      CHECK(
        snapDeltaToUvGrid(state, adapter, points, vm::vec2d{11.4, -17.4})
        == vm::approx{vm::vec2d{13.75, -20.25}});
    }

    SECTION("rounds the delta when no point is close to the grid")
    {
      selectFace(faceHandle);
      camera.setZoom(1.0f);

      CHECK(
        snapDeltaToUvGrid(state, adapter, points, vm::vec2d{1.4, -2.6})
        == vm::vec2d{1, -3});
    }

    SECTION("uses a smaller range if zoomed in")
    {
      selectFace(faceHandle);
      camera.setZoom(4.0f);

      CHECK(
        snapDeltaToUvGrid(state, adapter, points, vm::vec2d{11.4, -19.4})
        == vm::approx{vm::vec2d{11, -20.25}});
    }

    SECTION("rounds the delta without a texture")
    {
      selectFace(untexturedFaceHandle);
      camera.setZoom(1.0f);

      CHECK(
        snapDeltaToUvGrid(state, adapter, points, vm::vec2d{11.4, -17.4})
        == vm::vec2d{11, -17});
    }
  }

  SECTION("snapAngle")
  {
    camera.setZoom(1.0f);

    // the range is 150 / 32^0.8 = 9.375 degrees
    const auto distToOrigin = 32.0;

    SECTION("snaps to the closest edge angle when close enough")
    {
      CHECK(snapAngle(state, 25.0, {0.0, 30.0}, distToOrigin) == vm::approx{30.0});
      CHECK(snapAngle(state, 8.0, {0.0, 30.0}, distToOrigin) == vm::approx{0.0});
    }

    SECTION("snaps to a quarter turn from an edge angle")
    {
      CHECK(snapAngle(state, 115.0, {30.0}, distToOrigin) == vm::approx{120.0});
      CHECK(snapAngle(state, -55.0, {30.0}, distToOrigin) == vm::approx{-60.0});
      CHECK(snapAngle(state, 387.0, {30.0}, distToOrigin) == vm::approx{390.0});
    }

    SECTION("returns the given angle if it isn't close enough")
    {
      CHECK(snapAngle(state, 15.0, {30.0}, distToOrigin) == 15.0);
      CHECK(snapAngle(state, 25.0, {30.0}, 128.0) == 25.0);
    }

    SECTION("returns the given angle if there are no edge angles")
    {
      CHECK(snapAngle(state, 1.0, {}, distToOrigin) == 1.0);
    }
  }

  SECTION("snapShearFactors")
  {
    camera.setZoom(1.0f);

    // shearing by (-0.5, -2) makes the edge parallel to the X axis or the Y axis
    const auto edgeVectors = std::vector{vm::vec2d{20, 10}};

    SECTION("snaps each factor when close enough")
    {
      // the range is 10 / 50 = 0.2
      CHECK(
        snapShearFactors(state, vm::vec2d{-0.4, -1.9}, edgeVectors, vm::vec2d{50, -50})
        == vm::approx{vm::vec2d{-0.5, -2}});
      CHECK(
        snapShearFactors(state, vm::vec2d{-0.4, -1.7}, edgeVectors, vm::vec2d{50, -50})
        == vm::approx{vm::vec2d{-0.5, -1.7}});
      CHECK(
        snapShearFactors(state, vm::vec2d{-0.2, -1.9}, edgeVectors, vm::vec2d{50, -50})
        == vm::approx{vm::vec2d{-0.2, -2}});
    }

    SECTION("snaps to no shear if an edge is parallel to an axis")
    {
      CHECK(
        snapShearFactors(
          state,
          vm::vec2d{0.1, -0.1},
          {vm::vec2d{20, 0}, vm::vec2d{0, 10}},
          vm::vec2d{50, 50})
        == vm::vec2d{0, 0});
    }

    SECTION("returns the given factors if there are no edges")
    {
      CHECK(
        snapShearFactors(state, vm::vec2d{0.1, 0.1}, {}, vm::vec2d{50, 50})
        == vm::vec2d{0.1, 0.1});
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
