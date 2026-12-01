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
#include "fs/FileStamp.h"
#include "fs/FileSystem.h"
#include "fs/VirtualFileSystem.h"

#include "kd/path_hash.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace tb
{
class Logger;

namespace fs
{
class ImageFileSystemBase;
} // namespace fs

namespace mdl
{
struct EnvironmentConfig;
struct GameConfig;

class GameFileSystem : public fs::FileSystem
{
private:
  fs::VirtualFileSystem m_virtualFs;

  // The mounted packages and wads by their paths
  std::unordered_map<
    std::filesystem::path,
    std::shared_ptr<fs::ImageFileSystemBase>,
    kdl::path_hash>
    m_images;

public:
  /**
   * Mounts all folders, packages and wads, replacing everything that was mounted before.
   * Packages and wads that are already mounted and haven't changed aren't opened again.
   *
   * Must not be called from several threads at once.
   */
  void initialize(
    const EnvironmentConfig& environmentConfig,
    const GameConfig& config,
    const std::filesystem::path& gamePath,
    const std::vector<std::filesystem::path>& additionalSearchPaths,
    const std::vector<std::filesystem::path>& wadSearchPaths,
    const std::vector<std::filesystem::path>& wadPaths,
    Logger& logger);

  Result<std::filesystem::path> makeAbsolute(
    const std::filesystem::path& path) const override;

  Result<void> reload() override;

  fs::PathInfo pathInfo(const std::filesystem::path& path) const override;
  const fs::FileSystemMetadata* metadata(
    const std::filesystem::path& path, const std::string& key) const override;
  std::optional<fs::FileStamp> fileStamp(
    const std::filesystem::path& path) const override;

private:
  Result<std::vector<std::filesystem::path>> doFind(
    const std::filesystem::path& path,
    const fs::TraversalMode& traversalMode) const override;
  Result<std::shared_ptr<fs::File>> doOpenFile(
    const std::filesystem::path& path) const override;

  void addDefaultAssetPaths(
    const EnvironmentConfig& environmentConfig, const GameConfig& config, Logger& logger);
  void addGameFileSystems(
    const GameConfig& config,
    const std::filesystem::path& gamePath,
    const std::vector<std::filesystem::path>& additionalSearchPaths,
    Logger& logger);
  void addSearchPath(
    const GameConfig& config,
    const std::filesystem::path& gamePath,
    const std::filesystem::path& searchPath,
    Logger& logger);
  void addFileSystemPath(const std::filesystem::path& path, Logger& logger);
  void addFileSystemPackages(
    const GameConfig& config, const std::filesystem::path& searchPath, Logger& logger);

  void mountWads(
    const std::filesystem::path& rootPath,
    const std::vector<std::filesystem::path>& wadSearchPaths,
    const std::vector<std::filesystem::path>& wadPaths,
    Logger& logger);

  using OpenImage = std::function<Result<std::unique_ptr<fs::ImageFileSystemBase>>(
    const std::filesystem::path&)>;

  /**
   * Mounts the image file at the given path. The image file is only opened if it wasn't
   * opened before or if it has changed since.
   */
  Result<void> mountImage(
    const std::filesystem::path& mountPath,
    const std::filesystem::path& imagePath,
    const OpenImage& openImage);
  void removeUnmountedImages();
};

} // namespace mdl
} // namespace tb
