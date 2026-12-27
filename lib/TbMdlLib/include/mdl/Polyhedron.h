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

#pragma once

#include "kd/contracts.h"
#include "kd/ranges/cyclic_adjacent_transform_view.h"

#include "vm/bbox.h"
#include "vm/constants.h"
#include "vm/plane.h"
#include "vm/ray.h"
#include "vm/segment.h"
#include "vm/util.h"
#include "vm/vec.h"

#include <cstddef>
#include <initializer_list>
#include <limits>
#include <optional>
#include <ranges>
#include <string>
#include <variant>
#include <vector>

namespace tb::mdl
{

/**
 * A convex polyhedron.
 *
 * The vertices are stored as a list of positions. Each face is a loop of indices into
 * that list, ordered counter clockwise when seen from outside, that is, from the side
 * that its plane's normal points to. The edges are derived from the faces and are rebuilt
 * whenever the polyhedron changes.
 *
 * A polyhedron can be degenerate: it can be empty, a single point, a single edge, or a
 * polygon. A polygon has a single face and no back face.
 *
 * Every operation that changes a polyhedron rebuilds its vertices, edges and faces, so
 * indices into them are only valid until the polyhedron changes. The order of the faces
 * is stable, however: clipping keeps the order of the remaining faces and appends the new
 * face.
 */
class Polyhedron
{
public:
  static constexpr auto MinEdgeLength = 0.01;

  struct Face
  {
    /**
     * The indices of this face's vertices, in counter clockwise order.
     */
    std::vector<size_t> vertices;

    vm::plane3d plane;

    /**
     * Data that the owner of this polyhedron attaches to a face, e.g. the index of the
     * corresponding brush face.
     */
    std::optional<size_t> payload = std::nullopt;
  };

  /**
   * An edge of this polyhedron. Its first face contains it as a half edge that goes from
   * its first vertex to its second vertex, and its second face contains the opposite half
   * edge. The edges of a polygon have no second face, and the edge of a polyhedron that
   * consists of only two vertices has no faces at all.
   */
  struct Edge
  {
    size_t firstVertex;
    size_t secondVertex;
    std::optional<size_t> firstFace = std::nullopt;
    std::optional<size_t> secondFace = std::nullopt;
  };

  struct FaceHit
  {
    size_t face;
    double distance;
  };

  class ClipResult
  {
  public:
    enum class FailureReason
    {
      /**
       * The polyhedron does not intersect the plane, and it is entirely below it.
       */
      Unchanged,
      /**
       * The polyhedron does not intersect the plane, and it is entirely above it.
       */
      Empty
    };

  private:
    std::variant<size_t, FailureReason> m_value;

  public:
    explicit ClipResult(size_t face);
    explicit ClipResult(FailureReason reason);

    bool unchanged() const;
    bool empty() const;
    bool success() const;

    /**
     * The index of the new face if clipping succeeded.
     */
    std::optional<size_t> face() const;
  };

private:
  std::vector<vm::vec3d> m_vertices;
  std::vector<Face> m_faces;
  std::vector<Edge> m_edges;
  vm::bbox3d m_bounds;

public: // constructors
  /**
   * Creates an empty polyhedron.
   */
  Polyhedron();

  /**
   * Creates the convex hull of the given points.
   */
  Polyhedron(std::initializer_list<vm::vec3d> positions);

  /**
   * Creates a cuboid with the given bounds.
   */
  explicit Polyhedron(const vm::bbox3d& bounds);

  /**
   * Creates the convex hull of the given points.
   */
  explicit Polyhedron(std::vector<vm::vec3d> positions);

  /**
   * Two polyhedra are equal if they have the same vertices, edges and faces, regardless
   * of their order.
   */
  bool operator==(const Polyhedron& other) const;

public: // vertices
  size_t vertexCount() const;
  const std::vector<vm::vec3d>& vertices() const;
  const vm::vec3d& vertex(size_t vertexIndex) const;

