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

#include "mdl/Brush.h"

#include "mdl/BrushFace.h"
#include "mdl/BrushGeometry.h"
#include "mdl/MapFormat.h"
#include "mdl/Polyhedron_Matcher.h"
#include "mdl/UvCoordSystem.h"

#include "kd/contracts.h"
#include "kd/flat_map.h"
#include "kd/flat_set.h"
#include "kd/optional_utils.h"
#include "kd/range_utils.h"
#include "kd/ranges/concat_view.h"
#include "kd/ranges/contains.h"
#include "kd/ranges/to.h"
#include "kd/reflection_impl.h"
#include "kd/result.h"
#include "kd/result_fold.h"
#include "kd/vector_utils.h"

#include "vm/mat_ext.h"
#include "vm/polygon.h"
#include "vm/ray.h"
#include "vm/segment.h"
#include "vm/util.h"

#include <algorithm>
#include <iterator>
#include <ranges>
#include <string>
#include <unordered_map>
#include <vector>

namespace tb::mdl
{

namespace
{

class CopyCallback : public BrushGeometry::CopyCallback
{
public:
  void faceWasCopied(
    const BrushFaceGeometry* original, BrushFaceGeometry* copy) const override
  {
    copy->setPayload(original->payload());
  }
};

const BrushFace* findBestMatchingFace(
  const BrushFace& face, const std::vector<const BrushFace*>& candidates)
{
  if (candidates.empty())
  {
    return nullptr;
  }

  // First, look for coplanar candidates
  const auto coplanarCandidates = candidates
                                  | std::views::filter([&](const auto* candidate) {
                                      return candidate->coplanarWith(face.boundary());
                                    })
                                  | kdl::ranges::to<std::vector>();

  if (!coplanarCandidates.empty())
  {
    // Return the largest coplanar face
    return *std::ranges::max_element(
      coplanarCandidates,
      [](const auto* lhs, const auto* rhs) { return lhs->area() < rhs->area(); });
  }

  // No coplanar faces. Return the one with the smallest "face center off reference
  // plane" distance.
  const auto faceCenterOffPlaneDist = [&](const auto* candidate) -> double {
    return vm::abs(face.boundary().point_distance(candidate->center()));
  };

  return *std::ranges::min_element(candidates, [&](const auto* lhs, const auto* rhs) {
    return faceCenterOffPlaneDist(lhs) < faceCenterOffPlaneDist(rhs);
  });
}

/**
 * Returns whether a vertex edit left a face on its old plane: the face still points the
 * same way, and each of its new vertices lies on the old plane or is one of its old
 * vertices.
 */
bool isPlaneUnchanged(
  const BrushFaceGeometry& oldGeometry, const BrushFaceGeometry& newGeometry)
{
  const auto& oldPlane = oldGeometry.plane();
  return vm::dot(newGeometry.plane().normal, oldPlane.normal) > 0.0
         && std::ranges::all_of(newGeometry.vertexPositions(), [&](const auto& position) {
              return oldPlane.point_status(position) == vm::plane_status::inside
                     || oldGeometry.hasVertexPosition(position);
            });
}

BrushGeometry removeVerticesFromGeometry(
  const BrushGeometry& geometry, const std::vector<vm::vec3d>& vertexPositions)
{
  auto points = std::vector<vm::vec3d>{};
  points.reserve(geometry.vertexCount());

  for (const auto* vertex : geometry.vertices())
  {
    const auto& position = vertex->position();
    if (!kdl::ranges::contains(vertexPositions, position))
    {
      points.push_back(position);
    }
  }

  return BrushGeometry{points};
}

BrushGeometry snappedGeometry(const BrushGeometry& geometry, const double snapToF)
{
  auto points = std::vector<vm::vec3d>{};
  points.reserve(geometry.vertexCount());

  for (const auto* vertex : geometry.vertices())
  {
    points.push_back(snapToF * vm::round(vertex->position() / snapToF));
  }

  return BrushGeometry{std::move(points)};
}

} // namespace

kdl_reflect_impl(Brush);

Brush::Brush() {}

Brush::Brush(const Brush& other)
  : m_faces{other.m_faces}
  , m_geometry{
      other.m_geometry
        ? std::make_unique<BrushGeometry>(*other.m_geometry, CopyCallback())
        : nullptr}
{
  if (m_geometry)
  {
    for (auto* faceGeometry : m_geometry->faces())
    {
      if (const auto faceIndex = faceGeometry->payload())
      {
        auto& face = m_faces[*faceIndex];
        face.setGeometry(faceGeometry);
      }
    }
  }
}

Brush::Brush(Brush&& other) noexcept = default;

Brush& Brush::operator=(const Brush& other)
{
  *this = Brush{other};
  return *this;
}

Brush& Brush::operator=(Brush&& other) noexcept = default;

Brush::~Brush() = default;

Brush::Brush(std::vector<BrushFace> faces)
  : m_faces{std::move(faces)}
{
}

Result<Brush> Brush::create(const vm::bbox3d& worldBounds, std::vector<BrushFace> faces)
{
  auto brush = Brush{std::move(faces)};
  return brush.updateGeometryFromFaces(worldBounds)
         | kdl::transform([&]() { return std::move(brush); });
}

Result<void> Brush::updateGeometryFromFaces(const vm::bbox3d& worldBounds)
{
  // First, add all faces to the brush geometry
  BrushFace::sortFaces(m_faces);

  auto geometry = std::make_unique<BrushGeometry>(worldBounds);

  for (size_t i = 0u; i < m_faces.size(); ++i)
  {
    auto& face = m_faces[i];
    const auto result = geometry->clip(face.boundary());
    if (result.success())
    {
      auto* faceGeometry = result.face();
      face.setGeometry(faceGeometry);
      faceGeometry->setPayload(i);
    }
    else if (result.empty())
    {
      return Error{"Brush is empty"};
    }
  }

  // Correct vertex positions and heal short edges
  geometry->correctVertexPositions();
  if (!geometry->healEdges())
  {
    return Error{"Brush is invalid"};
  }

  // Now collect all faces which still remain
  auto remainingFaces = std::vector<BrushFace>{};
  remainingFaces.reserve(m_faces.size());

  for (auto* faceGeometry : geometry->faces())
  {
    if (const auto faceIndex = faceGeometry->payload())
    {
      remainingFaces.push_back(std::move(m_faces[*faceIndex]));
      faceGeometry->setPayload(remainingFaces.size() - 1u);
    }
    else
    {
      return Error{"Brush is incomplete"};
    }
  }

  m_faces = std::move(remainingFaces);
  m_geometry = std::move(geometry);

  // too expensive for contract_post
  assert(checkFaceLinks());

  return kdl::void_success;
}

const vm::bbox3d& Brush::bounds() const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->bounds();
}

