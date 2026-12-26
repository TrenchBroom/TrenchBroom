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
#include "kd/ranges/cyclic_adjacent_transform_view.h"
#include "kd/ranges/cyclic_adjacent_view.h"

#include "vm/constants.h"
#include "vm/plane.h"

#include <algorithm>
#include <functional>
#include <span>
#include <tuple>

namespace tb::mdl
{
namespace
{

struct HalfEdge
{
  size_t origin;
  size_t destination;
  size_t face;
};

bool operator<(const HalfEdge& lhs, const HalfEdge& rhs)
{
  return std::tie(lhs.origin, lhs.destination) < std::tie(rhs.origin, rhs.destination);
}

struct Crossing
{
  size_t firstVertex;
  size_t secondVertex;
  size_t vertex;
};

struct ClipBuffers
{
  std::vector<vm::plane_status> statuses;
  std::vector<Crossing> crossings;
  std::vector<vm::vec3d> crossingPositions;
  std::vector<size_t> clippedVertices;
  std::vector<std::optional<std::pair<size_t, size_t>>> clippedRanges;
  std::vector<HalfEdge> halfEdgesOnPlane;
  std::vector<HalfEdge> openHalfEdges;
  std::vector<size_t> incidentFaceCounts;
};

// Clipping is frequent, so it reuses its buffers instead of allocating them every time.
ClipBuffers& clearedClipBuffers()
{
  thread_local auto buffers = ClipBuffers{};
  buffers.statuses.clear();
  buffers.crossings.clear();
  buffers.crossingPositions.clear();
  buffers.clippedVertices.clear();
  buffers.clippedRanges.clear();
  buffers.halfEdgesOnPlane.clear();
  buffers.openHalfEdges.clear();
  return buffers;
}

} // namespace

/*
 Clipping first computes the new boundaries of the faces that remain, without changing
 this polyhedron. A face remains if it has a vertex below the plane. Its new boundary
 consists of its vertices that are not above the plane and of the points where its edges
 cross the plane. These points are shared between the two faces of an edge.

 The half edges of the remaining faces that have no opposite half edge form the boundary
 of the hole that the removed faces leave. If that boundary is a single loop, it becomes
 the boundary of the new face, reversed. Otherwise, the plane only touches the polyhedron,
 and we consider the polyhedron unchanged.

 Finally, the vertices of the new face that belong to only one other face are removed.
 */
Polyhedron::ClipResult Polyhedron::clip(const vm::plane3d& plane)
{
  const auto result = clipFacesAndVertices(plane);
  if (!result.unchanged())
  {
    rebuildEdges();
    updateBounds();
  }
  return result;
}

bool Polyhedron::clip(const std::vector<vm::plane3d>& planes)
{
  auto changed = false;
  auto empty = false;
  for (size_t i = 0; i < planes.size() && !empty; ++i)
  {
    const auto result = clipFacesAndVertices(planes[i]);
    if (const auto faceIndex = result.face())
    {
      m_faces[*faceIndex].payload = i;
    }
    changed |= !result.unchanged();
    empty = result.empty();
  }

  if (changed)
  {
    rebuildEdges();
    updateBounds();
  }
  return !empty;
}

Polyhedron::ClipResult Polyhedron::clipFacesAndVertices(const vm::plane3d& plane)
{
  contract_pre(polyhedron());

  auto& buffers = clearedClipBuffers();
  auto& statuses = buffers.statuses;

  auto anyAbove = false;
  auto anyBelow = false;
  for (const auto& position : m_vertices)
  {
    const auto status =
      plane.point_status(position, vm::constants<double>::point_status_epsilon());
    anyAbove |= status == vm::plane_status::above;
    anyBelow |= status == vm::plane_status::below;
    statuses.push_back(status);
  }

  if (!anyAbove)
  {
    return ClipResult{ClipResult::FailureReason::Unchanged};
  }
  if (!anyBelow)
  {
    return ClipResult{ClipResult::FailureReason::Empty};
  }

  const auto oldVertexCount = m_vertices.size();
  const auto isBelow = [&](const auto vertexIndex) {
    return vertexIndex < oldVertexCount
           && statuses[vertexIndex] == vm::plane_status::below;
  };
  const auto isAbove = [&](const auto vertexIndex) {
    return vertexIndex < oldVertexCount
           && statuses[vertexIndex] == vm::plane_status::above;
  };
  const auto isOnPlane = [&](const auto vertexIndex) {
    return vertexIndex >= oldVertexCount
           || statuses[vertexIndex] == vm::plane_status::inside;
  };

  // The points where the plane crosses an edge.
  auto& crossings = buffers.crossings;
  auto& crossingPositions = buffers.crossingPositions;

  const auto findOrAddCrossing = [&](const auto vertex1, const auto vertex2) {
    const auto [first, second] = std::minmax(vertex1, vertex2);
    for (const auto& crossing : crossings)
    {
      if (crossing.firstVertex == first && crossing.secondVertex == second)
      {
        return crossing.vertex;
      }
    }

    // Interpolate from the smaller position so that the result doesn't depend on the
    // direction of the edge.
    const auto& position1 = m_vertices[vertex1];
    const auto& position2 = m_vertices[vertex2];
    const auto& start = position1 < position2 ? position1 : position2;
    const auto& end = position1 < position2 ? position2 : position1;

    const auto startDistance = plane.point_distance(start);
    const auto endDistance = plane.point_distance(end);
    const auto dot = startDistance / (startDistance - endDistance);
    contract_assert(dot > 0.0 && dot < 1.0);

    const auto crossingVertex = oldVertexCount + crossingPositions.size();
    crossingPositions.push_back(start + dot * (end - start));
    crossings.push_back(Crossing{first, second, crossingVertex});
    return crossingVertex;
  };

  // The new boundaries of the remaining faces, stored one after another.
  auto& clippedVertices = buffers.clippedVertices;
  auto& clippedRanges = buffers.clippedRanges;

  for (const auto& face : m_faces)
  {
    if (std::ranges::none_of(face.vertices, isBelow))
    {
      clippedRanges.emplace_back(std::nullopt);
      continue;
    }

    const auto offset = clippedVertices.size();
    for (const auto& [origin, destination] : face.vertices | kdl::views::cyclic_pairwise)
    {
      if (!isAbove(origin))
      {
        clippedVertices.push_back(origin);
      }
      if (
        (isBelow(origin) && isAbove(destination))
        || (isAbove(origin) && isBelow(destination)))
      {
        clippedVertices.push_back(findOrAddCrossing(origin, destination));
      }
    }

    // A face that the plane cuts starts at the vertex on the plane that is followed by a
    // vertex below the plane.
    const auto clipped = std::span{clippedVertices}.subspan(offset);
    if (std::ranges::any_of(face.vertices, isAbove))
    {
      const auto startsFace = [&](const auto origin, const auto destination) {
        return isOnPlane(origin) && isBelow(destination);
      };
      if (
        const auto start = findIndex(
          clipped | kdl::views::cyclic_pairwise_transform(startsFace), std::identity{}))
      {
        std::ranges::rotate(clipped, clipped.begin() + std::ptrdiff_t(*start));
      }
    }

    clippedRanges.emplace_back(std::pair{offset, clipped.size()});
  }

  // Find the half edges on the plane that have no opposite half edge.
  auto& halfEdgesOnPlane = buffers.halfEdgesOnPlane;
  for (size_t f = 0; f < clippedRanges.size(); ++f)
  {
    if (const auto& range = clippedRanges[f])
    {
      const auto [offset, count] = *range;
      for (const auto& [origin, destination] :
           std::span{clippedVertices}.subspan(offset, count)
             | kdl::views::cyclic_pairwise)
      {
        if (isOnPlane(origin) && isOnPlane(destination))
        {
          halfEdgesOnPlane.push_back(HalfEdge{origin, destination, f});
        }
      }
    }
  }
  std::sort(halfEdgesOnPlane.begin(), halfEdgesOnPlane.end());

  auto& openHalfEdges = buffers.openHalfEdges;
  for (const auto& halfEdge : halfEdgesOnPlane)
  {
    if (!std::binary_search(
          halfEdgesOnPlane.begin(),
          halfEdgesOnPlane.end(),
          HalfEdge{halfEdge.destination, halfEdge.origin, 0}))
    {
      openHalfEdges.push_back(halfEdge);
    }
  }

  if (
    openHalfEdges.size() < 3
    || std::ranges::all_of(openHalfEdges, [&](const auto& halfEdge) {
         return halfEdge.face == openHalfEdges.front().face;
       }))
  {
    return ClipResult{ClipResult::FailureReason::Unchanged};
  }

  // Walk the open half edges backwards to build the boundary of the new face.
  const auto findOpenHalfEdgeTo = [&](const auto destination) {
    return std::ranges::count_if(
             openHalfEdges,
             [&](const auto& halfEdge) { return halfEdge.destination == destination; })
               == 1
             ? std::ranges::find_if(
                 openHalfEdges,
                 [&](const auto& halfEdge) {
                   return halfEdge.destination == destination;
                 })
             : openHalfEdges.end();
  };

  auto newFaceVertices = std::vector<size_t>{};
  newFaceVertices.reserve(openHalfEdges.size());

  const auto firstVertex = openHalfEdges.front().destination;
  auto currentVertex = firstVertex;
  do
  {
    const auto halfEdge = findOpenHalfEdgeTo(currentVertex);
    if (halfEdge == openHalfEdges.end() || newFaceVertices.size() == openHalfEdges.size())
    {
      return ClipResult{ClipResult::FailureReason::Unchanged};
    }
    newFaceVertices.push_back(currentVertex);
    currentVertex = halfEdge->origin;
  } while (currentVertex != firstVertex);

  if (newFaceVertices.size() != openHalfEdges.size())
  {
    return ClipResult{ClipResult::FailureReason::Unchanged};
  }

  // Now apply the changes.
  m_vertices.insert(m_vertices.end(), crossingPositions.begin(), crossingPositions.end());
  for (size_t f = 0; f < clippedRanges.size(); ++f)
  {
    auto& vertices = m_faces[f].vertices;
    if (const auto& range = clippedRanges[f])
    {
      const auto first = clippedVertices.begin() + std::ptrdiff_t(range->first);
      vertices.assign(first, first + std::ptrdiff_t(range->second));
    }
    else
    {
      vertices.clear();
    }
  }

  const auto newFace = m_faces.size();
  m_faces.push_back(Face{std::move(newFaceVertices), plane});

  // Remove the redundant vertices of the new face. Usually there are none, which a single
  // pass over the faces can tell.
  auto& incidentFaceCounts = buffers.incidentFaceCounts;
  incidentFaceCounts.assign(m_vertices.size(), 0);
  for (const auto& face : m_faces)
  {
    for (const auto vertexIndex : face.vertices)
    {
      ++incidentFaceCounts[vertexIndex];
    }
  }

  if (std::ranges::any_of(m_faces[newFace].vertices, [&](const auto vertexIndex) {
        return incidentFaceCounts[vertexIndex] == 2;
      }))
  {
    auto merges = FaceMerges{};
    for (auto found = true; found;)
    {
      found = false;
      for (const auto vertexIndex : m_faces[newFace].vertices)
      {
        if (countIncidentFaces(vertexIndex) == 2)
        {
          if (!removeVertexIfRedundant(vertexIndex, newFace, merges))
          {
            compact();
            return ClipResult{ClipResult::FailureReason::Empty};
          }
          found = true;
          break;
        }
      }
    }
  }

  compact();
  return ClipResult{m_faces.size() - 1};
}

namespace
{

using Planes = std::vector<vm::plane3d>;

/*
 From the two given planes, select the one whose normal is closer to the given axis (or
 its opposite), and return its iterator.
 */
Planes::iterator selectPlane(
  const Planes::iterator curIt,
  const Planes::iterator bestIt,
  const Planes::iterator end,
  const vm::vec3d& axis)
{
  const auto curDot = vm::dot(curIt->normal, axis);
  if (curDot == 0.0)
  {
    return bestIt;
  }
  if (curDot == 1.0)
  {
    return curIt;
  }

  const auto bestDot = bestIt != end ? vm::dot(bestIt->normal, axis) : 0.0;
  if (vm::abs(curDot) > vm::abs(bestDot))
  {
    return curIt;
  }
  if (vm::abs(curDot) < vm::abs(bestDot))
  {
    return bestIt; // implies bestIt != end
  }

  // vm::abs(curDot) == vm::abs(bestDot), resolve ambiguities.
  contract_assert(bestIt != end); // curDot != 0.0, so the same is true for bestDot!
  if (bestDot < 0.0 && curDot > 0.0)
  {
    // Prefer best matches pointing towards the direction of the axis, not the opposite.
    return curIt;
  }

  // Could not resolve ambiguities. Caller should try other axes.
  return end;
}

Planes::iterator selectPlanes(
  Planes::iterator begin, const Planes::iterator end, const std::vector<vm::vec3d>& axes)
{
  contract_pre(begin != end);
  contract_pre(!axes.empty());

  auto axis = axes.front();
  auto bestIt = end;
  for (auto it = begin; it != end; ++it)
  {
    auto newBestIt = selectPlane(it, bestIt, end, axis);
    // Resolve ambiguities if necessary.
    for (auto axIt = std::next(axes.begin()), axEnd = axes.end();
         newBestIt == end && axIt != axEnd;
         ++axIt)
    {
      newBestIt = selectPlane(it, bestIt, end, *axIt);
      if (newBestIt != end)
      {
        break;
      }
    }
    if (newBestIt != end)
    {
      bestIt = newBestIt;
    }
  }

  if (bestIt == end)
  {
    return end;
  }

  if (vm::abs(vm::dot(bestIt->normal, axis)) < 0.5)
  {
    return begin;
  }

  axis = -bestIt->normal;
  std::iter_swap(begin++, bestIt);

  bestIt = end;
  for (auto it = begin; it != end; ++it)
  {
    const auto bestDot = bestIt != end ? vm::dot(bestIt->normal, axis) : 0.0;
    const auto curDot = vm::dot(it->normal, axis);
    if (curDot > bestDot)
    {
      bestIt = it;
    }
    if (bestDot == 1.0)
    {
      break;
    }
  }

  if (bestIt != end)
  {
    std::iter_swap(begin++, bestIt);
  }

  return begin;
}

Planes::iterator sortPlanes(
  const Planes::iterator begin,
  const Planes::iterator end,
  const std::vector<vm::vec3d>& axes)
{
  if (begin == end)
  {
    return end;
  }

  auto it = begin;
  while (it != end)
  {
    auto next = selectPlanes(it, end, axes);
    if (next == it || next == end)
    {
      break; // no further progress
    }
    it = next;
  }
  return it;
}

Planes sortPlanes(Planes planes)
{
  auto it = planes.begin();
  it = sortPlanes(it, planes.end(), {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}});
  it = sortPlanes(it, planes.end(), {{0, 1, 0}, {1, 0, 0}, {0, 0, 1}});
  sortPlanes(it, planes.end(), {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}});
  return planes;
}