  bool hasVertex(const vm::vec3d& position, double epsilon = 0.0) const;
  bool hasAnyVertex(const std::vector<vm::vec3d>& positions, double epsilon = 0.0) const;

  /**
   * Indicates whether this polyhedron has exactly the given vertices.
   */
  bool hasAllVertices(
    const std::vector<vm::vec3d>& positions, double epsilon = 0.0) const;

  std::optional<size_t> findVertexByPosition(
    const vm::vec3d& position, double epsilon = 0.0) const;
  std::optional<size_t> findClosestVertex(
    const vm::vec3d& position,
    double maxDistance = std::numeric_limits<double>::max()) const;

  /**
   * Returns the faces that contain the given vertex.
   */
  std::vector<size_t> incidentFaces(size_t vertexIndex) const;

public: // edges
  size_t edgeCount() const;
  const std::vector<Edge>& edges() const;
  vm::segment3d edgeSegment(const Edge& edge) const;

  bool hasEdge(const vm::vec3d& pos1, const vm::vec3d& pos2, double epsilon = 0.0) const;

  std::optional<size_t> findEdgeByPositions(
    const vm::vec3d& pos1, const vm::vec3d& pos2, double epsilon = 0.0) const;

  /**
   * Finds the edge whose vertices are closest to the given positions. The distance of an
   * edge is the larger of the distances of the given positions to their closest vertex of
   * the edge.
   */
  std::optional<size_t> findClosestEdge(
    const vm::vec3d& pos1,
    const vm::vec3d& pos2,
    double maxDistance = std::numeric_limits<double>::max()) const;

public: // faces
  size_t faceCount() const;
  const std::vector<Face>& faces() const;
  const Face& face(size_t faceIndex) const;
  void setFacePayload(size_t faceIndex, std::optional<size_t> payload);

  auto faceVertices(const size_t faceIndex) const
  {
    contract_pre(faceIndex < m_faces.size());

    return m_faces[faceIndex].vertices
           | std::views::transform([this](const auto vertexIndex) -> const vm::vec3d& {
               return m_vertices[vertexIndex];
             });
  }

  /**
   * The segments of the edges of the given face, in the order of its vertices. A
   * segment's start is not necessarily the origin of the corresponding half edge.
   */
  auto faceEdgeSegments(const size_t faceIndex) const
  {
    return faceVertices(faceIndex)
           | kdl::views::cyclic_pairwise_transform(
             [](
               const auto& start, const auto& end) { return vm::segment3d{start, end}; });
  }

  vm::vec3d faceCenter(size_t faceIndex) const;

  bool faceHasVertex(
    size_t faceIndex, const vm::vec3d& position, double epsilon = 0.0) const;

  /**
   * Indicates whether the given face has the given vertices in the same cyclic order.
   */
  bool faceHasVertices(
    size_t faceIndex,
    const std::vector<vm::vec3d>& positions,
    double epsilon = 0.0) const;

  /**
   * Returns the distance of the given ray's origin to the point where it hits the given
   * face from the given side.
   */
  std::optional<double> intersectFaceWithRay(
    size_t faceIndex, const vm::ray3d& ray, vm::side side) const;

  /**
   * The position of the given point relative to the plane of the given face.
   */
  vm::plane_status facePointStatus(
    size_t faceIndex, const vm::vec3d& point, double epsilon) const;

  bool hasFace(const std::vector<vm::vec3d>& positions, double epsilon = 0.0) const;

  std::optional<size_t> findFaceByPositions(
    const std::vector<vm::vec3d>& positions, double epsilon = 0.0) const;

  /**
   * Finds the face whose vertices are closest to the given positions. The distance of a
   * face is the largest distance of its vertices to the given positions, starting at the
   * vertex closest to the first position.
   */
  std::optional<size_t> findClosestFace(
    const std::vector<vm::vec3d>& positions,
    double maxDistance = std::numeric_limits<double>::max()) const;

  /**
   * Returns the first face that the given ray hits from the front. A polygon can be hit
   * from either side.
   */
  std::optional<FaceHit> pickFace(const vm::ray3d& ray) const;

public: // shape
  const vm::bbox3d& bounds() const;