std::optional<size_t> Brush::findFace(const std::string& materialName) const
{
  return kdl::index_of(
    m_faces, [&](const auto& face) { return face.materialName() == materialName; });
}

std::optional<size_t> Brush::findFace(const vm::vec3d& normal) const
{
  return kdl::index_of(m_faces, [&](const auto& face) {
    return vm::is_equal(face.boundary().normal, normal, vm::Cd::almost_zero());
  });
}

std::optional<size_t> Brush::findFace(const vm::plane3d& boundary) const
{
  return kdl::index_of(m_faces, [&](const auto& face) {
    return vm::is_equal(face.boundary(), boundary, vm::Cd::almost_zero());
  });
}

std::optional<size_t> Brush::findFace(
  const vm::polygon3d& vertices, const double epsilon) const
{
  return kdl::index_of(
    m_faces, [&](const auto& face) { return face.hasVertices(vertices, epsilon); });
}

std::optional<size_t> Brush::findFace(
  const std::vector<vm::polygon3d>& candidates, const double epsilon) const
{
  for (const auto& candidate : candidates)
  {
    if (const auto faceIndex = findFace(candidate, epsilon))
    {
      return faceIndex;
    }
  }
  return std::nullopt;
}

const BrushFace& Brush::face(const size_t index) const
{
  contract_pre(index < faceCount());

  return m_faces[index];
}

BrushFace& Brush::face(const size_t index)
{
  contract_pre(index < faceCount());

  return m_faces[index];
}

size_t Brush::faceCount() const
{
  return m_faces.size();
}

const std::vector<BrushFace>& Brush::faces() const
{
  return m_faces;
}

std::vector<BrushFace>& Brush::faces()
{
  return m_faces;
}

bool Brush::closed() const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->closed();
}

bool Brush::fullySpecified() const
{
  contract_pre(m_geometry != nullptr);

  return std::ranges::all_of(m_geometry->faces(), [](const auto* face) {
    return face->payload() != std::nullopt;
  });
}

void Brush::cloneFaceAttributesFrom(const Brush& brush)
{
  for (auto& destination : m_faces)
  {
    if (const auto sourceIndex = brush.findFace(destination.boundary()))
    {
      const auto& source = brush.face(*sourceIndex);
      destination.setMaterialName(source.materialName());
      destination.setUvAttributes(source.uvAttributes()) | kdl::ignore();
      destination.setSurfaceAttributes(source.surfaceAttributes());

      if (auto snapshot = source.takeUvCoordSystemSnapshot())
      {
        destination.copyUvCoordSystemFromFace(
          *snapshot, source.uvAttributes(), source.boundary(), WrapStyle::Projection);
      }
    }
  }
}

void Brush::cloneFaceAttributesFrom(const std::vector<const Brush*>& brushes)
{
  auto candidates = std::vector<const BrushFace*>{};
  for (const auto* candidateBrush : brushes)
  {
    for (const auto& candidateFace : candidateBrush->faces())
    {
      candidates.push_back(&candidateFace);
    }
  }

  for (auto& face : m_faces)
  {
    if (const auto* bestMatch = findBestMatchingFace(face, candidates))
    {
      face.setMaterialName(bestMatch->materialName());
      face.setUvAttributes(bestMatch->uvAttributes()) | kdl::ignore();
      face.setSurfaceAttributes(bestMatch->surfaceAttributes());

      if (auto snapshot = bestMatch->takeUvCoordSystemSnapshot())
      {
        face.copyUvCoordSystemFromFace(
          *snapshot, bestMatch->uvAttributes(), face.boundary(), WrapStyle::Projection);
      }
    }
  }
}

