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
#include "fs/DiskFileSystem.h"
#include "fs/PathInfo.h"
#include "mdl/AssetDependencies.h"
#include "mdl/AssetSources.h"
#include "mdl/GameConfig.h"
#include "mdl/Palette.h"
#include "mdl/Quake3Shader.h"
#include "mdl/RecordingAssetSources.h"

#include "kd/result.h"

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("RecordingAssetSources")
{
  const auto fs = fs::DiskFileSystem{getFixtureRoot() / "test/mdl/Palette"};
  const auto materialConfig = MaterialConfig{};
  const auto palette = loadPalette(fs, "palette.lmp") | kdl::value();

  auto shader = Quake3Shader{};
  shader.shaderPath = "textures/shader";

  const auto assetSources = GameAssetSources{fs, materialConfig, palette, {shader}};

  auto dependencies = AssetDependencies{};
  const auto recordingAssetSources = RecordingAssetSources{assetSources, dependencies};

  SECTION("fileSystem")
  {
    CHECK(
      recordingAssetSources.fileSystem().pathInfo("palette.lmp") == fs::PathInfo::File);
  }

  SECTION("materialConfig")
  {
    CHECK(&recordingAssetSources.materialConfig() == &materialConfig);
  }

  SECTION("palette")
  {
    CHECK(recordingAssetSources.palette() == palette);
  }

  SECTION("findShader")
  {
    CHECK(
      recordingAssetSources.findShader("textures/shader.tga")
      == &assetSources.shaders().front());
    CHECK(recordingAssetSources.findShader("textures/other") == nullptr);
  }
}

} // namespace tb::mdl
