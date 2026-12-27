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

#include "mdl/Grid.h"

#include "mdl/BrushFace.h"
#include "mdl/BrushGeometry.h"

#include "kd/contracts.h"
#include "kd/ranges/contains.h"

#include "vm/intersection.h"
#include "vm/ray.h"
#include "vm/scalar.h"
#include "vm/vec.h"

#include <cmath>

namespace tb::mdl
{

Grid::Grid(const int size)
  : m_size{size}
{
}

double Grid::actualSize(const int size)
{
  return std::exp2(size);
}

int Grid::size() const
{
  return m_size;
}

void Grid::setSize(const int size)
{
  contract_pre(size <= MaxSize);
  contract_pre(size >= MinSize);

  m_size = size;
  gridDidChangeNotifier();
}

void Grid::incSize()
{
  if (m_size < MaxSize)
  {
    ++m_size;
    gridDidChangeNotifier();
  }
}

void Grid::decSize()
{
  if (m_size > MinSize)
  {
    --m_size;
    gridDidChangeNotifier();
  }
}

double Grid::actualSize() const
{
  return snap() ? actualSize(m_size) : double(1);
}

double Grid::angle() const
{
  return vm::to_radians(static_cast<double>(15.0));
}

bool Grid::visible() const
{
  return m_visible;
}

void Grid::toggleVisible()
{
  m_visible = !m_visible;
  gridDidChangeNotifier();
}

bool Grid::snap() const
{
  return m_snap;
}

void Grid::toggleSnap()
{
  m_snap = !m_snap;
  gridDidChangeNotifier();
}

double Grid::intersectWithRay(const vm::ray3d& ray, const size_t skip) const
{
  auto planeAnchor = vm::vec3d{};

  for (size_t i = 0; i < 3; ++i)
  {
    planeAnchor[i] =
      ray.direction[i] > 0.0
        ? snapUp(ray.origin[i], true) + static_cast<double>(skip) * actualSize()
        : snapDown(ray.origin[i], true) - static_cast<double>(skip) * actualSize();
  }

  const auto distX =
    vm::intersect_ray_plane(ray, vm::plane3d(planeAnchor, vm::vec3d{1, 0, 0}));
  const auto distY =
    vm::intersect_ray_plane(ray, vm::plane3d(planeAnchor, vm::vec3d{0, 1, 0}));
  const auto distZ =
    vm::intersect_ray_plane(ray, vm::plane3d(planeAnchor, vm::vec3d{0, 0, 1}));

  auto dist = distX;
  if (distY && (!dist || std::abs(*distY) < std::abs(*dist)))
  {
    dist = distY;
  }
  if (distZ && (!dist || std::abs(*distZ) < std::abs(*dist)))
  {
    dist = distZ;
  }
  return *dist;
}

vm::vec3d Grid::moveDeltaForPoint(const vm::vec3d& point, const vm::vec3d& delta) const
{
  const auto newPoint = snap(point + delta);
  auto actualDelta = newPoint - point;

  for (size_t i = 0; i < 3; ++i)
  {
    if (
      (actualDelta[i] > static_cast<double>(0.0))
      != (delta[i] > static_cast<double>(0.0)))
    {
      actualDelta[i] = static_cast<double>(0.0);
    }
  }
  return actualDelta;
}

/**
 * Suggests a placement for a box of the given size following some heuristics described
 * below.
 *
 * The placement is returned as a delta from bounds.min (which is not used, otherwise).
 * Intended to be used for placing objects (e.g. when pasting, or dragging from the entity
 * browser)
 *
 * - One of the box corners is placed at the ray/targetPlane intersection, grid snapped
 *   (snapping towards the ray origin)
 * - Exception to the previous point: if the targetPlane is axial plane,
 *   we'll treat the plane's normal axis as "on grid" even if it's not. This allows, e.g.
 * pasting on top of 1 unit thick floor detail on grid 8.
 * - The box is positioned so it's above the targetPlane (snapped to axial). It might
 *   clip into targetPlane.
 * - The box is positioned so it's on the opposite side of the ray/targetPlane
 * intersection point from the pickRay source. The effect of this rule is, when dragging
 * an entity from the entity browser onto the map, the mouse is always grabbing the edge
 * of the entity bbox that's closest to the camera.
 */
vm::vec3d Grid::moveDeltaForBounds(
  const vm::plane3d& targetPlane,
  const vm::bbox3d& bounds,
  const vm::bbox3d& /* worldBounds */,
  const vm::ray3d& ray) const
{
  // First, find the ray/plane intersection, and snap it to grid.
  // This will become one of the corners of our resulting bbox.
  // Note that this means we might let the box clip into the plane somewhat.
  const auto dist = vm::intersect_ray_plane(ray, targetPlane);
  if (!dist)
  {
    return vm::vec3d{0, 0, 0};
  }

  const auto hitPoint = vm::point_at_distance(ray, *dist);

  // Local axis system where Z is the largest magnitude component of targetPlane.normal,
  // and X and Y are the other two axes.
  const auto localZ = vm::find_abs_max_component(targetPlane.normal, 0);
  const auto localX = vm::find_abs_max_component(targetPlane.normal, 1);
  const auto localY = vm::find_abs_max_component(targetPlane.normal, 2);

  auto firstCorner = snapTowards(hitPoint, -ray.direction);
  if (vm::is_equal(
        targetPlane.normal,
        vm::get_abs_max_component_axis(targetPlane.normal),
        vm::Cd::almost_zero()))
  {
    // targetPlane is axial. As a special case, only snap X and Y
    firstCorner[localZ] = hitPoint[localZ];
  }

  auto newMinPos = firstCorner;

  // The remaining task is to decide which corner of the bbox firstCorner is.
  // Start with using firstCorner as the bbox min, and for each axis,
  // we'll either subtract the box size along that axis (or not) to shift the box
  // position.

  // 1. Look at the component of targetPlane.normal with the greatest magnitude.
  if (targetPlane.normal[localZ] < 0.0)
  {
    // The plane normal we're snapping to is negative in localZ (e.g. a ceiling), so
    // align the box max with the snap point on that axis
    newMinPos[localZ] -= bounds.size()[localZ];
  }
  // else, the plane normal is positive in localZ (e.g. a floor), so newMinPos
  // is already the correct box min position on that axis.

  // 2. After dealing with localZ, we'll adjust the box position on the other
  // two axes so it's furthest from the source of the ray. See moveDeltaForBounds() docs
  // for the rationale.
  if (ray.direction[localX] < 0.0)
  {
    newMinPos[localX] -= bounds.size()[localX];
  }
  if (ray.direction[localY] < 0.0)
  {
    newMinPos[localY] -= bounds.size()[localY];
  }

  return newMinPos - bounds.min;
}

double Grid::snapToGridPlane(const vm::line3d& line, const double distance) const
{
  auto snappedDistance = std::numeric_limits<double>::max();

  // x is a point on the line and it is located in one grid cube
  const auto x = vm::point_at_distance(line, distance);

  // find the corner of the grid that is closest to x:
  const auto c = snap(x);

  // intersect l with every grid plane that meets at that corner
  for (size_t i = 0; i < 3; ++i)
  {
    const auto p = vm::plane3d{c, vm::vec3d::axis(i)};
    const auto y = vm::intersect_line_plane(line, p);
    if (y && vm::abs(*y - distance) < vm::abs(snappedDistance - distance))
    {
      snappedDistance = *y;
    }
  }

  contract_post(!vm::is_nan(snappedDistance));
  return snappedDistance;
}

double Grid::snapMoveDistanceForFace(
  const BrushFace& face, const double moveDistance) const
{
  const auto& geometry = *face.geometry();
  const auto faceIndex = face.geometryFaceIndex();
  const auto& faceVertices = geometry.face(faceIndex).vertices;

  const auto& moveDirection = face.normal();
  auto snappedMoveDistance = std::numeric_limits<double>::max();

  const auto snapAlongEdge = [&](const auto origin, const auto destination) {
    // compute how far the vertex has to move along its edge vector to hit a grid plane
    const auto& originPosition = geometry.vertex(origin);
    const auto edgeDirection =
      vm::normalize(geometry.vertex(destination) - originPosition);
    const auto distanceOnEdge = moveDistance / vm::dot(edgeDirection, moveDirection);
    const auto line = vm::line3d{originPosition, edgeDirection};
    const auto snappedDistanceOnEdge = snapToGridPlane(line, distanceOnEdge);

    // convert this to a movement along moveDirection and minimize the difference
    const auto snappedMoveDistanceForEdge =
      snappedDistanceOnEdge * vm::dot(edgeDirection, moveDirection);
    if (
      vm::abs(snappedMoveDistanceForEdge - moveDistance)
      < vm::abs(snappedMoveDistance - moveDistance))
    {
      snappedMoveDistance = snappedMoveDistanceForEdge;
    }
  };

  // consider the edges that leave the face's vertices, but are not on the face
  for (const auto& edge : geometry.edges())
  {
    if (edge.firstFace != faceIndex && edge.secondFace != faceIndex)
    {
      if (kdl::ranges::contains(faceVertices, edge.firstVertex))
      {
        snapAlongEdge(edge.firstVertex, edge.secondVertex);
      }
      else if (kdl::ranges::contains(faceVertices, edge.secondVertex))
      {
        snapAlongEdge(edge.secondVertex, edge.firstVertex);
      }
    }
  }

  return snappedMoveDistance;
}

vm::vec3d Grid::referencePoint(const vm::bbox3d& bounds) const
{
  return snap(bounds.center());
}

} // namespace tb::mdl
