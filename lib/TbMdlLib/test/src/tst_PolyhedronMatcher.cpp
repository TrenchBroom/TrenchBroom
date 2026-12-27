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

#include "mdl/CatchConfig.h"
#include "mdl/Polyhedron.h"
#include "mdl/PolyhedronMatcher.h"

#include "kd/flat_map.h"
#include "kd/ranges/to.h"

#include "vm/bbox.h"
#include "vm/vec.h"
#include "vm/vec_io.h" // IWYU pragma: keep

#include <algorithm>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

namespace tb::mdl
{
using namespace Catch::Matchers;

namespace
{

/**
 * The vertices of a face in counter clockwise order, starting with the smallest vertex.
 */
using FaceVertices = std::vector<vm::vec3d>;

using FaceMatches = std::vector<std::pair<FaceVertices, FaceVertices>>;
using VertexPairs = std::vector<std::pair<vm::vec3d, vm::vec3d>>;
using VertexMap = kdl::flat_map<vm::vec3d, vm::vec3d>;

FaceVertices startWithSmallestVertex(FaceVertices vertices)
{
  std::ranges::rotate(vertices, std::ranges::min_element(vertices));
  return vertices;
}

/**
 * Returns the vertices of the matching left face and of the right face for every right
 * face that is processed.
 */
template <typename... Args>
FaceMatches processRightFaces(
  const Polyhedron& left, const Polyhedron& right, const Args&... matcherArgs)
{
  const auto matcher = PolyhedronMatcher{left, right, matcherArgs...};

  auto result = FaceMatches{};
  matcher.processRightFaces([&](const auto leftFace, const auto rightFace) {
    result.emplace_back(
      startWithSmallestVertex(
        left.faceVertices(leftFace) | kdl::ranges::to<std::vector>()),
      startWithSmallestVertex(
        right.faceVertices(rightFace) | kdl::ranges::to<std::vector>()));
  });
  return result;
}

template <typename... Args>
VertexPairs visitMatchingVertexPairs(
  const Polyhedron& left,
  const FaceVertices& leftFace,
  const Polyhedron& right,
  const FaceVertices& rightFace,
  const Args&... matcherArgs)
{
  const auto matcher = PolyhedronMatcher{left, right, matcherArgs...};

  auto result = VertexPairs{};
  matcher.visitMatchingVertexPairs(
    left.findFaceByPositions(leftFace).value(),
    right.findFaceByPositions(rightFace).value(),
    [&](const auto leftVertex, const auto rightVertex) {
      result.emplace_back(left.vertex(leftVertex), right.vertex(rightVertex));
    });
  return result;
}

} // namespace

TEST_CASE("PolyhedronMatcher")
{
  const auto cube = Polyhedron{vm::bbox3d{32.0}};

  const auto cubeLeft =
    FaceVertices{{-32, -32, -32}, {-32, -32, 32}, {-32, 32, 32}, {-32, 32, -32}};
  const auto cubeRight =
    FaceVertices{{32, -32, -32}, {32, 32, -32}, {32, 32, 32}, {32, -32, 32}};
  const auto cubeFront =
    FaceVertices{{-32, -32, -32}, {32, -32, -32}, {32, -32, 32}, {-32, -32, 32}};
  const auto cubeBack =
    FaceVertices{{-32, 32, -32}, {-32, 32, 32}, {32, 32, 32}, {32, 32, -32}};
  const auto cubeBottom =
    FaceVertices{{-32, -32, -32}, {-32, 32, -32}, {32, 32, -32}, {32, -32, -32}};
  const auto cubeTop =
    FaceVertices{{-32, -32, 32}, {32, -32, 32}, {32, 32, 32}, {-32, 32, 32}};

  SECTION("processRightFaces")
  {
    SECTION("Matches faces with identical vertices")
    {
      const auto right = Polyhedron{
        {32, 32, 32},
        {-32, 32, -32},
        {32, -32, -32},
        {-32, -32, 32},
        {32, 32, -32},
        {-32, 32, 32},
        {-32, -32, -32},
        {32, -32, 32},
      };

      CHECK_THAT(
        processRightFaces(cube, right),
        UnorderedEquals(FaceMatches{
          {cubeLeft, cubeLeft},
          {cubeRight, cubeRight},
          {cubeFront, cubeFront},
          {cubeBack, cubeBack},
          {cubeBottom, cubeBottom},
          {cubeTop, cubeTop},
        }));
    }

    SECTION("Matches the faces around an added vertex to the face they replace")
    {
      // The normals of the new faces are closer to those of the cube's sides
      const auto right = Polyhedron{
        {-32, -32, -32},
        {-32, -32, 32},
        {-32, 32, -32},
        {-32, 32, 32},
        {32, -32, -32},
        {32, -32, 32},
        {32, 32, -32},
        {32, 32, 32},
        {0, 0, 128},
      };

      CHECK_THAT(
        processRightFaces(cube, right),
        UnorderedEquals(FaceMatches{
          {cubeLeft, cubeLeft},
          {cubeRight, cubeRight},
          {cubeFront, cubeFront},
          {cubeBack, cubeBack},
          {cubeBottom, cubeBottom},
          {cubeTop, {{-32, -32, 32}, {0, 0, 128}, {-32, 32, 32}}},
          {cubeTop, {{0, 0, 128}, {32, -32, 32}, {32, 32, 32}}},
          {cubeTop, {{-32, -32, 32}, {32, -32, 32}, {0, 0, 128}}},
          {cubeTop, {{-32, 32, 32}, {0, 0, 128}, {32, 32, 32}}},
        }));
    }

    SECTION("Matches the faces around a removed vertex")
    {
      // The three faces that contained the removed vertex have the same score for the new
      // face, but the normal of the top face is the closest
      const auto left = Polyhedron{vm::bbox3d{{-64, -48, -16}, {64, 48, 16}}};
      const auto right = Polyhedron{
        {-64, -48, -16},
        {-64, -48, 16},
        {-64, 48, -16},
        {-64, 48, 16},
        {64, -48, -16},
        {64, -48, 16},
        {64, 48, -16},
      };

      const auto leftFace =
        FaceVertices{{-64, -48, -16}, {-64, -48, 16}, {-64, 48, 16}, {-64, 48, -16}};
      const auto rightFace =
        FaceVertices{{64, -48, -16}, {64, 48, -16}, {64, 48, 16}, {64, -48, 16}};
      const auto frontFace =
        FaceVertices{{-64, -48, -16}, {64, -48, -16}, {64, -48, 16}, {-64, -48, 16}};
      const auto backFace =
        FaceVertices{{-64, 48, -16}, {-64, 48, 16}, {64, 48, 16}, {64, 48, -16}};
      const auto bottomFace =
        FaceVertices{{-64, -48, -16}, {-64, 48, -16}, {64, 48, -16}, {64, -48, -16}};
      const auto topFace =
        FaceVertices{{-64, -48, 16}, {64, -48, 16}, {64, 48, 16}, {-64, 48, 16}};

      CHECK_THAT(
        processRightFaces(left, right),
        UnorderedEquals(FaceMatches{
          {leftFace, leftFace},
          {rightFace, {{64, -48, -16}, {64, 48, -16}, {64, -48, 16}}},
          {frontFace, frontFace},
          {backFace, {{-64, 48, -16}, {-64, 48, 16}, {64, 48, -16}}},
          {bottomFace, bottomFace},
          {topFace, {{-64, -48, 16}, {64, -48, 16}, {-64, 48, 16}}},
          {topFace, {{-64, 48, 16}, {64, -48, 16}, {64, 48, -16}}},
        }));
    }

    SECTION("Matches the faces of a pyramid that replaces a cube")
    {
      // The cube's bottom face has a lower score for the base than its other faces, but
      // its vertices are identical. For the pyramid's sides, the cube's top and one of
      // its sides have the same score, so the normals decide.

      SECTION("Matches the sides of a steep pyramid to the cube's sides")
      {
        const auto right = Polyhedron{
          {-32, -32, -32},
          {-32, 32, -32},
          {32, -32, -32},
          {32, 32, -32},
          {0, 0, 96},
        };

        CHECK_THAT(
          processRightFaces(cube, right),
          UnorderedEquals(FaceMatches{
            {cubeBottom, cubeBottom},
            {cubeLeft, {{-32, -32, -32}, {0, 0, 96}, {-32, 32, -32}}},
            {cubeRight, {{0, 0, 96}, {32, -32, -32}, {32, 32, -32}}},
            {cubeFront, {{-32, -32, -32}, {32, -32, -32}, {0, 0, 96}}},
            {cubeBack, {{-32, 32, -32}, {0, 0, 96}, {32, 32, -32}}},
          }));
      }

      SECTION("Matches the sides of a flat pyramid to the cube's top")
      {
        const auto right = Polyhedron{
          {-32, -32, -32},
          {-32, 32, -32},
          {32, -32, -32},
          {32, 32, -32},
          {0, 0, -16},
        };

        CHECK_THAT(
          processRightFaces(cube, right),
          UnorderedEquals(FaceMatches{
            {cubeBottom, cubeBottom},
            {cubeTop, {{-32, -32, -32}, {0, 0, -16}, {-32, 32, -32}}},
            {cubeTop, {{0, 0, -16}, {32, -32, -32}, {32, 32, -32}}},
            {cubeTop, {{-32, -32, -32}, {32, -32, -32}, {0, 0, -16}}},
            {cubeTop, {{-32, 32, -32}, {0, 0, -16}, {32, 32, -32}}},
          }));
      }
    }

    SECTION("Matches the faces around moved vertices using a vertex map")
    {
      const auto right = Polyhedron{
        {-32, -32, -32},
        {-32, 32, -32},
        {32, -32, -32},
        {32, 32, -32},
        {64, -32, 32},
        {64, 32, 32},
        {128, -32, 32},
        {128, 32, 32},
      };
      const auto vertexMap = VertexMap{
        {{-32, -32, -32}, {-32, -32, -32}},
        {{-32, 32, -32}, {-32, 32, -32}},
        {{32, -32, -32}, {32, -32, -32}},
        {{32, 32, -32}, {32, 32, -32}},
        {{-32, -32, 32}, {64, -32, 32}},
        {{-32, 32, 32}, {64, 32, 32}},
        {{32, -32, 32}, {128, -32, 32}},
        {{32, 32, 32}, {128, 32, 32}},
      };

      CHECK_THAT(
        processRightFaces(cube, right, vertexMap),
        UnorderedEquals(FaceMatches{
          {cubeLeft, {{-32, -32, -32}, {64, -32, 32}, {64, 32, 32}, {-32, 32, -32}}},
          {cubeRight, {{32, -32, -32}, {32, 32, -32}, {128, 32, 32}, {128, -32, 32}}},
          {cubeFront, {{-32, -32, -32}, {32, -32, -32}, {128, -32, 32}, {64, -32, 32}}},
          {cubeBack, {{-32, 32, -32}, {64, 32, 32}, {128, 32, 32}, {32, 32, -32}}},
          {cubeBottom, cubeBottom},
          {cubeTop, {{64, -32, 32}, {128, -32, 32}, {128, 32, 32}, {64, 32, 32}}},
        }));
    }

    SECTION("Matches faces by their normals if no vertices are related")
    {
      const auto right = Polyhedron{vm::bbox3d{{128, 128, 128}, {192, 192, 192}}};

      CHECK_THAT(
        processRightFaces(cube, right),
        UnorderedEquals(FaceMatches{
          {cubeLeft,
           {{128, 128, 128}, {128, 128, 192}, {128, 192, 192}, {128, 192, 128}}},
          {cubeRight,
           {{192, 128, 128}, {192, 192, 128}, {192, 192, 192}, {192, 128, 192}}},
          {cubeFront,
           {{128, 128, 128}, {192, 128, 128}, {192, 128, 192}, {128, 128, 192}}},
          {cubeBack,
           {{128, 192, 128}, {128, 192, 192}, {192, 192, 192}, {192, 192, 128}}},
          {cubeBottom,
           {{128, 128, 128}, {128, 192, 128}, {192, 192, 128}, {192, 128, 128}}},
          {cubeTop, {{128, 128, 192}, {192, 128, 192}, {192, 192, 192}, {128, 192, 192}}},
        }));
    }
  }

  SECTION("visitMatchingVertexPairs")
  {
    SECTION("Relates identical vertices")
    {
      CHECK_THAT(
        visitMatchingVertexPairs(cube, cubeTop, cube, cubeTop),
        UnorderedEquals(VertexPairs{
          {{-32, -32, 32}, {-32, -32, 32}},
          {{32, -32, 32}, {32, -32, 32}},
          {{32, 32, 32}, {32, 32, 32}},
          {{-32, 32, 32}, {-32, 32, 32}},
        }));

      CHECK_THAT(
        visitMatchingVertexPairs(cube, cubeTop, cube, cubeFront),
        UnorderedEquals(VertexPairs{
          {{-32, -32, 32}, {-32, -32, 32}},
          {{32, -32, 32}, {32, -32, 32}},
        }));

      CHECK_THAT(
        visitMatchingVertexPairs(cube, cubeTop, cube, cubeBottom),
        UnorderedEquals(VertexPairs{}));
    }

    SECTION("Relates an added vertex to its neighbours")
    {
      const auto right = Polyhedron{
        {-32, -32, -32},
        {-32, -32, 32},
        {-32, 32, -32},
        {-32, 32, 32},
        {32, -32, -32},
        {32, -32, 32},
        {32, 32, -32},
        {32, 32, 32},
        {0, 0, 128},
      };

      CHECK_THAT(
        visitMatchingVertexPairs(
          cube, cubeTop, right, {{-32, -32, 32}, {32, -32, 32}, {0, 0, 128}}),
        UnorderedEquals(VertexPairs{
          {{-32, -32, 32}, {-32, -32, 32}},
          {{32, -32, 32}, {32, -32, 32}},
          {{-32, -32, 32}, {0, 0, 128}},
          {{32, -32, 32}, {0, 0, 128}},
          {{32, 32, 32}, {0, 0, 128}},
          {{-32, 32, 32}, {0, 0, 128}},
        }));
    }

    SECTION("Relates a removed vertex to its neighbours")
    {
      const auto right = Polyhedron{
        {-32, -32, -32},
        {-32, -32, 32},
        {-32, 32, -32},
        {-32, 32, 32},
        {32, -32, -32},
        {32, -32, 32},
        {32, 32, -32},
      };

      CHECK_THAT(
        visitMatchingVertexPairs(
          cube, cubeTop, right, {{-32, 32, 32}, {32, -32, 32}, {32, 32, -32}}),
        UnorderedEquals(VertexPairs{
          {{32, -32, 32}, {32, -32, 32}},
          {{-32, 32, 32}, {-32, 32, 32}},
          {{32, 32, 32}, {32, -32, 32}},
          {{32, 32, 32}, {-32, 32, 32}},
          {{32, 32, 32}, {32, 32, -32}},
        }));
    }

    SECTION("Relates adjacent removed vertices to the neighbours of both")
    {
      const auto right = Polyhedron{
        {-32, -32, -32},
        {-32, -32, 32},
        {-32, 32, -32},
        {-32, 32, 32},
        {32, -32, -32},
        {32, 32, -32},
      };

      CHECK_THAT(
        visitMatchingVertexPairs(
          cube,
          cubeRight,
          right,
          {{-32, -32, 32}, {32, -32, -32}, {32, 32, -32}, {-32, 32, 32}}),
        UnorderedEquals(VertexPairs{
          {{32, -32, -32}, {32, -32, -32}},
          {{32, 32, -32}, {32, 32, -32}},
          {{32, -32, 32}, {-32, -32, 32}},
          {{32, -32, 32}, {32, -32, -32}},
          {{32, -32, 32}, {32, 32, -32}},
          {{32, -32, 32}, {-32, 32, 32}},
          {{32, 32, 32}, {-32, -32, 32}},
          {{32, 32, 32}, {32, -32, -32}},
          {{32, 32, 32}, {32, 32, -32}},
          {{32, 32, 32}, {-32, 32, 32}},
        }));
    }

    SECTION("Relates adjacent added vertices to the neighbours of both")
    {
      const auto left = Polyhedron{
        {-32, -32, -32},
        {-32, -32, 32},
        {-32, 32, -32},
        {-32, 32, 32},
        {32, -32, -32},
        {32, 32, -32},
      };

      CHECK_THAT(
        visitMatchingVertexPairs(
          left,
          {{-32, -32, 32}, {32, -32, -32}, {32, 32, -32}, {-32, 32, 32}},
          cube,
          cubeRight),
        UnorderedEquals(VertexPairs{
          {{32, -32, -32}, {32, -32, -32}},
          {{32, 32, -32}, {32, 32, -32}},
          {{-32, -32, 32}, {32, -32, 32}},
          {{32, -32, -32}, {32, -32, 32}},
          {{32, 32, -32}, {32, -32, 32}},
          {{-32, 32, 32}, {32, -32, 32}},
          {{-32, -32, 32}, {32, 32, 32}},
          {{32, -32, -32}, {32, 32, 32}},
          {{32, 32, -32}, {32, 32, 32}},
          {{-32, 32, 32}, {32, 32, 32}},
        }));
    }

    SECTION("Relates vertices according to a vertex map")
    {
      SECTION("Relates two vertices to the vertex they were merged into")
      {
        const auto right = Polyhedron{
          {-32, -32, -32},
          {-32, -32, 32},
          {-32, 32, -32},
          {-32, 32, 32},
          {32, -32, -32},
          {32, 32, -32},
        };
        const auto vertexMap = VertexMap{
          {{-32, -32, -32}, {-32, -32, -32}},
          {{-32, -32, 32}, {-32, -32, 32}},
          {{-32, 32, -32}, {-32, 32, -32}},
          {{-32, 32, 32}, {-32, 32, 32}},
          {{32, -32, -32}, {32, -32, -32}},
          {{32, 32, -32}, {32, 32, -32}},
          {{32, -32, 32}, {-32, -32, 32}},
          {{32, 32, 32}, {-32, 32, 32}},
        };

        CHECK_THAT(
          visitMatchingVertexPairs(
            cube,
            cubeTop,
            right,
            {{-32, -32, 32}, {32, -32, -32}, {32, 32, -32}, {-32, 32, 32}},
            vertexMap),
          UnorderedEquals(VertexPairs{
            {{-32, -32, 32}, {-32, -32, 32}},
            {{32, -32, 32}, {-32, -32, 32}},
            {{-32, 32, 32}, {-32, 32, 32}},
            {{32, 32, 32}, {-32, 32, 32}},
          }));
      }

      SECTION("Relates a vertex that isn't in the map to its neighbours")
      {
        // {32, 32, 32} is a vertex of both polyhedra, but only the map counts
        const auto vertexMap = VertexMap{
          {{-32, -32, -32}, {-32, -32, -32}},
          {{-32, -32, 32}, {-32, -32, 32}},
          {{-32, 32, -32}, {-32, 32, -32}},
          {{-32, 32, 32}, {-32, 32, 32}},
          {{32, -32, -32}, {32, -32, -32}},
          {{32, -32, 32}, {32, -32, 32}},
          {{32, 32, -32}, {32, 32, -32}},
        };

        CHECK_THAT(
          visitMatchingVertexPairs(cube, cubeTop, cube, cubeTop, vertexMap),
          UnorderedEquals(VertexPairs{
            {{-32, -32, 32}, {-32, -32, 32}},
            {{32, -32, 32}, {32, -32, 32}},
            {{-32, 32, 32}, {-32, 32, 32}},
            {{32, 32, 32}, {32, -32, 32}},
            {{32, 32, 32}, {-32, 32, 32}},
            {{32, -32, 32}, {32, 32, 32}},
            {{-32, 32, 32}, {32, 32, 32}},
          }));
      }
    }
  }
}

} // namespace tb::mdl
