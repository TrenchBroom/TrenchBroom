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

#include "mdl/HitType.h"

#include "vm/ray.h"
#include "vm/vec.h"

#include <optional>

namespace tb
{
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

vm::vec2f snapDelta(
  const UvViewState& state, const vm::vec2f& delta, const vm::vec2f& distance);
vm::vec2f computeDistanceFromUvGrid(
  const UvViewState& state, const UvAdapter& adapter, const vm::vec3d& position);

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

} // namespace ui
} // namespace tb
