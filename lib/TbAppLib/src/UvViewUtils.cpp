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

#include "ui/UvViewUtils.h"

#include "gl/Material.h"
#include "gl/OrthographicCamera.h"
#include "gl/Texture.h"
#include "mdl/PickResult.h"
#include "ui/UvAdapter.h"
#include "ui/UvViewState.h"

#include "kd/contracts.h"
#include "kd/optional_utils.h"

#include "vm/bbox.h"
#include "vm/intersection.h"
#include "vm/mat.h"
#include "vm/mat_ext.h"
#include "vm/vec.h"

#include <algorithm>

namespace tb::ui
{
namespace
{

vm::vec2f texelsToViewportCoords(
  const UvViewState& state, const UvAdapter& adapter, const vm::vec2f& pos)
{
  const auto posInWorldCoords = adapter.texelsToWorld() * vm::vec3d{pos, 0.0};
  return state.camera.project(vm::vec3f(posInWorldCoords)).xy();
}

void computeLineVertices(
  const UvViewState& state,
  const vm::vec2d& pos,
  vm::vec3d& x1,
  vm::vec3d& x2,
  vm::vec3d& y1,
  vm::vec3d& y2,
  const vm::mat4x4d& toTex,
  const vm::mat4x4d& toWorld)
{
  const auto viewportVertices = toTex * state.camera.viewportVertices();
  contract_pre(!viewportVertices.empty());

  const auto viewportBounds = *vm::bbox3d::build(viewportVertices);
  const auto& min = viewportBounds.min;
  const auto& max = viewportBounds.max;

  x1 = toWorld * vm::vec3d{pos.x(), min.y(), 0.0};
  x2 = toWorld * vm::vec3d{pos.x(), max.y(), 0.0};
  y1 = toWorld * vm::vec3d{min.x(), pos.y(), 0.0};
  y2 = toWorld * vm::vec3d{max.x(), pos.y(), 0.0};
}

vm::bbox3d computeBoundsInCameraCoords(const UvViewState& state, const UvAdapter& adapter)
{
  contract_pre(adapter.valid());

  const auto& camera = state.camera;
  const auto transform = vm::coordinate_system_matrix(
    vm::vec3d{camera.right()},
    vm::vec3d{camera.up()},
    vm::vec3d{-camera.direction()},
    vm::vec3d{camera.position()});

  auto result = vm::bbox3d{};
  const auto vertices = adapter.vertices();
  auto it = std::begin(vertices);
  auto end = std::end(vertices);

  result.min = result.max = transform * *it++;
  while (it != end)
  {
    result = merge(result, transform * *it++);
  }
  return result;
}

void resetZoom(UvViewState& state, const UvAdapter& adapter)
{
  static constexpr auto MinMargin = 2.0f;
  static constexpr auto MaxMargin = 40.0f;

  contract_pre(adapter.valid());

  auto& camera = state.camera;
  auto width = float(camera.viewport().width);
  auto height = float(camera.viewport().height);

  if (width <= 20.0f || height <= 20.0f)
  {
    return;
  }

  const auto horizontalMargin = std::clamp(width * 0.1f, MinMargin, MaxMargin);
  const auto verticalMargin = std::clamp(height * 0.1f, MinMargin, MaxMargin);

  width -= 2.0f * horizontalMargin;
  height -= 2.0f * verticalMargin;

  const auto bounds = computeBoundsInCameraCoords(state, adapter);
  const auto boundsSize = vm::vec3f(bounds.size());

  auto zoom = 3.0f;
  zoom = vm::min(zoom, width / boundsSize.x());
  zoom = vm::min(zoom, height / boundsSize.y());
  if (zoom > 0.0f)
  {
    camera.setZoom(zoom);
    state.zoomValid = true;
  }
}

void resetCamera(UvViewState& state, const UvAdapter& adapter)
{
  contract_pre(adapter.valid());

  const auto& normal = adapter.plane().normal;

  auto& camera = state.camera;
  camera.setNearPlane(-1.0f);
  camera.setFarPlane(+1.0f);
  camera.setDirection(vm::vec3f{-normal}, vm::vec3f{adapter.cameraUp()});
  camera.moveTo(vm::vec3f{adapter.center()});
  resetZoom(state, adapter);
}

} // namespace

void updateUvViewTarget(
  UvViewState& state, UvAdapter& adapter, const mdl::Selection& selection)
{
  if (adapter.update(selection) && adapter.valid())
  {
    resetCamera(state, adapter);
    state.origin = adapter.defaultOrigin(state.camera);
  }
}

void resetZoomIfInvalid(UvViewState& state, const UvAdapter& adapter)
{
  if (adapter.valid() && !state.zoomValid)
  {
    resetZoom(state, adapter);
  }
}

vm::vec2d stripeSize(const UvViewState& state, const UvAdapter& adapter)
{
  contract_pre(adapter.valid());

  if (const auto* texture = gl::getTexture(adapter.material()))
  {
    return vm::vec2d{texture->sizef()} / vm::vec2d{state.subDivisions};
  }

  return vm::vec2d{0, 0};
}

vm::vec2f originInViewCoords(const UvViewState& state, const UvAdapter& adapter)
{
  return vm::vec2f{adapter.worldToView() * state.origin};
}

vm::vec2f originInTexelCoords(const UvViewState& state, const UvAdapter& adapter)
{
  contract_pre(adapter.valid());

  return vm::vec2f{adapter.worldToTexels() * state.origin};
}

void setOriginInViewCoords(
  UvViewState& state, const UvAdapter& adapter, const vm::vec2f& originInViewCoords)
{
  state.origin = adapter.viewToWorld() * vm::vec3d{originInViewCoords};
}

std::optional<vm::vec3d> hitPointInWorldCoords(
  const UvAdapter& adapter, const vm::ray3d& ray)
{
  contract_pre(adapter.valid());

  return vm::intersect_ray_plane(ray, adapter.plane())
         | kdl::optional_transform(
           [&](const auto distance) { return vm::point_at_distance(ray, distance); });
}

std::optional<vm::vec2f> hitPointInViewCoords(
  const UvAdapter& adapter, const vm::ray3d& ray)
{
  return hitPointInWorldCoords(adapter, ray)
         | kdl::optional_transform([&](const auto& hitPoint) {
             return vm::vec2f{adapter.worldToView() * hitPoint};
           });
}

void pickUvGrid(
  const UvViewState& state,
  const UvAdapter& adapter,
  const vm::ray3d& ray,
  const mdl::HitType::Type hitTypes[2],
  mdl::PickResult& pickResult)
{
  contract_pre(adapter.valid());

  if (gl::getTexture(adapter.material()))
  {
    if (const auto distance = vm::intersect_ray_plane(ray, adapter.plane()))
    {
      const auto hitPointInWorldCoords = vm::point_at_distance(ray, *distance);
      const auto hitPointInUvCoords =
        vm::vec2f{adapter.worldToTexels() * hitPointInWorldCoords};
      const auto hitPointInViewportCoords =
        texelsToViewportCoords(state, adapter, hitPointInUvCoords);

      // X and Y distance in texels to the closest grid intersection.
      // (i.e. so the X component is the distance to the closest vertical gridline, and
      // the Y the distance to the closest horizontal gridline.)
      const auto distanceFromGridUvCoords =
        computeDistanceFromUvGrid(state, adapter, vm::vec3d{hitPointInUvCoords, 0});
      const vm::vec2f closestPointsOnGridInUvCoords[2] = {
        // closest point on a vertical gridline
        hitPointInUvCoords + vm::vec2f{distanceFromGridUvCoords.x(), 0},
        // closest point on a horizontal gridline
        hitPointInUvCoords + vm::vec2f{0, distanceFromGridUvCoords.y()},

      };

      // FIXME: should be measured in points so the grid isn't harder to hit with high-DPI
      const float distToClosestGridInViewportCoords[2] = {
        vm::distance(
          hitPointInViewportCoords,
          texelsToViewportCoords(state, adapter, closestPointsOnGridInUvCoords[0])),
        vm::distance(
          hitPointInViewportCoords,
          texelsToViewportCoords(state, adapter, closestPointsOnGridInUvCoords[1]))};

      // FIXME: factor out and share with other tools
      constexpr auto maxDistance = 5.0f;

      for (size_t i = 0; i < 2; ++i)
      {
        const auto error = distToClosestGridInViewportCoords[i];

        if (error <= maxDistance)
        {
          const auto stripe = stripeSize(state, adapter);
          const auto index = int(vm::round(hitPointInUvCoords[i] / stripe[i]));
          pickResult.addHit(
            {hitTypes[i], *distance, hitPointInWorldCoords, index, error});
        }
      }
    }
  }
}

vm::vec2f snapDelta(
  const UvViewState& state, const vm::vec2f& delta, const vm::vec2f& distance)
{
  const auto zoom = state.camera.zoom();

  auto result = vm::vec2f{};
  for (size_t i = 0; i < 2; ++i)
  {
    result[i] =
      vm::abs(distance[i]) < 8.0f / zoom ? delta[i] + distance[i] : vm::round(delta[i]);
  }
  return result;
}

vm::vec2f computeDistanceFromUvGrid(
  const UvViewState& state, const UvAdapter& adapter, const vm::vec3d& position)
{
  const auto stripe = stripeSize(state, adapter);
  contract_assert(stripe.x() != 0.0 && stripe.y() != 0.0);

  const auto closest = snap(position.xy(), stripe);
  return vm::vec2f{closest - position.xy()};
}

void computeOriginHandleVertices(
  const UvViewState& state,
  const UvAdapter& adapter,
  vm::vec3d& x1,
  vm::vec3d& x2,
  vm::vec3d& y1,
  vm::vec3d& y2)
{
  contract_pre(adapter.valid());

  computeLineVertices(
    state,
    vm::vec2d{originInViewCoords(state, adapter)},
    x1,
    x2,
    y1,
    y2,
    adapter.worldToView(),
    adapter.viewToWorld());
}

void computeScaleHandleVertices(
  const UvViewState& state,
  const UvAdapter& adapter,
  const vm::vec2d& pos,
  vm::vec3d& x1,
  vm::vec3d& x2,
  vm::vec3d& y1,
  vm::vec3d& y2)
{
  contract_pre(adapter.valid());

  computeLineVertices(
    state, pos, x1, x2, y1, y2, adapter.worldToTexels(), adapter.texelsToWorld());
}

} // namespace tb::ui
