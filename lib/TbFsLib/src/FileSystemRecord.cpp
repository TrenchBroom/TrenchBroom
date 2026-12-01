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

#include "fs/FileSystemRecord.h"

#include "fs/FileSystem.h"
#include "fs/PathInfo.h"

#include "kd/unpack.h"

#include <algorithm>

namespace tb::fs
{

void FileSystemRecord::recordPathInfo(
  const std::filesystem::path& path, const PathInfo pathInfo)
{
  m_pathInfos.emplace(path, pathInfo);
}

void FileSystemRecord::recordFileStamp(
  const std::filesystem::path& path, std::optional<FileStamp> fileStamp)
{
  // Keep the first stamp if the file is opened more than once. If it was modified in the
  // meantime, the first stamp doesn't match the file anymore.
  m_fileStamps.emplace(path, std::move(fileStamp));
}

void FileSystemRecord::recordFindResult(
  const std::filesystem::path& path,
  const TraversalMode& traversalMode,
  Result<std::vector<std::filesystem::path>> result)
{
  m_findResults.push_back({path, traversalMode, std::move(result)});
}

bool FileSystemRecord::isUpToDate(const FileSystem& fs) const
{
  return std::ranges::all_of(
           m_pathInfos, kdl::unpack([&](const auto& path, const auto& pathInfo) {
             return fs.pathInfo(path) == pathInfo;
           }))
         && std::ranges::all_of(
           m_fileStamps, kdl::unpack([&](const auto& path, const auto& fileStamp) {
             return fileStamp && fs.fileStamp(path) == fileStamp;
           }))
         && std::ranges::all_of(m_findResults, [&](const auto& findResult) {
              return fs.find(findResult.path, findResult.traversalMode)
                     == findResult.result;
            });
}

} // namespace tb::fs