void subtractFragments(
  const std::vector<Polyhedron>& fragments,
  const Planes::const_iterator curPlaneIt,
  const Planes::const_iterator endPlaneIt,
  std::vector<Polyhedron>& result)
{
  if (fragments.empty() || curPlaneIt == endPlaneIt)
  {
    // No more fragments to process, or the fragments are behind all of the subtrahend's
    // planes so they can be discarded.
    return;
  }

  const auto& curPlane = *curPlaneIt;
  const auto curPlaneInv = curPlane.flip();

  // Clip the fragments into those in front of the current plane, which go into the
  // result, and those behind it.
  auto backFragments = std::vector<Polyhedron>{};
  for (const auto& fragment : fragments)
  {
    auto fragmentInFront = fragment;
    if (!fragmentInFront.clip(curPlaneInv).empty())
    {
      result.push_back(std::move(fragmentInFront));
    }

    auto fragmentBehind = fragment;
    if (!fragmentBehind.clip(curPlane).empty())
    {
      backFragments.push_back(std::move(fragmentBehind));
    }
  }

  // The fragments behind the plane must be clipped by the remaining planes.
  subtractFragments(backFragments, std::next(curPlaneIt), endPlaneIt, result);
}

} // namespace

std::vector<Polyhedron> Polyhedron::subtract(const Polyhedron& subtrahend) const
{
  // Clip away the parts of the subtrahend that don't intersect this polyhedron. This
  // might result in better quality subtractions.
  auto clippedSubtrahend = subtrahend;
  if (!clippedSubtrahend.clip(
        m_faces | std::views::transform([](const auto& face) { return face.plane; })
        | kdl::ranges::to<std::vector>()))
  {
    // this polyhedron and the subtrahend are disjoint
    return {*this};
  }

  const auto planes = sortPlanes(
    clippedSubtrahend.faces()
    | std::views::transform([](const auto& face) { return face.plane; })
    | kdl::ranges::to<std::vector>());

  auto result = std::vector<Polyhedron>{};
  subtractFragments({*this}, planes.begin(), planes.end(), result);
  return result;
}

} // namespace tb::mdl
