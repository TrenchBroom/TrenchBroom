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

#include <filesystem>
#include <vector>

namespace kdl
{
class task_manager;
}

namespace tb
{
class Logger;

namespace fs
{
class FileSystem;
} // namespace fs

namespace mdl
{
struct MaterialConfig;
class Quake3Shader;

/**
 * Loads all shaders. The returned shaders are sorted by their paths, and each path is
 * unique.
 */
Result<std::vector<Quake3Shader>> loadShaders(
  const fs::FileSystem& fs,
  const MaterialConfig& materialConfig,
  kdl::task_manager& taskManager,
  Logger& logger);

/**
 * Finds the shader for the material with the given path, ignoring the path's extension.
 *
 * @param shaders the shaders to search, must be sorted as returned by loadShaders
 * @param materialPath the path of the material
 * @return the shader, or null if there is no shader for the given path
 */
const Quake3Shader* findShader(
  const std::vector<Quake3Shader>& shaders, const std::filesystem::path& materialPath);

} // namespace mdl
} // namespace tb
