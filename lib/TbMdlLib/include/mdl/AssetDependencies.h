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

#include "fs/FileSystemRecord.h"
#include "mdl/Palette.h"
#include "mdl/Quake3Shader.h"

#include "kd/path_hash.h"

#include <filesystem>
#include <optional>
#include <unordered_map>

namespace tb::mdl
{
class AssetSources;

/**
 * Records what an asset was loaded from, and determines whether loading it again would
 * yield the same result.
 *
 * Dependencies are recorded by RecordingAssetSources. This class isn't thread safe.
 */
class AssetDependencies
{
private:
  fs::FileSystemRecord m_fileSystemRecord;

  // The palette if it was used
  std::optional<std::optional<Palette>> m_palette;

  // The shaders that were looked up by material path
  std::unordered_map<std::filesystem::path, std::optional<Quake3Shader>, kdl::path_hash>
    m_shaders;

public:
  fs::FileSystemRecord& fileSystemRecord();

  void recordPalette(const std::optional<Palette>& palette);
  void recordShader(
    const std::filesystem::path& materialPath, const Quake3Shader* shader);

  /**
   * Indicates whether the given sources would still yield what was recorded. The file
   * system of the sources should have been reloaded before.
   */
  bool isUpToDate(const AssetSources& assetSources) const;
};

} // namespace tb::mdl
