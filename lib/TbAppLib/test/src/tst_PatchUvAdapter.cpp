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
#include "mdl/BezierPatch.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/LayerNode.h" // IWYU pragma: keep
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Patches.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/PatchNode.h"
#include "ui/PatchUvAdapter.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/ranges/to.h"
#include "kd/vector_utils.h"

#include "vm/approx.h"
#include "vm/mat_ext.h"
#include "vm/scalar.h"

#include <cmath>
#include <memory>
#include <ranges>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("PatchUvAdapter")
{
  auto fixture = mdl::MapFixture{};
  auto& map = fixture.create();

  // the texture isn't square, so the UV coordinates and the texel coordinates have
  // different proportions
  map.assetManager().materialManager().setMaterialCollections(
    kdl::vec_from(gl::MaterialCollection{kdl::vec_from(
      gl::Material{"material", gl::createTextureResource(gl::Texture{64, 128})},
      gl::Material{"wide_material", gl::createTextureResource(gl::Texture{256, 128})})}));

  const auto addPatch = [&](const std::string& materialName) {
    // in texel coordinates, the control points are at 8, 16, 24 and 16, 32, 48
    // clang-format off
    return mdl::addNode(map, *map.editorContext().currentLayer(), std::make_unique<mdl::PatchNode>(mdl::BezierPatch{3, 3, {
      {{0, 0, 0}, {0.125, 0.125}}, {{1, 0, 1}, {0.25, 0.125}}, {{2, 0, 0}, {0.375, 0.125}},
      {{0, 1, 1}, {0.125, 0.25 }}, {{1, 1, 2}, {0.25, 0.25 }}, {{2, 1, 1}, {0.375, 0.25 }},
      {{0, 2, 0}, {0.125, 0.375}}, {{1, 2, 1}, {0.25, 0.375}}, {{2, 2, 0}, {0.375, 0.375}},
    }, materialName}));
    // clang-format on
  };

  auto* patchNode = addPatch("material");
  auto* untexturedPatchNode = addPatch("missing");
  REQUIRE(patchNode->patch().material() != nullptr);
  REQUIRE(untexturedPatchNode->patch().material() == nullptr);

  auto adapter = PatchUvAdapter{};

  auto camera = gl::OrthographicCamera{
    1.0f,
    8000.0f,
    gl::Camera::Viewport{0, 0, 1024, 768},
    vm::vec3f{0, 0, 0},
    vm::vec3f{0, 0, 1},
    vm::vec3f{0, -1, 0}};
  auto state = UvViewState{.camera = camera};

  const auto selectPatch = [&](auto* node) {
    mdl::deselectAll(map);
    mdl::selectNodes(map, {node});
    updateUvViewTarget(state, adapter, map.selection());
    camera.setZoom(1.0f);
  };

  const auto texelCoords = [&]() {
    return adapter.vertices()
           | std::views::transform([](const auto& vertex) { return vertex.xy(); })
           | kdl::ranges::to<std::vector>();
  };

  SECTION("update")
  {
    REQUIRE(!adapter.valid());

    SECTION("does nothing if no patch is selected")
    {
      CHECK(!adapter.update(map.selection()));
      CHECK(!adapter.valid());
      CHECK(adapter.patchNode() == nullptr);
    }

    SECTION("does nothing if several patches are selected")
    {
      mdl::selectNodes(map, {patchNode, untexturedPatchNode});

      CHECK(!adapter.update(map.selection()));
      CHECK(!adapter.valid());
      CHECK(adapter.patchNode() == nullptr);
    }

    SECTION("takes the patch if exactly one patch is selected")
    {
      mdl::selectNodes(map, {patchNode});

      CHECK(adapter.update(map.selection()));
      CHECK(adapter.valid());
      CHECK(adapter.patchNode() == patchNode);
      CHECK(adapter.selectedControlPoints().empty());

      adapter.setSelectedControlPoints({1, 2});
      REQUIRE(adapter.selectedControlPoints() == kdl::flat_set<size_t>{1, 2});

      SECTION("updating with the same patch again changes nothing")
      {
        CHECK(!adapter.update(map.selection()));
        CHECK(adapter.patchNode() == patchNode);
        CHECK(adapter.selectedControlPoints() == kdl::flat_set<size_t>{1, 2});
      }

      SECTION("changing the patch's UV coordinates keeps the selected control points")
      {
        REQUIRE(mdl::transformControlPointUvs(
          map, {0}, vm::translation_matrix(vm::vec3d{1, 0, 0})));

        CHECK(!adapter.update(map.selection()));
        CHECK(adapter.selectedControlPoints() == kdl::flat_set<size_t>{1, 2});
      }

      SECTION("changing the number of control points deselects all control points")
      {
        REQUIRE(mdl::resamplePatches(map, 3, 5));

        CHECK(adapter.update(map.selection()));
        CHECK(adapter.patchNode() == patchNode);
        CHECK(adapter.selectedControlPoints().empty());
      }

      SECTION("changing the texture size keeps the selected control points")
      {
        REQUIRE(mdl::setPatchMaterial(map, "wide_material"));

        CHECK(adapter.update(map.selection()));
        CHECK(adapter.patchNode() == patchNode);
        CHECK(adapter.selectedControlPoints() == kdl::flat_set<size_t>{1, 2});
      }

      SECTION("selecting another patch takes that patch")
      {
        mdl::deselectAll(map);
        mdl::selectNodes(map, {untexturedPatchNode});

        CHECK(adapter.update(map.selection()));
        CHECK(adapter.patchNode() == untexturedPatchNode);
        CHECK(adapter.selectedControlPoints().empty());
      }

      SECTION("deselecting the patch clears the patch")
      {
        mdl::deselectAll(map);

        CHECK(adapter.update(map.selection()));
        CHECK(!adapter.valid());
        CHECK(adapter.patchNode() == nullptr);
        CHECK(adapter.selectedControlPoints().empty());
      }
    }
  }

  SECTION("the camera shows U to the right and V downwards")
  {
    selectPatch(patchNode);

    CHECK(camera.direction() == vm::vec3f{0, 0, 1});
    CHECK(camera.right() == vm::vec3f{1, 0, 0});
    CHECK(camera.up() == vm::vec3f{0, -1, 0});
    CHECK(camera.position() == vm::vec3f{16, 32, 0});
  }

  SECTION("controlPointsToTransform")
  {
    selectPatch(patchNode);

    CHECK(
      adapter.controlPointsToTransform()
      == kdl::flat_set<size_t>{0, 1, 2, 3, 4, 5, 6, 7, 8});

    adapter.setSelectedControlPoints({1, 2});
    CHECK(adapter.controlPointsToTransform() == kdl::flat_set<size_t>{1, 2});
  }

  SECTION("toggleControlPoints")
  {
    selectPatch(patchNode);

    adapter.toggleControlPoints({1, 2});
    CHECK(adapter.selectedControlPoints() == kdl::flat_set<size_t>{1, 2});

    adapter.toggleControlPoints({2, 3});
    CHECK(adapter.selectedControlPoints() == kdl::flat_set<size_t>{1, 3});
  }

  SECTION("containsPoint")
  {
    selectPatch(patchNode);

    CHECK(adapter.containsPoint(vm::vec2d{9, 17}));
    CHECK(adapter.containsPoint(vm::vec2d{16, 32}));
    CHECK(adapter.containsPoint(vm::vec2d{23, 47}));
    CHECK(!adapter.containsPoint(vm::vec2d{7, 32}));
    CHECK(!adapter.containsPoint(vm::vec2d{16, 49}));

    SECTION("uses the surface instead of the control points")
    {
      // moves the center of the first row up from v = 16 to v = 0, which moves the
      // surface's edge to v = 8 there
      REQUIRE(mdl::transformControlPointUvs(
        map, {1}, vm::translation_matrix(vm::vec3d{0, -0.125, 0})));

      CHECK(adapter.containsPoint(vm::vec2d{16, 9}));
      CHECK(!adapter.containsPoint(vm::vec2d{16, 7}));
    }

    SECTION("works for a mirrored patch")
    {
      REQUIRE(mdl::transformControlPointUvs(
        map,
        adapter.controlPointsToTransform(),
        vm::scaling_matrix(vm::vec3d{-1, 1, 1})));

      CHECK(adapter.containsPoint(vm::vec2d{-16, 32}));
      CHECK(!adapter.containsPoint(vm::vec2d{16, 32}));
    }
  }

  SECTION("vertices")
  {
    SECTION("returns the texel coordinates of all control points")
    {
      selectPatch(patchNode);
      adapter.setSelectedControlPoints({1, 2});

      CHECK(
        adapter.vertices()
        == std::vector<vm::vec3d>{
          {8, 16, 0},
          {16, 16, 0},
          {24, 16, 0},
          {8, 32, 0},
          {16, 32, 0},
          {24, 32, 0},
          {8, 48, 0},
          {16, 48, 0},
          {24, 48, 0},
        });
    }

    SECTION("assumes a size of 64 by 64 without a texture")
    {
      selectPatch(untexturedPatchNode);

      CHECK(adapter.vertices().front() == vm::vec3d{8, 8, 0});
      CHECK(adapter.vertices().back() == vm::vec3d{24, 24, 0});
    }
  }

  SECTION("center and defaultOrigin")
  {
    selectPatch(patchNode);

    CHECK(adapter.center() == vm::vec3d{16, 32, 0});
    CHECK(adapter.defaultOrigin(camera) == vm::vec3d{16, 32, 0});

    adapter.setSelectedControlPoints({1, 5});
    CHECK(adapter.center() == vm::vec3d{20, 24, 0});
    CHECK(adapter.defaultOrigin(camera) == vm::vec3d{20, 24, 0});
  }

  SECTION("closestHandleLines")
  {
    selectPatch(patchNode);

    CHECK(adapter.closestHandleLines(state, vm::vec2d{10, 47}) == vm::vec2d{8, 48});
    CHECK(adapter.closestHandleLines(state, vm::vec2d{100, -100}) == vm::vec2d{24, 16});

    adapter.setSelectedControlPoints({1, 5});
    CHECK(adapter.closestHandleLines(state, vm::vec2d{10, 47}) == vm::vec2d{16, 32});

    SECTION("does not need a texture")
    {
      selectPatch(untexturedPatchNode);
      CHECK(adapter.closestHandleLines(state, vm::vec2d{10, 23}) == vm::vec2d{8, 24});
    }
  }

  SECTION("translate")
  {
    SECTION("moves all control points by the given delta if not snapping")
    {
      selectPatch(patchNode);
      adapter.setSelectedControlPoints({1, 2});

      CHECK(
        adapter.translate(map, state, vm::vec2f{3.5f, -6.5f}, false)
        == vm::approx{vm::vec2f{3.5f, -6.5f}});
      CHECK(
        texelCoords()
        == std::vector<vm::vec2d>{
          {11.5, 9.5},
          {19.5, 9.5},
          {27.5, 9.5},
          {11.5, 25.5},
          {19.5, 25.5},
          {27.5, 25.5},
          {11.5, 41.5},
          {19.5, 41.5},
          {27.5, 41.5},
        });
    }

    SECTION("snaps a control point to the UV grid and returns the snapped delta")
    {
      selectPatch(patchNode);

      // the closest control points are at 24 + 37 = 61 and 16 - 13 = 3
      CHECK(
        adapter.translate(map, state, vm::vec2f{37, -13}, true)
        == vm::approx{vm::vec2f{40, -16}});
      CHECK(texelCoords().front() == vm::approx{vm::vec2d{48, 0}});
      CHECK(texelCoords().back() == vm::approx{vm::vec2d{64, 32}});
    }

    SECTION("snaps exactly even if the control points aren't at whole texels")
    {
      selectPatch(patchNode);
      REQUIRE(mdl::transformControlPointUvs(
        map, {0}, vm::translation_matrix(vm::vec3d{-0.1, -0.1, 0})));

      adapter.translate(map, state, vm::vec2f{-1, -1}, true);

      const auto uvCoords = patchNode->patch().controlPoint(0, 0).uvCoords;
      CHECK(uvCoords == vm::approx{vm::vec2d{0, 0}, 1e-14});
    }

    SECTION("snaps to whole texels away from the UV grid")
    {
      selectPatch(patchNode);

      CHECK(
        adapter.translate(map, state, vm::vec2f{10.4f, 20.6f}, true)
        == vm::approx{vm::vec2f{10, 21}});
      CHECK(texelCoords().front() == vm::approx{vm::vec2d{18, 37}});
    }

    SECTION("snaps to whole texels without a texture")
    {
      selectPatch(untexturedPatchNode);

      CHECK(
        adapter.translate(map, state, vm::vec2f{37.4f, -7.4f}, true)
        == vm::approx{vm::vec2f{37, -7}});
      CHECK(texelCoords().front() == vm::approx{vm::vec2d{45, 1}});
    }

    SECTION("returns zero and changes nothing if the delta is snapped to zero")
    {
      selectPatch(patchNode);
      const auto modificationCount = map.modificationCount();

      CHECK(
        adapter.translate(map, state, vm::vec2f{0.4f, 0.4f}, true) == vm::vec2f{0, 0});
      CHECK(map.modificationCount() == modificationCount);
    }
  }

  SECTION("translateSelectedControlPoints")
  {
    selectPatch(patchNode);
    adapter.setSelectedControlPoints({1, 8});

    SECTION("moves the selected control points by the given delta if not snapping")
    {
      CHECK(
        adapter.translateSelectedControlPoints(map, state, vm::vec2f{3.5f, -6.5f}, false)
        == vm::approx{vm::vec2f{3.5f, -6.5f}});
      CHECK(
        texelCoords()
        == std::vector<vm::vec2d>{
          {8, 16},
          {19.5, 9.5},
          {24, 16},
          {8, 32},
          {16, 32},
          {24, 32},
          {8, 48},
          {16, 48},
          {27.5, 41.5},
        });
    }

    SECTION("only snaps the selected control points")
    {
      // The unselected control points at u = 8 would snap to the grid line at u = 0, but
      // the selected ones at u = 16 and u = 24 don't end up close to it.
      CHECK(
        adapter.translateSelectedControlPoints(map, state, vm::vec2f{-6.6f, 0}, true)
        == vm::approx{vm::vec2f{-7, 0}});
      CHECK(texelCoords()[1] == vm::approx{vm::vec2d{9, 16}});
      CHECK(texelCoords()[8] == vm::approx{vm::vec2d{17, 48}});
    }
  }

  SECTION("transformAboutOrigin")
  {
    selectPatch(patchNode);
    state.origin = vm::vec3d{16, 32, 0};

    SECTION("transforms all control points if none are selected")
    {
      adapter.transformAboutOrigin(map, state, vm::mat4x4d::rot_90_z_ccw());

      // the patch keeps its shape in texel coordinates
      const auto points = texelCoords();
      CHECK(points[0] == vm::vec2d{32, 24});
      CHECK(points[4] == vm::vec2d{16, 32});
      CHECK(points[5] == vm::vec2d{16, 40});
      CHECK(points[7] == vm::vec2d{0, 32});
    }

    SECTION("only transforms the selected control points")
    {
      adapter.setSelectedControlPoints({5});
      adapter.transformAboutOrigin(map, state, vm::mat4x4d::mirror_x());

      const auto points = texelCoords();
      CHECK(points[3] == vm::vec2d{8, 32});
      CHECK(points[5] == vm::vec2d{8, 32});
    }
  }

  SECTION("rotate")
  {
    selectPatch(patchNode);
    state.origin = vm::vec3d{16, 32, 0};

    const auto pointAt = [&](const double degrees, const double distance) {
      const auto radians = vm::to_radians(degrees);
      return state.origin + distance * vm::vec3d{std::cos(radians), std::sin(radians), 0};
    };

    SECTION("rotates by the angle between the points if not snapping")
    {
      CHECK(
        adapter.rotate(map, state, pointAt(10, 32), pointAt(40, 16), false)
        == vm::approx{pointAt(40, 32)});

      // the patch keeps its shape in texel coordinates
      const auto cos30 = std::cos(vm::to_radians(30.0));
      const auto points = texelCoords();
      CHECK(points[4] == vm::approx{vm::vec2d{16, 32}});
      CHECK(points[5] == vm::approx{vm::vec2d{16 + 8 * cos30, 32 + 8 * 0.5}});
      CHECK(points[7] == vm::approx{vm::vec2d{16 - 16 * 0.5, 32 + 16 * cos30}});
    }

    SECTION("snaps the control points to the axes and returns the snapped point")
    {
      CHECK(
        adapter.rotate(map, state, pointAt(10, 32), pointAt(95, 32), true)
        == vm::approx{pointAt(100, 32)});

      const auto points = texelCoords();
      CHECK(points[4] == vm::approx{vm::vec2d{16, 32}});
      CHECK(points[5] == vm::approx{vm::vec2d{16, 40}});
      CHECK(points[7] == vm::approx{vm::vec2d{0, 32}});
    }

    SECTION("snaps lines that aren't parallel to an axis")
    {
      // moves the control point so that its lines to 1 and 3 are at 45 degrees to the
      // axes
      adapter.setSelectedControlPoints({0, 1});
      REQUIRE(mdl::transformControlPointUvs(
        map, {1}, vm::translation_matrix(vm::vec3d{0, 8.0 / 128.0, 0})));
      REQUIRE(texelCoords()[1] == vm::approx{vm::vec2d{16, 24}});

      adapter.rotate(map, state, pointAt(0, 32), pointAt(41, 32), true);

      const auto points = texelCoords();
      CHECK(points[0].x() == vm::approx{points[1].x()});
      CHECK(points[2] == vm::approx{vm::vec2d{24, 16}});
    }

    SECTION("does not snap far from the axes")
    {
      CHECK(
        adapter.rotate(map, state, pointAt(0, 32), pointAt(30, 32), true)
        == vm::approx{pointAt(30, 32)});
    }

    SECTION("only rotates the selected control points")
    {
      adapter.setSelectedControlPoints({5});
      adapter.rotate(map, state, pointAt(0, 32), pointAt(90, 32), false);

      const auto points = texelCoords();
      CHECK(points[5] == vm::approx{vm::vec2d{16, 40}});
      CHECK(points[2] == vm::approx{vm::vec2d{24, 16}});
      CHECK(points[3] == vm::approx{vm::vec2d{8, 32}});
    }

    SECTION("changes nothing if the rotation is snapped to zero")
    {
      const auto modificationCount = map.modificationCount();

      CHECK(
        adapter.rotate(map, state, pointAt(0, 32), pointAt(5, 32), true)
        == pointAt(0, 32));
      CHECK(map.modificationCount() == modificationCount);
    }
  }

  SECTION("scale")
  {
    selectPatch(patchNode);
    state.origin = vm::vec3d{8, 16, 0};

    const auto from = vm::vec3d{24, 48, 0};

    SECTION("scales along the given axes if not snapping")
    {
      // moves the handle from 16 to 24 units along X and from 32 to 8 units along Y
      const auto to = vm::vec3d{32, 24, 0};

      SECTION("X axis")
      {
        CHECK(
          adapter.scale(map, state, from, to, vm::vec2b{true, false}, false)
          == vm::approx{vm::vec3d{32, 48, 0}});
        CHECK(texelCoords()[0] == vm::approx{vm::vec2d{8, 16}});
        CHECK(texelCoords()[4] == vm::approx{vm::vec2d{20, 32}});
        CHECK(texelCoords()[8] == vm::approx{vm::vec2d{32, 48}});
      }

      SECTION("Y axis")
      {
        CHECK(
          adapter.scale(map, state, from, to, vm::vec2b{false, true}, false)
          == vm::approx{vm::vec3d{24, 24, 0}});
        CHECK(texelCoords()[0] == vm::approx{vm::vec2d{8, 16}});
        CHECK(texelCoords()[4] == vm::approx{vm::vec2d{16, 20}});
        CHECK(texelCoords()[8] == vm::approx{vm::vec2d{24, 24}});
      }

      SECTION("both axes")
      {
        CHECK(
          adapter.scale(map, state, from, to, vm::vec2b{true, true}, false)
          == vm::approx{vm::vec3d{32, 24, 0}});
        CHECK(texelCoords()[0] == vm::approx{vm::vec2d{8, 16}});
        CHECK(texelCoords()[4] == vm::approx{vm::vec2d{20, 20}});
        CHECK(texelCoords()[8] == vm::approx{vm::vec2d{32, 24}});
      }
    }

    SECTION("snaps the handle to the UV grid and returns the snapped position")
    {
      CHECK(
        adapter.scale(
          map, state, from, vm::vec3d{60, 48, 0}, vm::vec2b{true, false}, true)
        == vm::approx{vm::vec3d{64, 48, 0}});
      CHECK(texelCoords()[4] == vm::approx{vm::vec2d{36, 32}});
      CHECK(texelCoords()[8] == vm::approx{vm::vec2d{64, 48}});
    }

    SECTION("snaps the handle to whole texels away from the UV grid")
    {
      CHECK(
        adapter.scale(
          map, state, from, vm::vec3d{39.6, 48, 0}, vm::vec2b{true, false}, true)
        == vm::approx{vm::vec3d{40, 48, 0}});
      CHECK(texelCoords()[8] == vm::approx{vm::vec2d{40, 48}});
    }

    SECTION("mirrors the patch if the handle crosses the origin")
    {
      CHECK(
        adapter.scale(
          map, state, from, vm::vec3d{-8, 48, 0}, vm::vec2b{true, false}, false)
        == vm::approx{vm::vec3d{-8, 48, 0}});
      CHECK(texelCoords()[0] == vm::approx{vm::vec2d{8, 16}});
      CHECK(texelCoords()[8] == vm::approx{vm::vec2d{-8, 48}});
    }

    SECTION("only scales the selected control points")
    {
      adapter.setSelectedControlPoints({8});
      adapter.scale(map, state, from, vm::vec3d{32, 24, 0}, vm::vec2b{true, true}, false);

      CHECK(texelCoords()[4] == vm::approx{vm::vec2d{16, 32}});
      CHECK(texelCoords()[8] == vm::approx{vm::vec2d{32, 24}});
    }

    SECTION("does not move the handle to the origin")
    {
      const auto modificationCount = map.modificationCount();

      CHECK(
        adapter.scale(map, state, from, state.origin, vm::vec2b{true, true}, false)
        == from);
      CHECK(map.modificationCount() == modificationCount);
    }

    SECTION("does not move a handle that is at the origin")
    {
      const auto modificationCount = map.modificationCount();

      CHECK(
        adapter.scale(map, state, state.origin, from, vm::vec2b{true, true}, false)
        == state.origin);
      CHECK(map.modificationCount() == modificationCount);
    }
  }

  SECTION("shear")
  {
    selectPatch(patchNode);
    state.origin = vm::vec3d{8, 16, 0};

    // 16 and 32 units from the origin
    const auto from = vm::vec3d{24, 48, 0};

    SECTION("shears in proportion to the distance along the given axes if not snapping")
    {
      const auto to = vm::vec3d{32, 56, 0};

      SECTION("X axis")
      {
        adapter.shear(map, state, from, to, vm::vec2b{true, false}, false);
        CHECK(texelCoords()[0] == vm::approx{vm::vec2d{8, 16}});
        CHECK(texelCoords()[2] == vm::approx{vm::vec2d{24, 24}});
        CHECK(texelCoords()[6] == vm::approx{vm::vec2d{8, 48}});
        CHECK(texelCoords()[8] == vm::approx{vm::vec2d{24, 56}});
      }

      SECTION("Y axis")
      {
        adapter.shear(map, state, from, to, vm::vec2b{false, true}, false);
        CHECK(texelCoords()[0] == vm::approx{vm::vec2d{8, 16}});
        CHECK(texelCoords()[2] == vm::approx{vm::vec2d{24, 16}});
        CHECK(texelCoords()[6] == vm::approx{vm::vec2d{16, 48}});
        CHECK(texelCoords()[8] == vm::approx{vm::vec2d{32, 48}});
      }

      SECTION("both axes")
      {
        adapter.shear(map, state, from, to, vm::vec2b{true, true}, false);
        CHECK(texelCoords()[0] == vm::approx{vm::vec2d{8, 16}});
        CHECK(texelCoords()[2] == vm::approx{vm::vec2d{24, 24}});
        CHECK(texelCoords()[6] == vm::approx{vm::vec2d{16, 48}});
        CHECK(texelCoords()[8] == vm::approx{vm::vec2d{32, 56}});
      }
    }

    SECTION("only shears the selected control points")
    {
      adapter.setSelectedControlPoints({8});
      adapter.shear(
        map, state, from, vm::vec3d{24, 56, 0}, vm::vec2b{true, false}, false);

      CHECK(texelCoords()[2] == vm::approx{vm::vec2d{24, 16}});
      CHECK(texelCoords()[8] == vm::approx{vm::vec2d{24, 56}});
    }

    SECTION("snaps the control points to the axes")
    {
      adapter.shear(
        map, state, from, vm::vec3d{24, 80, 0}, vm::vec2b{true, false}, false);
      REQUIRE(texelCoords()[2] == vm::approx{vm::vec2d{24, 48}});

      // shearing back by 30 instead of 32 units is close enough to align the rows with
      // the U axis again
      adapter.shear(
        map,
        state,
        vm::vec3d{24, 80, 0},
        vm::vec3d{24, 50, 0},
        vm::vec2b{true, false},
        true);
      CHECK(texelCoords()[2] == vm::approx{vm::vec2d{24, 16}});
      CHECK(texelCoords()[8] == vm::approx{vm::vec2d{24, 48}});
    }

    SECTION("changes nothing if the shear is snapped to zero")
    {
      const auto modificationCount = map.modificationCount();

      adapter.shear(map, state, from, vm::vec3d{24, 50, 0}, vm::vec2b{true, false}, true);
      CHECK(map.modificationCount() == modificationCount);
    }
  }
}

} // namespace tb::ui
