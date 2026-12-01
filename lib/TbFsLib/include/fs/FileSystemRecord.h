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

#include "base/Result.h"
#include "fs/FileStamp.h"
#include "fs/TraversalMode.h"

#include "kd/path_hash.h"

#include <filesystem>
#include <optional>
#include <unordered_map>
#include <vector>

namespace tb::fs
{
class FileSystem;

enum class PathInfo;

/**
 * Records what was read from a file system in order to load something, and determines
 * whether reading it again would yield the same results.
 *
 * Besides the files that were opened, this includes paths that were looked up and folders
 * that were searched. This way, a record is also outdated if a file that was missing is
 * added, or if a file is overridden by another file.
 *
 * Use RecordingFileSystem to record what is read from a file system. This class isn't
 * thread safe.
 */
class FileSystemRecord
{
private:
  struct FindResult
  {
    std::filesystem::path path;
    TraversalMode traversalMode;
    Result<std::vector<std::filesystem::path>> result;
  };

  template <typename T>
  using PathMap = std::unordered_map<std::filesystem::path, T, kdl::path_hash>;

  PathMap<PathInfo> m_pathInfos;
  PathMap<std::optional<FileStamp>> m_fileStamps;
  std::vector<FindResult> m_findResults;

public:
  void recordPathInfo(const std::filesystem::path& path, PathInfo pathInfo);

  /**
   * Records the stamp of a file that is about to be opened. The stamp must be taken
   * before the file is opened so that the record is outdated if the file is modified
   * while it is being read.
   */
  void recordFileStamp(
    const std::filesystem::path& path, std::optional<FileStamp> fileStamp);

  void recordFindResult(
    const std::filesystem::path& path,
    const TraversalMode& traversalMode,
    Result<std::vector<std::filesystem::path>> result);

  /**
   * Indicates whether the given file system would still yield the recorded results. This
   * isn't the case if a file that was opened has no stamp, since there is no way to tell
   * whether it was modified.
   *
   * The file system should have been reloaded before because it may otherwise not know
   * about files that were added or removed.
   */
  bool isUpToDate(const FileSystem& fs) const;
};

} // namespace tb::fs
