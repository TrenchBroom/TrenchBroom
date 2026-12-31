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

#include <string>
#include <vector>

namespace tb
{
namespace gl
{
class Material;
}

namespace mdl
{
class BrushFaceHandle;
class Map;
class PatchNode;

/**
 * Returns the selected brush faces that have the given material. If neither brush faces
 * nor patches are selected, all brush faces in the map are considered. Hidden and locked
 * brush faces are skipped.
 */
std::vector<BrushFaceHandle> collectFacesWithMaterial(
  Map& map, const gl::Material& material);

/**
 * Returns the selected patches that have the given material. If neither brush faces nor
 * patches are selected, all patches in the map are considered. Hidden and locked patches
 * are skipped.
 */
std::vector<PatchNode*> collectPatchesWithMaterial(
  Map& map, const gl::Material& material);

/**
 * Sets the material of the given faces and patches and restores the selection afterwards.
 */
bool replaceMaterials(
  Map& map,
  const std::vector<BrushFaceHandle>& faces,
  const std::vector<PatchNode*>& patchNodes,
  const std::string& materialName);

} // namespace mdl
} // namespace tb
