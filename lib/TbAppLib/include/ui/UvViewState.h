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

#include "vm/vec.h"

namespace tb
{
namespace gl
{
class OrthographicCamera;
} // namespace gl

namespace ui
{

/**
 * The state that the tools of a UV view share, independent of what the view edits.
 */
struct UvViewState
{
  gl::OrthographicCamera& camera;

  /**
   * The number of grid stripes that the texture is divided into along each axis.
   */
  vm::vec2i subDivisions = {1, 1};

  /**
   * The position of the scaling origin / rotation center handle in world coordinates.
   */
  vm::vec3d origin = vm::vec3d{0, 0, 0};

  /**
   * Whether the zoom has been fitted to a target in a viewport that has the view's actual
   * size.
   */
  bool zoomValid = false;
};

} // namespace ui
} // namespace tb
