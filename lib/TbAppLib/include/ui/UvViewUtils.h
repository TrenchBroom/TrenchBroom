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

#pragma once

#include "base/Color.h"
#include "mdl/HitType.h"

#include "vm/ray.h"
#include "vm/vec.h"

#include <optional>
#include <vector>

namespace tb
{
namespace gl
{
class Texture;
} // namespace gl

namespace mdl
{
class PickResult;
class Selection;
} // namespace mdl

namespace ui
{
class UvAdapter;
struct UvViewState;

/**
 * Takes the adapter's target from the given selection. If the target changed, points
 * the camera at it, fits the zoom to it and moves the origin to its default position.
 */
void updateUvViewTarget(
  UvViewState& state, UvAdapter& adapter, const mdl::Selection& selection);

/**
 * Fits the zoom to the adapter's target unless that has succeeded before. Fitting fails
 * while the viewport is too small, e.g. if a target is selected before the view is shown
 * for the first time, so call this whenever the viewport changes.
 */
void resetZoomIfInvalid(UvViewState& state, const UvAdapter& adapter);

vm::vec2d stripeSize(const UvViewState& state, const UvAdapter& adapter);

vm::vec2f originInViewCoords(const UvViewState& state, const UvAdapter& adapter);
vm::vec2f originInTexelCoords(const UvViewState& state, const UvAdapter& adapter);
void setOriginInViewCoords(
  UvViewState& state, const UvAdapter& adapter, const vm::vec2f& originInViewCoords);

/**
 * Returns the width and height of a texel in view coordinates. They are negative if the
 * axes of the texel coordinates and the view coordinates have opposite directions.
 */
vm::vec2f texelSizeInViewCoords(const UvAdapter& adapter);

/**
 * Returns the point where the given ray hits the adapter's plane in world coordinates.
 */
std::optional<vm::vec3d> hitPointInWorldCoords(
  const UvAdapter& adapter, const vm::ray3d& ray);

/**
 * Returns the point where the given ray hits the adapter's plane in view coordinates.
 */
std::optional<vm::vec2f> hitPointInViewCoords(
  const UvAdapter& adapter, const vm::ray3d& ray);

/**
 * Adds a hit of the first type if the given ray hits the closest vertical handle line and
 * a hit of the second type if it hits the closest horizontal one. The target of each hit
 * is the position of both lines as returned by UvAdapter::closestHandleLines.
 */
void pickHandleLines(
  const UvViewState& state,
  const UvAdapter& adapter,
  const vm::ray3d& ray,
  const mdl::HitType::Type hitTypes[2],
  mdl::PickResult& pickResult);

vm::vec2d snapDelta(
  const UvViewState& state, const vm::vec2d& delta, const vm::vec2d& distance);
vm::vec2d computeDistanceFromUvGrid(
  const UvViewState& state, const UvAdapter& adapter, const vm::vec2d& position);

/**
 * Snaps the delta by which the given points move such that one of them ends up on a line
 * of the UV grid. Rounds the delta to whole texels if none of the points ends up close to
 * a grid line, or if there is no grid because the adapter has no texture.
 *
 * @param state the state of the view
 * @param adapter the adapter
 * @param points the points in texel coordinates, must not be empty
 * @param delta the delta in texel coordinates
 * @return the snapped delta in texel coordinates
 */
vm::vec2d snapDeltaToUvGrid(
  const UvViewState& state,
  const UvAdapter& adapter,
  const std::vector<vm::vec2d>& points,
  const vm::vec2d& delta);

/**
 * Snaps an angle such that it differs from one of the given edge angles by a multiple of
 * 90 degrees.
 *
 * @param state the state of the view
 * @param angle the angle in degrees
 * @param edgeAngles the edge angles in degrees
 * @param distToOrigin the distance of the dragged point from the origin; the angle snaps
 * more easily the smaller it is
 * @return the snapped angle, or the given angle if it isn't close enough to snap
 */
double snapAngle(
  const UvViewState& state,
  double angle,
  const std::vector<double>& edgeAngles,
  double distToOrigin);

/**
 * Snaps shear factors such that shearing makes one of the given edges parallel to an
 * axis. The X factor changes Y coordinates in proportion to X coordinates, and the Y
 * factor changes X coordinates in proportion to Y coordinates.
 *
 * @param state the state of the view
 * @param factors the shear factors
 * @param edgeVectors the edge vectors
 * @param distToOrigin the distance of the dragged point from the origin along each axis;
 * the factors snap more easily the smaller it is
 * @return the shear factors, each snapped if it is close enough
 */
vm::vec2d snapShearFactors(
  const UvViewState& state,
  const vm::vec2d& factors,
  const std::vector<vm::vec2d>& edgeVectors,
  const vm::vec2d& distToOrigin);

void computeOriginHandleVertices(
  const UvViewState& state,
  const UvAdapter& adapter,
  vm::vec3d& x1,
  vm::vec3d& x2,
  vm::vec3d& y1,
  vm::vec3d& y2);
void computeScaleHandleVertices(
  const UvViewState& state,
  const UvAdapter& adapter,
  const vm::vec2d& pos,
  vm::vec3d& x1,
  vm::vec3d& x2,
  vm::vec3d& y1,
  vm::vec3d& y2);

/**
 * Chooses a light overlay color on dark textures and a dark one on bright textures, so UV
 * view overlays stay visible on any texture (mirrors the adaptive grid). The UV view
 * shows a single texture, so a decision from its average color is stable.
 */
RgbaF adaptiveOverlayColor(const gl::Texture* texture, float alpha);

} // namespace ui
} // namespace tb
