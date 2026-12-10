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

#include "mdl/PolyhedronMatcher.h"

#include "PolyhedronUtils.h"
#include "mdl/Polyhedron.h"

#include "kd/contracts.h"

#include <vector>

namespace tb::mdl
{
namespace
{

using VertexRelation = kdl::binary_relation<size_t, size_t>;

std::vector<std::vector<size_t>> findNeighbours(const Polyhedron& polyhedron)
{
  auto result = std::vector<std::vector<size_t>>(polyhedron.vertexCount());
  for (const auto& edge : polyhedron.edges())
  {
    result[edge.firstVertex].push_back(edge.secondVertex);
    result[edge.secondVertex].push_back(edge.firstVertex);
  }
  return result;
}

/**
 * Relates every vertex of the right polyhedron that has no related vertex to the left
 * vertices related to its neighbours, until no more pairs are found.
 */
VertexRelation addedVertexRelation(
  const Polyhedron& right, const VertexRelation& initialRelation)
{
  auto addedVertices = std::vector<size_t>{};
  for (size_t i = 0; i < right.vertexCount(); ++i)
  {
    if (initialRelation.count_left(i) == 0)
    {
      addedVertices.push_back(i);
    }
  }

  const auto neighbours = findNeighbours(right);

  auto result = initialRelation;
  auto previousSize = size_t(0);
  do
  {
    previousSize = result.size();
    for (const auto addedVertex : addedVertices)
    {
      for (const auto neighbour : neighbours[addedVertex])
      {
        result.insert(result.left_range(neighbour), addedVertex);
      }
    }
  } while (result.size() > previousSize);

  return result;
}

/**
 * Relates every vertex of the left polyhedron that has no related vertex to the right
 * vertices related to its neighbours, until no more pairs are found.
 */
VertexRelation removedVertexRelation(
  const Polyhedron& left, const VertexRelation& initialRelation)
{
  auto removedVertices = std::vector<size_t>{};
  for (size_t i = 0; i < left.vertexCount(); ++i)
  {
    if (initialRelation.count_right(i) == 0)
    {
      removedVertices.push_back(i);
    }
  }

  const auto neighbours = findNeighbours(left);

  auto result = initialRelation;
  auto previousSize = size_t(0);
  do
  {
    previousSize = result.size();
    for (const auto removedVertex : removedVertices)
    {
      for (const auto neighbour : neighbours[removedVertex])
      {
        result.insert(removedVertex, result.right_range(neighbour));
      }
    }
  } while (result.size() > previousSize);

  return result;
}

VertexRelation expandVertexRelation(
  const Polyhedron& left, const Polyhedron& right, const VertexRelation& initialRelation)
{
  auto result = initialRelation;
  result.insert(addedVertexRelation(right, initialRelation));
  result.insert(removedVertexRelation(left, initialRelation));
  return result;
}

VertexRelation buildVertexRelation(const Polyhedron& left, const Polyhedron& right)
{
  auto result = VertexRelation{};
  for (size_t i = 0; i < left.vertexCount(); ++i)
  {
    if (const auto rightVertex = right.findVertexByPosition(left.vertex(i)))
    {
      result.insert(i, *rightVertex);
    }
  }
  return expandVertexRelation(left, right, result);
}

VertexRelation buildVertexRelation(
  const Polyhedron& left,
  const Polyhedron& right,
  const kdl::flat_map<vm::vec3d, vm::vec3d>& vertexMap)
{
  auto result = VertexRelation{};
  for (const auto& [leftPosition, rightPosition] : vertexMap)
  {
    const auto leftVertex = left.findVertexByPosition(leftPosition);
    const auto rightVertex = right.findVertexByPosition(rightPosition);
    contract_assert(leftVertex != std::nullopt);
    contract_assert(rightVertex != std::nullopt);

    result.insert(*leftVertex, *rightVertex);
  }
  return expandVertexRelation(left, right, result);
}

} // namespace

PolyhedronMatcher::PolyhedronMatcher(const Polyhedron& left, const Polyhedron& right)
  : m_left{left}
  , m_right{right}
  , m_vertexRelation{buildVertexRelation(m_left, m_right)}
{
}

PolyhedronMatcher::PolyhedronMatcher(
  const Polyhedron& left,
  const Polyhedron& right,
  const kdl::flat_map<vm::vec3d, vm::vec3d>& vertexMap)
  : m_left{left}
  , m_right{right}
  , m_vertexRelation{buildVertexRelation(m_left, m_right, vertexMap)}
{
}

size_t PolyhedronMatcher::rightFaceCount() const
{
  return m_right.faceCount();
}

const std::vector<size_t>& PolyhedronMatcher::leftFaceVertices(
  const size_t leftFace) const
{
  return m_left.face(leftFace).vertices;
}

const std::vector<size_t>& PolyhedronMatcher::rightFaceVertices(
  const size_t rightFace) const
{
  return m_right.face(rightFace).vertices;
}

size_t PolyhedronMatcher::findBestMatchingLeftFace(const size_t rightFace) const
{
  contract_pre(m_left.faceCount() > 0);

  const auto rightPositions = faceVertexList(m_right, rightFace);
  for (size_t leftFace = 0; leftFace < m_left.faceCount(); ++leftFace)
  {
    if (m_left.faceHasVertices(leftFace, rightPositions))
    {
      return leftFace;
    }
  }

  auto matchingFaces = std::vector<size_t>{};
  auto bestMatchScore = size_t(0);
  for (size_t leftFace = 0; leftFace < m_left.faceCount(); ++leftFace)
  {
    const auto matchScore = computeMatchScore(leftFace, rightFace);
    if (matchScore > bestMatchScore)
    {
      matchingFaces.clear();
      matchingFaces.push_back(leftFace);
      bestMatchScore = matchScore;
    }
    else if (matchScore == bestMatchScore)
    {
      matchingFaces.push_back(leftFace);
    }
  }

  // Among all matching faces, select the one whose normal is the most similar to the
  // right face's normal, and stop early if a face has an identical normal.
  const auto& rightNormal = m_right.face(rightFace).plane.normal;

  auto it = matchingFaces.begin();
  auto result = *it++;
  auto bestDot = vm::dot(rightNormal, m_left.face(result).plane.normal);

  while (it != matchingFaces.end() && bestDot < 1.0)
  {
    const auto currentDot = vm::dot(rightNormal, m_left.face(*it).plane.normal);
    if (currentDot > bestDot)
    {
      result = *it;
      bestDot = currentDot;
    }
    ++it;
  }

  return result;
}

size_t PolyhedronMatcher::computeMatchScore(
  const size_t leftFace, const size_t rightFace) const
{
  auto result = size_t(0);
  visitMatchingVertexPairs(leftFace, rightFace, [&](auto, auto) { ++result; });
  return result;
}

} // namespace tb::mdl
