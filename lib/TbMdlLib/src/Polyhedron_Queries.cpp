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

#include "PolyhedronUtils.h"
#include "mdl/Polyhedron.h"

#include "kd/contracts.h"
#include "kd/ranges/cyclic_adjacent_view.h"
#include "kd/unpack.h"

#include "vm/distance.h"
#include "vm/intersection.h"
#include "vm/ray.h"
#include "vm/segment.h"

#include <algorithm>

namespace tb::mdl
{
namespace
{

const vm::vec3d& firstVertex(const Polyhedron& polyhedron)
{
  return polyhedron.vertices().front();
}

vm::segment3d firstEdgeSegment(const Polyhedron& polyhedron)
{
  return polyhedron.edgeSegment(polyhedron.edges().front());
}

bool polygonContainsPoint(
  const Polyhedron& polyhedron, const size_t faceIndex, const vm::vec3d& point)
{
  const auto& vertices = polyhedron.face(faceIndex).vertices;
  return vm::polygon_contains_point(
    point, vertices.begin(), vertices.end(), [&](const auto vertexIndex) {
      return polyhedron.vertex(vertexIndex);
    });
}

bool edgeIntersectsFace(
  const vm::vec3d& start,
  const vm::vec3d& end,
  const Polyhedron& polyhedron,
  const size_t faceIndex)
{
  const auto ray = vm::ray3d{start, vm::normalize(end - start)};
  if (
    const auto distance = polyhedron.intersectFaceWithRay(faceIndex, ray, vm::side::both))
  {
    const auto rayLength = vm::dot(end - start, ray.direction);
    return *distance <= rayLength;
  }

  if (vm::is_zero(
        vm::dot(polyhedron.face(faceIndex).plane.normal, ray.direction),
        vm::constants<double>::almost_zero()))
  {
    constexpr auto MaxDistance =
      vm::constants<double>::almost_zero() * vm::constants<double>::almost_zero();

    return std::ranges::any_of(
      polyhedron.faceEdgeSegments(faceIndex), [&](const auto& segment) {
        return vm::distance(ray, segment).distance <= MaxDistance;
      });
  }

  return false;
}

bool faceIntersectsFace(
  const Polyhedron& lhs,
  const size_t lhsFaceIndex,
  const Polyhedron& rhs,
  const size_t rhsFaceIndex)
{
  const auto& lhsVertices = lhs.face(lhsFaceIndex).vertices;
  const auto& rhsVertices = rhs.face(rhsFaceIndex).vertices;
  return std::ranges::any_of(
           lhs.faceVertices(lhsFaceIndex) | kdl::views::cyclic_pairwise,
           kdl::unpack([&](const auto& start, const auto& end) {
             return edgeIntersectsFace(start, end, rhs, rhsFaceIndex);
           }))
         || polygonContainsPoint(rhs, rhsFaceIndex, lhs.vertex(lhsVertices.front()))
         || polygonContainsPoint(lhs, lhsFaceIndex, rhs.vertex(rhsVertices.front()));
}

bool pointIntersectsPoint(const Polyhedron& lhs, const Polyhedron& rhs)
{
  contract_pre(lhs.point());
  contract_pre(rhs.point());

  return firstVertex(lhs) == firstVertex(rhs);
}

bool pointIntersectsEdge(const Polyhedron& lhs, const Polyhedron& rhs)
{
  contract_pre(lhs.point());
  contract_pre(rhs.edge());

  return firstEdgeSegment(rhs).contains(
    firstVertex(lhs), vm::constants<double>::almost_zero());
}

bool pointIntersectsPolygon(const Polyhedron& lhs, const Polyhedron& rhs)
{
  contract_pre(lhs.point());
  contract_pre(rhs.polygon());

  const auto& rhsFace = rhs.face(0);
  return vm::polygon_contains_point(
    firstVertex(lhs),
    rhsFace.plane.normal,
    rhsFace.vertices.begin(),
    rhsFace.vertices.end(),
    [&](const auto vertexIndex) { return rhs.vertex(vertexIndex); });
}

bool pointIntersectsPolyhedron(const Polyhedron& lhs, const Polyhedron& rhs)
{
  contract_pre(lhs.point());
  contract_pre(rhs.polyhedron());

  return rhs.contains(firstVertex(lhs), vm::constants<double>::point_status_epsilon());
}

bool edgeIntersectsEdge(const Polyhedron& lhs, const Polyhedron& rhs)
{
  contract_pre(lhs.edge());
  contract_pre(rhs.edge());

  const auto& lhsStart = lhs.vertex(lhs.edges().front().firstVertex);
  const auto& lhsEnd = lhs.vertex(lhs.edges().front().secondVertex);
  const auto& rhsStart = rhs.vertex(rhs.edges().front().firstVertex);
  const auto& rhsEnd = rhs.vertex(rhs.edges().front().secondVertex);
  const auto rhsEdge = vm::segment3d{rhsStart, rhsEnd};

  if (
    lhsStart == rhsStart || lhsStart == rhsEnd || lhsEnd == rhsStart || lhsEnd == rhsEnd)
  {
    return true;
  }

  const auto lhsRay = vm::ray3d{lhsStart, vm::normalize(lhsEnd - lhsStart)};
  const auto dist = vm::squared_distance(lhsRay, rhsEdge);
  const auto rayLength = vm::distance_to_projected_point(lhsRay, lhsEnd);

  if (dist.parallel)
  {
    if (dist.is_colinear())
    {
      const auto rhsStartDist = vm::distance_to_projected_point(lhsRay, rhsStart);
      const auto rhsEndDist = vm::distance_to_projected_point(lhsRay, rhsEnd);

      return vm::contains(rhsStartDist, 0.0, rayLength)     // lhs contains rhs start
             || vm::contains(rhsEndDist, 0.0, rayLength)    // lhs contains rhs end
             || (rhsStartDist > 0.0) != (rhsEndDist > 0.0); // rhs contains lhs
    }
    return false;
  }

  constexpr auto epsilon2 =
    vm::constants<double>::almost_zero() * vm::constants<double>::almost_zero();
  return dist.distance < epsilon2 && dist.position1 <= rayLength;
}

bool edgeIntersectsPolygon(const Polyhedron& lhs, const Polyhedron& rhs)
{
  contract_pre(lhs.edge());
  contract_pre(rhs.polygon());

  const auto& lhsEdge = lhs.edges().front();
  return edgeIntersectsFace(
    lhs.vertex(lhsEdge.firstVertex), lhs.vertex(lhsEdge.secondVertex), rhs, 0);
}

bool edgeIntersectsPolyhedron(const Polyhedron& lhs, const Polyhedron& rhs)
{
  contract_pre(lhs.edge());
  contract_pre(rhs.polyhedron());

  const auto& lhsEdge = lhs.edges().front();
  const auto& lhsStart = lhs.vertex(lhsEdge.firstVertex);
  const auto& lhsEnd = lhs.vertex(lhsEdge.secondVertex);
  const auto lhsRay = vm::ray3d{lhsStart, vm::normalize(lhsEnd - lhsStart)};
  const auto rayLength = vm::dot(lhsEnd - lhsStart, lhsRay.direction);

  auto frontHit = false;
  auto backHit = false;
  for (const auto faceIndex : faceIndices(rhs))
  {
    if (
      const auto distance = rhs.intersectFaceWithRay(faceIndex, lhsRay, vm::side::front))
    {
      if (*distance <= rayLength)
      {
        return true;
      }
      frontHit = true;
    }
    else if (
      const auto backDistance =
        rhs.intersectFaceWithRay(faceIndex, lhsRay, vm::side::back))
    {
      if (*backDistance <= rayLength)
      {
        return true;
      }
      backHit = true;
    }
  }

  return backHit && !frontHit;
}

bool polygonIntersectsPolygon(const Polyhedron& lhs, const Polyhedron& rhs)
{
  contract_pre(lhs.polygon());
  contract_pre(rhs.polygon());

  return faceIntersectsFace(lhs, 0, rhs, 0);
}

bool polygonIntersectsPolyhedron(const Polyhedron& lhs, const Polyhedron& rhs)
{
  contract_pre(lhs.polygon());
  contract_pre(rhs.polyhedron());

  return std::ranges::any_of(
           faceIndices(rhs),
           [&](const auto rhsFaceIndex) {
             return faceIntersectsFace(lhs, 0, rhs, rhsFaceIndex);
           })
         || rhs.contains(firstVertex(lhs), vm::constants<double>::point_status_epsilon());
}

/*
 Returns whether all of the given vertices are above, below or on both sides of the given
 plane.
 */
vm::plane_status pointStatus(
  const vm::plane3d& plane, const std::vector<vm::vec3d>& vertices)
{
  auto above = false;
  auto below = false;
  for (const auto& vertex : vertices)
  {
    const auto status = plane.point_status(vertex);
    above = above || status == vm::plane_status::above;
    below = below || status == vm::plane_status::below;
    if (above && below)
    {
      return vm::plane_status::inside;
    }
  }
  return above ? vm::plane_status::above : vm::plane_status::below;
}

/*
 Returns whether any of the given faces' planes separates the given vertices from the
 faces' polyhedron.
 */
bool separate(const Polyhedron& polyhedron, const std::vector<vm::vec3d>& vertices)
{
  return std::ranges::any_of(polyhedron.faces(), [&](const auto& face) {
    return pointStatus(face.plane, vertices) == vm::plane_status::above;
  });
}

bool polyhedronIntersectsPolyhedron(const Polyhedron& lhs, const Polyhedron& rhs)
{
  contract_pre(lhs.polyhedron());
  contract_pre(rhs.polyhedron());

  if (separate(lhs, rhs.vertices()) || separate(rhs, lhs.vertices()))
  {
    return false;
  }

  for (const auto& lhsEdge : lhs.edges())
  {
    const auto& lhsEdgeOrigin = lhs.vertex(lhsEdge.firstVertex);
    const auto lhsEdgeVector = lhs.vertex(lhsEdge.secondVertex) - lhsEdgeOrigin;
    for (const auto& rhsEdge : rhs.edges())
    {
      const auto rhsEdgeVector =
        rhs.vertex(rhsEdge.secondVertex) - rhs.vertex(rhsEdge.firstVertex);
      const auto direction = vm::cross(lhsEdgeVector, rhsEdgeVector);
      if (!vm::is_zero(direction, vm::constants<double>::almost_zero()))
      {
        const auto plane = vm::plane3d{lhsEdgeOrigin, direction};
        const auto lhsStatus = pointStatus(plane, lhs.vertices());
        if (lhsStatus != vm::plane_status::inside)
        {
          const auto rhsStatus = pointStatus(plane, rhs.vertices());
          if (rhsStatus != vm::plane_status::inside && lhsStatus != rhsStatus)
          {
            return false;
          }
        }
      }
    }
  }

  return true;
}

} // namespace

bool Polyhedron::contains(const vm::vec3d& point, const double epsilon) const
{
  return polyhedron() && bounds().contains(point)
         && std::ranges::none_of(m_faces, [&](const auto& face) {
              return face.plane.point_status(point, epsilon) == vm::plane_status::above;
            });
}

bool Polyhedron::contains(const Polyhedron& other) const
{
  return polyhedron() && bounds().contains(other.bounds())
         && std::ranges::all_of(other.vertices(), [&](const auto& position) {
              return contains(position, vm::constants<double>::point_status_epsilon());
            });
}

bool Polyhedron::intersects(const Polyhedron& other) const
{
  if (!bounds().intersects(other.bounds()) || empty() || other.empty())
  {
    return false;
  }

  if (point())
  {
    return other.point()     ? pointIntersectsPoint(*this, other)
           : other.edge()    ? pointIntersectsEdge(*this, other)
           : other.polygon() ? pointIntersectsPolygon(*this, other)
                             : pointIntersectsPolyhedron(*this, other);
  }

  if (edge())
  {
    return other.point()     ? pointIntersectsEdge(other, *this)
           : other.edge()    ? edgeIntersectsEdge(*this, other)
           : other.polygon() ? edgeIntersectsPolygon(*this, other)
                             : edgeIntersectsPolyhedron(*this, other);
  }

  if (polygon())
  {
    return other.point()     ? pointIntersectsPolygon(other, *this)
           : other.edge()    ? edgeIntersectsPolygon(other, *this)
           : other.polygon() ? polygonIntersectsPolygon(*this, other)
                             : polygonIntersectsPolyhedron(*this, other);
  }

  return other.point()     ? pointIntersectsPolyhedron(other, *this)
         : other.edge()    ? edgeIntersectsPolyhedron(other, *this)
         : other.polygon() ? polygonIntersectsPolyhedron(other, *this)
                           : polyhedronIntersectsPolyhedron(*this, other);
}

} // namespace tb::mdl
