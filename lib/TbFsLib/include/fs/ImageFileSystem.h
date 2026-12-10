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
#include "fs/CachedFileTree.h"
#include "fs/FileStamp.h"
#include "fs/FileSystem.h"
#include "fs/FileSystemMetadata.h"

#include "kd/contracts.h"
#include "kd/result.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <unordered_map>

namespace tb::fs
{
class CFile;
class File;

using GetImageFile = std::function<Result<std::shared_ptr<File>>()>;

using ImageFileEntry = CachedFileEntry<GetImageFile>;
using ImageDirectoryEntry = CachedDirectoryEntry<GetImageFile>;
using ImageEntry = CachedEntry<GetImageFile>;

class ImageFileSystemBase : public FileSystem
{
protected:
  ImageEntry m_root;
  std::unordered_map<std::string, FileSystemMetadata> m_metadata;
  std::optional<FileStamp> m_fileStamp;

  /**
   * Guards m_root and m_metadata against concurrent reload() and reads. Only reload()
   * and the read-only pathInfo/metadata/doFind/doOpenFile paths take this lock -
   * addFile() runs solely from within doReadDirectory(), itself only ever called from
   * reload() while the exclusive lock is already held, so it needs no lock of its own.
   *
   * unique_ptr, not a plain std::shared_mutex member, because ImageFileSystemBase must
   * stay movable.
   */
  mutable std::unique_ptr<std::shared_mutex> m_mutex =
    std::make_unique<std::shared_mutex>();

  ImageFileSystemBase();

public:
  ImageFileSystemBase(ImageFileSystemBase&&) noexcept;
  ImageFileSystemBase& operator=(ImageFileSystemBase&&) noexcept;

  ~ImageFileSystemBase() override;

  Result<std::filesystem::path> makeAbsolute(
    const std::filesystem::path& path) const override;

  Result<void> reload() override;

  void setMetadata(std::unordered_map<std::string, FileSystemMetadata> metadata);

  /**
   * Returns the stamp of the image file, or nullopt if it wasn't set.
   */
  const std::optional<FileStamp>& fileStamp() const;

  /**
   * Sets the stamp of the image file. The files contained in it have the same stamp.
   */
  void setFileStamp(FileStamp fileStamp);

protected:
  void addFile(const std::filesystem::path& path, GetImageFile getFile);

  PathInfo pathInfo(const std::filesystem::path& path) const override;

  const FileSystemMetadata* metadata(
    const std::filesystem::path& path, const std::string& key) const override;

  std::optional<FileStamp> fileStamp(const std::filesystem::path& path) const override;

private:
  Result<std::vector<std::filesystem::path>> doFind(
    const std::filesystem::path& path, const TraversalMode& traversalMode) const override;
  Result<std::shared_ptr<File>> doOpenFile(
    const std::filesystem::path& path) const override;

  virtual Result<void> doReadDirectory() = 0;
};

template <typename FileType>
class ImageFileSystem : public ImageFileSystemBase
{
protected:
  std::shared_ptr<FileType> m_file;

public:
  explicit ImageFileSystem(std::shared_ptr<FileType> file)
    : m_file{std::move(file)}
  {
    contract_pre(m_file != nullptr);
  }
};

std::unordered_map<std::string, FileSystemMetadata> makeImageFileSystemMetadata(
  std::filesystem::path imageFilePath);

template <typename T, typename... Args>
Result<std::unique_ptr<T>> createImageFileSystem(Args&&... args)
{
  auto fs = std::make_unique<T>(std::forward<Args>(args)...);
  return fs->reload() | kdl::transform([&]() { return std::move(fs); });
}

} // namespace tb::fs
