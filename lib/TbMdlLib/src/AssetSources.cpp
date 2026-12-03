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

#include "mdl/AssetSources.h"

#include "base/Logger.h"
#include "mdl/GameConfig.h"
#include "mdl/LoadShaders.h"

#include "kd/contracts.h"
#include "kd/result.h"

#include <algorithm>
#include <functional>

namespace tb::mdl
{

AssetSources::~AssetSources() = default;

GameAssetSources::GameAssetSources(
  const fs::FileSystem& fileSystem,
  const MaterialConfig& materialConfig,
  std::optional<Palette> palette,
  std::vector<Quake3Shader> shaders)
  : m_fileSystem{fileSystem}
  , m_materialConfig{materialConfig}
  , m_palette{std::move(palette)}
  , m_shaders{std::move(shaders)}
{
  contract_assert(
    std::ranges::is_sorted(m_shaders, std::less{}, &Quake3Shader::shaderPath));
}

const fs::FileSystem& GameAssetSources::fileSystem() const
{
  return m_fileSystem;
}

const MaterialConfig& GameAssetSources::materialConfig() const
{
  return m_materialConfig;
}

const std::optional<Palette>& GameAssetSources::palette() const
{
  return m_palette;
}

const Quake3Shader* GameAssetSources::findShader(
  const std::filesystem::path& materialPath) const
{
  return mdl::findShader(m_shaders, materialPath);
}

const std::vector<Quake3Shader>& GameAssetSources::shaders() const
{
  return m_shaders;
}

GameAssetSources loadAssetSources(
  const fs::FileSystem& fileSystem,
  const MaterialConfig& materialConfig,
  kdl::task_manager& taskManager,
  Logger& logger)
{
  auto palette = loadPalette(fileSystem, materialConfig.palette)
                 | kdl::transform_error([&](const auto& e) {
                     logger.error() << e.msg;
                     return std::optional<Palette>{};
                   })
                 | kdl::value();

  auto shaders = loadShaders(fileSystem, materialConfig, taskManager, logger)
                 | kdl::transform_error([&](const auto& e) {
                     logger.error() << "Could not load shaders: " << e.msg;
                     return std::vector<Quake3Shader>{};
                   })
                 | kdl::value();

  return {fileSystem, materialConfig, std::move(palette), std::move(shaders)};
}

} // namespace tb::mdl