void Brush::cloneInvertedFaceAttributesFrom(const Brush& brush)
{
  for (auto& destination : m_faces)
  {
    if (const auto sourceIndex = brush.findFace(destination.boundary().flip()))
    {
      const auto& source = brush.face(*sourceIndex);
      // Todo: invert the face attributes?
      destination.setMaterialName(source.materialName());
      destination.setUvAttributes(source.uvAttributes()) | kdl::ignore();
      destination.setSurfaceAttributes(source.surfaceAttributes());

      if (auto snapshot = source.takeUvCoordSystemSnapshot())
      {
        destination.copyUvCoordSystemFromFace(
          *snapshot,
          source.uvAttributes(),
          destination.boundary(),
          WrapStyle::Projection);
      }
    }
  }
}

Result<void> Brush::clip(const vm::bbox3d& worldBounds, BrushFace face)
{
  m_faces.push_back(std::move(face));
  return updateGeometryFromFaces(worldBounds);
}

Result<void> Brush::moveBoundary(
  const vm::bbox3d& worldBounds,
  const size_t faceIndex,
  const vm::vec3d& delta,
  const bool lockMaterial)
{
  contract_pre(faceIndex < faceCount());

  return m_faces[faceIndex].transform(vm::translation_matrix(delta), lockMaterial)
         | kdl::and_then([&]() { return updateGeometryFromFaces(worldBounds); });
}

Result<void> Brush::expand(
  const vm::bbox3d& worldBounds, const double delta, const bool lockMaterial)
{
  for (auto& face : m_faces)
  {
    const auto moveAmount = face.boundary().normal * delta;
    if (!face.transform(vm::translation_matrix(moveAmount), lockMaterial))
    {
      return Error{"Brush has invalid face"};
    }
  }

  return updateGeometryFromFaces(worldBounds);
}

size_t Brush::vertexCount() const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->vertexCount();
}

const Brush::VertexList& Brush::vertices() const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->vertices();
}

const std::vector<vm::vec3d> Brush::vertexPositions() const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->vertexPositions();
}

bool Brush::hasVertex(const vm::vec3d& position, const double epsilon) const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->findVertexByPosition(position, epsilon) != nullptr;
}

vm::vec3d Brush::findClosestVertexPosition(const vm::vec3d& position) const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->findClosestVertex(position)->position();
}

std::vector<vm::vec3d> Brush::findClosestVertexPositions(
  const std::vector<vm::vec3d>& positions) const
{
  contract_pre(m_geometry != nullptr);

  auto result = std::vector<vm::vec3d>{};
  result.reserve(positions.size());

  for (const auto& position : positions)
  {
    if (
      const auto* newVertex = m_geometry->findClosestVertex(position, CloseVertexEpsilon))
    {
      result.push_back(newVertex->position());
    }
  }

  return result;
}

std::vector<vm::segment3d> Brush::findClosestEdgePositions(
  const std::vector<vm::segment3d>& positions) const
{
  contract_pre(m_geometry != nullptr);

  auto result = std::vector<vm::segment3d>{};
  result.reserve(positions.size());

  for (const auto& edgePosition : positions)
  {
    if (
      const auto* newEdge = m_geometry->findClosestEdge(
        edgePosition.start(), edgePosition.end(), CloseVertexEpsilon))
    {
      result.emplace_back(
        newEdge->firstVertex()->position(), newEdge->secondVertex()->position());
    }
  }

  return result;
}

std::vector<vm::polygon3d> Brush::findClosestFacePositions(
  const std::vector<vm::polygon3d>& positions) const
{
  contract_pre(m_geometry != nullptr);

  auto result = std::vector<vm::polygon3d>{};
  result.reserve(positions.size());

  for (const auto& facePosition : positions)
  {
    if (
      const auto* newFace =
        m_geometry->findClosestFace(facePosition.vertices(), CloseVertexEpsilon))
    {
      result.emplace_back(newFace->vertexPositions());
    }
  }

  return result;
}

bool Brush::hasEdge(const vm::segment3d& edge, const double epsilon) const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->findEdgeByPositions(edge.start(), edge.end(), epsilon) != nullptr;
}

bool Brush::hasFace(const vm::polygon3d& face, const double epsilon) const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->hasFace(face.vertices(), epsilon);
}

size_t Brush::edgeCount() const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->edgeCount();
}

const Brush::EdgeList& Brush::edges() const
{
  contract_pre(m_geometry != nullptr);

  return m_geometry->edges();
}

bool Brush::containsPoint(const vm::vec3d& point) const
{
  if (!bounds().contains(point))
  {
    return false;
  }

  return std::ranges::none_of(m_faces, [&](const auto& face) {
    return face.boundary().point_status(point) == vm::plane_status::above;
  });
}

std::vector<const BrushFace*> Brush::incidentFaces(const BrushVertex* vertex) const
{
  auto result = std::vector<const BrushFace*>{};
  result.reserve(m_faces.size());

  auto* first = vertex->leaving();
  auto* current = first;
  do
  {
    if (const auto faceIndex = current->face()->payload())
    {
      result.push_back(&m_faces[*faceIndex]);
    }
    current = current->nextIncident();
  } while (current != first);

  return result;
}

