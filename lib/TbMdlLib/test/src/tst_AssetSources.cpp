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

#include "TestEnvironment.h"
#include "TestLogger.h"
#include "fs/DiskFileSystem.h"
#include "mdl/AssetSources.h"
#include "mdl/CatchConfig.h"
#include "mdl/GameConfig.h"
#include "mdl/Palette.h"
#include "mdl/Quake3Shader.h"

#include "kd/result.h"
#include "kd/task_manager.h"

#include <optional>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("GameAssetSources")
{
  const auto fs = fs::DiskFileSystem{getFixtureRoot() / "test/mdl/Palette"};
  const auto materialConfig = MaterialConfig{};
  const auto palette = loadPalette(fs, "palette.lmp") | kdl::value();

  auto shader = Quake3Shader{};
  shader.shaderPath = "textures/some_shader";

  const auto assetSources = GameAssetSources{fs, materialConfig, palette, {shader}};

  SECTION("fileSystem")
  {
    CHECK(&assetSources.fileSystem() == &fs);
  }

  SECTION("materialConfig")
  {
    CHECK(&assetSources.materialConfig() == &materialConfig);
  }

  SECTION("palette")
  {
    CHECK(assetSources.palette() == palette);
  }

  SECTION("findShader")
  {
    CHECK(
      assetSources.findShader("textures/some_shader.tga")
      == &assetSources.shaders().front());
    CHECK(assetSources.findShader("textures/other_shader") == nullptr);
  }

  SECTION("shaders")
  {
    CHECK(assetSources.shaders() == std::vector{shader});
  }
}

TEST_CASE("AssetSources")
{
  auto logger = TestLogger{};
  auto taskManager = kdl::task_manager{};
  auto materialConfig = MaterialConfig{};

  SECTION("loadAssetSources")
  {
    SECTION("loads the palette")
    {
      const auto fs = fs::DiskFileSystem{getFixtureRoot() / "test/mdl/Palette"};
      materialConfig.palette = "palette.lmp";

      const auto assetSources = loadAssetSources(fs, materialConfig, taskManager, logger);

      CHECK(assetSources.palette() == loadPalette(fs, "palette.lmp"));
      CHECK(logger.countMessages(LogLevel::Error) == 0);
    }

    SECTION("logs an error if the palette cannot be loaded")
    {
      const auto fs = fs::DiskFileSystem{getFixtureRoot() / "test/mdl/Palette"};
      materialConfig.palette = "does_not_exist.lmp";

      const auto assetSources = loadAssetSources(fs, materialConfig, taskManager, logger);

      CHECK(assetSources.palette() == std::nullopt);
      CHECK(logger.countMessages(LogLevel::Error) == 1);
    }

    SECTION("loads the shaders")
    {
      const auto fs = fs::DiskFileSystem{
        getFixtureRoot() / "test/mdl/LoadMaterialCollections/shaders/shader_with_image"};
      materialConfig.shaderSearchPath = "scripts";

      const auto assetSources = loadAssetSources(fs, materialConfig, taskManager, logger);

      CHECK(assetSources.findShader("textures/test/some_shader") != nullptr);
      CHECK(logger.countMessages(LogLevel::Error) == 0);
    }
  }
}

} // namespace tb::mdl
