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

#include "mdl/AssetManager.h"

#include "base/Logger.h"
#include "base/SimpleParserStatus.h"
#include "fs/DiskIO.h"
#include "gl/ResourceManager.h"
#include "gl/TextureResource.h"
#include "mdl/EntityDefinitionManager.h"
#include "mdl/EntityDefinitionUtils.h"
#include "mdl/EntityModelDataResource.h"
#include "mdl/EntityModelManager.h"
#include "mdl/GameFileSystem.h"
#include "mdl/GameInfo.h"
#include "mdl/LoadEntityDefinitions.h"
#include "mdl/LoadShaders.h"
#include "mdl/MaterialManager.h"
#include "mdl/Quake3Shader.h"

#include "kd/result.h"

#include <fmt/format.h>
#include <fmt/std.h>

namespace tb::mdl
{
namespace
{

std::optional<Palette> loadPaletteAndLogErrors(
  const GameFileSystem& fs, const GameInfo& gameInfo, Logger& logger)
{
  return loadPalette(fs, gameInfo.gameConfig.materialConfig.palette)
         | kdl::transform_error([&](auto e) {
             logger.error() << e.msg;
             return std::optional<Palette>{};
           })
         | kdl::value();
}

std::vector<Quake3Shader> loadShadersAndLogErrors(
  const GameFileSystem& fs,
  const GameInfo& gameInfo,
  kdl::task_manager& taskManager,
  Logger& logger)
{
  return loadShaders(fs, gameInfo.gameConfig.materialConfig, taskManager, logger)
         | kdl::transform_error([&](auto e) {
             logger.error() << "Could not load shaders: " << e.msg;
             return std::vector<Quake3Shader>{};
           })
         | kdl::value();
}

template <typename Resource>
auto makeCreateResource(gl::ResourceManager& resourceManager)
{
  return [&](auto resourceLoader) {
    auto resource = std::make_shared<Resource>(std::move(resourceLoader));
    resourceManager.addResource(resource);
    return resource;
  };
}

auto findEntityDefinitionFile(
  const GameConfig& gameConfig,
  const EntityDefinitionFileSpec& spec,
  const std::vector<std::filesystem::path>& searchPaths)
{
  if (spec.type == EntityDefinitionFileSpec::Type::Builtin)
  {
    return gameConfig.findConfigFile(spec.path);
  }

  if (spec.path.is_absolute())
  {
    return spec.path;
  }

  return fs::Disk::resolvePath(searchPaths, spec.path);
}

} // namespace

AssetManager::AssetManager(
  const EnvironmentConfig& environmentConfig,
  const GameInfo& gameInfo,
  kdl::task_manager& taskManager,
  gl::ResourceManager& resourceManager,
  Logger& logger)
  : m_environmentConfig{environmentConfig}
  , m_gameInfo{gameInfo}
  , m_taskManager{taskManager}
  , m_resourceManager{resourceManager}
  , m_logger{logger}
  , m_gameFileSystem{std::make_unique<GameFileSystem>()}
  , m_entityDefinitionManager{std::make_unique<EntityDefinitionManager>()}
  , m_entityModelManager{std::make_unique<EntityModelManager>(
      m_gameInfo,
      *m_gameFileSystem,
      makeCreateResource<EntityModelDataResource>(m_resourceManager),
      logger)}
  , m_materialManager{std::make_unique<MaterialManager>(
      makeCreateResource<gl::TextureResource>(m_resourceManager), logger)}
{
}

AssetManager::~AssetManager() = default;

void AssetManager::reload(const AssetConfig& config)
{
  if (m_shaders)
  {
    m_resourceManager.waitForLoading();
  }

  const auto& gameConfig = m_gameInfo.gameConfig;
  m_gameFileSystem->initialize(
    m_environmentConfig,
    gameConfig,
    config.gamePath,
    config.searchPaths,
    config.wadSearchPaths,
    config.wadPaths,
    m_logger);

  m_palette = loadPaletteAndLogErrors(*m_gameFileSystem, m_gameInfo, m_logger);
  m_shaders = std::make_shared<const std::vector<Quake3Shader>>(
    loadShadersAndLogErrors(*m_gameFileSystem, m_gameInfo, m_taskManager, m_logger));

  loadEntityDefinitions(config);
  m_entityModelManager->reload(m_shaders, m_palette);
  m_materialManager->reload(
    *m_gameFileSystem, gameConfig.materialConfig, *m_shaders, m_palette);
}

EntityDefinitionManager& AssetManager::entityDefinitionManager()
{
  return *m_entityDefinitionManager;
}

const EntityDefinitionManager& AssetManager::entityDefinitionManager() const
{
  return *m_entityDefinitionManager;
}

EntityModelManager& AssetManager::entityModelManager()
{
  return *m_entityModelManager;
}

const EntityModelManager& AssetManager::entityModelManager() const
{
  return *m_entityModelManager;
}

MaterialManager& AssetManager::materialManager()
{
  return *m_materialManager;
}

const MaterialManager& AssetManager::materialManager() const
{
  return *m_materialManager;
}

void AssetManager::loadEntityDefinitions(const AssetConfig& config)
{
  m_entityDefinitionManager->clear();

  if (const auto& spec = config.entityDefinitionFile)
  {
    const auto& gameConfig = m_gameInfo.gameConfig;

    const auto path =
      findEntityDefinitionFile(gameConfig, *spec, config.entityDefinitionSearchPaths);
    const auto& defaultColor = gameConfig.entityConfig.defaultColor;
    auto status = SimpleParserStatus{m_logger};

    mdl::loadEntityDefinitions(path, defaultColor, status)
      | kdl::transform([&](auto entityDefinitions) {
          m_logger.info() << fmt::format(
            "Loaded entity definition file {}", path.filename());

          addOrSetDefaultEntityLinkProperties(entityDefinitions);
          addOrConvertOriginProperties(entityDefinitions);

          m_entityDefinitionManager->setDefinitions(std::move(entityDefinitions));
        })
      | kdl::transform_error([&](auto e) {
          switch (spec->type)
          {
          case EntityDefinitionFileSpec::Type::Builtin:
            m_logger.error() << "Could not load builtin entity definition file '"
                             << spec->path << "': " << e.msg;
            break;
          case EntityDefinitionFileSpec::Type::External:
            m_logger.error() << "Could not load external entity definition file '"
                             << spec->path << "': " << e.msg;
            break;
          }
        });
  }
}

} // namespace tb::mdl
