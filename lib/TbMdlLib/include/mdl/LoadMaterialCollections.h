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

#include "base/Result.h"
#include "gl/TextureResource.h"

#include <filesystem>
#include <vector>

namespace tb
{
class Logger;

namespace gl
{
class Material;
class MaterialCollection;
} // namespace gl

namespace mdl
{
class AssetSources;
class GameAssetSources;

/**
 * Loads the material with the given path. If there is a shader for the material, the
 * material is loaded from that shader.
 *
 * The given shaders must be sorted as returned by loadShaders.
 */
Result<gl::Material> loadMaterial(
  const AssetSources& assetSources,
  const std::filesystem::path& materialPath,
  const gl::CreateTextureResource& createResource,
  Logger& logger);

/**
 * Loads all materials and groups them into collections. Materials that have a shader are
 * loaded from that shader.
 *
 * The given shaders must be sorted as returned by loadShaders.
 */
Result<std::vector<gl::MaterialCollection>> loadMaterialCollections(
  const GameAssetSources& assetSources,
  const gl::CreateTextureResource& createResource,
  Logger& logger);

} // namespace mdl
} // namespace tb