bool Brush::canTransformVertices(
  const vm::bbox3d& worldBounds,
  const std::vector<vm::vec3d>& vertices,
  const vm::mat4x4d& transform) const
{
  return doCanTransformVertices(worldBounds, vertices, transform, true).success;
}

Result<void> Brush::transformVertices(
  const vm::bbox3d& worldBounds,
  const std::vector<vm::vec3d>& vertexPositions,
  const vm::mat4x4d& transform,
  const bool uvLock)
{
  return doTransformVertices(worldBounds, vertexPositions, transform, uvLock);
}

bool Brush::canAddVertex(const vm::bbox3d& worldBounds, const vm::vec3d& position) const
{
  contract_pre(m_geometry != nullptr);

  if (!worldBounds.contains(position))
  {
    return false;
  }

  auto newGeometry = BrushGeometry{
    kdl::views::concat(m_geometry->vertexPositions(), std::vector<vm::vec3d>{position})
    | kdl::ranges::to<std::vector>()};

  return newGeometry.hasVertex(position);
}

Result<void> Brush::addVertex(const vm::bbox3d& worldBounds, const vm::vec3d& position)
{
  auto newGeometry = BrushGeometry{
    kdl::views::concat(m_geometry->vertexPositions(), std::vector<vm::vec3d>{position})
    | kdl::ranges::to<std::vector>()};

  const auto matcher = PolyhedronMatcher<BrushGeometry>{*m_geometry, newGeometry};
  return updateFacesFromGeometry(worldBounds, matcher, newGeometry)
         | kdl::and_then([&]() -> Result<void> {
             if (!hasVertex(position, CloseVertexEpsilon))
             {
               return Error{"Brush does not contain the added vertex"};
             }
             return kdl::void_success;
           });
}

bool Brush::canRemoveVertices(
  const vm::bbox3d& /* worldBounds */,
  const std::vector<vm::vec3d>& vertexPositions) const
{
  contract_pre(m_geometry != nullptr);
  contract_pre(!vertexPositions.empty());

  return removeVerticesFromGeometry(*m_geometry, vertexPositions).polyhedron();
}

Result<void> Brush::removeVertices(
  const vm::bbox3d& worldBounds, const std::vector<vm::vec3d>& vertexPositions)
{
  contract_pre(m_geometry != nullptr);
  contract_pre(!vertexPositions.empty());
  contract_pre(canRemoveVertices(worldBounds, vertexPositions));

  const auto newGeometry = removeVerticesFromGeometry(*m_geometry, vertexPositions);
  const auto matcher = PolyhedronMatcher<BrushGeometry>{*m_geometry, newGeometry};

  return updateFacesFromGeometry(worldBounds, matcher, newGeometry);
}

bool Brush::canSnapVertices(
  const vm::bbox3d& /* worldBounds */, const double snapToF) const
{
  contract_pre(m_geometry != nullptr);

  return snappedGeometry(*m_geometry, snapToF).polyhedron();
}

Result<void> Brush::snapVertices(
  const vm::bbox3d& worldBounds, const double snapToF, const bool uvLock)
{
  contract_pre(m_geometry != nullptr);

  const auto newGeometry = snappedGeometry(*m_geometry, snapToF);

  auto vertexMapping = kdl::flat_map<vm::vec3d, vm::vec3d>{};
  for (const auto* vertex : m_geometry->vertices())
  {
    const auto& origin = vertex->position();
    if (const auto destination = snapToF * round(origin / snapToF);
        newGeometry.hasVertex(destination))
    {
      vertexMapping.emplace(origin, destination);
    }
  }

  const auto matcher =
    PolyhedronMatcher<BrushGeometry>{*m_geometry, newGeometry, vertexMapping};

  return updateFacesFromGeometry(worldBounds, matcher, newGeometry, uvLock);
}

bool Brush::canTransformEdges(
  const vm::bbox3d& worldBounds,
  const std::vector<vm::segment3d>& edgePositions,
  const vm::mat4x4d& transform) const
{
  contract_pre(m_geometry != nullptr);
  contract_pre(!edgePositions.empty());

  auto vertexPositions = std::vector<vm::vec3d>{};
  vm::segment3d::get_vertices(
    std::begin(edgePositions),
    std::end(edgePositions),
    std::back_inserter(vertexPositions));
  const auto result =
    doCanTransformVertices(worldBounds, vertexPositions, transform, false);

  if (!result.success)
  {
    return false;
  }

  return std::ranges::all_of(edgePositions, [&](const auto& edge) {
    return result.geometry->hasEdge(transform * edge.start(), transform * edge.end());
  });
}

Result<void> Brush::transformEdges(
  const vm::bbox3d& worldBounds,
  const std::vector<vm::segment3d>& edgePositions,
  const vm::mat4x4d& transform,
  const bool uvLock)
{
  // too expensive for contract_pre
  assert(canTransformEdges(worldBounds, edgePositions, transform));

  auto vertexPositions = std::vector<vm::vec3d>{};
  vm::segment3d::get_vertices(
    std::begin(edgePositions),
    std::end(edgePositions),
    std::back_inserter(vertexPositions));
  return doTransformVertices(worldBounds, vertexPositions, transform, uvLock);
}

