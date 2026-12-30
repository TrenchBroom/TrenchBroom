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

#include "vm/mat.h"
#include "vm/plane.h"
#include "vm/vec.h"

#include <memory>
#include <optional>
#include <vector>

namespace tb
{
namespace gl
{
class Camera;
class Material;
} // namespace gl

namespace mdl
{
class Map;
class Selection;
} // namespace mdl

namespace render
{
class RenderBatch;
} // namespace render

namespace ui
{
class MapDocument;
class ToolController;
struct UvViewState;

/**
 * Adapts the UV view to the object whose UV coordinates it edits, its target.
 *
 * The UV view shows the target in a plane. Points in that plane have view coordinates,
 * which are two-dimensional coordinates in the plane, and texel coordinates, which are
 * the coordinates of the texture's texels at those points.
 */
class UvAdapter
{
public:
  virtual ~UvAdapter() = default;

  /**
   * Creates the tools that the view only needs for this kind of target. They take
   * precedence over the view's other tools.
   *
   * The tools may refer to the given document, the given state and this adapter, so they
   * must not be used after any of these are destroyed.
   */
  virtual std::vector<std::unique_ptr<ToolController>> createTools(
    MapDocument& document, const UvViewState& state) = 0;

  /**
   * Takes the target from the given selection.
   *
   * @return true if the target changed
   */
  virtual bool update(const mdl::Selection& selection) = 0;

  /**
   * Indicates whether there is a target. The remaining functions require one.
   */
  virtual bool valid() const = 0;

  /**
   * Returns the target's material, or nullptr if it has none.
   */
  virtual const gl::Material* material() const = 0;

  /**
   * Returns the plane in which the view shows the target, in world coordinates.
   */
  virtual vm::plane3d plane() const = 0;

  /**
   * Returns the transformation from world coordinates to view coordinates. The z
   * component of the result is the distance from the plane.
   */
  virtual vm::mat4x4d worldToView() const = 0;

  /**
   * Returns the inverse of worldToView().
   */
  virtual vm::mat4x4d viewToWorld() const = 0;

  /**
   * Returns the transformation from world coordinates to texel coordinates. The z
   * component of the result is the distance from the plane.
   */
  virtual vm::mat4x4d worldToTexels() const = 0;

  /**
   * Returns the inverse of worldToTexels().
   */
  virtual vm::mat4x4d texelsToWorld() const = 0;

  /**
   * Returns the direction in world coordinates that points up in the view.
   */
  virtual vm::vec3d cameraUp() const = 0;

  /**
   * Returns the point in world coordinates that the view centers on. The origin snaps to
   * it.
   */
  virtual vm::vec3d center() const = 0;

  /**
   * Returns the target's vertices in world coordinates. The view fits them into its
   * viewport, and the origin snaps to them.
   */
  virtual std::vector<vm::vec3d> vertices() const = 0;

  /**
   * Returns the origin in world coordinates that the view starts with for a new target.
   */
  virtual vm::vec3d defaultOrigin(const gl::Camera& camera) const = 0;

  /**
   * Indicates whether the target's UV coordinates can be rotated, scaled and sheared.
   */
  virtual bool canTransform() const = 0;

  /**
   * Finds the lines closest to a point that can be dragged to scale or shear the target's
   * UV coordinates. These handle lines are parallel to the axes of the texel coordinates.
   *
   * @param state the state of the view
   * @param point the point in texel coordinates
   * @return the X coordinate of the closest vertical line and the Y coordinate of the
   * closest horizontal line in texel coordinates, or nullopt if there are no handle lines
   */
  virtual std::optional<vm::vec2d> closestHandleLines(
    const UvViewState& state, const vm::vec2d& point) const = 0;

  /**
   * Changes the target's UV coordinates such that whatever the user drags in the view
   * moves by the given delta.
   *
   * @param map the map that contains the target
   * @param state the state of the view
   * @param delta the delta in view coordinates
   * @param snap whether to snap the delta
   * @return the delta in view coordinates that was applied, which differs from the given
   * delta if it was snapped
   */
  virtual vm::vec2f translate(
    mdl::Map& map, const UvViewState& state, const vm::vec2f& delta, bool snap) const = 0;

  /**
   * Changes the target's UV coordinates such that whatever the user drags in the view
   * rotates about the origin. Requires canTransform().
   *
   * The points are in world coordinates because rotating the UV coordinates of a face
   * also rotates its view coordinates.
   *
   * @param map the map that contains the target
   * @param state the state of the view
   * @param from the point that the user drags
   * @param to the point to rotate towards
   * @param snap whether to snap the rotation
   * @return the point that the dragged point was moved to, which may not be in the
   * direction of the given point, e.g. if the rotation was snapped
   */
  virtual vm::vec3d rotate(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec3d& from,
    const vm::vec3d& to,
    bool snap) const = 0;

  /**
   * Changes the target's UV coordinates such that whatever the user drags in the view is
   * scaled about the origin. Requires canTransform(). A scale of 0 is not applied.
   *
   * @param map the map that contains the target
   * @param state the state of the view
   * @param from the position in world coordinates of the handle that the user drags
   * @param to the position in world coordinates to move the handle to
   * @param axes the axes of the view coordinates to scale along
   * @param snap whether to snap the handle
   * @return the position in world coordinates that the handle was moved to
   */
  virtual vm::vec3d scale(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec3d& from,
    const vm::vec3d& to,
    const vm::vec2b& axes,
    bool snap) const = 0;

  /**
   * Changes the target's UV coordinates such that whatever the user drags in the view is
   * sheared about the origin. Requires canTransform().
   *
   * Shearing along both axes can't be split into steps. To update the shear during a
   * drag, undo the previous one and shear from the drag's initial point again.
   *
   * @param map the map that contains the target
   * @param state the state of the view
   * @param from the position in world coordinates of the point that the user drags
   * @param to the position in world coordinates to move the point to
   * @param axes for each axis of the view coordinates, whether to shear in proportion to
   * the distance from the origin along that axis
   * @param snap whether to snap the shear
   */
  virtual void shear(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec3d& from,
    const vm::vec3d& to,
    const vm::vec2b& axes,
    bool snap) const = 0;

  /**
   * Renders the target. The view renders the handles of its tools on top.
   */
  virtual void renderTarget(
    const UvViewState& state, render::RenderBatch& renderBatch) const = 0;

  /**
   * Renders the parts of the target that appear on top of the handles.
   */
  virtual void renderOverlay(
    const UvViewState& state, render::RenderBatch& renderBatch) const = 0;
};

} // namespace ui
} // namespace tb
