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

#include "mdl/GameFileSystem.h"

#include "base/Logger.h"
#include "fs/DiskFileSystem.h"
#include "fs/DiskIO.h"
#include "fs/DkPakFileSystem.h"
#include "fs/IdPakFileSystem.h"
#include "fs/ImageFileSystem.h"
#include "fs/PathInfo.h"
#include "fs/TraversalMode.h"
#include "fs/WadFileSystem.h"
#include "fs/ZipFileSystem.h"
#include "mdl/EnvironmentConfig.h"
#include "mdl/GameConfig.h"

#include "kd/ranges/as_rvalue_view.h"
#include "kd/result_fold.h"
#include "kd/string_compare.h"
#include "kd/string_compare_natural.h"
#include "kd/unpack.h"

#include <memory>
#include <ranges>

namespace tb::mdl
{
namespace
{

template <typename T>
Result<std::unique_ptr<fs::ImageFileSystemBase>> openImage(
  const std::filesystem::path& path)
{
  return fs::Disk::openFile(path) | kdl::and_then([](auto file) {
           return fs::createImageFileSystem<T>(std::move(file));
         })
         | kdl::transform([](auto fs) {
             return std::unique_ptr<fs::ImageFileSystemBase>{std::move(fs)};
           });
}

Result<std::unique_ptr<fs::ImageFileSystemBase>> openPackage(
  const std::string& packageFormat, const std::filesystem::path& path)
{
  if (kdl::ci::str_is_equal(packageFormat, "idpak"))
  {
    return openImage<fs::IdPakFileSystem>(path);
  }
  else if (kdl::ci::str_is_equal(packageFormat, "dkpak"))
  {
    return openImage<fs::DkPakFileSystem>(path);
  }
  else if (kdl::ci::str_is_equal(packageFormat, "zip"))
  {
    return openImage<fs::ZipFileSystem>(path);
  }
  return Error{"Unknown package format: " + packageFormat};
}

} // namespace

void GameFileSystem::initialize(
  const EnvironmentConfig& environmentConfig,
  const GameConfig& gameConfig,
  const std::filesystem::path& gamePath,
  const std::vector<std::filesystem::path>& additionalSearchPaths,
  const std::vector<std::filesystem::path>& wadSearchPaths,
  const std::vector<std::filesystem::path>& wadPaths,
  Logger& logger)
{
  m_virtualFs.unmountAll();

  addDefaultAssetPaths(environmentConfig, gameConfig, logger);

  if (!gamePath.empty() && fs::Disk::pathInfo(gamePath) == fs::PathInfo::Directory)
  {
    addGameFileSystems(gameConfig, gamePath, additionalSearchPaths, logger);
  }

  mountWads(gameConfig.materialConfig.root, wadSearchPaths, wadPaths, logger);

  removeUnmountedImages();
}

Result<std::filesystem::path> GameFileSystem::makeAbsolute(
  const std::filesystem::path& path) const
{
  return m_virtualFs.makeAbsolute(path);
}

Result<void> GameFileSystem::reload()
{
  return m_virtualFs.reload();
}

fs::PathInfo GameFileSystem::pathInfo(const std::filesystem::path& path) const
{
  return m_virtualFs.pathInfo(path);
}

const fs::FileSystemMetadata* GameFileSystem::metadata(
  const std::filesystem::path& path, const std::string& key) const
{
  return m_virtualFs.metadata(path, key);
}

std::optional<fs::FileStamp> GameFileSystem::fileStamp(
  const std::filesystem::path& path) const
{
  return m_virtualFs.fileStamp(path);
}

Result<std::vector<std::filesystem::path>> GameFileSystem::doFind(
  const std::filesystem::path& path, const fs::TraversalMode& traversalMode) const
{
  return m_virtualFs.find(path, traversalMode);
}

Result<std::shared_ptr<fs::File>> GameFileSystem::doOpenFile(
  const std::filesystem::path& path) const
{
  return m_virtualFs.openFile(path);
}

void GameFileSystem::addDefaultAssetPaths(
  const EnvironmentConfig& environmentConfig, const GameConfig& config, Logger& logger)
{
  // There are two ways of providing default assets: The 'defaults/assets' folder in
  // TrenchBroom's resources folder, and the 'assets' folder in the game configuration
  // folders. We add filesystems for both types here.

  auto defaultFolderPaths = environmentConfig.defaultAssetFolderPaths;
  if (!config.path.empty())
  {
    defaultFolderPaths.push_back(config.path.parent_path());
  }

  for (const auto& defaultFolderPath : defaultFolderPaths)
  {
    const auto defaultAssetsPath = defaultFolderPath / std::filesystem::path("assets");
    if (fs::Disk::pathInfo(defaultAssetsPath) == fs::PathInfo::Directory)
    {
      addFileSystemPath(defaultAssetsPath, logger);
    }
  }
}

void GameFileSystem::addGameFileSystems(
  const GameConfig& config,
  const std::filesystem::path& gamePath,
  const std::vector<std::filesystem::path>& additionalSearchPaths,
  Logger& logger)
{
  const auto& fileSystemConfig = config.fileSystemConfig;
  addSearchPath(config, gamePath, fileSystemConfig.searchPath, logger);

  for (const auto& searchPath : additionalSearchPaths)
  {
    addSearchPath(config, gamePath, searchPath, logger);
  }
}

void GameFileSystem::addSearchPath(
  const GameConfig& config,
  const std::filesystem::path& gamePath,
  const std::filesystem::path& searchPath,
  Logger& logger)
{
  const auto fixedPath = fs::Disk::fixPath(gamePath / searchPath);
  addFileSystemPath(fixedPath, logger);
  addFileSystemPackages(config, fixedPath, logger);
}

void GameFileSystem::addFileSystemPath(const std::filesystem::path& path, Logger& logger)
{
  logger.info() << "Adding file system path " << path;
  m_virtualFs.mount("", std::make_unique<fs::DiskFileSystem>(path));
}

void GameFileSystem::addFileSystemPackages(
  const GameConfig& config, const std::filesystem::path& searchPath, Logger& logger)
{
  const auto& fileSystemConfig = config.fileSystemConfig;
  const auto& packageFormatConfig = fileSystemConfig.packageFormat;

  const auto& packageExtensions = packageFormatConfig.extensions;
  const auto& packageFormat = packageFormatConfig.format;

  if (fs::Disk::pathInfo(searchPath) == fs::PathInfo::Directory)
  {
    fs::Disk::find(
      searchPath,
      fs::TraversalMode::Flat,
      fs::makeExtensionPathMatcher(packageExtensions))
      | kdl::and_then([&](auto packagePaths) {
          std::ranges::sort(
            packagePaths, kdl::ci::string_less_natural{}, [](const auto& p) {
              return p.string();
            });
          return packagePaths | kdl::views::as_rvalue
                 | std::views::transform([&](auto absPackagePath) {
                     return mountImage(
                              "",
                              absPackagePath,
                              [&](const auto& path) {
                                return openPackage(packageFormat, path);
                              })
                            | kdl::transform([&]() {
                                logger.info()
                                  << "Adding file system package "
                                  << absPackagePath.lexically_relative(searchPath);
                              });
                   })
                 | kdl::fold;
        })
      | kdl::transform_error([&](auto e) {
          logger.error() << "Could not add file system packages: " << e.msg;
        });
  }
}

void GameFileSystem::mountWads(
  const std::filesystem::path& rootPath,
  const std::vector<std::filesystem::path>& wadSearchPaths,
  const std::vector<std::filesystem::path>& wadPaths,
  Logger& logger)
{
  for (const auto& wadPath : wadPaths)
  {
    const auto resolvedWadPath = fs::Disk::resolvePath(wadSearchPaths, wadPath);
    mountImage(rootPath, resolvedWadPath, openImage<fs::WadFileSystem>)
      | kdl::transform_error([&](auto e) {
          logger.error() << "Could not load wad file at '" << wadPath << "': " << e.msg;
        });
  }
}

Result<void> GameFileSystem::mountImage(
  const std::filesystem::path& mountPath,
  const std::filesystem::path& imagePath,
  const OpenImage& openImage)
{
  // Take the stamp before opening the image. If it changes in the meantime, then the
  // stamp is outdated, and the image is opened again the next time.
  const auto stamp = fs::Disk::fileStamp(imagePath);

  if (const auto it = m_images.find(imagePath);
      stamp && it != m_images.end() && it->second->fileStamp() == fs::FileStamp{*stamp})
  {
    m_virtualFs.mount(mountPath, it->second);
    return kdl::void_success;
  }

  return openImage(imagePath) | kdl::transform([&](auto openedImage) {
           auto image = std::shared_ptr<fs::ImageFileSystemBase>{std::move(openedImage)};
           image->setMetadata(fs::makeImageFileSystemMetadata(imagePath));

           if (stamp)
           {
             image->setFileStamp(*stamp);
             m_images.insert_or_assign(imagePath, image);
           }

           m_virtualFs.mount(mountPath, std::move(image));
         });
}

void GameFileSystem::removeUnmountedImages()
{
  std::erase_if(m_images, kdl::unpack([](const auto&, const auto& image) {
                  return image.use_count() == 1;
                }));
}

} // namespace tb::mdl