bool Brush::canTransformFaces(
  const vm::bbox3d& worldBounds,
  const std::vector<vm::polygon3d>& facePositions,
  const vm::mat4x4d& transform) const
{
  contract_pre(m_geometry != nullptr);
  contract_pre(!facePositions.empty());

  auto vertexPositions = std::vector<vm::vec3d>{};
  vm::polygon3d::get_vertices(
    std::begin(facePositions),
    std::end(facePositions),
    std::back_inserter(vertexPositions));
  const auto result =
    doCanTransformVertices(worldBounds, vertexPositions, transform, false);

  if (!result.success)
  {
    return false;
  }

  return std::ranges::all_of(facePositions, [&](const auto& face) {
    return result.geometry->hasFace(transform * face.vertices());
  });
}

Result<void> Brush::transformFaces(
  const vm::bbox3d& worldBounds,
  const std::vector<vm::polygon3d>& facePositions,
  const vm::mat4x4d& transform,
  const bool uvLock)
{
  // too expensive for contract_pre
  assert(canTransformFaces(worldBounds, facePositions, transform));

  auto vertexPositions = std::vector<vm::vec3d>{};
  vm::polygon3d::get_vertices(
    std::begin(facePositions),
    std::end(facePositions),
    std::back_inserter(vertexPositions));
  return doTransformVertices(worldBounds, vertexPositions, transform, uvLock);
}

Brush::CanTransformVerticesResult::CanTransformVerticesResult(
  const bool s, BrushGeometry&& g)
  : success{s}
  , geometry{std::make_unique<BrushGeometry>(std::move(g))}
{
}

Brush::CanTransformVerticesResult Brush::CanTransformVerticesResult::reject()
{
  return {false, BrushGeometry{}};
}

Brush::CanTransformVerticesResult Brush::CanTransformVerticesResult::accept(
  BrushGeometry&& result)
{
  return {true, std::move(result)};
}

/*
 We determine whether a transform is valid by considering the vertices being transformed
 and the vertices remaining at their positions as polyhedra. Depending on whether or not
 they really are polyhedra, polygons, edges, points, or empty, we have to consider the
 following cases.

 REMAINING  || Empty   | Point  | Edge   | Polygon | Polyhedron
 ===========||=========|========|========|=========|============
 MOVING     ||         |        |        |         |
 -----------||---------|--------|--------|---------|------------
 Empty      || n/a     | n/a    | n/a    | n/a     | no
 -----------||---------|--------|--------|---------|------------
 Point      || n/a     | n/a    | n/a    | ok      | check
 -----------||---------|--------|--------|---------|------------
 Edge       || n/a     | n/a    | ok     | check   | check
 -----------||---------|--------|--------|---------|------------
 Polygon    || n/a     | invert | invert | check   | check
 -----------||---------|--------|--------|---------|------------
 Polyhedron || ok      | invert | invert | invert  | check

 - n/a: This case can never occur.
 - ok: This case is always allowed unless the brush becomes invalid.
 - no: This case is always forbidden.
 - invert: This case is handled by swapping the remaining and the moving fragments and
   inverting the delta. This takes us from a cell at (column, row) to the cell at (row,
   column).
 - check: Check whether any of the moved vertices would travel through the remaining
   fragment, or vice versa if inverted case. Also check whether the brush would become
   invalid, i.e., not a polyhedron.

 If `allowVertexRemoval` is true, vertices can be moved inside a remaining polyhedron.

 */
