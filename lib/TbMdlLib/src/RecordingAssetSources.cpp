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

#include "mdl/RecordingAssetSources.h"

#include "mdl/AssetDependencies.h"

namespace tb::mdl
{

RecordingAssetSources::RecordingAssetSources(
  const AssetSources& assetSources, AssetDependencies& dependencies)
  : m_assetSources{assetSources}
  , m_dependencies{dependencies}
  , m_fileSystem{assetSources.fileSystem(), dependencies.fileSystemRecord()}
{
}

const fs::FileSystem& RecordingAssetSources::fileSystem() const
{
  return m_fileSystem;
}

const MaterialConfig& RecordingAssetSources::materialConfig() const
{
  return m_assetSources.materialConfig();
}

const std::optional<Palette>& RecordingAssetSources::palette() const
{
  const auto& palette = m_assetSources.palette();
  m_dependencies.recordPalette(palette);
  return palette;
}

const Quake3Shader* RecordingAssetSources::findShader(
  const std::filesystem::path& materialPath) const
{
  const auto* shader = m_assetSources.findShader(materialPath);
  m_dependencies.recordShader(materialPath, shader);
  return shader;
}

} // namespace tb::mdl
