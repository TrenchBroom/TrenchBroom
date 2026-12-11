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

#include "mdl/Polyhedron.h"

#include "kd/contracts.h"

#include "vm/scalar.h"
#include "vm/vec.h"

#include <utility>
#include <vector>

namespace tb::mdl
{
namespace
{

/**
 * Relates the vertices of a left polyhedron to those of a right polyhedron, stored as a
 * matrix with a row for each left vertex.
 */
class VertexRelation
{
  size_t m_leftCount;
  size_t m_rightCount;
  std::vector<bool> m_related;

public:
  VertexRelation(const size_t leftCount, const size_t rightCount)
    : m_leftCount{leftCount}
    , m_rightCount{rightCount}
    , m_related(leftCount * rightCount, false)
  {
  }

  size_t leftCount() const { return m_leftCount; }

  size_t rightCount() const { return m_rightCount; }

  bool contains(const size_t leftVertex, const size_t rightVertex) const
  {
    return m_related[leftVertex * m_rightCount + rightVertex];
  }

  bool hasLeft(const size_t rightVertex) const
  {
    for (size_t leftVertex = 0; leftVertex < m_leftCount; ++leftVertex)
    {
      if (contains(leftVertex, rightVertex))
      {
        return true;
      }
    }
    return false;
  }

  bool hasRight(const size_t leftVertex) const
  {
    for (size_t rightVertex = 0; rightVertex < m_rightCount; ++rightVertex)
    {
      if (contains(leftVertex, rightVertex))
      {
        return true;
      }
    }
    return false;
  }

  /**
   * Returns whether the pair was not contained before.
   */
  bool insert(const size_t leftVertex, const size_t rightVertex)
  {
    const auto index = leftVertex * m_rightCount + rightVertex;
    if (m_related[index])
    {
      return false;
    }
    m_related[index] = true;
    return true;
  }

  void insert(const VertexRelation& other)
  {
    for (size_t i = 0; i < m_related.size(); ++i)
    {
      if (other.m_related[i])
      {
        m_related[i] = true;
      }
    }
  }

  std::vector<bool> release() && { return std::move(m_related); }
};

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
    if (!initialRelation.hasLeft(i))
    {
      addedVertices.push_back(i);
    }
  }

  const auto neighbours = findNeighbours(right);

  auto result = initialRelation;
  for (auto changed = true; changed;)
  {
    changed = false;
    for (const auto addedVertex : addedVertices)
    {
      for (const auto neighbour : neighbours[addedVertex])
      {
        for (size_t leftVertex = 0; leftVertex < result.leftCount(); ++leftVertex)
        {
          if (result.contains(leftVertex, neighbour))
          {
            changed |= result.insert(leftVertex, addedVertex);
          }
        }
      }
    }
  }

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
    if (!initialRelation.hasRight(i))
    {
      removedVertices.push_back(i);
    }
  }

  const auto neighbours = findNeighbours(left);

  auto result = initialRelation;
  for (auto changed = true; changed;)
  {
    changed = false;
    for (const auto removedVertex : removedVertices)
    {
      for (const auto neighbour : neighbours[removedVertex])
      {
        for (size_t rightVertex = 0; rightVertex < result.rightCount(); ++rightVertex)
        {
          if (result.contains(neighbour, rightVertex))
          {
            changed |= result.insert(removedVertex, rightVertex);
          }
        }
      }
    }
  }

  return result;
}

std::vector<bool> expandVertexRelation(
  const Polyhedron& left, const Polyhedron& right, const VertexRelation& initialRelation)
{
  auto result = addedVertexRelation(right, initialRelation);
  result.insert(removedVertexRelation(left, initialRelation));
  return std::move(result).release();
}

std::vector<bool> buildVertexRelation(const Polyhedron& left, const Polyhedron& right)
{
  auto result = VertexRelation{left.vertexCount(), right.vertexCount()};
  for (size_t i = 0; i < left.vertexCount(); ++i)
  {
    if (const auto rightVertex = right.findVertexByPosition(left.vertex(i)))
    {
      result.insert(i, *rightVertex);
    }
  }
  return expandVertexRelation(left, right, result);
}

std::vector<bool> buildVertexRelation(
  const Polyhedron& left,
  const Polyhedron& right,
  const kdl::flat_map<vm::vec3d, vm::vec3d>& vertexMap)
{
  auto result = VertexRelation{left.vertexCount(), right.vertexCount()};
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

/**
 * Indicates whether the given faces have the same vertices in the same cyclic order.
 */
bool haveSameVertices(
  const Polyhedron& left,
  const size_t leftFace,
  const Polyhedron& right,
  const size_t rightFace)
{
  const auto& leftVertices = left.face(leftFace).vertices;
  const auto& rightVertices = right.face(rightFace).vertices;
  const auto count = leftVertices.size();
  if (rightVertices.size() != count)
  {
    return false;
  }

  for (size_t start = 0; start < count; ++start)
  {
    auto matches = true;
    for (size_t i = 0; i < count && matches; ++i)
    {
      matches = vm::is_equal(
        left.vertex(leftVertices[vm::succ(start, count, i)]),
        right.vertex(rightVertices[i]),
        0.0);
    }
    if (matches)
    {
      return true;
    }
  }
  return false;
}

} // namespace

PolyhedronMatcher::PolyhedronMatcher(const Polyhedron& left, const Polyhedron& right)
  : m_left{left}
  , m_right{right}
  , m_rightVertexCount{right.vertexCount()}
  , m_vertexRelation{buildVertexRelation(m_left, m_right)}
{
}

PolyhedronMatcher::PolyhedronMatcher(
  const Polyhedron& left,
  const Polyhedron& right,
  const kdl::flat_map<vm::vec3d, vm::vec3d>& vertexMap)
  : m_left{left}
  , m_right{right}
  , m_rightVertexCount{right.vertexCount()}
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

  for (size_t leftFace = 0; leftFace < m_left.faceCount(); ++leftFace)
  {
    if (haveSameVertices(m_left, leftFace, m_right, rightFace))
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
