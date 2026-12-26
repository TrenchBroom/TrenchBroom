/*
 Copyright (C) 2010 Kristian Duske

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

#pragma once

#include "kd/flat_map.h"

#include "vm/vec.h"

#include <cstddef>
#include <vector>

namespace tb::mdl
{
class Polyhedron;

/**
 * Matches the faces of two polyhedra. The two polyhedra are expected to have the majority
 * of their vertices in common as a result of a vertex move / addition / removal
 * operation.
 *
 * Two faces match if they have identical vertices or if they have an optimal
 * matching score. The matching score is based on a relation over the vertices of the left
 * and the vertices of the right polyhedron. The score of two faces is then the sum of all
 * pairs of related vertices (l,r), where l is a vertex of the left face L, and r is a
 * vertex of the right face R. Two vertices (l,r) are related if any of the following
 * conditions apply:
 *
 * 1. l and r have identical positions
 * 2. There is no vertex in the right polyhedron that corresponds to l, but there is a
 * vertex l' in the left polyhedron such that (l',r) are related, and l and l' are
 * adjacent in the left polyhedron.
 * 3. There is no vertex in the left polyhedron that corresponds to r, but there is a
 * vertex r' in the right polyhedron such that (l,r') are related, and r and r' are
 * adjacent in the right polyhedron.
 *
 * Case 2. corresponds to a vertex removal, that is, a vertex was removed from the left
 * polyhedron. Case 3. corresponds to a vertex addition, that is, a vertex was added to
 * the right polyhedron. If a vertex is moved, both cases apply since the move can be
 * regarded as a vertex removal and a subsequent addition.
 *
 * Using this relation over the vertices, the matcher will find the best matching face
 * from the left polyhedron for each face of the right polyhedron. If multiple faces of
 * the left polyhedron have a maximal matching score, the matcher selects a face such that
 * its normal is closest to the normal of the right face.
 *
 * Vertices and faces are identified by their indices in their polyhedron.
 */
class PolyhedronMatcher
{
private:
  const Polyhedron& m_left;
  const Polyhedron& m_right;
  size_t m_rightVertexCount;

  /**
   * Whether a left vertex is related to a right vertex, stored as a matrix with a row for
   * each left vertex.
   */
  std::vector<bool> m_vertexRelation;

public:
  /**
   * Relates the vertices of the given polyhedra that have identical positions.
   */
  PolyhedronMatcher(const Polyhedron& left, const Polyhedron& right);

  /**
   * Relates the vertices of the given polyhedra according to the given vertex map. Every
   * key must be a vertex of the left polyhedron, and every value must be a vertex of the
   * right polyhedron.
   */
  PolyhedronMatcher(
    const Polyhedron& left,
    const Polyhedron& right,
    const kdl::flat_map<vm::vec3d, vm::vec3d>& vertexMap);

  /**
   * Calls the given callback with the index of the best matching left face and the index
   * of the right face, for every face of the right polyhedron, in order.
   */
  template <typename Callback>
  void processRightFaces(const Callback& callback) const
  {
    for (size_t rightFace = 0; rightFace < rightFaceCount(); ++rightFace)
    {
      callback(findBestMatchingLeftFace(rightFace), rightFace);
    }
  }

  /**
   * Calls the given visitor with every pair of related vertex indices where the left
   * vertex belongs to the given left face and the right vertex belongs to the given right
   * face.
   */
  template <typename Visitor>
  void visitMatchingVertexPairs(
    const size_t leftFace, const size_t rightFace, const Visitor& visitor) const
  {
    for (const auto leftVertex : leftFaceVertices(leftFace))
    {
      for (const auto rightVertex : rightFaceVertices(rightFace))
      {
        if (related(leftVertex, rightVertex))
        {
          visitor(leftVertex, rightVertex);
        }
      }
    }
  }

private:
  bool related(const size_t leftVertex, const size_t rightVertex) const
  {
    return m_vertexRelation[leftVertex * m_rightVertexCount + rightVertex];
  }

  size_t rightFaceCount() const;
  const std::vector<size_t>& leftFaceVertices(size_t leftFace) const;
  const std::vector<size_t>& rightFaceVertices(size_t rightFace) const;

  size_t findBestMatchingLeftFace(size_t rightFace) const;
  size_t computeMatchScore(size_t leftFace, size_t rightFace) const;
};

} // namespace tb::mdl
