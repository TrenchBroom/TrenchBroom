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

#include "mdl/Palette.h"
#include "mdl/Quake3Shader.h"

#include <filesystem>
#include <optional>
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

/**
 * Provides everything that assets such as materials and entity models are loaded from.
 */
class AssetSources
{
public:
  virtual ~AssetSources();

  virtual const fs::FileSystem& fileSystem() const = 0;
  virtual const MaterialConfig& materialConfig() const = 0;
  virtual const std::optional<Palette>& palette() const = 0;

  /**
   * Finds the shader for the material with the given path, ignoring the path's extension.
   *
   * @return the shader, or null if there is no shader for the given path
   */
  virtual const Quake3Shader* findShader(
    const std::filesystem::path& materialPath) const = 0;
};

/**
 * Provides a file system along with the palette and the shaders that were loaded from it.
 * The file system and the material config must outlive this object.
 */
class GameAssetSources : public AssetSources
{
private:
  const fs::FileSystem& m_fileSystem;
  const MaterialConfig& m_materialConfig;
  std::optional<Palette> m_palette;
  std::vector<Quake3Shader> m_shaders;

public:
  /**
   * @param shaders the shaders, must be sorted as returned by loadShaders
   */
  GameAssetSources(
    const fs::FileSystem& fileSystem,
    const MaterialConfig& materialConfig,
    std::optional<Palette> palette = std::nullopt,
    std::vector<Quake3Shader> shaders = {});

  const fs::FileSystem& fileSystem() const override;
  const MaterialConfig& materialConfig() const override;
  const std::optional<Palette>& palette() const override;
  const Quake3Shader* findShader(
    const std::filesystem::path& materialPath) const override;

  const std::vector<Quake3Shader>& shaders() const;
};

/**
 * Loads the palette and the shaders from the given file system. Logs an error if either
 * of them cannot be loaded and continues without it.
 */
GameAssetSources loadAssetSources(
  const fs::FileSystem& fileSystem,
  const MaterialConfig& materialConfig,
  kdl::task_manager& taskManager,
  Logger& logger);

} // namespace mdl
} // namespace tb
