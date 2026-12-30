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

#include "mdl/BrushFaceHandle.h"
#include "ui/UvAdapter.h"

#include <optional>

namespace tb
{
namespace mdl
{
class BrushFace;
} // namespace mdl

namespace ui
{

/**
 * Adapts the UV view to a single selected brush face.
 *
 * The view coordinates are the face's UV coordinates without offset and scale, and the
 * texel coordinates are its UV coordinates with offset and scale.
 */
class BrushFaceUvAdapter : public UvAdapter
{
private:
  std::optional<mdl::BrushFaceHandle> m_faceHandle;

public:
  /**
   * Returns no tools.
   */
  std::vector<std::unique_ptr<ToolController>> createTools(
    MapDocument& document, const UvViewState& state) override;

  bool update(const mdl::Selection& selection) override;
  bool valid() const override;

  /**
   * Returns the face, or nullptr if there is none.
   */
  const mdl::BrushFace* face() const;

  const gl::Material* material() const override;
  vm::plane3d plane() const override;

  vm::mat4x4d worldToView() const override;
  vm::mat4x4d viewToWorld() const override;
  vm::mat4x4d worldToTexels() const override;
  vm::mat4x4d texelsToWorld() const override;

  vm::vec3d cameraUp() const override;
  vm::vec3d center() const override;
  std::vector<vm::vec3d> vertices() const override;
  vm::vec3d defaultOrigin(const gl::Camera& camera) const override;

  /**
   * Returns false if the face's UV attributes are invalid, e.g. if its UV scale is 0.
   */
  bool canTransform() const override;

  /**
   * The handle lines are the lines of the UV grid, so there are none without a texture.
   */
  std::optional<vm::vec2d> closestHandleLines(
    const UvViewState& state, const vm::vec2d& point) const override;

  /**
   * Moves the texture on the face by changing the face's UV offset.
   */
  vm::vec2f translate(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec2f& delta,
    bool snap) const override;

  /**
   * Rotates the texture on the face by changing the face's UV rotation and offset. The
   * rotation snaps such that the texture's axes align with the face's edges.
   */
  vm::vec3d rotate(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec3d& from,
    const vm::vec3d& to,
    bool snap) const override;

  /**
   * Scales the texture on the face by changing the face's UV scale and offset. The handle
   * snaps to the face's vertices.
   */
  vm::vec3d scale(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec3d& from,
    const vm::vec3d& to,
    const vm::vec2b& axes,
    bool snap) const override;

  /**
   * Shears the texture on the face by changing the face's UV axes and offset, which has
   * no effect unless the map format supports arbitrary UV axes. The shear snaps such that
   * the texture's axes align with the face's edges.
   */
  void shear(
    mdl::Map& map,
    const UvViewState& state,
    const vm::vec3d& from,
    const vm::vec3d& to,
    const vm::vec2b& axes,
    bool snap) const override;

  void renderTarget(
    const UvViewState& state, render::RenderBatch& renderBatch) const override;

  /**
   * Renders the axes of the face's UV coordinates.
   */
  void renderOverlay(
    const UvViewState& state, render::RenderBatch& renderBatch) const override;
};

} // namespace ui
} // namespace tb
