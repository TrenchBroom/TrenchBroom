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

#include "ui/BrushFaceUvAdapter.h"

#include "base/PreferenceManager.h"
#include "gl/Camera.h"
#include "gl/Material.h"
#include "gl/OrthographicCamera.h"
#include "gl/PrimType.h"
#include "gl/VertexArray.h"
#include "gl/VertexType.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushGeometry.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Selection.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "mdl/UvUtils.h"
#include "prefs/Preferences.h"
#include "render/EdgeRenderer.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"
#include "kd/ranges/fold.h"
#include "kd/ranges/to.h"

#include "vm/mat.h"
#include "vm/mat_ext.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <ranges>
#include <vector>

namespace tb::ui
{
namespace
{

vm::vec2f snapOffsetDelta(
  const UvViewState& state, const BrushFaceUvAdapter& adapter, const vm::vec2f& delta)
{
  if (gl::getTexture(adapter.material()))
  {
    const auto& uvAttributes = adapter.face()->uvAttributes();
    const auto transform = adapter.face()->toUvCoordSystemMatrix(
      uvAttributes.offset - delta, uvAttributes.scale);

    // a face always has vertices, so the fold always has a result
    const auto distance = *kdl::ranges::fold_left_first(
      adapter.vertices() | std::views::transform([&](const auto& vertex) {
        return computeDistanceFromUvGrid(state, adapter, transform * vertex);
      }),
      [&](const auto lhs, const auto rhs) { return vm::abs_min(lhs, rhs); });

    return snapDelta(state, delta, -distance);
  }

  return vm::round(delta);
}

float measureAngle(
  const UvViewState& state, const BrushFaceUvAdapter& adapter, const vm::vec2f& point)
{
  const auto origin = originInViewCoords(state, adapter);
  return vm::mod(adapter.face()->measureUvAngle(origin, point), 360.0f);
}

float snapAngle(
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const float angle,
  const float distToOrigin)
{
  auto minDelta = std::numeric_limits<float>::max();

  const auto toView = adapter.worldToView();
  for (const auto* edge : adapter.face()->edges())
  {
    const auto start = vm::vec2f{toView * edge->firstVertex()->position()};
    const auto end = vm::vec2f{toView * edge->secondVertex()->position()};
    const auto edgeAngle = adapter.face()->measureUvAngle(start, end);

    // the texture's axes align with the edge every quarter turn
    const auto delta = angle - edgeAngle;
    const auto deltaToQuarterTurn = delta - 90.0f * std::round(delta / 90.0f);
    if (std::abs(deltaToQuarterTurn) < std::abs(minDelta))
    {
      minDelta = deltaToQuarterTurn;
    }
  }

  // These constants and the use of POW don't have a rational -- they were just determined
  // by trial and error.
  const auto threshold = 150.0f / std::pow(distToOrigin, 0.8f) / state.camera.zoom();
  if (std::abs(minDelta) < threshold)
  {
    return angle - minDelta;
  }
  return angle;
}

vm::vec2f snapToVertices(
  const UvViewState& state, const BrushFaceUvAdapter& adapter, const vm::vec2f& position)
{
  const auto toView = adapter.worldToView();

  const auto vertices = adapter.vertices();
  auto distance = std::accumulate(
    vertices.begin(),
    vertices.end(),
    vm::vec2f::max(),
    [&](const auto& current, const auto& vertex) {
      return vm::abs_min(current, position - vm::vec2f{toView * vertex});
    });

  for (size_t i = 0; i < 2; ++i)
  {
    if (vm::abs(distance[i]) > 8.0f / state.camera.zoom())
    {
      distance[i] = 0.0f;
    }
  }

  return position - distance;
}

/**
 * Returns the face's edge vectors in view coordinates.
 */
std::vector<vm::vec2f> getEdgeVectors(const BrushFaceUvAdapter& adapter)
{
  const auto toView = adapter.worldToView();
  return adapter.face()->edges() | std::views::transform([&](const auto* edge) {
           const auto& segment = edge->segment();
           return vm::vec2f{toView * segment.end()} - vm::vec2f{toView * segment.start()};
         })
         | kdl::ranges::to<std::vector>();
}

std::vector<float> getSnappedShearFactors(
  const std::vector<vm::vec2f>& edgeVectors, const vm::axis::type axis)
{
  return edgeVectors | std::views::filter([&](const auto& v) {
           return !vm::is_zero(v[axis], vm::Cf::almost_zero());
         })
         | std::views::transform([&](const auto& v) { return -v[1 - axis] / v[axis]; })
         | kdl::ranges::to<std::vector>();
}

float snapShearFactor(
  const UvViewState& state,
  const std::vector<vm::vec2f>& edgeVectors,
  const float factor,
  const float distToOrigin,
  const vm::axis::type axis)
{
  const auto snappedFactors = getSnappedShearFactors(edgeVectors, axis);

  const auto absDiff = [&](const auto& x) { return vm::abs(x - factor); };

  const auto it = std::ranges::min_element(
    snappedFactors,
    [&](const auto& lhs, const auto& rhs) { return absDiff(lhs) < absDiff(rhs); });

  const auto threshold = 10.0f / vm::abs(distToOrigin) / state.camera.zoom();
  return it != snappedFactors.end() && absDiff(*it) < threshold ? *it : factor;
}

vm::vec2f snapShearFactors(
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const vm::vec2f& factors,
  const vm::vec2f& distToOrigin)
{
  const auto edgeVectors = getEdgeVectors(adapter);
  return vm::vec2f{
    snapShearFactor(state, edgeVectors, factors.x(), distToOrigin.x(), vm::axis::x),
    snapShearFactor(state, edgeVectors, factors.y(), distToOrigin.y(), vm::axis::y),
  };
}

/**
 * Changes the face's UV offset such that the origin has the given texel coordinates.
 */
void moveOriginToTexelCoords(
  mdl::Map& map,
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const vm::vec2f& texelCoords)
{
  const auto delta = texelCoords - originInTexelCoords(state, adapter);
  setBrushFaceAttributes(
    map,
    {
      .xOffset = mdl::AddValue{delta.x()},
      .yOffset = mdl::AddValue{delta.y()},
    });
}

} // namespace

bool BrushFaceUvAdapter::update(const mdl::Selection& selection)
{
  const auto& faces = selection.brushFaces;
  auto faceHandle = faces.size() == 1 ? std::optional{faces.back()}
                                      : std::optional<mdl::BrushFaceHandle>{};

  if (faceHandle != m_faceHandle)
  {
    m_faceHandle = std::move(faceHandle);
    return true;
  }
  return false;
}

bool BrushFaceUvAdapter::valid() const
{
  return m_faceHandle.has_value();
}

const mdl::BrushFace* BrushFaceUvAdapter::face() const
{
  return valid() ? &m_faceHandle->face() : nullptr;
}

const gl::Material* BrushFaceUvAdapter::material() const
{
  contract_pre(valid());

  return face()->material();
}

vm::plane3d BrushFaceUvAdapter::plane() const
{
  contract_pre(valid());

  return face()->boundary();
}

vm::mat4x4d BrushFaceUvAdapter::worldToView() const
{
  contract_pre(valid());

  return face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
}

vm::mat4x4d BrushFaceUvAdapter::viewToWorld() const
{
  contract_pre(valid());

  return face()->fromUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
}

vm::mat4x4d BrushFaceUvAdapter::worldToTexels() const
{
  contract_pre(valid());

  return face()->toUvCoordSystemMatrix(
    face()->uvAttributes().offset, face()->uvAttributes().scale);
}

vm::mat4x4d BrushFaceUvAdapter::texelsToWorld() const
{
  contract_pre(valid());

  return face()->fromUvCoordSystemMatrix(
    face()->uvAttributes().offset, face()->uvAttributes().scale);
}

vm::vec3d BrushFaceUvAdapter::cameraUp() const
{
  contract_pre(valid());

  const auto [up, right] = mdl::computeCameraAxesForFaceNormal(face()->boundary().normal);
  return up;
}

vm::vec3d BrushFaceUvAdapter::center() const
{
  contract_pre(valid());

  return face()->boundsCenter();
}

std::vector<vm::vec3d> BrushFaceUvAdapter::vertices() const
{
  contract_pre(valid());

  return face()->vertexPositions();
}

vm::vec3d BrushFaceUvAdapter::defaultOrigin(const gl::Camera& camera) const
{
  contract_pre(valid());

  const auto texVertices = worldToView() * face()->vertexPositions();

  const auto toCam = vm::mat4x4d{camera.viewMatrix()};
  const auto camVertices = toCam * face()->vertexPositions();

  // The origin is at the "lower left" corner of the bounding box.
  auto originFace = texVertices[0];
  auto originCam = camVertices[0];
  for (size_t i = 1; i < texVertices.size(); ++i)
  {
    auto vertexCam = camVertices[i];
    for (size_t j = 0; j < 2; ++j)
    {
      if (vertexCam[j] < originCam[j])
      {
        originCam[j] = vertexCam[j];
        originFace[j] = texVertices[i][j];
      }
    }
  }

  return viewToWorld() * vm::vec3d{vm::vec2f{originFace}};
}

bool BrushFaceUvAdapter::canTransform() const
{
  contract_pre(valid());

  return face()->uvAttributes().valid();
}

std::optional<vm::vec2d> BrushFaceUvAdapter::closestHandleLines(
  const UvViewState& state, const vm::vec2d& point) const
{
  contract_pre(valid());

  return gl::getTexture(material())
           ? std::optional{vm::snap(point, stripeSize(state, *this))}
           : std::nullopt;
}

vm::vec2f BrushFaceUvAdapter::translate(
  mdl::Map& map, const UvViewState& state, const vm::vec2f& delta, const bool snap) const
{
  contract_pre(valid());

  // the delta is a vector, so it must not be translated
  const auto viewToTexels = vm::strip_translation(worldToTexels() * viewToWorld());
  const auto texelsToView = vm::strip_translation(worldToView() * texelsToWorld());

  const auto deltaInTexelCoords = vm::vec2f{viewToTexels * vm::vec3d{delta}};
  const auto snapped =
    snap ? snapOffsetDelta(state, *this, deltaInTexelCoords) : deltaInTexelCoords;

  const auto oldOffset = face()->uvAttributes().offset;
  const auto newOffset = vm::correct(oldOffset - snapped, 4, 0.0f);
  if (newOffset == oldOffset)
  {
    return vm::vec2f{0, 0};
  }

  setBrushFaceAttributes(
    map,
    {
      .xOffset = mdl::SetValue{newOffset.x()},
      .yOffset = mdl::SetValue{newOffset.y()},
    });

  return vm::vec2f{texelsToView * vm::vec3d{snapped}};
}

vm::vec3d BrushFaceUvAdapter::rotate(
  mdl::Map& map,
  const UvViewState& state,
  const vm::vec3d& from,
  const vm::vec3d& to,
  const bool snap) const
{
  contract_pre(canTransform());

  const auto oldToView = worldToView();
  const auto oldOriginInTexelCoords = originInTexelCoords(state, *this);

  const auto angle = face()->uvAttributes().rotation
                     + measureAngle(state, *this, vm::vec2f{oldToView * to})
                     - measureAngle(state, *this, vm::vec2f{oldToView * from});
  const auto distToOrigin = float(vm::length(to - state.origin));
  const auto newRotation =
    vm::correct(snap ? snapAngle(state, *this, angle, distToOrigin) : angle, 4, 0.0f);

  setBrushFaceAttributes(map, {.rotation = mdl::SetValue{newRotation}});

  moveOriginToTexelCoords(map, state, *this, oldOriginInTexelCoords);

  // The view coordinates rotate with the texture, so the dragged point keeps its position
  // relative to the origin.
  const auto fromOrigin = oldToView * from - oldToView * state.origin;
  return viewToWorld() * (worldToView() * state.origin + fromOrigin);
}

vm::vec3d BrushFaceUvAdapter::scale(
  mdl::Map& map,
  const UvViewState& state,
  const vm::vec3d& from,
  const vm::vec3d& to,
  const vm::vec2b& axes,
  const bool snap) const
{
  contract_pre(canTransform());

  const auto handleInTexelCoords = worldToTexels() * from;
  const auto oldOriginInTexelCoords = originInTexelCoords(state, *this);

  const auto toInViewCoords = vm::vec2f{worldToView() * to};
  const auto newHandleInViewCoords =
    snap ? snapToVertices(state, *this, toInViewCoords) : toInViewCoords;

  const auto distInTexelCoords = vm::vec2f{handleInTexelCoords} - oldOriginInTexelCoords;
  const auto newDistInViewCoords =
    newHandleInViewCoords - originInViewCoords(state, *this);

  auto newScale = face()->uvAttributes().scale;
  for (size_t i = 0; i < 2; ++i)
  {
    if (axes[i])
    {
      if (const auto value = newDistInViewCoords[i] / distInTexelCoords[i]; value != 0.0f)
      {
        newScale[i] = value;
      }
    }
  }
  newScale = vm::correct(newScale, 4, 0.0f);

  setBrushFaceAttributes(
    map,
    {
      .xScale = mdl::SetValue{newScale.x()},
      .yScale = mdl::SetValue{newScale.y()},
    });

  moveOriginToTexelCoords(map, state, *this, oldOriginInTexelCoords);

  // The handle is attached to the texture, so it keeps its texel coordinates.
  return texelsToWorld() * handleInTexelCoords;
}

void BrushFaceUvAdapter::shear(
  mdl::Map& map,
  const UvViewState& state,
  const vm::vec3d& from,
  const vm::vec3d& to,
  const vm::vec2b& axes,
  const bool snap) const
{
  contract_pre(canTransform());

  const auto toView = worldToView();
  const auto fromDist = vm::vec2f{toView * from - toView * state.origin};
  const auto toDist = vm::vec2f{toView * to - toView * state.origin};
  const auto delta = toDist - fromDist;

  const auto factors = vm::vec2f{
    -delta.y() / fromDist.x(),
    -delta.x() / fromDist.y(),
  };
  const auto snappedFactors =
    snap ? snapShearFactors(state, *this, factors, toDist) : factors;
  const auto selectedFactors = vm::vec2f{
    axes.x() ? snappedFactors.x() : 0.0f,
    axes.y() ? snappedFactors.y() : 0.0f,
  };

  if (!vm::is_zero(selectedFactors, vm::Cf::almost_zero()))
  {
    const auto oldOriginInTexelCoords = originInTexelCoords(state, *this);
    shearUv(map, selectedFactors);
    moveOriginToTexelCoords(map, state, *this, oldOriginInTexelCoords);
  }
}

void BrushFaceUvAdapter::renderTarget(
  const UvViewState&, render::RenderBatch& renderBatch) const
{
  using Vertex = gl::VertexTypes::P3::Vertex;

  contract_pre(valid());

  auto edgeVertices = face()->vertices() | std::views::transform([](const auto* vertex) {
                        return Vertex{vm::vec3f{vertex->position()}};
                      })
                      | kdl::ranges::to<std::vector>();

  auto edgeRenderer = render::DirectEdgeRenderer{
    gl::VertexArray::move(std::move(edgeVertices)), gl::PrimType::LineLoop};

  const auto edgeColor = adaptiveOverlayColor(gl::getTexture(material()), 1.0f);
  edgeRenderer.renderOnTop(renderBatch, edgeColor, 2.5f);
}

void BrushFaceUvAdapter::renderUvAxes(
  const UvViewState& state, render::RenderBatch& renderBatch) const
{
  using Vertex = gl::VertexTypes::P3C4::Vertex;

  contract_pre(valid());

  const auto& normal = face()->boundary().normal;
  const auto uAxis =
    vm::vec3f{face()->uAxis() - vm::dot(face()->uAxis(), normal) * normal};
  const auto vAxis =
    vm::vec3f{face()->vAxis() - vm::dot(face()->vAxis(), normal) * normal};
  const auto centerPosition = vm::vec3f{center()};

  const auto length = 32.0f / state.camera.zoom();
  const auto xAxisColor = pref(Preferences::XAxisColor).to<RgbaF>().toVec();
  const auto yAxisColor = pref(Preferences::YAxisColor).to<RgbaF>().toVec();

  auto edgeRenderer = render::DirectEdgeRenderer{
    gl::VertexArray::move(std::vector{
      Vertex{centerPosition, xAxisColor},
      Vertex{centerPosition + length * uAxis, xAxisColor},
      Vertex{centerPosition, yAxisColor},
      Vertex{centerPosition + length * vAxis, yAxisColor},
    }),
    gl::PrimType::Lines};
  edgeRenderer.renderOnTop(renderBatch, 2.0f);
}

} // namespace tb::ui
