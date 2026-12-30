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


#include "vm/bbox.h"
#include "vm/plane.h"

#include <algorithm>
#include <functional>
#include <ranges>
#include <utility>

namespace tb
{
namespace gl
{
class Camera;
}

namespace mdl
{
struct VertexHandle;
struct EdgeHandle;
struct FaceHandle;
struct ControlPointHandle;
} // namespace mdl

namespace render
{
class RenderBatch;
class RenderContext;
} // namespace render

namespace ui
{

class Lasso
{
private:
  const gl::Camera& m_camera;
  const double m_distance;
  const vm::vec3d m_start;
  vm::vec3d m_cur;

public:
  Lasso(const gl::Camera& camera, double distance, const vm::vec3d& point);

  void update(const vm::vec3d& point);

  /**
   * Copies the handles that the lasso selects to the given output iterator. The given
   * projection must return a position or a node handle for each handle.
   */
  template <std::ranges::range R, typename O, typename P = std::identity>
  void selected(R&& handles, O out, P proj = P{}) const
  {
    const auto plane = getPlane();
    const auto box = getBox(getTransform());

    std::ranges::copy_if(
      handles,
      out,
      [&](const auto& handle) { return selects(handle, plane, box); },
      std::move(proj));
  }

private:
  bool selects(
    const vm::vec3d& point, const vm::plane3d& plane, const vm::bbox2d& box) const;
  bool selects(
    const mdl::VertexHandle& handle,
    const vm::plane3d& plane,
    const vm::bbox2d& box) const;
  bool selects(
    const mdl::EdgeHandle& handle, const vm::plane3d& plane, const vm::bbox2d& box) const;
  bool selects(
    const mdl::FaceHandle& handle, const vm::plane3d& plane, const vm::bbox2d& box) const;
  bool selects(
    const mdl::ControlPointHandle& handle,
    const vm::plane3d& plane,
    const vm::bbox2d& box) const;
  std::optional<vm::vec3d> project(
    const vm::vec3d& point, const vm::plane3d& plane) const;

public:
  void render(
    render::RenderContext& renderContext, render::RenderBatch& renderBatch) const;

private:
  vm::plane3d getPlane() const;
  vm::mat4x4d getTransform() const;
  vm::bbox2d getBox(const vm::mat4x4d& transform) const;
};

} // namespace ui
} // namespace tb
