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

#include "fs/RecordingFileSystem.h"
#include "mdl/AssetSources.h"

namespace tb::mdl
{
class AssetDependencies;

/**
 * Provides access to other sources and records what is used in the given dependencies.
 *
 * The material config isn't recorded because it doesn't change while a map is open.
 *
 * This class isn't thread safe because it records to dependencies.
 */
class RecordingAssetSources : public AssetSources
{
private:
  const AssetSources& m_assetSources;
  AssetDependencies& m_dependencies;
  fs::RecordingFileSystem m_fileSystem;

public:
  RecordingAssetSources(
    const AssetSources& assetSources, AssetDependencies& dependencies);

  const fs::FileSystem& fileSystem() const override;
  const MaterialConfig& materialConfig() const override;
  const std::optional<Palette>& palette() const override;
  const Quake3Shader* findShader(
    const std::filesystem::path& materialPath) const override;
};

} // namespace tb::mdl
