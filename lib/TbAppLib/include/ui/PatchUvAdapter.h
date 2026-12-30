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

#include "ui/UvAdapter.h"

#include "kd/flat_set.h"

#include <cstddef>

namespace tb
{
namespace mdl
{
class PatchNode;
} // namespace mdl

namespace ui
{

/**
 * Adapts the UV view to a single selected patch.
 *
 * Every control point of a patch has its own UV coordinates, so unlike for a face, the
 * texture stays fixed and the control points move over it. The view shows the patch in
 * texel coordinates, which are also its view and world coordinates. Without a texture,
 * the UV coordinates are shown as if there was a texture of 64 by 64 texels.
 *
 * Control points are identified by their indices into BezierPatch::controlPoints().
 */
class PatchUvAdapter : public UvAdapter
{
private:
  const mdl::PatchNode* m_patchNode = nullptr;
  size_t m_pointRowCount = 0;
  size_t m_pointColumnCount = 0;
  vm::vec2d m_textureSize = vm::vec2d{0, 0};
  kdl::flat_set<size_t> m_selectedControlPoints;

public:
  /**
   * Returns the tools that select control points and move the selected ones.
   */
  std::vector<std::unique_ptr<ToolController>> createTools(
    MapDocument& document, const UvViewState& state) override;

  /**
   * Takes the patch if it is the only selected patch. Deselects all control points if the
   * patch or its number of control points changed.
   *
   * @return true if the patch, its number of control points or the size of its texture
   * changed, since all of these change what the view shows
   */
  bool update(const mdl::Selection& selection) override;
  bool valid() const override;

  /**
   * Returns the patch node, or nullptr if there is none.
   */
  const mdl::PatchNode* patchNode() const;

  const kdl::flat_set<size_t>& selectedControlPoints() const;
  void setSelectedControlPoints(kdl::flat_set<size_t> indices);

  /**
   * Selects those of the given control points that aren't selected and deselects the
   * others.
   */
  void toggleControlPoints(const kdl::flat_set<size_t>& indices);

  /**
   * Returns the control points to rotate, scale and shear. These are the selected control
   * points, or all control points if none are selected.
   */
  kdl::flat_set<size_t> controlPointsToTransform() const;

  /**
   * Indicates whether the patch's surface contains the given point in texel coordinates.
   */
  bool containsPoint(const vm::vec2d& point) const;

  const gl::Material* material() const override;
  vm::plane3d plane() const override;

  vm::mat4x4d worldToView() const override;
  vm::mat4x4d viewToWorld() const override;
  vm::mat4x4d worldToTexels() const override;
  vm::mat4x4d texelsToWorld() const override;

  vm::vec3d cameraUp() const override;

  /**
   * Returns the center of the control points to transform.
   */
  vm::vec3d center() const override;

  /**
   * Returns the positions of all control points.
   */
  std::vector<vm::vec3d> vertices() const override;

  /**
   * Returns the center of the control points to transform.
   */
  vm::vec3d defaultOrigin(const gl::Camera& camera) const override;

  bool canTransform() const override;

  /**
   * The handle lines are the edges of the bounds of the control points to transform.
   */
  std::optional<vm::vec2d> closestHandleLines(
    const UvViewState& state, const vm::vec2d& point) const override;

  /**
   * Moves all control points, even if only some are selected. The control points snap to
   * the UV grid or move by whole texels.
   */
  vm::vec2f translate(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec2f& delta,
    bool snap) const override;

  /**
   * Like translate, but only moves the selected control points. Requires that at least
   * one control point is selected.
   */
  vm::vec2f translateSelectedControlPoints(
    mdl::Map& map, const UvViewState& state, const vm::vec2f& delta, bool snap) const;

  /**
   * Applies the given transformation of texel coordinates to the control points to
   * transform, with the origin as its center.
   */
  void transformAboutOrigin(
    mdl::Map& map, const UvViewState& state, const vm::mat4x4d& transform) const;

  /**
   * Rotates the control points to transform. The rotation snaps such that a line between
   * two neighboring control points aligns with the texture's axes.
   */
  vm::vec3d rotate(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec3d& from,
    const vm::vec3d& to,
    bool snap) const override;

  /**
   * Scales the control points to transform. The handle snaps to the UV grid or moves by
   * whole texels.
   */
  vm::vec3d scale(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec3d& from,
    const vm::vec3d& to,
    const vm::vec2b& axes,
    bool snap) const override;

  /**
   * Shears the control points to transform. The shear snaps such that a line between two
   * neighboring control points aligns with the texture's axes.
   */
  void shear(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec3d& from,
    const vm::vec3d& to,
    const vm::vec2b& axes,
    bool snap) const override;

  /**
   * Renders the patch's surface and the lines between its control points.
   */
  void renderTarget(
    const UvViewState& state, render::RenderBatch& renderBatch) const override;

  /**
   * Renders the control points. They appear on top of the handles because they take
   * precedence over them.
   */
  void renderOverlay(
    const UvViewState& state, render::RenderBatch& renderBatch) const override;
};

} // namespace ui
} // namespace tb
