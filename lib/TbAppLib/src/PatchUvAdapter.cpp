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

#include "ui/PatchUvAdapter.h"

#include "base/PreferenceManager.h"
#include "gl/Material.h"
#include "gl/PrimType.h"
#include "gl/Texture.h"
#include "gl/VertexArray.h"
#include "gl/VertexType.h"
#include "mdl/BezierPatch.h"
#include "mdl/Map_Patches.h"
#include "mdl/PatchNode.h"
#include "mdl/Selection.h"
#include "prefs/Preferences.h"
#include "render/EdgeRenderer.h"
#include "render/PointHandleRenderer.h"
#include "render/RenderBatch.h"
#include "ui/PatchUvControlPointTool.h"
#include "ui/PatchUvLassoTool.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"
#include "kd/ranges/to.h"
#include "kd/vector_utils.h"

#include "vm/bbox.h"
#include "vm/intersection.h"
#include "vm/mat.h"
#include "vm/mat_ext.h"
#include "vm/ray.h"
#include "vm/scalar.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <ranges>
#include <utility>
#include <vector>

namespace tb::ui
{
namespace
{

vm::vec2d textureSize(const gl::Material* material)
{
  const auto* texture = gl::getTexture(material);
  return texture ? vm::vec2d{texture->sizef()} : vm::vec2d{64, 64};
}

kdl::flat_set<size_t> getAllControlPoints(const PatchUvAdapter& adapter)
{
  return std::views::iota(size_t(0), adapter.patchNode()->patch().controlPoints().size())
         | kdl::ranges::to<kdl::flat_set>();
}

vm::bbox2d getBoundsToTransform(const PatchUvAdapter& adapter)
{
  const auto vertices = adapter.vertices();
  return *vm::bbox2d::build(
    adapter.controlPointsToTransform()
    | std::views::transform([&](const auto index) { return vertices[index].xy(); }));
}

/**
 * Returns the vectors between neighboring control points if both are to be transformed.
 */
std::vector<vm::vec2d> getEdgeVectors(const PatchUvAdapter& adapter)
{
  const auto vertices = adapter.vertices();
  const auto indices = adapter.controlPointsToTransform();
  const auto columnCount = adapter.patchNode()->patch().pointColumnCount();

  auto result = std::vector<vm::vec2d>{};
  const auto addEdge = [&](const auto index, const auto neighbor) {
    if (indices.contains(neighbor))
    {
      const auto vector = (vertices[neighbor] - vertices[index]).xy();
      if (!vm::is_zero(vector, vm::Cd::almost_zero()))
      {
        result.push_back(vector);
      }
    }
  };

  for (const auto index : indices)
  {
    if ((index + 1) % columnCount != 0)
    {
      addEdge(index, index + 1);
    }
    addEdge(index, index + columnCount);
  }
  return result;
}

double measureAngle(const vm::vec2d& vector)
{
  return vm::to_degrees(std::atan2(vector.y(), vector.x()));
}

/**
 * Transforms the given control points in texel coordinates.
 */
void transformControlPoints(
  mdl::Map& map,
  const PatchUvAdapter& adapter,
  const kdl::flat_set<size_t>& indices,
  const vm::mat4x4d& transform)
{
  const auto size = textureSize(adapter.material());
  const auto uvToTexels = vm::scaling_matrix(vm::vec3d{size, 1});
  const auto texelsToUv =
    vm::scaling_matrix(vm::vec3d{1.0 / size.x(), 1.0 / size.y(), 1});

  mdl::transformControlPointUvs(map, indices, texelsToUv * transform * uvToTexels);
}

/**
 * Moves the given control points and returns the applied delta.
 */
vm::vec2f translateControlPoints(
  mdl::Map& map,
  const UvViewState& state,
  const PatchUvAdapter& adapter,
  const kdl::flat_set<size_t>& indices,
  const vm::vec2d& delta,
  const bool snap)
{
  const auto vertices = adapter.vertices();
  const auto points =
    indices
    | std::views::transform([&](const auto index) { return vertices[index].xy(); })
    | kdl::ranges::to<std::vector>();
  const auto newDelta = snap ? snapDeltaToUvGrid(state, adapter, points, delta) : delta;

  if (newDelta != vm::vec2d{0, 0})
  {
    transformControlPoints(
      map, adapter, indices, vm::translation_matrix(vm::vec3d{newDelta, 0}));
  }

  return vm::vec2f{newDelta};
}

vm::mat4x4d aboutOrigin(const UvViewState& state, const vm::mat4x4d& transform)
{
  return vm::translation_matrix(state.origin) * transform
         * vm::translation_matrix(-state.origin);
}

using EdgeVertex = gl::VertexTypes::P3::Vertex;

/**
 * Returns the vertices of the lines between neighboring points of a grid.
 */
std::vector<EdgeVertex> getGridLineVertices(
  const std::vector<EdgeVertex>& points, const size_t rowCount, const size_t columnCount)
{
  auto result = std::vector<EdgeVertex>{};
  for (size_t row = 0; row < rowCount; ++row)
  {
    for (size_t col = 0; col < columnCount; ++col)
    {
      const auto index = row * columnCount + col;
      if (col + 1 < columnCount)
      {
        result.push_back(points[index]);
        result.push_back(points[index + 1]);
      }
      if (row + 1 < rowCount)
      {
        result.push_back(points[index]);
        result.push_back(points[index + columnCount]);
      }
    }
  }
  return result;
}

/**
 * Returns the vertices of the line loop around a grid.
 */
std::vector<EdgeVertex> getOutlineVertices(
  const std::vector<EdgeVertex>& points, const size_t rowCount, const size_t columnCount)
{
  auto result = std::vector<EdgeVertex>{};
  for (size_t col = 0; col + 1 < columnCount; ++col)
  {
    result.push_back(points[col]);
  }
  for (size_t row = 0; row + 1 < rowCount; ++row)
  {
    result.push_back(points[row * columnCount + columnCount - 1]);
  }
  for (size_t col = columnCount - 1; col > 0; --col)
  {
    result.push_back(points[(rowCount - 1) * columnCount + col]);
  }
  for (size_t row = rowCount - 1; row > 0; --row)
  {
    result.push_back(points[row * columnCount]);
  }
  return result;
}

} // namespace

std::vector<std::unique_ptr<ToolController>> PatchUvAdapter::createTools(
  MapDocument& document, const UvViewState& state)
{
  return kdl::vec_from<std::unique_ptr<ToolController>>(
    std::make_unique<PatchUvControlPointTool>(document, state, *this),
    std::make_unique<PatchUvLassoTool>(state, *this));
}

bool PatchUvAdapter::update(const mdl::Selection& selection)
{
  const auto& patches = selection.patches;
  const auto* newPatchNode = patches.size() == 1 ? patches.front() : nullptr;
  const auto newPointRowCount = newPatchNode ? newPatchNode->patch().pointRowCount() : 0;
  const auto newPointColumnCount =
    newPatchNode ? newPatchNode->patch().pointColumnCount() : 0;
  const auto newTextureSize =
    newPatchNode ? textureSize(newPatchNode->patch().material()) : vm::vec2d{0, 0};

  const auto patchChanged = newPatchNode != m_patchNode
                            || newPointRowCount != m_pointRowCount
                            || newPointColumnCount != m_pointColumnCount;
  const auto textureSizeChanged = newTextureSize != m_textureSize;

  if (patchChanged)
  {
    m_patchNode = newPatchNode;
    m_pointRowCount = newPointRowCount;
    m_pointColumnCount = newPointColumnCount;
    m_selectedControlPoints.clear();
  }
  m_textureSize = newTextureSize;

  return patchChanged || textureSizeChanged;
}

bool PatchUvAdapter::valid() const
{
  return m_patchNode != nullptr;
}

const mdl::PatchNode* PatchUvAdapter::patchNode() const
{
  return m_patchNode;
}

const kdl::flat_set<size_t>& PatchUvAdapter::selectedControlPoints() const
{
  return m_selectedControlPoints;
}

void PatchUvAdapter::setSelectedControlPoints(kdl::flat_set<size_t> indices)
{
  contract_pre(valid());
  contract_pre(std::ranges::all_of(indices, [&](const auto index) {
    return index < m_patchNode->patch().controlPoints().size();
  }));

  m_selectedControlPoints = std::move(indices);
}

void PatchUvAdapter::toggleControlPoints(const kdl::flat_set<size_t>& indices)
{
  auto selection = m_selectedControlPoints;
  for (const auto index : indices)
  {
    if (!selection.insert(index).second)
    {
      selection.erase(index);
    }
  }
  setSelectedControlPoints(std::move(selection));
}

kdl::flat_set<size_t> PatchUvAdapter::controlPointsToTransform() const
{
  contract_pre(valid());

  return m_selectedControlPoints.empty() ? getAllControlPoints(*this)
                                         : m_selectedControlPoints;
}

bool PatchUvAdapter::containsPoint(const vm::vec2d& point) const
{
  contract_pre(valid());

  const auto size = textureSize(material());
  const auto& grid = m_patchNode->grid();
  const auto position = [&](const size_t row, const size_t col) {
    return vm::vec3d{grid.point(row, col).uvCoords * size, 0};
  };

  const auto ray = vm::ray3d{vm::vec3d{point, -1}, vm::vec3d{0, 0, 1}};
  for (size_t row = 0; row < grid.quadRowCount(); ++row)
  {
    for (size_t col = 0; col < grid.quadColumnCount(); ++col)
    {
      const auto p0 = position(row, col);
      const auto p1 = position(row, col + 1);
      const auto p2 = position(row + 1, col + 1);
      const auto p3 = position(row + 1, col);

      if (
        vm::intersect_ray_triangle(ray, p0, p1, p2)
        || vm::intersect_ray_triangle(ray, p2, p3, p0))
      {
        return true;
      }
    }
  }
  return false;
}

const gl::Material* PatchUvAdapter::material() const
{
  contract_pre(valid());

  return m_patchNode->patch().material();
}

vm::plane3d PatchUvAdapter::plane() const
{
  // the camera looks along the positive Z axis so that V coordinates increase downwards
  return vm::plane3d{0.0, vm::vec3d{0, 0, -1}};
}

vm::mat4x4d PatchUvAdapter::worldToView() const
{
  return vm::mat4x4d::identity();
}

vm::mat4x4d PatchUvAdapter::viewToWorld() const
{
  return vm::mat4x4d::identity();
}

vm::mat4x4d PatchUvAdapter::worldToTexels() const
{
  return vm::mat4x4d::identity();
}

vm::mat4x4d PatchUvAdapter::texelsToWorld() const
{
  return vm::mat4x4d::identity();
}

vm::vec3d PatchUvAdapter::cameraUp() const
{
  return vm::vec3d{0, -1, 0};
}

vm::vec3d PatchUvAdapter::center() const
{
  contract_pre(valid());

  return vm::vec3d{getBoundsToTransform(*this).center(), 0};
}

std::vector<vm::vec3d> PatchUvAdapter::vertices() const
{
  contract_pre(valid());

  const auto size = textureSize(material());
  return m_patchNode->patch().controlPoints()
         | std::views::transform([&](const auto& controlPoint) {
             return vm::vec3d{controlPoint.uvCoords * size, 0};
           })
         | kdl::ranges::to<std::vector>();
}

vm::vec3d PatchUvAdapter::defaultOrigin(const gl::Camera&) const
{
  return center();
}

bool PatchUvAdapter::canTransform() const
{
  return true;
}

std::optional<vm::vec2d> PatchUvAdapter::closestHandleLines(
  const UvViewState&, const vm::vec2d& point) const
{
  contract_pre(valid());

  const auto bounds = getBoundsToTransform(*this);

  auto result = vm::vec2d{};
  for (size_t i = 0; i < 2; ++i)
  {
    result[i] = vm::abs(point[i] - bounds.min[i]) < vm::abs(point[i] - bounds.max[i])
                  ? bounds.min[i]
                  : bounds.max[i];
  }
  return result;
}

vm::vec2f PatchUvAdapter::translate(
  mdl::Map& map, const UvViewState& state, const vm::vec2f& delta, const bool snap) const
{
  contract_pre(valid());

  return translateControlPoints(
    map, state, *this, getAllControlPoints(*this), vm::vec2d{delta}, snap);
}

vm::vec2f PatchUvAdapter::translateSelectedControlPoints(
  mdl::Map& map, const UvViewState& state, const vm::vec2f& delta, const bool snap) const
{
  contract_pre(valid());
  contract_pre(!m_selectedControlPoints.empty());

  return translateControlPoints(
    map, state, *this, m_selectedControlPoints, vm::vec2d{delta}, snap);
}

void PatchUvAdapter::transformAboutOrigin(
  mdl::Map& map, const UvViewState& state, const vm::mat4x4d& transform) const
{
  contract_pre(valid());

  transformControlPoints(
    map, *this, controlPointsToTransform(), aboutOrigin(state, transform));
}

vm::vec3d PatchUvAdapter::rotate(
  mdl::Map& map,
  const UvViewState& state,
  const vm::vec3d& from,
  const vm::vec3d& to,
  const bool snap) const
{
  contract_pre(valid());

  auto angle =
    measureAngle((to - state.origin).xy()) - measureAngle((from - state.origin).xy());
  if (snap)
  {
    // rotating an edge by the opposite of its angle aligns it with the U axis
    const auto edgeAngles =
      getEdgeVectors(*this)
      | std::views::transform([](const auto& vector) { return -measureAngle(vector); })
      | kdl::ranges::to<std::vector>();
    angle = snapAngle(state, angle, edgeAngles, vm::length(to - state.origin));
  }

  if (angle == 0.0)
  {
    return from;
  }

  const auto transform =
    aboutOrigin(state, vm::rotation_matrix(vm::vec3d{0, 0, 1}, vm::to_radians(angle)));
  transformControlPoints(map, *this, controlPointsToTransform(), transform);
  return transform * from;
}

vm::vec3d PatchUvAdapter::scale(
  mdl::Map& map,
  const UvViewState& state,
  const vm::vec3d& from,
  const vm::vec3d& to,
  const vm::vec2b& axes,
  const bool snap) const
{
  contract_pre(valid());

  const auto delta = (to - from).xy();
  const auto newDelta =
    snap ? snapDeltaToUvGrid(state, *this, {from.xy()}, delta) : delta;

  const auto fromDist = (from - state.origin).xy();
  const auto toDist = fromDist + newDelta;

  auto newPosition = from;
  auto factors = vm::vec3d{1, 1, 1};
  for (size_t i = 0; i < 2; ++i)
  {
    if (
      axes[i] && !vm::is_zero(fromDist[i], vm::Cd::almost_zero())
      && !vm::is_zero(toDist[i], vm::Cd::almost_zero()))
    {
      newPosition[i] = from[i] + newDelta[i];
      factors[i] = toDist[i] / fromDist[i];
    }
  }

  if (newPosition != from)
  {
    transformControlPoints(
      map,
      *this,
      controlPointsToTransform(),
      aboutOrigin(state, vm::scaling_matrix(factors)));
  }

  return newPosition;
}

void PatchUvAdapter::shear(
  mdl::Map& map,
  const UvViewState& state,
  const vm::vec3d& from,
  const vm::vec3d& to,
  const vm::vec2b& axes,
  const bool snap) const
{
  contract_pre(valid());

  const auto fromDist = (from - state.origin).xy();
  const auto toDist = (to - state.origin).xy();
  const auto delta = toDist - fromDist;

  const auto factors = vm::vec2d{
    delta.y() / fromDist.x(),
    delta.x() / fromDist.y(),
  };
  const auto snappedFactors =
    snap ? snapShearFactors(state, factors, getEdgeVectors(*this), toDist) : factors;
  const auto selectedFactors = vm::vec2d{
    axes.x() ? snappedFactors.x() : 0.0,
    axes.y() ? snappedFactors.y() : 0.0,
  };

  if (selectedFactors != vm::vec2d{0, 0})
  {
    transformControlPoints(
      map,
      *this,
      controlPointsToTransform(),
      aboutOrigin(
        state,
        vm::shear_matrix(selectedFactors.x(), 0.0, selectedFactors.y(), 0.0, 0.0, 0.0)));
  }
}

void PatchUvAdapter::renderTarget(
  const UvViewState&, render::RenderBatch& renderBatch) const
{
  contract_pre(valid());

  const auto size = textureSize(material());
  const auto toVertex = [&](const auto& point) {
    return EdgeVertex{vm::vec3f{vm::vec3d{point.uvCoords * size, 0}}};
  };

  const auto& grid = m_patchNode->grid();
  const auto surfacePoints =
    grid.points | std::views::transform(toVertex) | kdl::ranges::to<std::vector>();

  const auto* texture = gl::getTexture(material());

  auto surfaceRenderer = render::DirectEdgeRenderer{
    gl::VertexArray::move(
      getGridLineVertices(surfacePoints, grid.pointRowCount, grid.pointColumnCount)),
    gl::PrimType::Lines};
  surfaceRenderer.renderOnTop(renderBatch, adaptiveOverlayColor(texture, 0.25f), 1.0f);

  auto outlineRenderer = render::DirectEdgeRenderer{
    gl::VertexArray::move(
      getOutlineVertices(surfacePoints, grid.pointRowCount, grid.pointColumnCount)),
    gl::PrimType::LineLoop};
  outlineRenderer.renderOnTop(renderBatch, adaptiveOverlayColor(texture, 1.0f), 2.5f);

  const auto& patch = m_patchNode->patch();
  const auto controlPoints = patch.controlPoints() | std::views::transform(toVertex)
                             | kdl::ranges::to<std::vector>();
  auto controlPointRenderer = render::DirectEdgeRenderer{
    gl::VertexArray::move(getGridLineVertices(
      controlPoints, patch.pointRowCount(), patch.pointColumnCount())),
    gl::PrimType::Lines};
  controlPointRenderer.renderOnTop(renderBatch, pref(Preferences::HandleColor), 1.0f);
}

void PatchUvAdapter::renderOverlay(
  const UvViewState&, render::RenderBatch& renderBatch) const
{
  contract_pre(valid());

  const auto& handleColor = pref(Preferences::HandleColor);
  const auto& selectedHandleColor = pref(Preferences::SelectedHandleColor);

  const auto positions = vertices();
  auto handleRenderer = std::make_unique<render::PointHandleRenderer>();
  for (size_t i = 0; i < positions.size(); ++i)
  {
    const auto selected = m_selectedControlPoints.contains(i);
    handleRenderer->addPoint(
      selected ? selectedHandleColor : handleColor, vm::vec3f{positions[i]});
  }
  renderBatch.addOneShot(std::move(handleRenderer));
}

} // namespace tb::ui
