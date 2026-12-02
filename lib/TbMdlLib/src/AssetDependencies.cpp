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

#include "mdl/AssetDependencies.h"

#include "mdl/AssetSources.h"

#include "kd/unpack.h"

#include <algorithm>

namespace tb::mdl
{
namespace
{

std::optional<Quake3Shader> toOptional(const Quake3Shader* shader)
{
  return shader ? std::optional{*shader} : std::nullopt;
}

} // namespace

fs::FileSystemRecord& AssetDependencies::fileSystemRecord()
{
  return m_fileSystemRecord;
}

void AssetDependencies::recordPalette(const std::optional<Palette>& palette)
{
  if (!m_palette)
  {
    m_palette = palette;
  }
}

void AssetDependencies::recordShader(
  const std::filesystem::path& materialPath, const Quake3Shader* shader)
{
  m_shaders.emplace(materialPath, toOptional(shader));
}

bool AssetDependencies::isUpToDate(const AssetSources& assetSources) const
{
  return (!m_palette || *m_palette == assetSources.palette())
         && std::ranges::all_of(
           m_shaders, kdl::unpack([&](const auto& materialPath, const auto& shader) {
             return toOptional(assetSources.findShader(materialPath)) == shader;
           }))
         && m_fileSystemRecord.isUpToDate(assetSources.fileSystem());
}

} // namespace tb::mdl
