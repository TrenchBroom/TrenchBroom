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
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "mdl/BezierPatch.h"
#include "mdl/BezierPatchApprox.h"
#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/CatchConfig.h"
#include "mdl/MapFormat.h"
#include "mdl/PatchUtils.h"
#include "mdl/UvAttributes.h"
#include "mdl/UvCoordSystem.h"

#include "kd/ranges/to.h"
#include "kd/result.h"

#include "vm/approx.h"
#include "vm/bbox.h"
#include "vm/scalar.h"
#include "vm/vec.h"

#include <cmath>
#include <ranges>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::mdl
{
namespace
{

/**
 * Creates a patch by extruding the given profile (X and Z coordinates) along the given Y
 * coordinates.
 */
BezierPatch extrude(const std::vector<vm::vec2d>& profile, const std::vector<double>& ys)
{
  auto points = std::vector<BezierPatch::Point>{};
  for (const auto y : ys)
  {
    for (const auto& p : profile)
    {
      points.push_back(BezierPatch::Point{{p.x(), y, p.y()}, {9, 9}});
    }
  }
  return BezierPatch{ys.size(), profile.size(), std::move(points), "material"};
}

std::vector<vm::vec2d> getUvCoords(const BezierPatch& patch)
{
  return patch.controlPoints() | std::views::transform([](const auto& point) {
           return vm::correct(point.uvCoords);
         })
         | kdl::ranges::to<std::vector>();
}

} // namespace

TEST_CASE("PatchUtils")
{
  SECTION("createPatch")
  {
    const auto worldBounds = vm::bbox3d{8192.0};
    const auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    SECTION("n=4")
    {
      const auto brush = builder.createCube(64.0, "material") | kdl::value();

      const auto faceIndex = brush.findFace(vm::vec3d{0, 0, 1});
      REQUIRE(faceIndex);

      const auto& face = brush.face(*faceIndex);

      CHECK(
        createPatch(face, 3, 3)
        == std::vector<BezierPatch>{BezierPatch{
          3,
          3,
          {
            {{32, -32, 32}, {32, 32}},
            {{0, -32, 32}, {0, 32}},
            {{-32, -32, 32}, {-32, 32}},
            {{32, 0, 32}, {32, 0}},
            {{0, 0, 32}, {0, 0}},
            {{-32, 0, 32}, {-32, 0}},
            {{32, 32, 32}, {32, -32}},
            {{0, 32, 32}, {0, -32}},
            {{-32, 32, 32}, {-32, -32}},
          },
          "material"}});
    }

    SECTION("n=3")
    {
      const auto brush = builder.createBrush(
                           std::vector<vm::vec3d>{
                             {-4, 4, -8},
                             {-4, -4, -8},
                             {4, -4, -8},
                             {-4, 4, 8},
                             {-4, -4, 8},
                             {4, -4, 8},
                           },
                           "material")
                         | kdl::value();

      const auto faceIndex = brush.findFace(vm::vec3d{0, 0, 1});
      REQUIRE(faceIndex);

      const auto& face = brush.face(*faceIndex);

      CHECK(
        createPatch(face, 3, 3)
        == std::vector<BezierPatch>{BezierPatch{
          3,
          3,
          {
            {{-4, -4, 8}, {-4, 4}},
            {{-4, 0, 8}, {-4, 0}},
            {{-4, 4, 8}, {-4, -4}},
            {{0, -4, 8}, {0, 4}},
            {{0, -2, 8}, {0, 2}},
            {{0, 0, 8}, {0, 0}},
            {{4, -4, 8}, {4, 4}},
            {{4, -4, 8}, {4, 4}},
            {{4, -4, 8}, {4, 4}},
          },
          "material"}});
    }

    SECTION("n=5")
    {
      const auto brush = builder.createBrush(
                           std::vector<vm::vec3d>{
                             {-6, 2, -8},
                             {-4, -4, -8},
                             {2, -5, -8},
                             {6, -1, -8},
                             {1, 5, -8},
                             {-6, 2, 8},
                             {-4, -4, 8},
                             {2, -5, 8},
                             {6, -1, 8},
                             {1, 5, 8},
                           },
                           "material")
                         | kdl::value();

      const auto faceIndex = brush.findFace(vm::vec3d{0, 0, 1});
      REQUIRE(faceIndex);

      const auto& face = brush.face(*faceIndex);

      CHECK(
        createPatch(face, 3, 3)
        == std::vector<BezierPatch>{
          BezierPatch{
            3,
            3,
            {
              {{-4, -4, 8}, {-4, 4}},
              {{-5, -1, 8}, {-5, 1}},
              {{-6, 2, 8}, {-6, -2}},
              {{1, -2.5, 8}, {1, 2.5}},
              {{-0.75, 0.5, 8}, {-0.75, -0.5}},
              {{-2.5, 3.5, 8}, {-2.5, -3.5}},
              {{6, -1, 8}, {6, 1}},
              {{3.5, 2, 8}, {3.5, -2}},
              {{1, 5, 8}, {1, -5}},
            },
            "material"},
          BezierPatch{
            3,
            3,
            {
              {{6, -1, 8}, {6, 1}},
              {{4, -3, 8}, {4, 3}},
              {{2, -5, 8}, {2, 5}},
              {{1, -2.5, 8}, {1, 2.5}},
              {{0, -3.5, 8}, {0, 3.5}},
              {{-1, -4.5, 8}, {-1, 4.5}},
              {{-4, -4, 8}, {-4, 4}},
              {{-4, -4, 8}, {-4, 4}},
              {{-4, -4, 8}, {-4, 4}},
            },
            "material"},
        });
    }

    SECTION("n=6")
    {
      const auto brush = builder.createBrush(
                           std::vector<vm::vec3d>{
                             {-6, 0, -8},
                             {-3, -5, -8},
                             {3, -5, -8},
                             {6, 0, -8},
                             {3, 5, -8},
                             {-3, 5, -8},
                             {-6, 0, 8},
                             {-3, -5, 8},
                             {3, -5, 8},
                             {6, 0, 8},
                             {3, 5, 8},
                             {-3, 5, 8},
                           },
                           "material")
                         | kdl::value();

      const auto faceIndex = brush.findFace(vm::vec3d{0, 0, 1});
      REQUIRE(faceIndex);

      const auto& face = brush.face(*faceIndex);

      CHECK(
        createPatch(face, 3, 3)
        == std::vector<BezierPatch>{
          BezierPatch{
            3,
            3,
            {
              {{3, -5, 8}, {3, 5}},
              {{0, -5, 8}, {0, 5}},
              {{-3, -5, 8}, {-3, 5}},
              {{0, 0, 8}, {0, 0}},
              {{-2.25, -1.25, 8}, {-2.25, 1.25}},
              {{-4.5, -2.5, 8}, {-4.5, 2.5}},
              {{-3, 5, 8}, {-3, -5}},
              {{-4.5, 2.5, 8}, {-4.5, -2.5}},
              {{-6, 0, 8}, {-6, 0}},
            },
            "material"},
          BezierPatch{
            3,
            3,
            {
              {{6, 0, 8}, {6, 0}},
              {{4.5, -2.5, 8}, {4.5, 2.5}},
              {{3, -5, 8}, {3, 5}},
              {{4.5, 2.5, 8}, {4.5, -2.5}},
              {{2.25, 1.25, 8}, {2.25, -1.25}},
              {{0, 0, 8}, {0, 0}},
              {{3, 5, 8}, {3, -5}},
              {{0, 5, 8}, {0, -5}},
              {{-3, 5, 8}, {-3, -5}},
            },
            "material"},
        });
    }

    SECTION("n=6, irregular hexagon")
    {
      const auto brush = builder.createBrush(
                           std::vector<vm::vec3d>{
                             {-208, -448, 16},
                             {-256, -400, 16},
                             {-208, -448, 32},
                             {-256, -400, 32},
                             {-128, -448, 16},
                             {-128, -368, 16},
                             {-128, -368, 32},
                             {-128, -448, 32},
                             {-256, -320, 16},
                             {-256, -320, 32},
                             {-176, -320, 16},
                             {-176, -320, 32},
                           },
                           "material")
                         | kdl::value();

      const auto topFaceIndex = brush.findFace(vm::vec3d{0, 0, 1});
      REQUIRE(topFaceIndex);

      const auto& topFace = brush.face(*topFaceIndex);

      // The two patches must share the diagonal between (-208,-448,32) and
      // (-176,-320,32), not a boundary edge, so that together they exactly tile the
      // hexagonal face without overlapping or leaving a gap.
      CHECK(
        createPatch(topFace, 3, 3)
        == std::vector<BezierPatch>{
          BezierPatch{
            3,
            3,
            {
              {{-208, -448, 32}, {-208, 448}},
              {{-232, -424, 32}, {-232, 424}},
              {{-256, -400, 32}, {-256, 400}},
              {{-192, -384, 32}, {-192, 384}},
              {{-224, -372, 32}, {-224, 372}},
              {{-256, -360, 32}, {-256, 360}},
              {{-176, -320, 32}, {-176, 320}},
              {{-216, -320, 32}, {-216, 320}},
              {{-256, -320, 32}, {-256, 320}},
            },
            "material"},
          BezierPatch{
            3,
            3,
            {
              {{-128, -448, 32}, {-128, 448}},
              {{-168, -448, 32}, {-168, 448}},
              {{-208, -448, 32}, {-208, 448}},
              {{-128, -408, 32}, {-128, 408}},
              {{-160, -396, 32}, {-160, 396}},
              {{-192, -384, 32}, {-192, 384}},
              {{-128, -368, 32}, {-128, 368}},
              {{-152, -344, 32}, {-152, 344}},
              {{-176, -320, 32}, {-176, 320}},
            },
            "material"},
        });
    }
  }

  SECTION("resamplePatch")
  {
    // clang-format off
    const auto patch = BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}},
    }, "material"};
    // clang-format on

    SECTION("same point counts returns the patch unchanged")
    {
      // Resampling at the same resolution is a degenerate case of exact subdivision:
      // every new sub-surface boundary coincides with an old one, so the fit must recover
      // the original control points (modulo floating point error from numeric quadrature)
      // rather than flattening them.
      const auto resampled = resamplePatch(patch, 3, 3);

      REQUIRE(resampled.pointRowCount() == patch.pointRowCount());
      REQUIRE(resampled.pointColumnCount() == patch.pointColumnCount());
      CHECK(resampled.materialName() == patch.materialName());

      for (size_t row = 0; row < patch.pointRowCount(); ++row)
      {
        for (size_t col = 0; col < patch.pointColumnCount(); ++col)
        {
          CAPTURE(row, col);
          CHECK(
            vm::approx{resampled.controlPoint(row, col), 1e-9}
            == patch.controlPoint(row, col));
        }
      }
    }

    SECTION("more point counts refines the patch without changing its shape")
    {
      // These control points are an exact Bezier subdivision (verified by hand via the de
      // Casteljau split formula).
      // clang-format off
      const auto expected = BezierPatch{5, 5, {
        {{0, 0,   0}},   {{0.5, 0,   0.5}}, {{1, 0,   0.5}}, {{1.5, 0,   0.5}}, {{2, 0,   0}},
        {{0, 0.5, 0.5}}, {{0.5, 0.5, 1}},   {{1, 0.5, 1}},    {{1.5, 0.5, 1}},   {{2, 0.5, 0.5}},
        {{0, 1,   0.5}}, {{0.5, 1,   1}},   {{1, 1,   1}},    {{1.5, 1,   1}},   {{2, 1,   0.5}},
        {{0, 1.5, 0.5}}, {{0.5, 1.5, 1}},   {{1, 1.5, 1}},    {{1.5, 1.5, 1}},   {{2, 1.5, 0.5}},
        {{0, 2,   0}},   {{0.5, 2,   0.5}}, {{1, 2,   0.5}},  {{1.5, 2,   0.5}}, {{2, 2,   0}},
      }, "material"};
      // clang-format on

      const auto resampled = resamplePatch(patch, 5, 5);

      REQUIRE(resampled.pointRowCount() == expected.pointRowCount());
      REQUIRE(resampled.pointColumnCount() == expected.pointColumnCount());
      CHECK(resampled.materialName() == expected.materialName());

      for (size_t row = 0; row < expected.pointRowCount(); ++row)
      {
        for (size_t col = 0; col < expected.pointColumnCount(); ++col)
        {
          CAPTURE(row, col);
          CHECK(
            vm::approx{resampled.controlPoint(row, col), 1e-9}
            == expected.controlPoint(row, col));
        }
      }

      // The exact control points above guarantee that the refined patch must trace out
      // precisely the same surface as the original at every parameter, not just at its
      // own control points.
      for (size_t i = 0; i <= 10; ++i)
      {
        const auto u = double(i) / 10.0;
        for (size_t j = 0; j <= 10; ++j)
        {
          const auto v = double(j) / 10.0;
          CAPTURE(u, v);
          CHECK(vm::approx{resampled.evaluateAt(u, v), 1e-9} == patch.evaluateAt(u, v));
        }
      }
    }

    SECTION("fewer point counts still preserves the patch's corners exactly")
    {
      // clang-format off
      const auto largePatch = BezierPatch{5, 5, {
        {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}}, {{3, 0, 1}}, {{4, 0, 0}},
        {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}}, {{3, 1, 2}}, {{4, 1, 1}},
        {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}}, {{3, 2, 1}}, {{4, 2, 0}},
        {{0, 3, 1}}, {{1, 3, 2}}, {{2, 3, 1}}, {{3, 3, 2}}, {{4, 3, 1}},
        {{0, 4, 0}}, {{1, 4, 1}}, {{2, 4, 0}}, {{3, 4, 1}}, {{4, 4, 0}},
      }, "material"};
      // clang-format on

      const auto resampled = resamplePatch(largePatch, 3, 3);

      CHECK(resampled.pointRowCount() == 3u);
      CHECK(resampled.pointColumnCount() == 3u);
      CHECK(resampled.materialName() == "material");
      CHECK(resampled.controlPoint(0, 0) == largePatch.controlPoint(0, 0));
      CHECK(resampled.controlPoint(0, 2) == largePatch.controlPoint(0, 4));
      CHECK(resampled.controlPoint(2, 0) == largePatch.controlPoint(4, 0));
      CHECK(resampled.controlPoint(2, 2) == largePatch.controlPoint(4, 4));

      // A single quadratic sub-surface cannot exactly reproduce a 2x2 grid of independent
      // quadratic sub-surfaces, so this fit is necessarily lossy, but it should still
      // stay visibly close to the original surface rather than diverge wildly.
      for (size_t i = 0; i <= 10; ++i)
      {
        const auto u = double(i) / 10.0;
        for (size_t j = 0; j <= 10; ++j)
        {
          const auto v = double(j) / 10.0;
          CAPTURE(u, v);
          CHECK(
            vm::approx{resampled.evaluateAt(u, v), 1.0} == largePatch.evaluateAt(u, v));
        }
      }
    }

    SECTION("refining an asymmetric patch preserves its shape")
    {
      // The row and column directions use independent code paths throughout (separate
      // sub-surface counts, separate fit calls), so a patch with the same number of rows
      // and columns cannot tell those paths apart if one is accidentally used for the
      // other. This patch refines rows by 1 -> 2 and columns by 2 -> 4 sub-surfaces, two
      // different exact multiples, so a row/column mix-up would distort the surface.

      // clang-format off
      const auto asymmetricPatch = BezierPatch{3, 5, {
        {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}}, {{3, 0, 1}}, {{4, 0, 0}},
        {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}}, {{3, 1, 2}}, {{4, 1, 1}},
        {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}}, {{3, 2, 1}}, {{4, 2, 0}},
      }, "material"};
      // clang-format on

      const auto resampled = resamplePatch(asymmetricPatch, 5, 9);

      REQUIRE(resampled.pointRowCount() == 5u);
      REQUIRE(resampled.pointColumnCount() == 9u);

      for (size_t i = 0; i <= 10; ++i)
      {
        const auto u = double(i) / 10.0;
        for (size_t j = 0; j <= 10; ++j)
        {
          const auto v = double(j) / 10.0;
          CAPTURE(u, v);
          CHECK(
            vm::approx{resampled.evaluateAt(u, v), 1e-9}
            == asymmetricPatch.evaluateAt(u, v));
        }
      }
    }

    SECTION(
      "fewer point counts across multiple old sub-surfaces only fits to the relevant "
      "boundaries")
    {
      // The old patch has 3 column sub-surfaces (boundaries at 1/3 and 2/3) but only 1
      // row sub-surface, so the row direction stays unchanged while resampling to 2
      // column sub-surfaces forces each new column sub-surface to fit against exactly one
      // of the two old boundaries while excluding the other (the new boundary at u = 0.5
      // lies between them), exercising the boundary-splitting logic that the other
      // sections above never reach.

      // clang-format off
      const auto patchWithManySubSurfaces = BezierPatch{3, 7, {
        {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}}, {{3, 0, 2}}, {{4, 0, 0}}, {{5, 0, 1}}, {{6, 0, 0}},
        {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}}, {{3, 1, 3}}, {{4, 1, 1}}, {{5, 1, 2}}, {{6, 1, 1}},
        {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}}, {{3, 2, 2}}, {{4, 2, 0}}, {{5, 2, 1}}, {{6, 2, 0}},
      }, "material"};
      // clang-format on

      const auto resampled = resamplePatch(patchWithManySubSurfaces, 3, 5);

      REQUIRE(resampled.pointRowCount() == 3u);
      REQUIRE(resampled.pointColumnCount() == 5u);

      // u = 0 and u = 1 are the patch's own domain boundaries, so every row's fitted
      // curve must reduce to the original boundary control point there, modulo floating
      // point error from the quadrature-based fit (only rows 0 and 2 are exact corners,
      // computed by direct surface evaluation; row 1 is itself fitted, so it can only
      // match approximately).
      for (size_t row = 0; row < 3u; ++row)
      {
        CAPTURE(row);
        CHECK(
          vm::approx{resampled.controlPoint(row, 0), 1e-9}
          == patchWithManySubSurfaces.controlPoint(row, 0));
        CHECK(
          vm::approx{resampled.controlPoint(row, 4), 1e-9}
          == patchWithManySubSurfaces.controlPoint(row, 6));
      }

      // The middle column of the new grid (u = 0.5) is a true corner only for the even
      // (row-corner) rows; there it must lie exactly on the original surface.
      for (const auto row : {size_t{0}, size_t{2}})
      {
        const auto v = double(row) / 2.0;
        CAPTURE(row);
        CHECK(
          vm::approx{resampled.controlPoint(row, 2), 1e-9}
          == patchWithManySubSurfaces.evaluateAt(0.5, v));
      }

      // The two new edge midpoints (u = 0.25 and u = 0.75) are independently computed
      // below by exact symbolic integration of the same L2 fit, deliberately not reusing
      // the production code's own quadrature. The new boundary at u = 0.5 sits strictly
      // between the old boundaries at 1/3 and 2/3, so the [0, 0.5] fit must include only
      // the 1/3 boundary and the [0.5, 1] fit must include only the 2/3 boundary; using
      // the wrong sub-surface count (e.g. mixing up rows and columns) would silently skip
      // that split and miss this exact value while staying within the very loose
      // surface-closeness tolerance used below.
      for (const auto row : {size_t{0}, size_t{2}})
      {
        const auto y = double(row);
        CAPTURE(row);
        CHECK(
          vm::approx{resampled.controlPoint(row, 1), 1e-9}
          == BezierPatch::Point{{1.5, y, 7.0 / 27.0}});
        CHECK(
          vm::approx{resampled.controlPoint(row, 3), 1e-9}
          == BezierPatch::Point{{4.5, y, 7.0 / 27.0}});
      }

      for (size_t i = 0; i <= 10; ++i)
      {
        const auto u = double(i) / 10.0;
        for (size_t j = 0; j <= 10; ++j)
        {
          const auto v = double(j) / 10.0;
          CAPTURE(u, v);
          CHECK(
            vm::approx{resampled.evaluateAt(u, v), 0.5}
            == patchWithManySubSurfaces.evaluateAt(u, v));
        }
      }
    }
  }

  SECTION("wrapUv")
  {
    const auto builder = BrushBuilder{MapFormat::Standard, vm::bbox3d{8192.0}};
    auto brush = builder.createCube(64.0, "material") | kdl::value();

    const auto faceIndex = brush.findFace(vm::vec3d{0, 0, 1});
    REQUIRE(faceIndex);

    auto& face = brush.face(*faceIndex);
    REQUIRE(face.setUvAttributes(UvAttributes{{8, 16}, {2, 4}, 0}));

    // The patches below touch the face if their profile starts at 32, 32

    SECTION("Patch that bends away from the face")
    {
      const auto profile = GENERATE(
        // upwards and downwards, starting in the direction of the face
        std::vector<vm::vec2d>{{32, 32}, {64, 32}, {64, 64}},
        std::vector<vm::vec2d>{{32, 32}, {64, 32}, {64, 0}},
        // upwards and downwards, starting at a right angle
        std::vector<vm::vec2d>{{32, 32}, {32, 64}, {64, 64}},
        std::vector<vm::vec2d>{{32, 32}, {32, 0}, {64, 0}},
        // flat, at a right angle
        std::vector<vm::vec2d>{{32, 32}, {32, 64}, {32, 96}},
        std::vector<vm::vec2d>{{32, 32}, {32, 0}, {32, -32}});
      CAPTURE(profile);

      const auto patch = extrude(profile, {32, 0, -32});
      const auto wrapped = wrapUv(face, patch);

      CHECK(
        getUvCoords(wrapped)
        == std::vector<vm::vec2d>{
          {24, 8},
          {40, 8},
          {56, 8},
          {24, 16},
          {40, 16},
          {56, 16},
          {24, 24},
          {40, 24},
          {56, 24},
        });

      SECTION("Only changes the UV coordinates")
      {
        CHECK(wrapped.materialName() == patch.materialName());
        for (size_t i = 0; i < patch.controlPoints().size(); ++i)
        {
          CHECK(wrapped.controlPoints()[i].position == patch.controlPoints()[i].position);
        }
      }
    }

    SECTION("Patch whose last column touches the face")
    {
      const auto patch = extrude({{64, 64}, {64, 32}, {32, 32}}, {-32, 0, 32});

      CHECK(
        getUvCoords(wrapUv(face, patch))
        == std::vector<vm::vec2d>{
          {56, 24},
          {40, 24},
          {24, 24},
          {56, 16},
          {40, 16},
          {24, 16},
          {56, 8},
          {40, 8},
          {24, 8},
        });
    }

    SECTION("Patch whose first row touches the face")
    {
      // The rows are at {32, 32}, {64, 32}, {64, 64}
      const auto patch = BezierPatch{
        3,
        3,
        {
          {{32, -32, 32}, {9, 9}},
          {{32, 0, 32}, {9, 9}},
          {{32, 32, 32}, {9, 9}},
          {{64, -32, 32}, {9, 9}},
          {{64, 0, 32}, {9, 9}},
          {{64, 32, 32}, {9, 9}},
          {{64, -32, 64}, {9, 9}},
          {{64, 0, 64}, {9, 9}},
          {{64, 32, 64}, {9, 9}},
        },
        "material"};

      CHECK(
        getUvCoords(wrapUv(face, patch))
        == std::vector<vm::vec2d>{
          {24, 24},
          {24, 16},
          {24, 8},
          {40, 24},
          {40, 16},
          {40, 8},
          {56, 24},
          {56, 16},
          {56, 8},
        });
    }

    SECTION("Patch that bends back over the face")
    {
      const auto patch =
        extrude({{32, 32}, {64, 32}, {64, 64}, {64, 96}, {32, 96}}, {32, 0, -32});

      const auto uvCoords = getUvCoords(wrapUv(face, patch));
      CHECK(
        std::vector(uvCoords.begin(), uvCoords.begin() + 5)
        == std::vector<vm::vec2d>{{24, 8}, {40, 8}, {56, 8}, {72, 8}, {88, 8}});
    }

    SECTION("Patch that bends by small angles")
    {
      // 32 segments of length 32 that turn by 1 degree each
      auto profile = std::vector<vm::vec2d>{{32, 32}};
      for (size_t i = 0; i < 32; ++i)
      {
        const auto angle = vm::to_radians(double(i));
        profile.push_back(
          profile.back() + 32.0 * vm::vec2d{std::cos(angle), std::sin(angle)});
      }

      const auto uvCoords = getUvCoords(wrapUv(face, extrude(profile, {32, 0, -32})));
      CHECK(uvCoords[0] == vm::vec2d{24, 8});
      CHECK(vm::approx{uvCoords[32], 0.01} == vm::vec2d{24 + 32 * 16, 8});
    }

    SECTION("Patch with coinciding columns")
    {
      const auto patch =
        extrude({{32, 32}, {32, 32}, {64, 32}, {64, 32}, {64, 64}}, {32, 0, -32});

      const auto uvCoords = getUvCoords(wrapUv(face, patch));
      CHECK(
        std::vector(uvCoords.begin(), uvCoords.begin() + 5)
        == std::vector<vm::vec2d>{{24, 8}, {24, 8}, {40, 8}, {40, 8}, {56, 8}});
    }

    SECTION("Patch with slanted ends")
    {
      // The ends are slanted in the bent part only, so their edges keep their angle
      const auto patch = BezierPatch{
        3,
        3,
        {
          {{32, 32, 32}, {9, 9}},
          {{64, 32, 32}, {9, 9}},
          {{64, 64, 64}, {9, 9}},
          {{32, 0, 32}, {9, 9}},
          {{64, 0, 32}, {9, 9}},
          {{64, 0, 64}, {9, 9}},
          {{32, -32, 32}, {9, 9}},
          {{64, -32, 32}, {9, 9}},
          {{64, -64, 64}, {9, 9}},
        },
        "material"};

      CHECK(
        getUvCoords(wrapUv(face, patch))
        == std::vector<vm::vec2d>{
          {24, 8},
          {40, 8},
          {56, 0},
          {24, 16},
          {40, 16},
          {56, 16},
          {24, 24},
          {40, 24},
          {56, 32},
        });
    }

    SECTION("Patch that stands on the edge of the face and bends sideways")
    {
      const auto patch = BezierPatch{
        3,
        3,
        {
          {{32, 32, 96}, {9, 9}},
          {{32, 0, 96}, {9, 9}},
          {{64, 0, 96}, {9, 9}},
          {{32, 32, 64}, {9, 9}},
          {{32, 0, 64}, {9, 9}},
          {{64, 0, 64}, {9, 9}},
          {{32, 32, 32}, {9, 9}},
          {{32, 0, 32}, {9, 9}},
          {{64, 0, 32}, {9, 9}},
        },
        "material"};

      CHECK(
        getUvCoords(wrapUv(face, patch))
        == std::vector<vm::vec2d>{
          {56, 8},
          {56, 16},
          {56, 24},
          {40, 8},
          {40, 16},
          {40, 24},
          {24, 8},
          {24, 16},
          {24, 24},
        });
    }

    SECTION("Patch that stands on the edge of the face and bends sideways slightly")
    {
      // Bends by 10 degrees. All points in a row have a distance of 32.
      const auto angle = vm::to_radians(10.0);
      const auto x = 32 + 32 * std::sin(angle);
      const auto y = -32 * std::cos(angle);
      const auto patch = BezierPatch{
        3,
        3,
        {
          {{32, 32, 96}, {9, 9}},
          {{32, 0, 96}, {9, 9}},
          {{x, y, 96}, {9, 9}},
          {{32, 32, 64}, {9, 9}},
          {{32, 0, 64}, {9, 9}},
          {{x, y, 64}, {9, 9}},
          {{32, 32, 32}, {9, 9}},
          {{32, 0, 32}, {9, 9}},
          {{x, y, 32}, {9, 9}},
        },
        "material"};

      const auto uvCoords = getUvCoords(wrapUv(face, patch));
      CHECK(uvCoords[6] == vm::approx{vm::vec2d{24, 8}});
      CHECK(uvCoords[7] == vm::approx{vm::vec2d{24, 16}});
      CHECK(uvCoords[8] == vm::approx{vm::vec2d{24, 24}});
    }

    SECTION("Patch that bends in both directions")
    {
      const auto patch = BezierPatch{
        3,
        3,
        {
          {{32, 32, 32}, {9, 9}},
          {{64, 32, 32}, {9, 9}},
          {{64, 32, 0}, {9, 9}},
          {{32, 0, 32}, {9, 9}},
          {{64, 0, 32}, {9, 9}},
          {{64, 0, 0}, {9, 9}},
          {{32, 0, 0}, {9, 9}},
          {{64, 0, 0}, {9, 9}},
          {{64, 0, -32}, {9, 9}},
        },
        "material"};

      CHECK(
        getUvCoords(wrapUv(face, patch))
        == std::vector<vm::vec2d>{
          {24, 8},
          {40, 8},
          {56, 8},
          {24, 16},
          {40, 16},
          {56, 16},
          {24, 24},
          {40, 24},
          {56, 24},
        });
    }

    SECTION("Dome whose tip touches the face")
    {
      const auto patch = BezierPatch{
        3,
        3,
        {
          {{32, 0, 32}, {9, 9}},
          {{32, 0, 32}, {9, 9}},
          {{32, 0, 32}, {9, 9}},
          {{64, 0, 32}, {9, 9}},
          {{64, 32, 32}, {9, 9}},
          {{32, 32, 32}, {9, 9}},
          {{64, 0, 0}, {9, 9}},
          {{64, 32, 0}, {9, 9}},
          {{32, 32, 0}, {9, 9}},
        },
        "material"};

      // The last column runs along the edge of the face and then bends down
      const auto uvCoords = getUvCoords(wrapUv(face, patch));
      CHECK(uvCoords[2] == vm::vec2d{24, 16});
      CHECK(uvCoords[5] == vm::vec2d{24, 8});
      CHECK(uvCoords[8] == vm::vec2d{24, 0});
    }

    SECTION("Patch that bends in both directions and has coinciding points")
    {
      // The first two points in the first column coincide, so their distance comes from
      // the second column
      const auto patch = BezierPatch{
        3,
        3,
        {
          {{32, 32, 32}, {9, 9}},
          {{64, 32, 32}, {9, 9}},
          {{64, 32, 0}, {9, 9}},
          {{32, 32, 32}, {9, 9}},
          {{64, 16, 32}, {9, 9}},
          {{64, 16, 0}, {9, 9}},
          {{32, 0, 32}, {9, 9}},
          {{64, 0, 32}, {9, 9}},
          {{48, 0, 0}, {9, 9}},
        },
        "material"};

      const auto uvCoords = getUvCoords(wrapUv(face, patch));
      CHECK(uvCoords[0] == vm::vec2d{24, 8});
      CHECK(uvCoords[3] == vm::vec2d{24, 12});
      CHECK(uvCoords[6] == vm::vec2d{24, 20});
    }

    SECTION("Elbow whose inner edge is a single point")
    {
      // The profile at the face turns about the point {32, 32, 32} until it faces in the
      // direction of the Y axis. All points on the inner edge coincide.
      const auto touchingProfile = std::vector<BezierPatch::Point>{
        {{32, 32, 32}, {9, 9}}, {{32, 0, 32}, {9, 9}}, {{32, 0, 0}, {9, 9}}};
      const auto middleProfile = std::vector<BezierPatch::Point>{
        {{32, 32, 32}, {9, 9}}, {{64, 0, 32}, {9, 9}}, {{64, 0, 0}, {9, 9}}};
      const auto farProfile = std::vector<BezierPatch::Point>{
        {{32, 32, 32}, {9, 9}}, {{64, 32, 32}, {9, 9}}, {{64, 32, 0}, {9, 9}}};

      SECTION("The last row touches the face")
      {
        const auto patch = BezierPatch{
          3,
          3,
          std::vector{farProfile, middleProfile, touchingProfile} | std::views::join
            | kdl::ranges::to<std::vector>(),
          "material"};

        const auto uvCoords = getUvCoords(wrapUv(face, patch));
        CHECK(
          std::vector(uvCoords.begin() + 6, uvCoords.end())
          == std::vector<vm::vec2d>{{24, 8}, {24, 16}, {24, 24}});
      }

      SECTION("The first row touches the face")
      {
        // The profiles are reversed so that the front still faces outwards
        const auto patch = BezierPatch{
          3,
          3,
          std::vector{touchingProfile, middleProfile, farProfile}
            | std::views::transform([](const auto& profile) {
                return std::vector(profile.rbegin(), profile.rend());
              })
            | std::views::join | kdl::ranges::to<std::vector>(),
          "material"};

        const auto uvCoords = getUvCoords(wrapUv(face, patch));
        CHECK(
          std::vector(uvCoords.begin(), uvCoords.begin() + 3)
          == std::vector<vm::vec2d>{{24, 24}, {24, 16}, {24, 8}});
      }
    }

    SECTION("Patch without an area")
    {
      const auto patch = extrude({{32, 32}, {64, 32}, {64, 64}}, {0, 0, 0});

      const auto uvCoords = getUvCoords(wrapUv(face, patch));
      CHECK(
        std::vector(uvCoords.begin(), uvCoords.begin() + 3)
        == std::vector<vm::vec2d>{{24, 16}, {40, 16}, {40, 16}});
    }

    SECTION("Patch that doesn't touch the face")
    {
      using T = std::tuple<std::vector<vm::vec2d>, std::vector<vm::vec2d>>;

      const auto [profile, expectedUvCoords] = GENERATE(values<T>({
        // parallel to the face
        {{{32, 48}, {64, 48}, {96, 48}}, {{24, 8}, {40, 8}, {56, 8}}},
        // at a right angle, the planes intersect at x = 48
        {{{48, 48}, {48, 80}, {48, 112}}, {{40, 8}, {56, 8}, {72, 8}}},
      }));
      CAPTURE(profile);

      const auto uvCoords = getUvCoords(wrapUv(face, extrude(profile, {32, 0, -32})));
      CHECK(std::vector(uvCoords.begin(), uvCoords.begin() + 3) == expectedUvCoords);
    }

    SECTION("Doesn't change a patch that was created from the face")
    {
      const auto patches = createPatch(face, 3, 3);
      REQUIRE(patches.size() == 1);
      CHECK(wrapUv(face, patches.front()) == patches.front());
    }

    SECTION("From another patch")
    {
      SECTION("Patch that continues a bent patch")
      {
        // All segments have a length of 32
        const auto profile = GENERATE(
          std::vector<vm::vec2d>{{32, 32}, {64, 32}, {64, 64}, {64, 96}, {32, 96}},
          std::vector<vm::vec2d>{{32, 32}, {64, 32}, {64, 0}, {64, -32}, {96, -32}},
          std::vector<vm::vec2d>{{32, 32}, {32, 0}, {64, 0}, {64, -32}, {64, -64}});
        CAPTURE(profile);

        const auto sourceProfile = std::vector(profile.begin(), profile.begin() + 3);
        const auto sourcePatch = wrapUv(face, extrude(sourceProfile, {32, 0, -32}));

        SECTION("The first column touches the source patch")
        {
          const auto patch =
            extrude(std::vector(profile.begin() + 2, profile.end()), {32, 0, -32});
          const auto wrapped = wrapUv(sourcePatch, patch) | kdl::value();

          CHECK(
            getUvCoords(wrapped)
            == std::vector<vm::vec2d>{
              {56, 8},
              {72, 8},
              {88, 8},
              {56, 16},
              {72, 16},
              {88, 16},
              {56, 24},
              {72, 24},
              {88, 24},
            });
        }

        SECTION("The last column touches the source patch")
        {
          const auto patch =
            extrude(std::vector(profile.rbegin(), profile.rbegin() + 3), {-32, 0, 32});
          const auto wrapped = wrapUv(sourcePatch, patch) | kdl::value();

          CHECK(
            getUvCoords(wrapped)
            == std::vector<vm::vec2d>{
              {88, 24},
              {72, 24},
              {56, 24},
              {88, 16},
              {72, 16},
              {56, 16},
              {88, 8},
              {72, 8},
              {56, 8},
            });
        }
      }

      SECTION("Patches that touch at a curved border")
      {
        // The second profile bends by 10 degrees only
        const auto angle = vm::to_radians(10.0);
        const auto profile = GENERATE_COPY(
          std::vector<vm::vec2d>{{32, 32}, {64, 32}, {64, 0}},
          std::vector<vm::vec2d>{
            {32, 32}, {64, 32}, {64 + 32 * std::cos(angle), 32 - 32 * std::sin(angle)}});
        CAPTURE(profile);

        const auto sourcePatch = wrapUv(face, extrude(profile, {32, 0, -32}));

        SECTION("The first row touches the source patch")
        {
          const auto patch = extrude(profile, {-32, -64, -96});
          const auto uvCoords = getUvCoords(wrapUv(sourcePatch, patch) | kdl::value());
          const auto expectedUvCoords = std::vector<vm::vec2d>{
            {24, 24},
            {40, 24},
            {56, 24},
            {24, 32},
            {40, 32},
            {56, 32},
            {24, 40},
            {40, 40},
            {56, 40},
          };
          for (size_t i = 0; i < uvCoords.size(); ++i)
          {
            CAPTURE(i);
            CHECK(uvCoords[i] == vm::approx{expectedUvCoords[i]});
          }
        }

        SECTION("The last row touches the source patch")
        {
          const auto patch =
            extrude(std::vector(profile.rbegin(), profile.rend()), {-96, -64, -32});
          const auto uvCoords = getUvCoords(wrapUv(sourcePatch, patch) | kdl::value());
          const auto expectedUvCoords = std::vector<vm::vec2d>{
            {56, 40},
            {40, 40},
            {24, 40},
            {56, 32},
            {40, 32},
            {24, 32},
            {56, 24},
            {40, 24},
            {24, 24},
          };
          for (size_t i = 0; i < uvCoords.size(); ++i)
          {
            CAPTURE(i);
            CHECK(uvCoords[i] == vm::approx{expectedUvCoords[i]});
          }
        }
      }

      SECTION("Patches that touch an elbow")
      {
        const auto straightPatch =
          wrapUv(face, extrude({{32, 32}, {64, 32}, {64, 0}}, {32, 0, -32}));

        // Turns about the Z axis at {96, -32}
        const auto elbow = BezierPatch{
          3,
          3,
          {
            {{32, -32, 32}, {9, 9}},
            {{64, -32, 32}, {9, 9}},
            {{64, -32, 0}, {9, 9}},
            {{32, -96, 32}, {9, 9}},
            {{64, -64, 32}, {9, 9}},
            {{64, -64, 0}, {9, 9}},
            {{96, -96, 32}, {9, 9}},
            {{96, -64, 32}, {9, 9}},
            {{96, -64, 0}, {9, 9}},
          },
          "material"};
        const auto wrappedElbow = wrapUv(straightPatch, elbow) | kdl::value();

        // The distances between the rows are 64, 32, and 32
        const auto v = 24.0 + 2.0 * (128.0 / 3.0) / 4.0;

        const auto elbowUvCoords = getUvCoords(wrappedElbow);
        CHECK(elbowUvCoords[0] == vm::approx{vm::vec2d{24, 24}});
        CHECK(elbowUvCoords[1] == vm::approx{vm::vec2d{40, 24}});
        CHECK(elbowUvCoords[2] == vm::approx{vm::vec2d{56, 24}});
        CHECK(elbowUvCoords[6] == vm::approx{vm::vec2d{24, v}});
        CHECK(elbowUvCoords[7] == vm::approx{vm::vec2d{40, v}});
        CHECK(elbowUvCoords[8] == vm::approx{vm::vec2d{56, v}});

        // The scale is the same as before the elbow
        const auto nextPatch = BezierPatch{
          3,
          3,
          {
            {{96, -96, 32}, {9, 9}},
            {{96, -64, 32}, {9, 9}},
            {{96, -64, 0}, {9, 9}},
            {{128, -96, 32}, {9, 9}},
            {{128, -64, 32}, {9, 9}},
            {{128, -64, 0}, {9, 9}},
            {{160, -96, 32}, {9, 9}},
            {{160, -64, 32}, {9, 9}},
            {{160, -64, 0}, {9, 9}},
          },
          "material"};

        const auto nextUvCoords =
          getUvCoords(wrapUv(wrappedElbow, nextPatch) | kdl::value());
        CHECK(nextUvCoords[0] == vm::approx{vm::vec2d{24, v}});
        CHECK(nextUvCoords[1] == vm::approx{vm::vec2d{40, v}});
        CHECK(nextUvCoords[2] == vm::approx{vm::vec2d{56, v}});
        CHECK(nextUvCoords[6] == vm::approx{vm::vec2d{24, v + 16}});
        CHECK(nextUvCoords[7] == vm::approx{vm::vec2d{40, v + 16}});
        CHECK(nextUvCoords[8] == vm::approx{vm::vec2d{56, v + 16}});
      }

      SECTION("Source patch whose first columns coincide")
      {
        const auto sourcePatch = wrapUv(
          face,
          extrude({{32, 32}, {64, 32}, {64, 0}, {64, -32}, {64, -32}}, {32, 0, -32}));
        const auto patch = extrude({{64, -32}, {64, -64}, {64, -96}}, {32, 0, -32});

        const auto uvCoords = getUvCoords(wrapUv(sourcePatch, patch) | kdl::value());
        CHECK(
          std::vector(uvCoords.begin(), uvCoords.begin() + 3)
          == std::vector<vm::vec2d>{{72, 8}, {88, 8}, {104, 8}});
      }

      SECTION("Source patch without a valid UV alignment")
      {
        const auto patch = extrude({{64, 0}, {64, -32}, {64, -64}}, {32, 0, -32});

        // all UV coordinates are the same
        CHECK(
          wrapUv(extrude({{32, 32}, {64, 32}, {64, 0}}, {32, 0, -32}), patch).is_error());

        // no area
        CHECK(
          wrapUv(extrude({{32, 32}, {64, 32}, {64, 0}}, {0, 0, 0}), patch).is_error());
      }
    }
  }

  SECTION("copyUvToFace")
  {
    auto material =
      gl::Material{"material", gl::createTextureResource(gl::Texture{64, 128})};

    const auto setMaterial = [&](Brush& brush) {
      for (auto& face : brush.faces())
      {
        face.setMaterial(&material);
      }
    };

    const auto getFace = [](Brush& brush, const vm::vec3d& normal) -> BrushFace& {
      const auto faceIndex = brush.findFace(normal);
      REQUIRE(faceIndex);
      return brush.face(*faceIndex);
    };

    // The offsets of a face wrap around, so its UV coordinates can differ by integers
    const auto wrapsTo = [](const vm::vec2f& lhs, const vm::vec2f& rhs) {
      const auto delta = lhs - rhs;
      return vm::is_zero(delta - vm::round(delta), 0.001f);
    };

    SECTION("Yields the same alignment as the face that the patch was created from")
    {
      const auto wrapStyle = GENERATE(WrapStyle::Projection, WrapStyle::Rotation);
      const auto sourceNormal = GENERATE(vm::vec3d{0, 0, 1}, vm::vec3d{-1, 0, 0});
      const auto resetToParaxial = GENERATE(true, false);
      const auto targetNormal = GENERATE(
        vm::vec3d{0, 0, 1},
        vm::vec3d{0, 0, -1},
        vm::vec3d{1, 0, 0},
        vm::vec3d{-1, 0, 0},
        vm::vec3d{0, 1, 0},
        vm::vec3d{0, -1, 0});
      CAPTURE(wrapStyle, sourceNormal, resetToParaxial, targetNormal);

      const auto builder = BrushBuilder{MapFormat::Valve, vm::bbox3d{8192.0}};
      auto brush = builder.createCube(64.0, "material") | kdl::value();
      setMaterial(brush);

      auto& sourceFace = getFace(brush, sourceNormal);
      if (resetToParaxial)
      {
        sourceFace.resetUvAxesToParaxial();
      }
      REQUIRE(sourceFace.setUvAttributes(UvAttributes{{8, 16}, {2, 4}, 30}));

      auto patch = createPatch(sourceFace, 3, 3).front();
      patch.setMaterial(&material);

      auto expectedBrush = brush;
      auto& expectedFace = getFace(expectedBrush, targetNormal);
      REQUIRE(expectedFace.setUvAttributes(sourceFace.uvAttributes()));
      expectedFace.copyUvCoordSystemFromFace(
        *sourceFace.takeUvCoordSystemSnapshot(),
        sourceFace.uvAttributes(),
        sourceFace.boundary(),
        wrapStyle);

      auto& face = getFace(brush, targetNormal);
      REQUIRE(copyUvToFace(patch, face, wrapStyle));

      for (const auto& position : face.vertexPositions())
      {
        CAPTURE(position, face.uvCoords(position), expectedFace.uvCoords(position));
        CHECK(wrapsTo(face.uvCoords(position), expectedFace.uvCoords(position)));
      }
      CHECK(face.uvAttributes().scale == vm::approx{vm::vec2f{2, 4}});
      CHECK(face.uvAttributes().rotation == vm::approx{30.0f});
    }

    SECTION("Continues a bent patch")
    {
      const auto mapFormat = GENERATE(MapFormat::Valve, MapFormat::Standard);
      CAPTURE(mapFormat);

      const auto builder = BrushBuilder{mapFormat, vm::bbox3d{8192.0}};
      auto sourceBrush = builder.createCube(64.0, "material") | kdl::value();
      setMaterial(sourceBrush);

      auto& sourceFace = getFace(sourceBrush, vm::vec3d{0, 0, 1});
      REQUIRE(sourceFace.setUvAttributes(UvAttributes{{8, 16}, {2, 4}, 0}));

      // Ends at x = 64 and z = 0, facing in the direction of the X axis
      auto patch =
        wrapUv(sourceFace, extrude({{32, 32}, {64, 32}, {64, 0}}, {32, 0, -32}));
      patch.setMaterial(&material);

      using T = std::tuple<vm::vec2d, vm::vec3d>;
      const auto [end, normal] = GENERATE(values<T>({
        // continues downwards
        {{64, -64}, {1, 0, 0}},
        // turns by 90 degrees
        {{128, 0}, {0, 0, 1}},
        // turns by 45 degrees
        {{128, -64}, {1, 0, 1}},
      }));
      CAPTURE(end, normal);

      const auto length = vm::distance(vm::vec2d{64, 0}, end);
      auto brush = builder.createBrush(
                     std::vector<vm::vec3d>{
                       {64, -32, 0},
                       {64, 32, 0},
                       {end.x(), -32, end.y()},
                       {end.x(), 32, end.y()},
                       {32, -32, -96},
                       {32, 32, -96},
                     },
                     "material")
                   | kdl::value();
      setMaterial(brush);

      auto& face = getFace(brush, vm::normalize(normal));
      REQUIRE(copyUvToFace(patch, face, WrapStyle::Rotation));

      const auto startU = 56.0;
      const auto endU = startU + length / 2.0;
      const auto textureSize = vm::vec2d{64, 128};

      const auto expectedUvCoords = std::vector<std::tuple<vm::vec3d, vm::vec2d>>{
        {{64, 32, 0}, {startU, 8}},
        {{64, -32, 0}, {startU, 24}},
        {{end.x(), 32, end.y()}, {endU, 8}},
        {{end.x(), -32, end.y()}, {endU, 24}},
      };
      for (const auto& [position, expected] : expectedUvCoords)
      {
        CAPTURE(position, face.uvCoords(position), expected / textureSize);
        CHECK(wrapsTo(face.uvCoords(position), vm::vec2f{expected / textureSize}));
      }

      // The face keeps the kind of UV coordinate system that the map format requires
      CHECK(
        face.uvCoordSystem().is<ParallelUvCoordSystem>()
        == (mapFormat == MapFormat::Valve));
    }

    SECTION("Patch without a valid UV alignment")
    {
      const auto builder = BrushBuilder{MapFormat::Valve, vm::bbox3d{8192.0}};
      auto brush = builder.createCube(64.0, "material") | kdl::value();

      // all UV coordinates are the same
      const auto patch = extrude({{32, 32}, {64, 32}, {64, 64}}, {32, 0, -32});
      CHECK(
        !copyUvToFace(patch, getFace(brush, vm::vec3d{0, 0, 1}), WrapStyle::Projection));
    }
  }
}

} // namespace tb::mdl