Brush::CanTransformVerticesResult Brush::doCanTransformVertices(
  const vm::bbox3d& worldBounds,
  const std::vector<vm::vec3d>& vertexPositions,
  vm::mat4x4d transform,
  const bool allowVertexRemoval) const
{
  // Should never occur, takes care of the first row.
  if (
    vertexPositions.empty()
    || vm::is_equal(transform, vm::mat4x4d::identity(), vm::Cd::almost_zero()))
  {
    return CanTransformVerticesResult::reject();
  }

  const auto vertexSet =
    kdl::flat_set<vm::vec3d>{std::begin(vertexPositions), std::end(vertexPositions)};

  auto remainingPoints = std::vector<vm::vec3d>{};
  remainingPoints.reserve(vertexCount());

  auto transformedPoints = std::vector<vm::vec3d>{};
  transformedPoints.reserve(vertexCount());

  auto resultPoints = std::vector<vm::vec3d>{};
  resultPoints.reserve(vertexCount());

  for (const auto* vertex : m_geometry->vertices())
  {
    const auto& position = vertex->position();
    if (!vertexSet.count(position))
    {
      // the vertex is not transformed
      remainingPoints.push_back(position);
      resultPoints.push_back(position);
    }
    else
    {
      // the vertex is transformed
      transformedPoints.push_back(position);
      resultPoints.push_back(transform * position);
    }
  }

  auto remaining = BrushGeometry{remainingPoints};
  auto transformed = BrushGeometry{transformedPoints};
  auto result = BrushGeometry{resultPoints};

  // Will the result go out of world bounds?
  if (!worldBounds.contains(result.bounds()))
  {
    return CanTransformVerticesResult::reject();
  }

  // Special case, takes care of the first column.
  if (transformed.vertexCount() == vertexCount())
  {
    return CanTransformVerticesResult::accept(std::move(result));
  }

  // Will vertices be removed?
  if (!allowVertexRemoval)
  {
    // All moving vertices must still be present in the result
    if (!std::ranges::all_of(transformed.vertexPositions(), [&](const auto& vertex) {
          return result.hasVertex(transform * vertex);
        }))
    {
      return CanTransformVerticesResult::reject();
    }
  }

  // Will the brush become invalid?
  if (!result.polyhedron())
  {
    return CanTransformVerticesResult::reject();
  }

  // One of the remaining two ok cases?
  if (
    (transformed.point() && remaining.polygon())
    || (transformed.edge() && remaining.edge()))
  {
    return CanTransformVerticesResult::accept(std::move(result));
  }

  // Invert if necessary.
  if (
    remaining.point() || remaining.edge()
    || (remaining.polygon() && transformed.polyhedron()))
  {
    const auto inverted = vm::invert(transform);
    if (!inverted)
    {
      return CanTransformVerticesResult::reject();
    }

    using std::swap;
    swap(remaining, transformed);
    transform = *inverted;
  }

  // Now check if any of the moving vertices would travel through the remaining fragment
  // and out the other side.
  for (const auto* vertex : transformed.vertices())
  {
    const auto& oldPos = vertex->position();
    const auto newPos = transform * oldPos;

    for (const auto* face : remaining.faces())
    {
      if (
        face->pointStatus(oldPos, vm::constants<double>::point_status_epsilon())
          == vm::plane_status::below
        && face->pointStatus(newPos, vm::constants<double>::point_status_epsilon())
             == vm::plane_status::above)
      {
        const auto ray = vm::ray3d{oldPos, normalize(newPos - oldPos)};
        if (face->intersectWithRay(ray, vm::side::back))
        {
          return CanTransformVerticesResult::reject();
        }
      }
    }
  }

  return CanTransformVerticesResult::accept(std::move(result));
}

Result<void> Brush::doTransformVertices(
  const vm::bbox3d& worldBounds,
  const std::vector<vm::vec3d>& vertexPositions,
  const vm::mat4x4d& transform,
  const bool uvLock)
{
  contract_pre(m_geometry != nullptr);
  contract_pre(!vertexPositions.empty());

  // too expensive for contract_pre
  assert(canTransformVertices(worldBounds, vertexPositions, transform));

  auto newVertices = std::vector<vm::vec3d>{};
  newVertices.reserve(vertexCount());

  for (const auto* vertex : m_geometry->vertices())
  {
    const auto& position = vertex->position();
    if (kdl::ranges::contains(vertexPositions, position))
    {
      newVertices.push_back(transform * position);
    }
    else
    {
      newVertices.push_back(position);
    }
  }

  auto newGeometry = BrushGeometry{newVertices};

  auto vertexMapping = kdl::flat_map<vm::vec3d, vm::vec3d>{};
  for (auto* oldVertex : m_geometry->vertices())
  {
    const auto& oldPosition = oldVertex->position();
    const auto transformed = kdl::ranges::contains(vertexPositions, oldPosition);
    const auto newPosition = transformed ? transform * oldPosition : oldPosition;
    const auto* newVertex =
      newGeometry.findClosestVertex(newPosition, CloseVertexEpsilon);
    if (newVertex != nullptr)
    {
      vertexMapping.insert(std::make_pair(oldPosition, newVertex->position()));
    }
  }

  const auto matcher =
    PolyhedronMatcher<BrushGeometry>{*m_geometry, newGeometry, vertexMapping};
  return updateFacesFromGeometry(worldBounds, matcher, newGeometry, uvLock);
}

std::optional<vm::mat4x4d> Brush::findTransformForUvLock(
  const PolyhedronMatcher<BrushGeometry>& matcher,
  BrushFaceGeometry* left,
  BrushFaceGeometry* right)
{
  auto unmovedVerts = std::vector<vm::vec3d>{};
  auto movedVerts = std::vector<std::pair<vm::vec3d, vm::vec3d>>{};

  matcher.visitMatchingVertexPairs(
    left, right, [&](BrushVertex* leftVertex, BrushVertex* rightVertex) {
      const auto leftPosition = leftVertex->position();
      const auto rightPosition = rightVertex->position();

      if (vm::is_equal(leftPosition, rightPosition, vm::constants<double>::almost_zero()))
      {
        unmovedVerts.push_back(leftPosition);
      }
      else
      {
        movedVerts.emplace_back(leftPosition, rightPosition);
      }
    });

  // If 3 or more are unmoving, give up.
  // (Picture a square with one corner being moved, we can't possibly lock the UV's of
  // all 4 corners.)
  if (unmovedVerts.size() >= 3)
  {
    return std::nullopt;
  }

  auto referenceVerts = std::vector<std::pair<vm::vec3d, vm::vec3d>>{};

  // Use unmoving, then moving
  for (const auto& unmovedVert : unmovedVerts)
  {
    referenceVerts.emplace_back(unmovedVert, unmovedVert);
  }
  // TODO: When there are multiple choices of moving verts (unmovedVerts.size() +
  // movedVerts.size() > 3) we should sort them somehow. This can be seen if you select
  // and move 3/5 verts of a pentagon; which of the 3 moving verts currently gets UV
  // lock is arbitrary.
  kdl::vec_append(referenceVerts, movedVerts);

  if (referenceVerts.size() < 3)
  {
    // Can't create a transform as there are not enough verts
    return std::nullopt;
  }

  const auto M = vm::points_transformation_matrix(
    referenceVerts[0].first,
    referenceVerts[1].first,
    referenceVerts[2].first,
    referenceVerts[0].second,
    referenceVerts[1].second,
    referenceVerts[2].second);

  if (!(M == M))
  {
    // Transform contains nan
    return std::nullopt;
  }

  return M;
}

