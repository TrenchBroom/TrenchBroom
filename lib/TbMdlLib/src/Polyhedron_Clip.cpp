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
#include "kd/ranges/contains.h"
#include "kd/ranges/cyclic_adjacent_transform_view.h"
#include "kd/ranges/cyclic_adjacent_view.h"
#include "kd/vector_utils.h"

#include "vm/constants.h"
#include "vm/plane.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <ranges>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

namespace tb::mdl
{
namespace
{

struct HalfEdge
{
  size_t origin;
  size_t destination;
};

bool operator<(const HalfEdge& lhs, const HalfEdge& rhs)
{
  return std::tie(lhs.origin, lhs.destination) < std::tie(rhs.origin, rhs.destination);
}

/**
 * An edge that the plane crosses, that is, one of its vertices is above and the other is
 * below the plane. The edge is identified by the indices of its vertices, the smaller one
 * first, so that both of its faces find the same crossing. `crossingVertex` and
 * `position` are the index and the position of the new vertex at the point where the
 * plane crosses the edge.
 */
struct Crossing
{
  size_t firstVertex;
  size_t secondVertex;
  size_t crossingVertex;
  vm::vec3d position;
};

/**
 * The intermediate results of clipping a polyhedron. The points where the plane crosses
 * an edge become new vertices, whose indices follow those of the polyhedron's vertices.
 */
struct ClipState
{
  // The positions of the polyhedron's vertices relative to the plane.
  std::vector<vm::plane_status> statuses;

  // The new vertices are added to the polyhedron in this order once clipping succeeds.
  std::vector<Crossing> crossings;

  // The boundaries of the faces that the plane cuts, without the part above the plane,
  // and of the other remaining faces that have at least two vertices on the plane. The
  // latter don't change, but their half edges on the plane are needed to build the new
  // face.
  //
  // The boundaries are stored as vertex indices, one after another, and indexed with the
  // offsets stored in clippedRanges.
  std::vector<size_t> clippedVertices;

  // Contains one entry per face, indexed with the face's index in the polyhedron:
  // - std::nullopt if the face has no vertex below the plane and is removed.
  // - Otherwise, the offset of the face's new boundary in clippedVertices and its number
  //   of vertices, which is 0 if nothing was added for the face.
  std::vector<std::optional<std::pair<size_t, size_t>>> clippedRanges;

  // Contains one entry per face, indexed like clippedRanges. An entry is true if the face
  // has a vertex below the plane and none above it. The plane neither cuts nor removes
  // such a face, so it keeps its boundary even if clippedRanges has a range for it.
  std::vector<bool> unchangedFaces;

  // The half edges of the boundaries in clippedVertices that have both vertices on the
  // plane, sorted by origin and destination to find opposite half edges quickly.
  std::vector<HalfEdge> halfEdgesOnPlane;

  // The half edges in halfEdgesOnPlane that have no opposite half edge there. They
  // surround the hole that the removed parts of the polyhedron leave. If they form a
  // single loop, the new face closes the hole and its boundary is that loop, reversed.
  std::vector<HalfEdge> openHalfEdges;

  bool isAbove(const size_t vertexIndex) const
  {
    return vertexIndex < statuses.size()
           && statuses[vertexIndex] == vm::plane_status::above;
  }

  bool isBelow(const size_t vertexIndex) const
  {
    return vertexIndex < statuses.size()
           && statuses[vertexIndex] == vm::plane_status::below;
  }

