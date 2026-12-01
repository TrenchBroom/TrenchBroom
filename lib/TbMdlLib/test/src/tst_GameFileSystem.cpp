/*
 Copyright (C) 2025 Kristian Duske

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

#include "TestEnvironment.h"
#include "base/Logger.h"
#include "fs/DiskIO.h"
#include "fs/File.h"
#include "fs/FileStamp.h"
#include "fs/FileSystemMetadata.h"
#include "fs/PathInfo.h"
#include "fs/TestEnvironment.h"
#include "fs/TestUtils.h"
#include "mdl/CatchConfig.h"
#include "mdl/EnvironmentConfig.h"
#include "mdl/GameConfig.h"
#include "mdl/GameFileSystem.h"
#include "mdl/TestUtils.h"

#include <chrono>
#include <filesystem>
#include <optional>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("GameFileSystem")
{
  /*
  id1
    id1_pak0_loose_file - contents: "id1"
    pak0.pak
      id1_pak0_1.txt - contents: "id1_pak0_1"
      id1_pak0_2.txt - contents: "id1_pak0_2"
      id1_pak0_loose_file - contents: "pak0"
  mod1
    id1_pak0_loose_file - contents: "mod1"
    pak0.pak
      id1_pak0_2.txt - contents: "mod1_pak0_2", overrides id1/pak0.pak
      mod1_pak0_1.txt - contents: "mod1_pak0_1"
      mod1_pak0_2.txt - contents: "mod1_pak0_2"
    pak1.PAK
      mod1_pak0_2.txt - contents: "mod1_pak1_2", overrides mod1/pak0.pak
  natural_order
    pak2.pak
      shared.txt - contents: "pak2"
    pak10.pak
      shared.txt - contents: "pak10", overrides pak2.pak/shared.txt
  */
  const auto fixturePath = getFixtureRoot() / "test/mdl/GameFileSystem";

  auto logger = NullLogger{};

  auto fs = GameFileSystem{};

  auto environmentConfig = EnvironmentConfig{};
  const auto gameConfig = GameConfig{
    "some game",
    {},
    {},
    false,
    {},
    {
      "id1",
      {
        {".pak"},
        "idpak",
      },
    },
    {},
    {},
    {},
    {},
    {},
    {},
  };

  SECTION("Mounts packages in game path")
  {
    fs.initialize(environmentConfig, gameConfig, fixturePath, {}, {}, {}, logger);

    CHECK(fs.pathInfo("id1_pak0_1.txt") == fs::PathInfo::File);
    CHECK(fs.pathInfo("id1_pak0_2.txt") == fs::PathInfo::File);
    CHECK(fs.pathInfo("id1_pak0_loose_file.txt") == fs::PathInfo::File);
    CHECK(fs.pathInfo("mod1_pak0_1.txt") == fs::PathInfo::Unknown);
  }

  SECTION("Packages files override loose files")
  {
    fs.initialize(environmentConfig, gameConfig, fixturePath, {}, {}, {}, logger);

    CHECK(fs::readTextFile(fs, "id1_pak0_loose_file.txt") == "pak0");
  }

  SECTION("Mounts packages in additional search paths")
  {
    fs.initialize(
      environmentConfig, gameConfig, fixturePath, {fixturePath / "mod1"}, {}, {}, logger);

    CHECK(fs.pathInfo("id1_pak0_1.txt") == fs::PathInfo::File);
    CHECK(fs.pathInfo("id1_pak0_2.txt") == fs::PathInfo::File);
    CHECK(fs.pathInfo("id1_pak0_loose_file.txt") == fs::PathInfo::File);
    CHECK(fs.pathInfo("mod1_pak0_1.txt") == fs::PathInfo::File);
    CHECK(fs.pathInfo("mod1_pak0_2.txt") == fs::PathInfo::File);
  }

  SECTION("Additional search paths override game path")
  {
    fs.initialize(
      environmentConfig, gameConfig, fixturePath, {fixturePath / "mod1"}, {}, {}, logger);

    CHECK(fs::readTextFile(fs, "id1_pak0_loose_file.txt") == "mod1");
    CHECK(fs::readTextFile(fs, "id1_pak0_1.txt") == "id1_pak0_1");
    CHECK(fs::readTextFile(fs, "id1_pak0_2.txt") == "mod1_pak0_2");
    CHECK(fs::readTextFile(fs, "mod1_pak0_1.txt") == "mod1_pak0_1");
    CHECK(fs::readTextFile(fs, "mod1_pak0_2.txt") == "mod1_pak1_2");
  }

  SECTION("Mounts numbered packages in natural order")
  {
    fs.initialize(
      environmentConfig,
      gameConfig,
      fixturePath,
      {fixturePath / "natural_order"},
      {},
      {},
      logger);

    CHECK(fs::readTextFile(fs, "shared.txt") == "pak10");
  }

  SECTION("Game path is case insensitive")
  {

    const auto ucConfig = GameConfig{
      "some game",
      {},
      {},
      false,
      {},
      {
        "ID1",
        {
          {".pak"},
          "idpak",
        },
      },
      {},
      {},
      {},
      {},
      {},
      {},
    };

    fs.initialize(environmentConfig, ucConfig, fixturePath, {}, {}, {}, logger);

    CHECK(fs.pathInfo("id1_pak0_1.txt") == fs::PathInfo::File);
    CHECK(fs.pathInfo("id1_pak0_2.txt") == fs::PathInfo::File);
    CHECK(fs.pathInfo("id1_pak0_loose_file.txt") == fs::PathInfo::File);
    CHECK(fs.pathInfo("mod1_pak0_1.txt") == fs::PathInfo::Unknown);
  }

  SECTION("Sets the image file path of packages")
  {
    fs.initialize(environmentConfig, gameConfig, fixturePath, {}, {}, {}, logger);

    const auto* metadata =
      fs.metadata("id1_pak0_1.txt", fs::FileSystemMetadataKeys::ImageFilePath);
    REQUIRE(metadata != nullptr);
    CHECK(*metadata == fs::FileSystemMetadata{fixturePath / "id1" / "pak0.pak"});
  }

  SECTION("Sets the image file path of wads")
  {
    const auto wadPath =
      getFixtureRoot() / "test/mdl/LoadMaterialCollections/wads/cr8_a_excerpt.wad";

    fs.initialize(
      environmentConfig,
      gameConfig,
      fixturePath,
      {},
      {wadPath.parent_path()},
      {wadPath.filename()},
      logger);

    const auto* metadata =
      fs.metadata("added.D", fs::FileSystemMetadataKeys::ImageFilePath);
    REQUIRE(metadata != nullptr);
    CHECK(*metadata == fs::FileSystemMetadata{wadPath});
  }

  SECTION("initializing again")
  {
    const auto wadFixturePath =
      getFixtureRoot() / "test/mdl/LoadMaterialCollections/wads";

    auto env = fs::TestEnvironment{[&](auto& e) {
      std::filesystem::copy(
        fixturePath / "id1", e.dir() / "id1", std::filesystem::copy_options::recursive);
      std::filesystem::copy(
        fixturePath / "mod1", e.dir() / "mod1", std::filesystem::copy_options::recursive);
      std::filesystem::copy_file(wadFixturePath / "cr8_czg.wad", e.dir() / "wad1.wad");
      std::filesystem::copy_file(
        wadFixturePath / "cr8_a_excerpt.wad", e.dir() / "wad2.wad");
    }};

    // Must be destroyed before the test environment because it keeps the packages open
    auto gameFs = GameFileSystem{};

    const auto initialize =
      [&](
        const std::vector<std::filesystem::path>& additionalSearchPaths,
        const std::vector<std::filesystem::path>& wadPaths) {
        gameFs.initialize(
          environmentConfig,
          gameConfig,
          env.dir(),
          additionalSearchPaths,
          {env.dir()},
          wadPaths,
          logger);
      };

    // An image file system returns the same file every time unless it's opened again
    const auto openFile = [&](const auto& path) {
      return gameFs.openFile(path) | kdl::value();
    };

    const auto touch = [&](const auto& path) {
      std::filesystem::last_write_time(
        env.dir() / path,
        std::filesystem::last_write_time(env.dir() / path) + std::chrono::seconds{1});
    };

    initialize({"mod1"}, {"wad1.wad", "wad2.wad"});

    const auto id1File = openFile("id1_pak0_1.txt");
    const auto mod1File = openFile("mod1_pak0_1.txt");
    const auto wad1File = openFile("czg_backhole.D");
    const auto wad2File = openFile("added.D");

    SECTION("doesn't open unchanged packages and wads again")
    {
      initialize({"mod1"}, {"wad1.wad", "wad2.wad"});

      CHECK(openFile("id1_pak0_1.txt") == id1File);
      CHECK(openFile("mod1_pak0_1.txt") == mod1File);
      CHECK(openFile("czg_backhole.D") == wad1File);
      CHECK(openFile("added.D") == wad2File);
    }

    SECTION("opens changed packages again")
    {
      touch("id1/pak0.pak");
      initialize({"mod1"}, {"wad1.wad", "wad2.wad"});

      CHECK(openFile("id1_pak0_1.txt") != id1File);
      CHECK(openFile("mod1_pak0_1.txt") == mod1File);
      CHECK(openFile("czg_backhole.D") == wad1File);
    }

    SECTION("opens changed wads again")
    {
      std::filesystem::copy_file(
        wadFixturePath / "cr8_a_excerpt.wad",
        env.dir() / "wad1.wad",
        std::filesystem::copy_options::overwrite_existing);
      initialize({"mod1"}, {"wad1.wad", "wad2.wad"});

      CHECK(gameFs.pathInfo("czg_backhole.D") == fs::PathInfo::Unknown);
      CHECK(openFile("added.D") == wad2File);
      CHECK(openFile("id1_pak0_1.txt") == id1File);
    }

    SECTION("updates the mount order")
    {
      REQUIRE(fs::readTextFile(gameFs, "id1_pak0_2.txt") == "mod1_pak0_2");
      const auto wad2Override = openFile("cr8_czg_1.D");

      initialize({}, {"wad2.wad", "wad1.wad"});

      CHECK(openFile("id1_pak0_1.txt") == id1File);
      CHECK(fs::readTextFile(gameFs, "id1_pak0_2.txt") == "id1_pak0_2");

      CHECK(openFile("czg_backhole.D") == wad1File);
      CHECK(openFile("cr8_czg_1.D") != wad2Override);
    }

    SECTION("picks up added files and packages")
    {
      env.createFile("id1/new_file.txt", "new file");
      std::filesystem::copy_file(
        fixturePath / "natural_order/pak2.pak", env.dir() / "id1/pak1.pak");
      initialize({"mod1"}, {"wad1.wad", "wad2.wad"});

      CHECK(fs::readTextFile(gameFs, "new_file.txt") == "new file");
      CHECK(fs::readTextFile(gameFs, "shared.txt") == "pak2");
      CHECK(openFile("id1_pak0_1.txt") == id1File);
    }

    SECTION("unmounts and closes packages and wads that aren't used anymore")
    {
      initialize({}, {"wad1.wad"});

      CHECK(gameFs.pathInfo("mod1_pak0_1.txt") == fs::PathInfo::Unknown);
      CHECK(gameFs.pathInfo("added.D") == fs::PathInfo::Unknown);

      CHECK(openFile("id1_pak0_1.txt") == id1File);
      CHECK(openFile("czg_backhole.D") == wad1File);

      initialize({"mod1"}, {"wad1.wad", "wad2.wad"});

      CHECK(openFile("mod1_pak0_1.txt") != mod1File);
      CHECK(openFile("added.D") != wad2File);
    }

    SECTION("unmounts packages that were deleted")
    {
#ifndef _WIN32
      // an open file cannot be deleted on Windows
      REQUIRE(env.remove("id1/pak0.pak"));
      initialize({"mod1"}, {"wad1.wad", "wad2.wad"});

      CHECK(gameFs.pathInfo("id1_pak0_1.txt") == fs::PathInfo::Unknown);
      CHECK(openFile("mod1_pak0_1.txt") == mod1File);
#endif
    }

    SECTION("mounts the same package more than once")
    {
      initialize({"mod1", "mod1"}, {"wad1.wad", "wad1.wad"});

      CHECK(openFile("mod1_pak0_1.txt") == mod1File);
      CHECK(openFile("czg_backhole.D") == wad1File);
    }
  }

  SECTION("fileStamp returns the stamp of the package or wad that contains the file")
  {
    const auto wadPath =
      getFixtureRoot() / "test/mdl/LoadMaterialCollections/wads/cr8_czg.wad";

    fs.initialize(environmentConfig, gameConfig, fixturePath, {}, {}, {wadPath}, logger);

    const auto packageStamp = fs::Disk::fileStamp(fixturePath / "id1/pak0.pak");
    REQUIRE(packageStamp);
    CHECK(fs.fileStamp("id1_pak0_1.txt") == std::optional<fs::FileStamp>{packageStamp});

    const auto wadStamp = fs::Disk::fileStamp(wadPath);
    REQUIRE(wadStamp);
    CHECK(fs.fileStamp("czg_backhole.D") == std::optional<fs::FileStamp>{wadStamp});
  }
}

} // namespace tb::mdl