void Brush::applyUvLock(
  const PolyhedronMatcher<BrushGeometry>& matcher,
  const BrushFace& leftFace,
  BrushFace& rightFace)
{
  if (
    const auto M =
      findTransformForUvLock(matcher, leftFace.geometry(), rightFace.geometry()))
  {

    // We want to re-set the alignment of `rightFace` using the alignment from M *
    // leftFace. We don't want to disturb the actual geometry of `rightFace` which is
    // already finalized. So the idea is, clone `leftFace`, transform it by M with the
    // material alignment locked, then copy the UV attributes from the transformed clone
    // (which should have an identical plane to `rightFace` within FP error) to
    // `rightFace`.
    auto leftClone = BrushFace{leftFace};
    leftClone.transform(*M, true) | kdl::transform([&]() {
      const auto snapshot = leftClone.takeUvCoordSystemSnapshot();
      rightFace.setUvAttributes(leftClone.uvAttributes()) | kdl::ignore();
      rightFace.setSurfaceAttributes(leftClone.surfaceAttributes());
      if (snapshot)
      {
        // Note, the wrap style doesn't matter because the source and destination faces
        // should have the same plane
        rightFace.copyUvCoordSystemFromFace(
          *snapshot, leftClone.uvAttributes(), leftClone.boundary(), WrapStyle::Rotation);
      }
      rightFace.resetUvCoordSystemCache();
    }) | kdl::transform_error([](auto) {
      // do nothing
    });
  }
}

Result<void> Brush::updateFacesFromGeometry(
  const vm::bbox3d& worldBounds,
  const PolyhedronMatcher<BrushGeometry>& matcher,
  const BrushGeometry& newGeometry,
  const bool uvLock)
{
  auto newFaces = std::vector<BrushFace>{};
  newFaces.reserve(newGeometry.faces().size());

  auto error = std::optional<Error>{};
  matcher.processRightFaces([&](BrushFaceGeometry* left, BrushFaceGeometry* right) {
    if (const auto leftFaceIndex = left->payload())
    {
      const auto& leftFace = m_faces[*leftFaceIndex];
      auto& rightFace = newFaces.emplace_back(leftFace);

      rightFace.setGeometry(right);

      // If the face's plane is unchanged, keep its plane points. UV lock still applies
      // because vertices may have moved within the plane.
      auto pointsUpdated = isPlaneUnchanged(*left, *right)
                             ? Result<void>{kdl::void_success}
                             : rightFace.updatePointsFromVertices();

      std::move(pointsUpdated) | kdl::transform([&]() {
        if (uvLock)
        {
          applyUvLock(matcher, leftFace, rightFace);
        }
      }) | kdl::transform_error([&](auto e) {
        if (!error)
        {
          error = std::move(e);
        }
      });
    }
  });

  if (error)
  {
    return *error;
  }

  m_faces = std::move(newFaces);
  return updateGeometryFromFaces(worldBounds);
}

std::vector<Result<Brush>> Brush::subtract(
  const MapFormat mapFormat,
  const vm::bbox3d& worldBounds,
  const std::string& defaultMaterialName,
  const std::vector<const Brush*>& subtrahends) const
{
  auto result = std::vector<BrushGeometry>{*m_geometry};

  for (const auto* subtrahend : subtrahends)
  {
    auto nextResults = std::vector<BrushGeometry>{};

    for (const BrushGeometry& fragment : result)
    {
      auto subFragments = fragment.subtract(*subtrahend->m_geometry);
      kdl::vec_append(nextResults, std::move(subFragments));
    }

    result = std::move(nextResults);
  }

  return result | std::views::transform([&](const auto& geometry) {
           return createBrush(
             mapFormat, worldBounds, defaultMaterialName, geometry, subtrahends);
         })
         | kdl::ranges::to<std::vector>();
}

std::vector<Result<Brush>> Brush::subtract(
  const MapFormat mapFormat,
  const vm::bbox3d& worldBounds,
  const std::string& defaultMaterialName,
  const Brush& subtrahend) const
{
  return subtract(
    mapFormat, worldBounds, defaultMaterialName, std::vector<const Brush*>{&subtrahend});
}

Result<void> Brush::intersect(const vm::bbox3d& worldBounds, const Brush& brush)
{
  kdl::vec_append(m_faces, brush.faces());
  return updateGeometryFromFaces(worldBounds);
}