  bool isOnPlane(const size_t vertexIndex) const
  {
    return vertexIndex >= statuses.size()
           || statuses[vertexIndex] == vm::plane_status::inside;
  }
};

// Clipping is frequent, so it reuses its buffers instead of allocating them every time.
ClipState& clearedClipState()
{
  thread_local auto state = ClipState{};
  state.statuses.clear();
  state.crossings.clear();
  state.clippedVertices.clear();
  state.clippedRanges.clear();
  state.unchangedFaces.clear();
  state.halfEdgesOnPlane.clear();
  state.openHalfEdges.clear();
  return state;
}

void computeStatuses(
  const std::vector<vm::vec3d>& vertices, const vm::plane3d& plane, ClipState& state)
{
  for (const auto& position : vertices)
  {
    state.statuses.push_back(
      plane.point_status(position, vm::constants<double>::point_status_epsilon()));
  }
}

vm::vec3d computeCrossingPosition(
  const vm::vec3d& position1, const vm::vec3d& position2, const vm::plane3d& plane)
{
  // Interpolate from the smaller position so that the result doesn't depend on the
  // direction of the edge.
  const auto& start = position1 < position2 ? position1 : position2;
  const auto& end = position1 < position2 ? position2 : position1;

  const auto startDistance = plane.point_distance(start);
  const auto endDistance = plane.point_distance(end);
  const auto dot = startDistance / (startDistance - endDistance);
  contract_assert(dot > 0.0 && dot < 1.0);

  return start + dot * (end - start);
}

/**
 * Returns the index of the new vertex where the plane crosses the edge between the given
 * vertices.
 */
size_t findOrAddCrossing(
  const size_t vertex1,
  const size_t vertex2,
  const std::vector<vm::vec3d>& vertices,
  const vm::plane3d& plane,
  ClipState& state)
{
  const auto [first, second] = std::minmax(vertex1, vertex2);
  const auto isCrossing = [&](const auto& crossing) {
    return crossing.firstVertex == first && crossing.secondVertex == second;
  };

  if (const auto iCrossing = std::ranges::find_if(state.crossings, isCrossing);
      iCrossing != state.crossings.end())
  {
    return iCrossing->crossingVertex;
  }

  const auto crossingVertex = vertices.size() + state.crossings.size();
  state.crossings.push_back(Crossing{
    first,
    second,
    crossingVertex,
    computeCrossingPosition(vertices[vertex1], vertices[vertex2], plane)});
  return crossingVertex;
}

/**
 * Computes the new boundary of the given face, or no boundary if the face is removed
 * because it has no vertex below the plane.
 */
void clipFace(
  const std::vector<size_t>& faceVertices,
  const std::vector<vm::vec3d>& vertices,
  const vm::plane3d& plane,
  ClipState& state)
{
  const auto isAbove = [&](const auto vertexIndex) { return state.isAbove(vertexIndex); };
  const auto isBelow = [&](const auto vertexIndex) { return state.isBelow(vertexIndex); };

  auto hasAbove = false;
  auto hasBelow = false;
  auto onPlaneCount = size_t(0);
  for (const auto vertexIndex : faceVertices)
  {
    const auto status = state.statuses[vertexIndex];
    hasAbove = hasAbove || status == vm::plane_status::above;
    hasBelow = hasBelow || status == vm::plane_status::below;
    onPlaneCount += status == vm::plane_status::inside ? 1 : 0;
  }

  state.unchangedFaces.push_back(hasBelow && !hasAbove);
  if (!hasBelow)
  {
    // The face is completely clipped away.
    state.clippedRanges.emplace_back(std::nullopt);
    return;
  }

  const auto offset = state.clippedVertices.size();

  if (!hasAbove && onPlaneCount < 2)
  {
    // The face remains unchanged and has no half edge on the plane. Nothing needs its
    // boundary, so don't copy it. This is an optimization for polyhedra with many faces.
    state.clippedRanges.emplace_back(std::pair{offset, size_t(0)});
    return;
  }

  contract_assert(hasBelow && (hasAbove || onPlaneCount >= 2));

  for (const auto& [origin, destination] : faceVertices | kdl::views::cyclic_pairwise)
  {
    if (!isAbove(origin))
    {
      state.clippedVertices.push_back(origin);
    }
    if (
      (isBelow(origin) && isAbove(destination))
      || (isAbove(origin) && isBelow(destination)))
    {
      state.clippedVertices.push_back(
        findOrAddCrossing(origin, destination, vertices, plane, state));
    }
  }

  const auto clipped = std::span{state.clippedVertices}.subspan(offset);
  if (hasAbove)
  {
    // Rotate the boundary of the face so that it starts with the vertex on the plane that
    // is followed by a vertex below it. Such a vertex exists because the face has
    // vertices on both sides. Brush faces derive their plane points from the first two
    // vertices and the last one, so the start must be predictable.
    const auto startsFace = [&](const auto origin, const auto destination) {
      return state.isOnPlane(origin) && isBelow(destination);
    };
    const auto start = findIndex(
      clipped | kdl::views::cyclic_pairwise_transform(startsFace), std::identity{});
    contract_assert(start != std::nullopt);
    std::ranges::rotate(clipped, clipped.begin() + std::ptrdiff_t(*start));
  }

  state.clippedRanges.emplace_back(std::pair{offset, clipped.size()});
}

/**
 * Finds the half edges on the plane that have no opposite half edge.
 */
void findOpenHalfEdges(ClipState& state)
{
  for (const auto& range : state.clippedRanges)
  {
    if (range)
    {
      const auto [offset, count] = *range;
      if (count == 0)
      {
        continue;
      }

      for (const auto& [origin, destination] :
           std::span{state.clippedVertices}.subspan(offset, count)
             | kdl::views::cyclic_pairwise)
      {
        if (state.isOnPlane(origin) && state.isOnPlane(destination))
        {
          state.halfEdgesOnPlane.push_back(HalfEdge{origin, destination});
        }
      }
    }
  }
  std::ranges::sort(state.halfEdgesOnPlane, std::less{});

  for (const auto& halfEdge : state.halfEdgesOnPlane)
  {
    if (!std::ranges::binary_search(
          state.halfEdgesOnPlane,
          HalfEdge{halfEdge.destination, halfEdge.origin},
          std::less{}))
    {
      state.openHalfEdges.push_back(halfEdge);
    }
  }
}

/**
 * Walks the given open half edges backwards to build the boundary of the new face.
 * Returns nothing if they don't form a single loop.
 */
std::optional<std::vector<size_t>> buildNewFace(
  const std::vector<HalfEdge>& openHalfEdges)
{
  if (openHalfEdges.empty())
  {
    // The polyhedron has vertices on both sides of the plane, so if it is closed,
    // removing the part above the plane always leaves a hole that is surrounded by open
    // half edges. There can only be none if the polyhedron already has holes.
    return std::nullopt;
  }

  const auto findOpenHalfEdgeTo = [&](const auto destination) {
    return std::ranges::find(openHalfEdges, destination, &HalfEdge::destination);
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
      return std::nullopt;
    }
    newFaceVertices.push_back(currentVertex);
    currentVertex = halfEdge->origin;
  } while (currentVertex != firstVertex);

