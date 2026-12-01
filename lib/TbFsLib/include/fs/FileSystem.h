/*
 Copyright (C) 2010 Kristian Duske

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
#include "fs/File.h"
#include "fs/FileStamp.h"
#include "fs/FileSystemMetadata.h"
#include "fs/PathMatcher.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace tb::fs
{
enum class PathInfo;
struct TraversalMode;

/** A FileSystem provides access to a hierarchy of files and directories, abstracting
 * over how they are physically stored, e.g. on disk or inside an archive.
 *
 * Every FileSystem implementation is case insensitive in one direction only: paths
 * passed *into* pathInfo(), find(), openFile() and path matchers are matched without
 * regard to case, but paths returned *from* find() always reflect the true stored
 * case of every path component - the on-disk case for DiskFileSystem, the in-archive
 * case for ImageFileSystemBase-derived filesystems - never the case the caller
 * queried with, and never all-lowercase. This holds even for the portion of a
 * returned path that was already covered by a case-mismatched search path passed to
 * find().
 */
class FileSystem
{
public:
  virtual ~FileSystem();

  /** Return an absolute path for the given relative path.
   *
   * @return an absolute path or an error if the given path is already an absolute path or
   * if the given path is invalid
   */
  virtual Result<std::filesystem::path> makeAbsolute(
    const std::filesystem::path& path) const = 0;

  /** Indicates whether the given path denotes a file, a directory, or is unknown. The
   * given path is matched case insensitively.
   */
  virtual PathInfo pathInfo(const std::filesystem::path& path) const = 0;

  /** Reloads this file system, refreshing any cached view of its contents from the
   * underlying storage.
   */
  virtual Result<void> reload() = 0;

  /** Returns the meta data associated with the given path and key, or null if no metadata
   * is associated with the given path and key.
   */
  virtual const FileSystemMetadata* metadata(
    const std::filesystem::path& path, const std::string& key) const = 0;

  /** Returns a stamp that identifies the current state of the file at the given path, or
   * nullopt if the given path does not denote a file or if its state cannot be
   * identified. If the stamps that were returned for a path at two different times are
   * equal, then the file can be assumed to be unmodified. The given path is matched case
   * insensitively.
   */
  virtual std::optional<FileStamp> fileStamp(const std::filesystem::path& path) const = 0;

  /** Returns a vector of paths listing the contents of the directory  at the given path
   * that satisfy the given path matcher. The returned paths are relative to the root of
   * this file system. The given path is matched case insensitively, but every returned
   * path reflects the true stored case of each of its components, regardless of the
   * case of the given path.
   *
   * @param path the path to the directory to search
   * @param traversalMode the traversal mode
   * @param pathMatcher only return paths that satisfy this path matcher
   */
  Result<std::vector<std::filesystem::path>> find(
    const std::filesystem::path& path,
    const TraversalMode& traversalMode,
    const PathMatcher& pathMatcher = matchAnyPath) const;

  /** Open a file at the given path and return it. The given path is matched case
   * insensitively.
   */
  Result<std::shared_ptr<File>> openFile(const std::filesystem::path& path) const;

protected:
  virtual Result<std::vector<std::filesystem::path>> doFind(
    const std::filesystem::path& path, const TraversalMode& traversalMode) const = 0;
  virtual Result<std::shared_ptr<File>> doOpenFile(
    const std::filesystem::path& path) const = 0;
};

class WritableFileSystem : public virtual FileSystem
{
public:
  ~WritableFileSystem() override;

  Result<void> createFileAtomic(
    const std::filesystem::path& path, const std::string& contents);
  Result<void> createFile(const std::filesystem::path& path, const std::string& contents);
  Result<bool> createDirectory(const std::filesystem::path& path);
  Result<bool> deleteFile(const std::filesystem::path& path);
  Result<void> copyFile(
    const std::filesystem::path& sourcePath, const std::filesystem::path& destPath);
  Result<void> moveFile(
    const std::filesystem::path& sourcePath, const std::filesystem::path& destPath);
  Result<void> renameDirectory(
    const std::filesystem::path& sourcePath, const std::filesystem::path& destPath);

private:
  virtual Result<void> doCreateFile(
    const std::filesystem::path& path, const std::string& contents) = 0;
  virtual Result<bool> doCreateDirectory(const std::filesystem::path& path) = 0;
  virtual Result<bool> doDeleteFile(const std::filesystem::path& path) = 0;
  virtual Result<void> doCopyFile(
    const std::filesystem::path& sourcePath, const std::filesystem::path& destPath) = 0;
  virtual Result<void> doMoveFile(
    const std::filesystem::path& sourcePath, const std::filesystem::path& destPath) = 0;
  virtual Result<void> doRenameDirectory(
    const std::filesystem::path& sourcePath, const std::filesystem::path& destPath) = 0;
};

} // namespace tb::fs
