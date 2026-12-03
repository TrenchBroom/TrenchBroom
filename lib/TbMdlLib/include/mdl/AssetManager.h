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

#include "mdl/EntityDefinitionFileSpec.h"
#include "mdl/Palette.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace kdl
{
class task_manager;
}

namespace tb
{
class Logger;

namespace gl
{
class ResourceManager;
}

namespace mdl
{
class EntityDefinitionManager;
class EntityModelManager;
class GameFileSystem;
class MaterialManager;
class Quake3Shader;

struct EnvironmentConfig;
struct GameInfo;

/**
 * Determines where the assets of a map are loaded from.
 */
struct AssetConfig
{
  std::filesystem::path gamePath;

  // the enabled mods
  std::vector<std::filesystem::path> searchPaths;

  std::vector<std::filesystem::path> wadSearchPaths;
  std::vector<std::filesystem::path> wadPaths;

  std::optional<EntityDefinitionFileSpec> entityDefinitionFile;
  std::vector<std::filesystem::path> entityDefinitionSearchPaths;
};

/**
 * Loads and owns the assets of a map: the game file system and everything that is loaded
 * from it, such as entity definitions, entity models, and materials.
 */
class AssetManager
{
private:
  const EnvironmentConfig& m_environmentConfig;
  const GameInfo& m_gameInfo;
  kdl::task_manager& m_taskManager;
  gl::ResourceManager& m_resourceManager;
  Logger& m_logger;

  bool m_assetsLoaded = false;

  std::unique_ptr<GameFileSystem> m_gameFileSystem;

  // the palette and the shaders are shared by the materials and the entity models
  std::optional<Palette> m_palette;
  std::vector<Quake3Shader> m_shaders;

  std::unique_ptr<EntityDefinitionManager> m_entityDefinitionManager;
  std::unique_ptr<EntityModelManager> m_entityModelManager;
  std::unique_ptr<MaterialManager> m_materialManager;

public:
  AssetManager(
    const EnvironmentConfig& environmentConfig,
    const GameInfo& gameInfo,
    kdl::task_manager& taskManager,
    gl::ResourceManager& resourceManager,
    Logger& logger);
  ~AssetManager();

  /**
   * Loads all assets from the locations given by the given config. This invalidates all
   * pointers to assets that were loaded before.
   *
   * Waits for resources that are still being loaded, since they may read from the game
   * file system, the shaders and the palette.
   */
  void reload(const AssetConfig& config);

  EntityDefinitionManager& entityDefinitionManager();
  const EntityDefinitionManager& entityDefinitionManager() const;

  EntityModelManager& entityModelManager();
  const EntityModelManager& entityModelManager() const;

  MaterialManager& materialManager();
  const MaterialManager& materialManager() const;

private:
  void loadEntityDefinitions(const AssetConfig& config);
};

} // namespace mdl
} // namespace tb