  // The walk uses at most one half edge per vertex. If the half edges form several loops,
  // which may touch at a vertex, some of them are left over.
  return newFaceVertices.size() == openHalfEdges.size()
           ? std::optional{std::move(newFaceVertices)}
           : std::nullopt;
}

/**
 * Replaces the boundaries of the given faces with the new boundaries, except for those
 * that don't change. A face that has no new boundary loses all of its vertices.
 */
void applyClippedFaces(const ClipState& state, std::vector<Polyhedron::Face>& faces)
{
  for (size_t f = 0; f < state.clippedRanges.size(); ++f)
  {
    if (state.unchangedFaces[f])
    {
      continue;
    }

    auto& vertices = faces[f].vertices;
    if (const auto& range = state.clippedRanges[f])
    {
      const auto first = state.clippedVertices.begin() + std::ptrdiff_t(range->first);
      vertices.assign(first, first + std::ptrdiff_t(range->second));
    }
    else
    {
      vertices.clear();
    }
  }
}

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
    changed = changed || !result.unchanged();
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

  auto& state = clearedClipState();
  computeStatuses(m_vertices, plane, state);

  if (!kdl::ranges::contains(state.statuses, vm::plane_status::above))
  {
    return ClipResult{ClipResult::FailureReason::Unchanged};
  }

  if (!kdl::ranges::contains(state.statuses, vm::plane_status::below))
  {
    return ClipResult{ClipResult::FailureReason::Empty};
  }

  for (const auto& face : m_faces)
  {
    clipFace(face.vertices, m_vertices, plane, state);
  }

  findOpenHalfEdges(state);
  auto newFaceVertices = buildNewFace(state.openHalfEdges);
  if (!newFaceVertices)
  {
    return ClipResult{ClipResult::FailureReason::Unchanged};
  }

  // Now apply the changes.
  kdl::vec_append(
    m_vertices, state.crossings | std::views::transform(&Crossing::position));
  applyClippedFaces(state, m_faces);

  const auto newFace = m_faces.size();
  m_faces.push_back(Face{std::move(*newFaceVertices), plane});

  const auto isPolyhedron = removeRedundantVertices(newFace);
  compact();
  return isPolyhedron ? ClipResult{m_faces.size() - 1}
                      : ClipResult{ClipResult::FailureReason::Empty};
}

bool Polyhedron::removeRedundantVertices(const size_t faceIndex)
{
  // Usually there are none, which a single pass over the faces can tell.
  thread_local auto incidentFaceCounts = std::vector<size_t>{};
  incidentFaceCounts.assign(m_vertices.size(), 0);
  for (const auto& face : m_faces)
  {
    for (const auto vertexIndex : face.vertices)
    {
      ++incidentFaceCounts[vertexIndex];
    }
  }

  if (std::ranges::none_of(m_faces[faceIndex].vertices, [](const auto vertexIndex) {
        return incidentFaceCounts[vertexIndex] == 2;
      }))
  {
    return true;
  }

  auto merges = FaceMerges{};
  for (auto found = true; found;)
  {
    found = false;
    for (const auto vertexIndex : m_faces[faceIndex].vertices)
    {
      if (countIncidentFaces(vertexIndex) == 2)
      {
        if (!removeVertexIfRedundant(vertexIndex, faceIndex, merges))
        {
          return false;
        }
        found = true;
        break;
      }
    }
  }
  return true;
}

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