  bool empty() const;
  bool point() const;
  bool edge() const;
  bool polygon() const;
  bool polyhedron() const;
  bool closed() const;

  void clear();

public: // vertex correction and edge healing
  /**
   * Rounds the vertices to the given number of decimals if they are within the given
   * epsilon of their rounded values.
   */
  void correctVertices(
    size_t decimals = 0, double epsilon = vm::constants<double>::correct_epsilon());

  /**
   * Removes all edges shorter than the given length. Returns false if a short edge cannot
   * be removed or if this is no longer a polyhedron.
   */
  bool healEdges(double minLength = MinEdgeLength);

public: // clipping and CSG
  /**
   * Removes the part of this polyhedron that is above the given plane and closes the
   * resulting hole with a new face, which is appended to the faces.
   */
  ClipResult clip(const vm::plane3d& plane);

  /**
   * Clips this polyhedron by each of the given planes in order, like clip, and sets the
   * payload of each new face to the index of the plane that created it. This is faster
   * than clipping by each plane separately because it updates the edges and the bounds
   * only once.
   *
   * Returns false if this polyhedron becomes empty, in which case it is not clipped by
   * the remaining planes.
   */
  bool clip(const std::vector<vm::plane3d>& planes);

  std::vector<Polyhedron> subtract(const Polyhedron& subtrahend) const;

public: // queries
  bool contains(const vm::vec3d& point, double epsilon) const;
  bool contains(const Polyhedron& other) const;
  bool intersects(const Polyhedron& other) const;

public: // export
  std::string exportObj() const;

private: // convex hull
  struct HorizonEdge;
  struct Horizon;
  struct Cone;

  void addPoints(std::vector<vm::vec3d> points);
  void addPoint(const vm::vec3d& position, double planeEpsilon);
  void addThirdPoint(const vm::vec3d& position);
  void addPointToPolygon(const vm::vec3d& position, double planeEpsilon);
  void addPointInPlaneOfPolygon(const vm::vec3d& position, double planeEpsilon);
  void addPointToPolyhedron(const vm::vec3d& position, double planeEpsilon);

  std::optional<Horizon> findHorizon(
    const vm::vec3d& position, double planeEpsilon) const;
  std::optional<Cone> addCone(const vm::vec3d& position, const Horizon& horizon);
  bool mergeCoplanarIncidentFaces(const Cone& cone, double planeEpsilon);

private: // clipping
  /**
   * Clips this polyhedron like clip, but leaves its edges and bounds outdated.
   */
  ClipResult clipFacesAndVertices(const vm::plane3d& plane);

  /**
   * Removes the vertices of the given face that belong to only one other face. Returns
   * whether this is still a polyhedron.
   */
  bool removeRedundantVertices(size_t faceIndex);

private: // editing helpers, which can leave removed faces and unused vertices behind
  class FaceMerges;

  size_t countFaces() const;
  size_t countIncidentFaces(size_t vertexIndex) const;
  std::optional<size_t> findFaceWithHalfEdge(size_t origin, size_t destination) const;

  bool coplanar(size_t faceIndex1, size_t faceIndex2, double epsilon) const;
  double maximumVertexDistance(size_t faceIndex, const vm::plane3d& plane) const;

  bool mergeFaces(size_t keep, size_t remove, FaceMerges& merges);
  bool removeVertexIfRedundant(size_t vertexIndex, size_t keep, FaceMerges& merges);
  bool canRemoveEdge(size_t vertexIndex1, size_t vertexIndex2) const;
  bool removeEdge(size_t vertexToKeep, size_t vertexToRemove);

  /**
   * Erases the faces that editing removed and the vertices that no face uses anymore.
   */
  void compact();

  void rebuildEdges();
  void updateBounds();

  /**
   * Compacts this polyhedron and rebuilds its edges and bounds.
   */
  void finishEditing();
};

} // namespace tb::mdl
