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

#include "kd/flat_set.h"

#include "vm/mat.h"
#include "vm/vec.h"

#include <cstddef>
#include <string>
#include <vector>

namespace tb::mdl
{
class BezierPatch;
class BrushFace;
class Map;

void convertSelectionToPatches(Map& map, size_t pointRowCount, size_t pointColumnCount);

bool resamplePatches(Map& map, size_t pointRowCount, size_t pointColumnCount);

/**
 * Transforms the positions of the control points at the given positions in all selected
 * patches.
 *
 * Control points are addressed by position so that coincident control points, even in
 * different patches, move together.
 *
 * @param map the map
 * @param controlPointPositions the positions of the control points to transform
 * @param transform the transformation to apply
 * @return true if the control points were transformed
 */
bool transformControlPointPositions(
  Map& map,
  const std::vector<vm::vec3d>& controlPointPositions,
  const vm::mat4x4d& transform);

/**
 * Transforms the UV coordinates of the control points with the given indices into the
 * control points of the selected patch. Exactly one patch must be selected.
 *
 * Control points are addressed by index because coincident control points can have
 * different UV coordinates.
 *
 * @param map the map
 * @param controlPointIndices the indices of the control points to transform
 * @param transform the transformation to apply
 * @return true if the UV coordinates were transformed
 */
bool transformControlPointUvs(
  Map& map,
  const kdl::flat_set<size_t>& controlPointIndices,
  const vm::mat4x4d& transform);

bool setPatchMaterial(Map& map, const std::string& materialName);

/**
 * Wraps the material of the given face around all selected patches, see wrapUv.
 */
bool copyUvToPatches(Map& map, const BrushFace& sourceFace);

/**
 * Wraps the material of the given patch around all selected patches, see wrapUv.
 */
bool copyUvToPatches(Map& map, const BezierPatch& sourcePatch);

} // namespace tb::mdl