Result<void> Brush::transform(
  const vm::bbox3d& worldBounds,
  const vm::mat4x4d& transformation,
  const bool lockMaterials)
{
  for (auto& face : m_faces)
  {
    if (!face.transform(transformation, lockMaterials))
    {
      return Error{"Brush has invalid face"};
    }
  }

  return updateGeometryFromFaces(worldBounds);
}

bool Brush::contains(const vm::bbox3d& bounds) const
{
  if (!this->bounds().contains(bounds))
  {
    return false;
  }

  for (const auto& vertex : bounds.vertices())
  {
    if (!containsPoint(vertex))
    {
      return false;
    }
  }

  return true;
}

bool Brush::contains(const Brush& brush) const
{
  return m_geometry->contains(*brush.m_geometry);
}

bool Brush::intersects(const vm::bbox3d& bounds) const
{
  return this->bounds().intersects(bounds);
}

bool Brush::intersects(const Brush& brush) const
{
  return m_geometry->intersects(*brush.m_geometry);
}

Result<Brush> Brush::createBrush(
  const MapFormat mapFormat,
  const vm::bbox3d& worldBounds,
  const std::string& defaultMaterialName,
  const BrushGeometry& geometry,
  const std::vector<const Brush*>& subtrahends) const
{
  const auto sourceBrushes = kdl::views::concat(std::views::single(this), subtrahends)
                             | kdl::ranges::to<std::vector>();

  const auto planePoints = [&](const auto* face) {
    if (const auto points = findPointsOnPlane(face->plane(), sourceBrushes))
    {
      return *points;
    }

    const auto* h1 = face->boundary().front();
    const auto* h0 = h1->next();
    const auto* h2 = h0->next();

    return BrushFace::Points{
      h0->origin()->position(),
      h1->origin()->position(),
      h2->origin()->position(),
    };
  };

  return geometry.faces() | std::views::transform([&](const auto* face) {
           const auto points = planePoints(face);

           return BrushFace::create(
             points[0],
             points[1],
             points[2],
             defaultMaterialName,
             UvAttributes{},
             SurfaceAttributes{},
             mapFormat);
         })
         | kdl::fold | kdl::and_then([&](std::vector<BrushFace>&& faces) {
             return Brush::create(worldBounds, std::move(faces));
           })
         | kdl::transform([&](Brush&& brush) {
             brush.cloneFaceAttributesFrom(*this);
             for (const auto* subtrahend : subtrahends)
             {
               brush.cloneFaceAttributesFrom(*subtrahend);
               brush.cloneInvertedFaceAttributesFrom(*subtrahend);
             }
             return std::move(brush);
           });
}

Result<Brush> Brush::convertToParaxial() const
{
  auto result = Brush{*this};
  return result.m_faces
         | std::views::transform([](auto& face) { return face.convertToParaxial(); })
         | kdl::fold | kdl::transform([&]() { return std::move(result); });
}

Result<Brush> Brush::convertToParallel() const
{
  auto result = Brush{*this};
  return result.m_faces
         | std::views::transform([](auto& face) { return face.convertToParallel(); })
         | kdl::fold | kdl::transform([&]() { return std::move(result); });
}

bool Brush::checkFaceLinks() const
{
  if (faceCount() != m_geometry->faceCount())
  {
    return false;
  }

  const auto findFaceGeometry = [&](const BrushFaceGeometry* g) {
    return kdl::ranges::contains(m_geometry->faces(), g);
  };

  for (const auto* faceGeometry : m_geometry->faces())
  {
    if (const auto faceIndex = faceGeometry->payload())
    {
      if (*faceIndex >= m_faces.size())
      {
        return false;
      }
    }
    else
    {
      return false;
    }
  }

  auto faceGeometries = kdl::flat_set<const BrushFaceGeometry*>{};
  for (const auto& face : m_faces)
  {
    const auto* faceGeometry = face.geometry();
    if (faceGeometry == nullptr)
    {
      return false;
    }
    if (!findFaceGeometry(faceGeometry))
    {
      return false;
    }
    if (const auto faceIndex = faceGeometry->payload())
    {
      if (*faceIndex >= m_faces.size())
      {
        return false;
      }
      if (&m_faces[*faceIndex] != &face)
      {
        return false;
      }
    }
    else
    {
      return false;
    }
    if (!faceGeometries.insert(faceGeometry).second)
    {
      return false;
    }
  }

  return true;
}

bool operator==(const Brush& lhs, const Brush& rhs)
{
  return lhs.faces() == rhs.faces();
}

bool operator!=(const Brush& lhs, const Brush& rhs)
{
  return !(lhs == rhs);
}

std::optional<std::array<vm::vec3d, 3>> findPointsOnPlane(
  const vm::plane3d& plane, const std::vector<const Brush*>& brushes)
{
  const auto findPoints = [&](const auto& p) -> std::optional<std::array<vm::vec3d, 3>> {
    for (const auto* brush : brushes)
    {
      if (const auto faceIndex = brush->findFace(p))
      {
        return brush->face(*faceIndex).points();
      }
    }

    return std::nullopt;
  };

  return findPoints(plane) | kdl::optional_or_else([&]() {
           return findPoints(plane.flip())
                  | kdl::optional_transform([](const auto& points) {
                      return BrushFace::Points{points[0], points[2], points[1]};
                    });
         });
}

} // namespace tb::mdl
