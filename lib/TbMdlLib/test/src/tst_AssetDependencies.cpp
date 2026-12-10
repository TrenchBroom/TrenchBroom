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

#include "fs/DiskFileSystem.h"
#include "fs/TestEnvironment.h"
#include "mdl/AssetDependencies.h"
#include "mdl/AssetSources.h"
#include "mdl/GameConfig.h"
#include "mdl/Palette.h"
#include "mdl/Quake3Shader.h"
#include "mdl/RecordingAssetSources.h"

#include "kd/result.h"

#include <optional>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::mdl
{

TEST_CASE("AssetDependencies")
{
  auto env = fs::TestEnvironment{[](auto& e) {
    e.createFile("file.txt", "some content");
    e.createFile("other.txt", "other content");
  }};

  auto fs = fs::DiskFileSystem{env.dir()};
  const auto materialConfig = MaterialConfig{};

  const auto makePalette = [](const unsigned char value) {
    return mdl::makePalette(
             std::vector<unsigned char>(768, value), PaletteColorFormat::Rgb)
           | kdl::value();
  };

  const auto makeShader = [](const auto& path, const auto culling) {
    auto shader = Quake3Shader{};
    shader.shaderPath = path;
    shader.culling = culling;
    return shader;
  };

  const auto palette = std::optional{makePalette(0)};
  const auto shaders = std::vector{
    makeShader("textures/a", Quake3Shader::Culling::None),
    makeShader("textures/b", Quake3Shader::Culling::None),
  };

  const auto assetSources = GameAssetSources{fs, materialConfig, palette, shaders};

  auto dependencies = AssetDependencies{};
  const auto recordingAssetSources = RecordingAssetSources{assetSources, dependencies};

  SECTION("recordPalette")
  {
    SECTION("keeps the first palette that was recorded")
    {
      const auto otherAssetSources =
        GameAssetSources{fs, materialConfig, makePalette(1), shaders};

      REQUIRE(recordingAssetSources.palette() == palette);
      REQUIRE(
        RecordingAssetSources{otherAssetSources, dependencies}.palette() != palette);

      CHECK(dependencies.isUpToDate(assetSources));
      CHECK(!dependencies.isUpToDate(otherAssetSources));
    }
  }

  SECTION("isUpToDate")
  {
    SECTION("nothing was used")
    {
      const auto otherAssetSources = GameAssetSources{fs, materialConfig};
      CHECK(dependencies.isUpToDate(otherAssetSources));
    }

    SECTION("the palette was used")
    {
      REQUIRE(recordingAssetSources.palette() == palette);

      using T = std::tuple<std::optional<Palette>, bool>;
      const auto [otherPalette, expectUpToDate] = GENERATE_COPY(values<T>({
        {palette, true},
        {makePalette(0), true},
        {makePalette(1), false},
        {std::nullopt, false},
      }));

      CHECK(
        dependencies.isUpToDate(
          GameAssetSources{fs, materialConfig, otherPalette, shaders})
        == expectUpToDate);
    }

    SECTION("the palette was used, but it was missing")
    {
      const auto sourcesWithoutPalette = GameAssetSources{fs, materialConfig};
      const auto recordingSourcesWithoutPalette =
        RecordingAssetSources{sourcesWithoutPalette, dependencies};
      REQUIRE(recordingSourcesWithoutPalette.palette() == std::nullopt);

      CHECK(dependencies.isUpToDate(sourcesWithoutPalette));
      CHECK(!dependencies.isUpToDate(assetSources));
    }

    SECTION("a shader was looked up")
    {
      REQUIRE(recordingAssetSources.findShader("textures/a.tga") != nullptr);
      REQUIRE(recordingAssetSources.findShader("textures/c.tga") == nullptr);

      using T = std::tuple<std::vector<Quake3Shader>, bool>;
      const auto [otherShaders, expectUpToDate] = GENERATE_COPY(values<T>({
        // another shader was changed
        {
          std::vector{
            makeShader("textures/a", Quake3Shader::Culling::None),
            makeShader("textures/b", Quake3Shader::Culling::Back),
          },
          true,
        },
        // the shader was changed
        {
          std::vector{
            makeShader("textures/a", Quake3Shader::Culling::Back),
            makeShader("textures/b", Quake3Shader::Culling::None),
          },
          false,
        },
        // the shader was removed
        {
          std::vector{
            makeShader("textures/b", Quake3Shader::Culling::None),
          },
          false,
        },
        // a shader was added for a material that had no shader
        {
          std::vector{
            makeShader("textures/a", Quake3Shader::Culling::None),
            makeShader("textures/b", Quake3Shader::Culling::None),
            makeShader("textures/c", Quake3Shader::Culling::None),
          },
          false,
        },
      }));

      CHECK(
        dependencies.isUpToDate(
          GameAssetSources{fs, materialConfig, palette, otherShaders})
        == expectUpToDate);

      // the palette wasn't used
      CHECK(dependencies.isUpToDate(GameAssetSources{fs, materialConfig, {}, shaders}));
    }

    SECTION("a file was opened")
    {
      REQUIRE(recordingAssetSources.fileSystem().openFile("file.txt").is_success());
      REQUIRE(dependencies.isUpToDate(assetSources));

      SECTION("another file was modified")
      {
        env.createFileAtomically("other.txt", "changed content");
        REQUIRE(fs.reload().is_success());
        CHECK(dependencies.isUpToDate(assetSources));
      }

      SECTION("the file was modified")
      {
        env.createFileAtomically("file.txt", "changed content");
        REQUIRE(fs.reload().is_success());
        CHECK(!dependencies.isUpToDate(assetSources));
      }
    }
  }
}

} // namespace tb::mdl
