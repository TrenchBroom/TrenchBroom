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
#include "kd/ranges/to.h"
#include "kd/vector_utils.h"

#include "vm/bbox.h"
#include "vm/constants.h"
#include "vm/plane.h"
#include "vm/scalar.h"
#include "vm/segment.h"

#include <algorithm>
#include <tuple>
#include <vector>

namespace tb::mdl
{
namespace
{

double computePlaneEpsilon(const std::vector<vm::vec3d>& points)
{
  contract_pre(!points.empty());

  const auto bounds = vm::bbox3d::build(points);
  const auto size = bounds->size();
  const auto defaultEpsilon = vm::constants<double>::point_status_epsilon();
  const auto computedEpsilon =
    vm::get_max_component(size) / 10.0 * vm::constants<double>::point_status_epsilon();
  return std::max(computedEpsilon, defaultEpsilon);
}

/**
 * A half edge of a visible face and its position in the face's boundary.
 */
struct VisibleHalfEdge
{
  size_t origin;
  size_t destination;
  size_t face;
  size_t index;
};

constexpr auto compareHalfEdges = [](const auto& lhs, const auto& rhs) {
  return std::tie(lhs.origin, lhs.destination) < std::tie(rhs.origin, rhs.destination);
};

} // namespace

/**
 * A half edge of a face that is not visible from a point that is added to the polyhedron,
 * where the opposite half edge belongs to a visible face.
 */
struct Polyhedron::HorizonEdge
{
  size_t origin;
  size_t destination;
};

/**
 * The faces that are visible from a point and the half edges along which the visible
 * faces border the faces that aren't. The half edges form a loop, and each half edge's
 * destination is its predecessor's origin.
 */
struct Polyhedron::Horizon
{
  std::vector<HorizonEdge> edges;
  std::vector<size_t> visibleFaces;
};

struct Polyhedron::Cone
{
  size_t top;
  size_t firstFace;
};

void Polyhedron::addPoints(std::vector<vm::vec3d> points)
{
  if (!points.empty())
  {
    points = kdl::vec_sort_and_remove_duplicates(std::move(points));
    const auto planeEpsilon = computePlaneEpsilon(points);
    for (const auto& point : points)
    {
      addPoint(point, planeEpsilon);
    }
  }

  rebuildEdges();
  updateBounds();
}

void Polyhedron::addPoint(const vm::vec3d& position, const double planeEpsilon)
{
  if (std::ranges::any_of(m_vertices, [&](const auto& vertex) {
        return vm::distance(position, vertex) < MinEdgeLength;
      }))
  {
    return;
  }

  switch (vertexCount())
  {
  case 0:
  case 1:
    m_vertices.push_back(position);
    break;
  case 2:
    addThirdPoint(position);
    break;
  default:
    if (faceCount() == 1)
    {
      addPointToPolygon(position, planeEpsilon);
    }
    else
    {
      addPointToPolyhedron(position, planeEpsilon);
    }
    compact();
    break;
  }
}

void Polyhedron::addThirdPoint(const vm::vec3d& position)
{
  contract_pre(edge());

  const auto& v1 = m_vertices[0];
  const auto& v2 = m_vertices[1];

  if (vm::is_colinear(v1, v2, position))
  {
    if (vm::segment3d{v1, v2}.contains(position, vm::constants<double>::almost_zero()))
    {
      return;
    }

    if (vm::segment3d{position, v2}.contains(v1, vm::constants<double>::almost_zero()))
    {
      m_vertices[0] = position;
    }
    else
    {
      m_vertices[1] = position;
    }
  }
  else if (const auto plane = vm::from_points(v2, v1, position))
  {
    m_vertices.push_back(position);
    m_faces.push_back(Face{{0, 1, 2}, *plane});
  }
}

void Polyhedron::addPointToPolygon(const vm::vec3d& position, const double planeEpsilon)
{
  contract_pre(polygon());

  switch (facePointStatus(0, position, planeEpsilon))
  {
  case vm::plane_status::inside:
    addPointInPlaneOfPolygon(position, planeEpsilon);
    return;
  case vm::plane_status::above: {
    // the polygon must face away from the point to become the base of a cone
    auto& face = m_faces.front();
    std::ranges::reverse(face.vertices);
    face.plane = face.plane.flip();
    break;
  }
  case vm::plane_status::below:
    break;
  }

  // The polygon is not visible from the point, and every one of its half edges is on the
  // horizon, in reverse order.
  const auto& vertices = m_faces.front().vertices;
  auto horizonEdges = vertices
                      | kdl::views::cyclic_pairwise_transform(
                        [](const auto& origin, const auto& destination) {
                          return HorizonEdge{origin, destination};
                        })
                      | std::views::reverse | kdl::ranges::to<std::vector>();

  const auto horizon = Horizon{std::move(horizonEdges), {}};
  if (const auto cone = addCone(position, horizon))
  {
    mergeCoplanarIncidentFaces(*cone, planeEpsilon);
  }
}

void Polyhedron::addPointInPlaneOfPolygon(
  const vm::vec3d& position, const double planeEpsilon)
{
  contract_pre(polygon());

  const auto& vertices = m_faces.front().vertices;
  const auto& normal = m_faces.front().plane.normal;
  const auto count = vertices.size();

  // The status of the point relative to a plane that contains a half edge and is
  // orthogonal to the polygon. The point is outside of the polygon if it is above that
  // plane.
  const auto edgeStatus = [&](const auto origin, const auto destination) {
    const auto& originPosition = m_vertices[origin];
    const auto edgeNormal = vm::normalize(
      vm::cross(vm::normalize(m_vertices[destination] - originPosition), normal));
    return vm::plane3d{originPosition, edgeNormal}.point_status(position, planeEpsilon);
  };

  const auto statuses = vertices | kdl::views::cyclic_pairwise_transform(edgeStatus)
                        | kdl::ranges::to<std::vector>();

  auto firstVisible = std::optional<size_t>{};
  auto lastVisible = std::optional<size_t>{};
  for (size_t i = 0; i < count && !(firstVisible && lastVisible); ++i)
  {
    const auto previousStatus = statuses[vm::pred(i, count)];
    const auto currentStatus = statuses[i];
    const auto nextStatus = statuses[vm::succ(i, count)];

    if (
      currentStatus == vm::plane_status::inside
      && vm::segment3d{m_vertices[vertices[i]], m_vertices[vertices[vm::succ(i, count)]]}
           .contains(position, vm::constants<double>::almost_zero()))
    {
      // the point is on the boundary of the polygon
      return;
    }

    if (
      previousStatus == vm::plane_status::below
      && currentStatus != vm::plane_status::below)
    {
      firstVisible = i;
    }
    if (currentStatus != vm::plane_status::below && nextStatus == vm::plane_status::below)
    {
      lastVisible = i;
    }
  }

  if (!firstVisible || !lastVisible)
  {
    return;
  }

  // Replace the vertices between the visible half edges by the new vertex.
  const auto newVertex = m_vertices.size();
  m_vertices.push_back(position);

  auto newVertices = std::vector<size_t>{};
  newVertices.reserve(count + 1);
  newVertices.push_back(vertices[*firstVisible]);
  newVertices.push_back(newVertex);
  for (auto i = vm::succ(*lastVisible, count); i != *firstVisible; i = vm::succ(i, count))
  {
    newVertices.push_back(vertices[i]);
  }

  m_faces.front().vertices = std::move(newVertices);
}

void Polyhedron::addPointToPolyhedron(
  const vm::vec3d& position, const double planeEpsilon)
{
  contract_pre(polyhedron());

  const auto horizon = findHorizon(position, planeEpsilon);
  if (!horizon || horizon->edges.size() < 3)
  {
    return;
  }

  // The horizon must be a single closed loop.
  const auto& edges = horizon->edges;
  if (edges.front().destination != edges.back().origin)
  {
    return;
  }

  auto visitedVertices = std::vector<bool>(m_vertices.size(), false);
  for (const auto& edge : edges)
  {
    if (visitedVertices[edge.destination])
    {
      return;
    }
    visitedVertices[edge.destination] = true;

    if (!vm::plane_normal(
          position, m_vertices[edge.destination], m_vertices[edge.origin]))
    {
      return;
    }
  }

  if (const auto cone = addCone(position, *horizon))
  {
    mergeCoplanarIncidentFaces(*cone, planeEpsilon);
  }
}

/*
 A face is visible from the point if the point is not below its plane. Starting with the
 first visible face, this visits all visible faces that are connected to it, depth first,
 and collects the half edges of their invisible neighbours along the way.
 */
std::optional<Polyhedron::Horizon> Polyhedron::findHorizon(
  const vm::vec3d& position, const double planeEpsilon) const
{
  const auto visible =
    m_faces | std::views::transform([&](const auto& face) {
      return face.plane.point_status(position, planeEpsilon) != vm::plane_status::below;
    })
    | kdl::ranges::to<std::vector>();

  const auto initialFace = std::ranges::find(visible, true);
  if (initialFace == visible.end())
  {
    return std::nullopt;
  }

  // The opposite of a visible face's half edge belongs to another visible face, or the
  // half edge is on the horizon. So it is enough to search the visible faces, which are
  // usually only a few.
  auto visibleHalfEdges = std::vector<VisibleHalfEdge>{};
  for (size_t f = 0; f < m_faces.size(); ++f)
  {
    if (visible[f])
    {
      const auto& vertices = m_faces[f].vertices;
      for (size_t i = 0; i < vertices.size(); ++i)
      {
        visibleHalfEdges.push_back(
          VisibleHalfEdge{vertices[i], vertices[vm::succ(i, vertices.size())], f, i});
      }
    }
  }
  std::ranges::sort(visibleHalfEdges, compareHalfEdges);

  const auto findVisibleHalfEdge =
    [&](const auto origin, const auto destination) -> const VisibleHalfEdge* {
    const auto key = VisibleHalfEdge{origin, destination, 0, 0};
    const auto it = std::ranges::lower_bound(visibleHalfEdges, key, compareHalfEdges);
    return it != visibleHalfEdges.end() && it->origin == origin
               && it->destination == destination
             ? &*it
             : nullptr;
  };

  auto horizon = Horizon{};
  auto visited = std::vector<bool>(m_faces.size(), false);

  const auto visitFace =
    [&](const auto& self, const auto faceIndex, const auto start) -> bool {
    const auto& vertices = m_faces[faceIndex].vertices;
    const auto count = vertices.size();

    auto i = start;
    do
    {
      const auto origin = vertices[i];
      const auto destination = vertices[vm::succ(i, count)];
      if (const auto* opposite = findVisibleHalfEdge(destination, origin))
      {
        if (!visited[opposite->face])
        {
          visited[opposite->face] = true;
          horizon.visibleFaces.push_back(opposite->face);
          if (!self(self, opposite->face, opposite->index))
          {
            return false;
          }
        }
      }
      else
      {
        if (!horizon.edges.empty() && horizon.edges.back().origin != origin)
        {
          return false;
        }
        horizon.edges.push_back(HorizonEdge{destination, origin});
      }

      i = vm::succ(i, count);
    } while (i != start);

    return true;
  };

  const auto initialFaceIndex = size_t(std::distance(visible.begin(), initialFace));
  visited[initialFaceIndex] = true;
  horizon.visibleFaces.push_back(initialFaceIndex);
  if (!visitFace(visitFace, initialFaceIndex, 0u))
  {
    return std::nullopt;
  }

  return horizon;
}

/*
 Replaces the visible faces by a cone of triangles that connect the horizon to the new
 vertex. Nothing changes if any of the triangles is degenerate.
 */
std::optional<Polyhedron::Cone> Polyhedron::addCone(
  const vm::vec3d& position, const Horizon& horizon)
{
  auto planes = std::vector<vm::plane3d>{};
  planes.reserve(horizon.edges.size());
  for (const auto& edge : horizon.edges)
  {
    const auto plane =
      vm::from_points(m_vertices[edge.destination], position, m_vertices[edge.origin]);
    if (!plane)
    {
      return std::nullopt;
    }
    planes.push_back(*plane);
  }

  for (const auto faceIndex : horizon.visibleFaces)
  {
    m_faces[faceIndex].vertices.clear();
  }

  const auto top = m_vertices.size();
  m_vertices.push_back(position);

  const auto firstFace = m_faces.size();
  for (size_t i = 0; i < horizon.edges.size(); ++i)
  {
    const auto& edge = horizon.edges[i];
    m_faces.push_back(Face{{top, edge.destination, edge.origin}, planes[i]});
  }

  return Cone{top, firstFace};
}

/*
 Merges the coplanar faces around the top of the given cone. The faces are visited in
 the order of the cone's faces, starting with the second face and ending with the first.
 Two faces are merged by keeping the face whose plane is closer to the other face's
 vertices.

 If the top has only three incident faces, it becomes redundant when two of them are
 merged and it is removed. If the polyhedron is a tetrahedron then, it becomes a polygon
 again.

 Two faces that contain all vertices are not merged because that would leave fewer than
 four faces, and further points could not be added.

 Returns false if the top was removed.
 */
bool Polyhedron::mergeCoplanarIncidentFaces(const Cone& cone, const double planeEpsilon)
{
  const auto top = cone.top;
  auto merges = FaceMerges{};

  // Returns the face that contains the twin of the half edge that leaves the top in the
  // given face. Usually, that is one of the cone's faces.
  const auto nextIncidentFace = [&](const auto faceIndex) -> std::optional<size_t> {
    const auto& vertices = m_faces[faceIndex].vertices;
    if (const auto i = findVertex(vertices, top))
    {
      const auto origin = vertices[vm::succ(*i, vertices.size())];
      for (auto j = cone.firstFace; j < m_faces.size(); ++j)
      {
        if (findHalfEdge(m_faces[j].vertices, origin, top))
        {
          return j;
        }
      }
      return findFaceWithHalfEdge(origin, top);
    }
    return std::nullopt;
  };

  const auto containAllVertices = [&](const auto faceIndex1, const auto faceIndex2) {
    return std::ranges::all_of(m_faces, [&](const auto& face) {
      return std::ranges::all_of(face.vertices, [&](const auto vertexIndex) {
        return kdl::ranges::contains(m_faces[faceIndex1].vertices, vertexIndex)
               || kdl::ranges::contains(m_faces[faceIndex2].vertices, vertexIndex);
      });
    });
  };

  const auto mergeIfCoplanar = [&](const auto faceIndex) -> std::optional<size_t> {
    const auto next = nextIncidentFace(faceIndex);
    if (!next)
    {
      return std::nullopt;
    }

    if (coplanar(faceIndex, *next, planeEpsilon))
    {
      // Search from the end because that's where the cone's faces are.
      auto incidentFaceCount = size_t(0);
      for (auto f = m_faces.size(); f > 0 && incidentFaceCount < 4; --f)
      {
        incidentFaceCount +=
          kdl::ranges::contains(m_faces[f - 1].vertices, top) ? 1u : 0u;
      }
      const auto hasThreeIncidentFaces = incidentFaceCount == 3;
      if (hasThreeIncidentFaces && countFaces() == 4)
      {
        // Only the face that doesn't contain the top remains.
        for (auto& face : m_faces)
        {
          if (kdl::ranges::contains(face.vertices, top))
          {
            face.vertices.clear();
          }
        }
        return std::nullopt;
      }

      if (containAllVertices(faceIndex, *next))
      {
        return next;
      }

      if (
        maximumVertexDistance(*next, m_faces[faceIndex].plane)
        < maximumVertexDistance(faceIndex, m_faces[*next].plane))
      {
        mergeFaces(faceIndex, *next, merges);
      }
      else
      {
        mergeFaces(*next, faceIndex, merges);
      }

      if (hasThreeIncidentFaces)
      {
        return std::nullopt;
      }
    }

    return next;
  };

  const auto first = cone.firstFace;
  auto current = nextIncidentFace(first);
  for (size_t i = 0; current && merges.resolve(*current) != merges.resolve(first); ++i)
  {
    if (i > m_faces.size())
    {
      return false;
    }
    current = mergeIfCoplanar(merges.resolve(*current));
  }

  return current && mergeIfCoplanar(merges.resolve(first));
}

} // namespace tb::mdl
