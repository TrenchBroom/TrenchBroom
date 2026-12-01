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

#include "fs/RecordingFileSystem.h"

#include "fs/FileSystemRecord.h"
#include "fs/PathInfo.h"

namespace tb::fs
{

RecordingFileSystem::RecordingFileSystem(const FileSystem& fs, FileSystemRecord& record)
  : m_fs{fs}
  , m_record{record}
{
}

Result<std::filesystem::path> RecordingFileSystem::makeAbsolute(
  const std::filesystem::path& path) const
{
  return m_fs.makeAbsolute(path);
}

PathInfo RecordingFileSystem::pathInfo(const std::filesystem::path& path) const
{
  const auto result = m_fs.pathInfo(path);
  m_record.recordPathInfo(path, result);
  return result;
}

Result<void> RecordingFileSystem::reload()
{
  return Error{"A recording file system cannot be reloaded"};
}

const FileSystemMetadata* RecordingFileSystem::metadata(
  const std::filesystem::path& path, const std::string& key) const
{
  return m_fs.metadata(path, key);
}

std::optional<FileStamp> RecordingFileSystem::fileStamp(
  const std::filesystem::path& path) const
{
  return m_fs.fileStamp(path);
}

Result<std::vector<std::filesystem::path>> RecordingFileSystem::doFind(
  const std::filesystem::path& path, const TraversalMode& traversalMode) const
{
  const auto result = m_fs.find(path, traversalMode);
  m_record.recordFindResult(path, traversalMode, result);
  return result;
}

Result<std::shared_ptr<File>> RecordingFileSystem::doOpenFile(
  const std::filesystem::path& path) const
{
  m_record.recordFileStamp(path, m_fs.fileStamp(path));
  return m_fs.openFile(path);
}

} // namespace tb::fs
