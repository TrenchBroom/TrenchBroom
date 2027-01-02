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

#include "base/PreferenceManager.h"
#include "gl/Material.h"
#include "gl/OrthographicCamera.h"
#include "gl/Texture.h"
#include "mdl/PickResult.h"
#include "prefs/Preferences.h"
#include "ui/UvAdapter.h"
#include "ui/UvViewState.h"

#include "kd/contracts.h"
#include "kd/optional_utils.h"
#include "kd/ranges/fold.h"
#include "kd/ranges/to.h"

#include "vm/bbox.h"
#include "vm/intersection.h"
#include "vm/mat.h"
#include "vm/mat_ext.h"
#include "vm/vec.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <ranges>

namespace tb::ui
{
namespace
{

vm::vec2f texelsToViewportCoords(
  const UvViewState& state, const UvAdapter& adapter, const vm::vec2d& pos)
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

std::vector<double> getSnappedShearFactors(
  const std::vector<vm::vec2d>& edgeVectors, const vm::axis::type axis)
{
  return edgeVectors | std::views::filter([&](const auto& v) {
           return !vm::is_zero(v[axis], vm::Cd::almost_zero());
         })
         | std::views::transform([&](const auto& v) { return -v[1 - axis] / v[axis]; })
         | kdl::ranges::to<std::vector>();
}

double snapShearFactor(
  const UvViewState& state,
  const double factor,
  const std::vector<vm::vec2d>& edgeVectors,
  const double distToOrigin,
  const vm::axis::type axis)
{
  const auto snappedFactors = getSnappedShearFactors(edgeVectors, axis);

  const auto absDiff = [&](const auto& x) { return vm::abs(x - factor); };

  const auto it = std::ranges::min_element(
    snappedFactors,
    [&](const auto& lhs, const auto& rhs) { return absDiff(lhs) < absDiff(rhs); });

  const auto threshold = 10.0 / vm::abs(distToOrigin) / double(state.camera.zoom());
  return it != snappedFactors.end() && absDiff(*it) < threshold ? *it : factor;
}

} // namespace

bool updateUvViewTarget(
  UvViewState& state, UvAdapter& adapter, const mdl::Selection& selection)
{
  if (adapter.update(selection) && adapter.valid())
  {
    resetCamera(state, adapter);
    state.origin = adapter.defaultOrigin(state.camera);
    return true;
  }
  return false;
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

vm::vec2f texelSizeInViewCoords(const UvAdapter& adapter)
{
  contract_pre(adapter.valid());

  const auto texelsToView = adapter.worldToView() * adapter.texelsToWorld();
  return vm::vec2f{vm::vec2d{texelsToView[0][0], texelsToView[1][1]}};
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

void pickHandleLines(
  const UvViewState& state,
  const UvAdapter& adapter,
  const vm::ray3d& ray,
  const mdl::HitType::Type hitTypes[2],
  mdl::PickResult& pickResult)
{
  contract_pre(adapter.valid());

  if (const auto distance = vm::intersect_ray_plane(ray, adapter.plane()))
  {
    const auto hitPoint = vm::point_at_distance(ray, *distance);
    const auto hitPointInTexelCoords = vm::vec2d{adapter.worldToTexels() * hitPoint};

    if (const auto handleLines = adapter.closestHandleLines(state, hitPointInTexelCoords))
    {
      const auto hitPointInViewportCoords =
        texelsToViewportCoords(state, adapter, hitPointInTexelCoords);

      const vm::vec2d closestPointsInTexelCoords[2] = {
        // closest point on the vertical line
        {handleLines->x(), hitPointInTexelCoords.y()},
        // closest point on the horizontal line
        {hitPointInTexelCoords.x(), handleLines->y()},
      };

      // FIXME: factor out and share with other tools
      constexpr auto maxDistance = 5.0f;

      for (size_t i = 0; i < 2; ++i)
      {
        // FIXME: should be measured in points so the lines aren't harder to hit with
        // high-DPI
        const auto error = vm::distance(
          hitPointInViewportCoords,
          texelsToViewportCoords(state, adapter, closestPointsInTexelCoords[i]));

        if (error <= maxDistance)
        {
          pickResult.addHit({hitTypes[i], *distance, hitPoint, *handleLines, error});
        }
      }
    }
  }
}

vm::vec2d snapDelta(
  const UvViewState& state, const vm::vec2d& delta, const vm::vec2d& distance)
{
  const auto zoom = double(state.camera.zoom());

  auto result = vm::vec2d{};
  for (size_t i = 0; i < 2; ++i)
  {
    result[i] =
      vm::abs(distance[i]) < 8.0 / zoom ? delta[i] + distance[i] : vm::round(delta[i]);
  }
  return result;
}

vm::vec2d computeDistanceFromUvGrid(
  const UvViewState& state, const UvAdapter& adapter, const vm::vec2d& position)
{
  const auto stripe = stripeSize(state, adapter);
  contract_assert(stripe.x() != 0.0 && stripe.y() != 0.0);

  return vm::snap(position, stripe) - position;
}

vm::vec2d snapDeltaToUvGrid(
  const UvViewState& state,
  const UvAdapter& adapter,
  const std::vector<vm::vec2d>& points,
  const vm::vec2d& delta)
{
  contract_pre(!points.empty());

  if (!gl::getTexture(adapter.material()))
  {
    return vm::round(delta);
  }

  const auto distance = *kdl::ranges::fold_left_first(
    points | std::views::transform([&](const auto& point) {
      return computeDistanceFromUvGrid(state, adapter, point + delta);
    }),
    [](const auto lhs, const auto rhs) { return vm::abs_min(lhs, rhs); });

  return snapDelta(state, delta, distance);
}

double snapAngle(
  const UvViewState& state,
  const double angle,
  const std::vector<double>& edgeAngles,
  const double distToOrigin)
{
  auto minDelta = std::numeric_limits<double>::max();

  for (const auto edgeAngle : edgeAngles)
  {
    const auto delta = angle - edgeAngle;
    const auto deltaToQuarterTurn = delta - 90.0 * std::round(delta / 90.0);
    if (std::abs(deltaToQuarterTurn) < std::abs(minDelta))
    {
      minDelta = deltaToQuarterTurn;
    }
  }

  // These constants and the use of POW don't have a rational -- they were just determined
  // by trial and error.
  const auto threshold =
    150.0 / std::pow(distToOrigin, 0.8) / double(state.camera.zoom());
  if (std::abs(minDelta) < threshold)
  {
    return angle - minDelta;
  }
  return angle;
}

vm::vec2d snapShearFactors(
  const UvViewState& state,
  const vm::vec2d& factors,
  const std::vector<vm::vec2d>& edgeVectors,
  const vm::vec2d& distToOrigin)
{
  return vm::vec2d{
    snapShearFactor(state, factors.x(), edgeVectors, distToOrigin.x(), vm::axis::x),
    snapShearFactor(state, factors.y(), edgeVectors, distToOrigin.y(), vm::axis::y),
  };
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

RgbaF adaptiveOverlayColor(const gl::Texture* texture, const float alpha)
{
  auto luma = 0.0f;
  if (texture)
  {
    const auto avg = texture->averageColor().to<RgbF>();
    luma = pref(Preferences::Brightness)
           * (0.299f * avg.get<ColorChannel::r>() + 0.587f * avg.get<ColorChannel::g>()
              + 0.114f * avg.get<ColorChannel::b>());
  }
  const auto shade = luma < 0.5f ? 0.9f : 0.1f;
  return RgbaF{shade, shade, shade, alpha};
}

} // namespace tb::ui
