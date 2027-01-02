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

#include "mdl/Polyhedron.h"

#include "PolyhedronUtils.h"

#include "kd/contracts.h"
#include "kd/optional_utils.h"
#include "kd/range_utils.h"
#include "kd/ranges/contains.h"
#include "kd/ranges/cyclic_adjacent_view.h"
#include "kd/ranges/fold.h"
#include "kd/ranges/to.h"

#include "vm/intersection.h"
#include "vm/scalar.h"
#include "vm/vec_io.h" // IWYU pragma: keep

#include <algorithm>
#include <array>
#include <iterator>
#include <ranges>
#include <sstream>

namespace tb::mdl
{
namespace
{

/**
 * Returns the index of the first element with the smallest distance if that distance is
 * less than the given maximum distance.
 */
template <typename T, typename Distance>
std::optional<size_t> findClosest(
  const std::vector<T>& elements, const Distance& distance, const double maxDistance)
{
  const auto closest = std::ranges::min_element(elements, {}, distance);
  return closest != elements.end() && distance(*closest) < maxDistance
           ? std::optional{size_t(std::distance(elements.begin(), closest))}
           : std::nullopt;
}

bool hasMoreThanThreeFaces(const std::vector<Polyhedron::Face>& faces)
{
  auto count = size_t(0);
  for (auto it = faces.rbegin(); it != faces.rend() && count < 4; ++it)
  {
    count += it->vertices.empty() ? 0u : 1u;
  }
  return count > 3;
}

} // namespace

Polyhedron::ClipResult::ClipResult(const size_t face)
  : m_value{face}
{
}

Polyhedron::ClipResult::ClipResult(const FailureReason reason)
  : m_value{reason}
{
}

bool Polyhedron::ClipResult::unchanged() const
{
  const auto* reason = std::get_if<FailureReason>(&m_value);
  return reason && *reason == FailureReason::Unchanged;
}

bool Polyhedron::ClipResult::empty() const
{
  const auto* reason = std::get_if<FailureReason>(&m_value);
  return reason && *reason == FailureReason::Empty;
}

bool Polyhedron::ClipResult::success() const
{
  return std::holds_alternative<size_t>(m_value);
}

std::optional<size_t> Polyhedron::ClipResult::face() const
{
  const auto* face = std::get_if<size_t>(&m_value);
  return face ? std::optional{*face} : std::nullopt;
}

Polyhedron::Polyhedron()
{
  updateBounds();
}

Polyhedron::Polyhedron(std::initializer_list<vm::vec3d> positions)
  : Polyhedron{std::vector<vm::vec3d>(positions)}
{
}

Polyhedron::Polyhedron(const vm::bbox3d& bounds)
  : m_bounds{bounds}
{
  if (bounds.min == bounds.max)
  {
    m_vertices.push_back(bounds.min);
    return;
  }

  const auto& min = bounds.min;
  const auto& max = bounds.max;

  // Explicitly create the cuboid for better performance when building brushes.
  m_vertices = {
    {min.x(), min.y(), min.z()},
    {min.x(), min.y(), max.z()},
    {min.x(), max.y(), min.z()},
    {min.x(), max.y(), max.z()},
    {max.x(), min.y(), min.z()},
    {max.x(), min.y(), max.z()},
    {max.x(), max.y(), min.z()},
    {max.x(), max.y(), max.z()},
  };

  m_faces = {
    Face{{0, 4, 5, 1}, vm::plane3d{min, {0, -1, 0}}},
    Face{{0, 1, 3, 2}, vm::plane3d{min, {-1, 0, 0}}},
    Face{{0, 2, 6, 4}, vm::plane3d{min, {0, 0, -1}}},
    Face{{1, 5, 7, 3}, vm::plane3d{max, {0, 0, 1}}},
    Face{{2, 3, 7, 6}, vm::plane3d{max, {0, 1, 0}}},
    Face{{4, 6, 7, 5}, vm::plane3d{max, {1, 0, 0}}},
  };

  m_edges = {
    Edge{0, 1, 1, 0},
    Edge{0, 2, 2, 1},
    Edge{0, 4, 0, 2},
    Edge{1, 3, 1, 3},
    Edge{1, 5, 3, 0},
    Edge{2, 3, 4, 1},
    Edge{2, 6, 2, 4},
    Edge{3, 7, 4, 3},
    Edge{4, 5, 0, 5},
    Edge{4, 6, 5, 2},
    Edge{5, 7, 3, 5},
    Edge{6, 7, 5, 4},
  };
}

Polyhedron::Polyhedron(std::vector<vm::vec3d> positions)
{
  addPoints(std::move(positions));
}

bool Polyhedron::operator==(const Polyhedron& other) const
{
  return vertexCount() == other.vertexCount() && edgeCount() == other.edgeCount()
         && faceCount() == other.faceCount()
         && std::ranges::all_of(
           m_vertices,
           [&](const auto& position) { return other.hasVertex(position, 0.0); })
         && std::ranges::all_of(
           m_edges,
           [&](const auto& edge) {
             return other.hasEdge(
               m_vertices[edge.firstVertex], m_vertices[edge.secondVertex], 0.0);
           })
         && std::ranges::all_of(faceIndices(*this), [&](const auto faceIndex) {
              return other.hasFace(faceVertexList(*this, faceIndex), 0.0);
            });
}

size_t Polyhedron::vertexCount() const
{
  return m_vertices.size();
}

const std::vector<vm::vec3d>& Polyhedron::vertices() const
{
  return m_vertices;
}

const vm::vec3d& Polyhedron::vertex(const size_t vertexIndex) const
{
  contract_pre(vertexIndex < m_vertices.size());

  return m_vertices[vertexIndex];
}

bool Polyhedron::hasVertex(const vm::vec3d& position, const double epsilon) const
{
  return findVertexByPosition(position, epsilon) != std::nullopt;
}

bool Polyhedron::hasAnyVertex(
  const std::vector<vm::vec3d>& positions, const double epsilon) const
{
  return std::ranges::any_of(
    positions, [&](const auto& position) { return hasVertex(position, epsilon); });
}

bool Polyhedron::hasAllVertices(
  const std::vector<vm::vec3d>& positions, const double epsilon) const
{
  return positions.size() == vertexCount()
         && std::ranges::all_of(
           positions, [&](const auto& position) { return hasVertex(position, epsilon); });
}

std::optional<size_t> Polyhedron::findVertexByPosition(
  const vm::vec3d& position, const double epsilon) const
{
  return findIndex(m_vertices, [&](const auto& vertex) {
    return vm::is_equal(vertex, position, epsilon);
  });
}

std::optional<size_t> Polyhedron::findClosestVertex(
  const vm::vec3d& position, const double maxDistance) const
{
  return findClosest(
    m_vertices,
    [&](const auto& vertex) { return vm::squared_distance(vertex, position); },
    maxDistance * maxDistance);
}

std::vector<size_t> Polyhedron::incidentFaces(const size_t vertexIndex) const
{
  contract_pre(vertexIndex < m_vertices.size());

  return std::views::iota(size_t{0}, m_faces.size())
         | std::views::filter([&](const auto& i) {
             return kdl::ranges::contains(m_faces[i].vertices, vertexIndex);
           })
         | kdl::ranges::to<std::vector>();
}

size_t Polyhedron::edgeCount() const
{
  return m_edges.size();
}

const std::vector<Polyhedron::Edge>& Polyhedron::edges() const
{
  return m_edges;
}

vm::segment3d Polyhedron::edgeSegment(const Edge& edge) const
{
  contract_pre(edge.firstVertex < m_vertices.size());
  contract_pre(edge.secondVertex < m_vertices.size());

  return vm::segment3d{m_vertices[edge.firstVertex], m_vertices[edge.secondVertex]};
}

bool Polyhedron::hasEdge(
  const vm::vec3d& pos1, const vm::vec3d& pos2, const double epsilon) const
{
  return findEdgeByPositions(pos1, pos2, epsilon) != std::nullopt;
}

std::optional<size_t> Polyhedron::findEdgeByPositions(
  const vm::vec3d& pos1, const vm::vec3d& pos2, const double epsilon) const
{
  return findIndex(m_edges, [&](const auto& edge) {
    const auto& first = m_vertices[edge.firstVertex];
    const auto& second = m_vertices[edge.secondVertex];
    return (vm::is_equal(first, pos1, epsilon) && vm::is_equal(second, pos2, epsilon))
           || (vm::is_equal(first, pos2, epsilon) && vm::is_equal(second, pos1, epsilon));
  });
}

std::optional<size_t> Polyhedron::findClosestEdge(
  const vm::vec3d& pos1, const vm::vec3d& pos2, const double maxDistance) const
{
  return findClosest(
    m_edges,
    [&](const auto& edge) {
      const auto& first = m_vertices[edge.firstVertex];
      const auto& second = m_vertices[edge.secondVertex];
      return vm::max(
        vm::min(vm::squared_distance(first, pos1), vm::squared_distance(second, pos1)),
        vm::min(vm::squared_distance(first, pos2), vm::squared_distance(second, pos2)));
    },
    maxDistance * maxDistance);
}

size_t Polyhedron::faceCount() const
{
  return m_faces.size();
}

const std::vector<Polyhedron::Face>& Polyhedron::faces() const
{
  return m_faces;
}

const Polyhedron::Face& Polyhedron::face(const size_t faceIndex) const
{
  contract_pre(faceIndex < m_faces.size());

  return m_faces[faceIndex];
}

void Polyhedron::setFacePayload(const size_t faceIndex, std::optional<size_t> payload)
{
  contract_pre(faceIndex < m_faces.size());

  m_faces[faceIndex].payload = payload;
}

vm::vec3d Polyhedron::faceCenter(const size_t faceIndex) const
{
  const auto positions = faceVertices(faceIndex);
  return vm::average(positions.begin(), positions.end());
}

bool Polyhedron::faceHasVertex(
  const size_t faceIndex, const vm::vec3d& position, const double epsilon) const
{
  return std::ranges::any_of(faceVertices(faceIndex), [&](const auto& vertex) {
    return vm::is_equal(vertex, position, epsilon);
  });
}

bool Polyhedron::faceHasVertices(
  const size_t faceIndex,
  const std::vector<vm::vec3d>& positions,
  const double epsilon) const
{
  contract_pre(faceIndex < m_faces.size());

  const auto& vertices = m_faces[faceIndex].vertices;
  const auto count = vertices.size();
  if (positions.size() != count)
  {
    return false;
  }

  const auto indices = std::views::iota(size_t(0), count);
  return std::ranges::any_of(indices, [&](const auto start) {
    return std::ranges::all_of(indices, [&](const auto i) {
      return vm::is_equal(
        m_vertices[vertices[vm::succ(start, count, i)]], positions[i], epsilon);
    });
  });
}

std::optional<double> Polyhedron::intersectFaceWithRay(
  const size_t faceIndex, const vm::ray3d& ray, const vm::side side) const
{
  contract_pre(faceIndex < m_faces.size());

  const auto& plane = m_faces[faceIndex].plane;
  const auto cos = vm::dot(plane.normal, ray.direction);
  if (vm::is_zero(cos, vm::constants<double>::almost_zero()))
  {
    return std::nullopt;
  }

  const auto front = cos < 0.0;
  if ((side == vm::side::front && !front) || (side == vm::side::back && front))
  {
    return std::nullopt;
  }

  const auto& vertices = m_faces[faceIndex].vertices;
  return vm::intersect_ray_polygon(
    ray, plane, vertices.begin(), vertices.end(), [&](const auto vertexIndex) {
      return m_vertices[vertexIndex];
    });
}

vm::plane_status Polyhedron::facePointStatus(
  const size_t faceIndex, const vm::vec3d& point, const double epsilon) const
{
  contract_pre(faceIndex < m_faces.size());

  return m_faces[faceIndex].plane.point_status(point, epsilon);
}

bool Polyhedron::hasFace(
  const std::vector<vm::vec3d>& positions, const double epsilon) const
{
  return findFaceByPositions(positions, epsilon) != std::nullopt;
}

std::optional<size_t> Polyhedron::findFaceByPositions(
  const std::vector<vm::vec3d>& positions, const double epsilon) const
{
  return findIndex(faceIndices(*this), [&](const auto faceIndex) {
    return faceHasVertices(faceIndex, positions, epsilon);
  });
}

std::optional<size_t> Polyhedron::findClosestFace(
  const std::vector<vm::vec3d>& positions, const double maxDistance) const
{
  const auto distanceToFirstPosition = [&](const auto vertexIndex) {
    return vm::distance(m_vertices[vertexIndex], positions.front());
  };

  return findClosest(
    m_faces,
    [&](const auto& face) {
      const auto& vertices = face.vertices;
      const auto count = vertices.size();
      if (positions.size() != count)
      {
        return maxDistance;
      }

      const auto start = size_t(std::distance(
        vertices.begin(),
        std::ranges::min_element(vertices, {}, distanceToFirstPosition)));

      return kdl::ranges::fold_left(
        std::views::iota(size_t(0), count), 0.0, [&](const auto distance, const auto i) {
          return vm::max(
            distance,
            vm::distance(m_vertices[vertices[vm::succ(start, count, i)]], positions[i]));
        });
    },
    maxDistance);
}

std::optional<Polyhedron::FaceHit> Polyhedron::pickFace(const vm::ray3d& ray) const
{
  const auto side = polygon() ? vm::side::both : vm::side::front;
  return kdl::find_first_value(faceIndices(*this), [&](const auto faceIndex) {
    return intersectFaceWithRay(faceIndex, ray, side)
           | kdl::optional_transform(
             [&](const auto distance) { return FaceHit{faceIndex, distance}; });
  });
}

const vm::bbox3d& Polyhedron::bounds() const
{
  return m_bounds;
}

bool Polyhedron::empty() const
{
  return vertexCount() == 0;
}

bool Polyhedron::point() const
{
  return vertexCount() == 1;
}

bool Polyhedron::edge() const
{
  return vertexCount() == 2;
}

bool Polyhedron::polygon() const
{
  return faceCount() == 1;
}

bool Polyhedron::polyhedron() const
{
  return faceCount() > 3;
}

bool Polyhedron::closed() const
{
  return vertexCount() + faceCount() == edgeCount() + 2;
}

void Polyhedron::clear()
{
  m_vertices.clear();
  m_faces.clear();
  m_edges.clear();
  updateBounds();
}

void Polyhedron::correctVertices(const size_t decimals, const double epsilon)
{
  for (auto& position : m_vertices)
  {
    position = vm::correct(position, decimals, epsilon);
  }
  updateBounds();
}

bool Polyhedron::healEdges(const double minLength)
{
  const auto findEdge =
    [&](const auto& predicate) -> std::optional<std::pair<size_t, size_t>> {
    for (const auto& face : m_faces)
    {
      for (const auto& [origin, destination] :
           face.vertices | kdl::views::cyclic_pairwise)
      {
        if (predicate(origin, destination))
        {
          return std::pair{origin, destination};
        }
      }
    }
    return std::nullopt;
  };

  const auto isShort = [&](const auto origin, const auto destination) {
    return vm::squared_distance(m_vertices[origin], m_vertices[destination])
           < minLength * minLength;
  };

  if (!findEdge(isShort))
  {
    return polyhedron();
  }

  // Skipped edges can become removable when other edges are removed.
  const auto isShortAndRemovable = [&](const auto origin, const auto destination) {
    return isShort(origin, destination) && canRemoveEdge(origin, destination);
  };

  auto shortEdge = findEdge(isShortAndRemovable);
  while (shortEdge && countFaces() > 3)
  {
    // Keep the vertex with the smaller position so that the result doesn't depend on the
    // order of the faces.
    auto [keep, remove] = *shortEdge;
    if (m_vertices[remove] < m_vertices[keep])
    {
      std::swap(keep, remove);
    }

    if (!removeEdge(keep, remove))
    {
      finishEditing();
      return false;
    }
    shortEdge = findEdge(isShortAndRemovable);
  }

  finishEditing();

  return polyhedron() && !findEdge(isShort);
}

std::string Polyhedron::exportObj() const
{
  auto stream = std::stringstream{};
  for (const auto& position : m_vertices)
  {
    stream << "v " << position << "\n";
  }

  for (const auto& face : m_faces)
  {
    stream << "f ";
    for (const auto vertexIndex : face.vertices)
    {
      // .obj indices are 1-based
      stream << (vertexIndex + 1) << " ";
    }
    stream << "\n";
  }
  return stream.str();
}

size_t Polyhedron::countFaces() const
{
  return size_t(std::ranges::count_if(
    m_faces, [](const auto& face) { return !face.vertices.empty(); }));
}

size_t Polyhedron::countIncidentFaces(const size_t vertexIndex) const
{
  return size_t(std::ranges::count_if(m_faces, [&](const auto& face) {
    return kdl::ranges::contains(face.vertices, vertexIndex);
  }));
}

std::optional<size_t> Polyhedron::findFaceWithHalfEdge(
  const size_t origin, const size_t destination) const
{
  return findIndex(m_faces, [&](const auto& face) {
    return findHalfEdge(face.vertices, origin, destination) != std::nullopt;
  });
}

bool Polyhedron::coplanar(
  const size_t faceIndex1, const size_t faceIndex2, const double epsilon) const
{
  const auto& plane1 = m_faces[faceIndex1].plane;
  const auto& plane2 = m_faces[faceIndex2].plane;
  if (
    1.0 - vm::dot(plane1.normal, plane2.normal)
    >= vm::constants<double>::colinear_epsilon())
  {
    return false;
  }

  const auto verticesOnPlane = [&](const auto faceIndex, const auto& plane) {
    return std::ranges::all_of(faceVertices(faceIndex), [&](const auto& position) {
      return plane.point_status(position, epsilon) == vm::plane_status::inside;
    });
  };

  return verticesOnPlane(faceIndex2, plane1) && verticesOnPlane(faceIndex1, plane2);
}

double Polyhedron::maximumVertexDistance(
  const size_t faceIndex, const vm::plane3d& plane) const
{
  return kdl::ranges::fold_left(
    faceVertices(faceIndex), 0.0, [&](const auto maxDistance, const auto& position) {
      return vm::max(vm::abs(plane.point_distance(position)), maxDistance);
    });
}

/*
 Merges the face `remove` into the face `keep` along their contiguous border. The vertices
 inside of the border are no longer used afterwards. Then, the end points of the border
 are removed if they have become redundant.

 The faces must share a border. Returns whether this is still a polyhedron.
 */
bool Polyhedron::mergeFaces(const size_t keep, const size_t remove, FaceMerges& merges)
{
  const auto& keepVertices = m_faces[keep].vertices;
  const auto& removeVertices = m_faces[remove].vertices;
  const auto keepCount = keepVertices.size();

  const auto isBorder = [&](const auto i) {
    return findHalfEdge(
             removeVertices, keepVertices[vm::succ(i, keepCount)], keepVertices[i])
           != std::nullopt;
  };

  const auto borderEdge = findIndex(std::views::iota(size_t(0), keepCount), isBorder);
  contract_assert(borderEdge != std::nullopt);

  // find the half edges of `keep` from first to last that border `remove`
  auto first = *borderEdge;
  while (isBorder(vm::pred(first, keepCount))
         && vm::pred(first, keepCount) != *borderEdge)
  {
    first = vm::pred(first, keepCount);
  }
  auto last = first;
  while (isBorder(vm::succ(last, keepCount)) && vm::succ(last, keepCount) != first)
  {
    last = vm::succ(last, keepCount);
  }

  const auto borderStart = keepVertices[first];
  const auto borderEnd = keepVertices[vm::succ(last, keepCount)];

  // Walk around `keep` from the end of the border to its start, then around `remove`
  // from the start of the border to its end.
  auto vertices = std::vector<size_t>{};
  vertices.reserve(keepCount + removeVertices.size());
  for (auto i = vm::succ(last, keepCount); i != first; i = vm::succ(i, keepCount))
  {
    vertices.push_back(keepVertices[i]);
  }
  vertices.push_back(borderStart);

  const auto removeCount = removeVertices.size();
  const auto removeStart = *findVertex(removeVertices, borderStart);
  for (auto i = vm::succ(removeStart, removeCount); removeVertices[i] != borderEnd;
       i = vm::succ(i, removeCount))
  {
    vertices.push_back(removeVertices[i]);
  }

  m_faces[keep].vertices = std::move(vertices);
  m_faces[remove].vertices.clear();
  merges.record(remove, keep);

  return removeVertexIfRedundant(borderStart, keep, merges)
         && removeVertexIfRedundant(borderEnd, keep, merges);
}

/*
 A vertex is redundant if it belongs to only two faces, because then it lies on the line
 between its neighbours. If either face is a triangle, the faces are merged, keeping the
 given face if it is one of them. Otherwise, the vertex is removed from both faces unless
 its neighbours already share an edge, because then two edges would connect them.

 Returns whether this is still a polyhedron.
 */
bool Polyhedron::removeVertexIfRedundant(
  const size_t vertexIndex, const size_t keep, FaceMerges& merges)
{
  // Fewer than four faces can't form a polyhedron. This doesn't use polyhedron() because
  // that also counts the faces that were emptied by merging.
  if (!hasMoreThanThreeFaces(m_faces))
  {
    return false;
  }

  // Search from the end because that's where adding points and clipping add new faces,
  // which usually contain the vertex.
  auto incident = std::array<size_t, 2>{};
  auto incidentCount = size_t(0);
  for (auto i = m_faces.size(); i > 0 && incidentCount < 3; --i)
  {
    if (kdl::ranges::contains(m_faces[i - 1].vertices, vertexIndex))
    {
      if (incidentCount < incident.size())
      {
        incident[incidentCount] = i - 1;
      }
      ++incidentCount;
    }
  }

  if (incidentCount == 2)
  {
    const auto face1 = incident[1];
    const auto face2 = incident[0];
    if (m_faces[face1].vertices.size() == 3 || m_faces[face2].vertices.size() == 3)
    {
      const auto kept = face2 == keep ? face2 : face1;
      const auto removed = kept == face1 ? face2 : face1;
      return mergeFaces(kept, removed, merges);
    }

    const auto& vertices = m_faces[face1].vertices;
    const auto i = *findVertex(vertices, vertexIndex);
    const auto previous = vertices[vm::pred(i, vertices.size())];
    const auto next = vertices[vm::succ(i, vertices.size())];
    if (!findFaceWithHalfEdge(previous, next))
    {
      std::erase(m_faces[face1].vertices, vertexIndex);
      std::erase(m_faces[face2].vertices, vertexIndex);
    }
  }

  return true;
}

/*
 Removing an edge merges its vertices. This tears the polyhedron open in two cases:

 - Another face contains both vertices, so it would touch itself.
 - Both vertices have an edge to the same third vertex, but the three vertices don't form
   a triangle that collapses. Then two edges would connect the same vertices.
 */
bool Polyhedron::canRemoveEdge(const size_t vertexIndex1, const size_t vertexIndex2) const
{
  auto sharedFaceCount = size_t(0);
  auto sharedTriangleCount = size_t(0);
  auto sharedNeighbourCount = size_t(0);
  for (const auto& face : m_faces)
  {
    if (const auto i = findVertex(face.vertices, vertexIndex1))
    {
      const auto count = face.vertices.size();
      if (kdl::ranges::contains(face.vertices, vertexIndex2))
      {
        ++sharedFaceCount;
        sharedTriangleCount += count == 3 ? 1 : 0;
      }

      const auto neighbour = face.vertices[vm::succ(*i, count)];
      if (findFaceWithHalfEdge(vertexIndex2, neighbour))
      {
        ++sharedNeighbourCount;
      }
    }
  }

  return sharedFaceCount == 2 && sharedNeighbourCount == sharedTriangleCount;
}

/*
 Removes the edge between the given vertices by merging the second vertex into the first.
 Triangles that contain the edge collapse into an edge that connects their neighbours, so
 they are removed. Then, their remaining vertices and the merged vertex are removed if
 they have become redundant.

 The edge must be removable. Returns whether this is still a polyhedron.
 */
bool Polyhedron::removeEdge(const size_t vertexToKeep, const size_t vertexToRemove)
{
  auto changedVertices = std::vector<size_t>{vertexToKeep};
  for (auto& [vertices, plane, payload] : m_faces)
  {
    if (!kdl::ranges::contains(vertices, vertexToKeep))
    {
      std::ranges::replace(vertices, vertexToRemove, vertexToKeep);
    }
    else if (std::erase(vertices, vertexToRemove) > 0 && vertices.size() == 2)
    {
      changedVertices.push_back(
        vertices.front() == vertexToKeep ? vertices.back() : vertices.front());
      vertices.clear();
    }
  }

  auto merges = FaceMerges{};
  return std::ranges::all_of(changedVertices, [&](const auto vertexIndex) {
    // If the vertex belongs to a triangle and another face, keep the other face.
    const auto largestFace = std::ranges::max_element(m_faces, {}, [&](const auto& face) {
      return kdl::ranges::contains(face.vertices, vertexIndex) ? face.vertices.size() : 0;
    });
    return removeVertexIfRedundant(
      vertexIndex, size_t(std::distance(m_faces.begin(), largestFace)), merges);
  });
}

void Polyhedron::compact()
{
  std::erase_if(m_faces, [](const auto& face) { return face.vertices.empty(); });
  if (m_faces.empty())
  {
    return;
  }

  constexpr auto Unused = std::numeric_limits<size_t>::max();
  thread_local auto newIndices = std::vector<size_t>{};
  newIndices.assign(m_vertices.size(), Unused);
  for (const auto& face : m_faces)
  {
    for (const auto vertexIndex : face.vertices)
    {
      newIndices[vertexIndex] = 0;
    }
  }

  if (std::ranges::find(newIndices, Unused) == newIndices.end())
  {
    return;
  }

  auto count = size_t(0);
  for (size_t i = 0; i < m_vertices.size(); ++i)
  {
    if (newIndices[i] != Unused)
    {
      newIndices[i] = count;
      m_vertices[count++] = m_vertices[i];
    }
  }
  m_vertices.resize(count);

  for (auto& face : m_faces)
  {
    for (auto& vertexIndex : face.vertices)
    {
      vertexIndex = newIndices[vertexIndex];
    }
  }
}

void Polyhedron::rebuildEdges()
{
  m_edges.clear();

  if (m_faces.empty())
  {
    if (m_vertices.size() == 2)
    {
      m_edges.push_back(Edge{0, 1});
    }
    return;
  }

  auto halfEdgeCount = size_t(0);
  for (const auto& face : m_faces)
  {
    halfEdgeCount += face.vertices.size();
  }
  m_edges.reserve(m_faces.size() == 1 ? halfEdgeCount : halfEdgeCount / 2);

  // First, add an edge for every half edge whose origin is smaller than its destination.
  for (size_t f = 0; f < m_faces.size(); ++f)
  {
    for (const auto& [origin, destination] :
         m_faces[f].vertices | kdl::views::cyclic_pairwise)
    {
      if (origin < destination)
      {
        m_edges.push_back(Edge{origin, destination, f});
      }
    }
  }

  const auto compareEdges = [](const auto& lhs, const auto& rhs) {
    return std::tie(lhs.firstVertex, lhs.secondVertex)
           < std::tie(rhs.firstVertex, rhs.secondVertex);
  };
  std::ranges::sort(m_edges, compareEdges);
  const auto pairedEdgeCount = std::ptrdiff_t(m_edges.size());

  // Then, find the edges of the opposite half edges. If there is none, as in a polygon,
  // the half edge gets its own edge.
  for (size_t f = 0; f < m_faces.size(); ++f)
  {
    for (const auto& [origin, destination] :
         m_faces[f].vertices | kdl::views::cyclic_pairwise)
    {
      if (origin > destination)
      {
        const auto key = Edge{destination, origin};
        const auto end = m_edges.begin() + pairedEdgeCount;
        const auto it = std::lower_bound(m_edges.begin(), end, key, compareEdges);
        if (
          it != end && it->firstVertex == destination && it->secondVertex == origin
          && !it->secondFace)
        {
          it->secondFace = f;
        }
        else
        {
          m_edges.push_back(Edge{origin, destination, f});
        }
      }
    }
  }
}

void Polyhedron::updateBounds()
{
  if (const auto bounds = vm::bbox3d::build(m_vertices))
  {
    m_bounds = *bounds;
  }
  else
  {
    m_bounds.min = m_bounds.max = vm::vec3d::nan();
  }
}

void Polyhedron::finishEditing()
{
  compact();
  rebuildEdges();
  updateBounds();
}

} // namespace tb::mdl
