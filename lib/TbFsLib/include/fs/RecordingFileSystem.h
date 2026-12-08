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

#include "fs/FileSystem.h"

namespace tb::fs
{
class FileSystemRecord;

/**
 * Provides access to another file system and records what is read from it.
 *
 * Absolute paths, metadata and file stamps aren't recorded because they don't affect the
 * data that is read.
 *
 * This class isn't thread safe because it writes to a FileSystemRecord.
 */
class RecordingFileSystem : public FileSystem
{
private:
  const FileSystem& m_fs;
  FileSystemRecord& m_record;

public:
  RecordingFileSystem(const FileSystem& fs, FileSystemRecord& record);

  Result<std::filesystem::path> makeAbsolute(
    const std::filesystem::path& path) const override;

  PathInfo pathInfo(const std::filesystem::path& path) const override;

  /**
   * Always returns an error because the other file system cannot be modified.
   */
  Result<void> reload() override;

  const FileSystemMetadata* metadata(
    const std::filesystem::path& path, const std::string& key) const override;

  std::optional<FileStamp> fileStamp(const std::filesystem::path& path) const override;

protected:
  Result<std::vector<std::filesystem::path>> doFind(
    const std::filesystem::path& path, const TraversalMode& traversalMode) const override;
  Result<std::shared_ptr<File>> doOpenFile(
    const std::filesystem::path& path) const override;
};

} // namespace tb::fs
