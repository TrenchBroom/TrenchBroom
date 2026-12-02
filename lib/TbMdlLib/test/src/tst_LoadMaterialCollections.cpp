/*
 Copyright (C) 2024 Kristian Duske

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
#include "base/Logger.h"
#include "fs/DiskFileSystem.h"
#include "fs/TestEnvironment.h"
#include "fs/TestUtils.h"
#include "fs/VirtualFileSystem.h"
#include "fs/WadFileSystem.h"
#include "gl/MaterialCollection.h"
#include "gl/Resource.h"
#include "gl/Texture.h"
#include "mdl/AssetSources.h"
#include "mdl/CatchConfig.h"
#include "mdl/CreateTextureResource.h"
#include "mdl/GameConfig.h"
#include "mdl/LoadMaterialCollections.h"
#include "mdl/LoadShaders.h"
#include "mdl/TestUtils.h"

#include "kd/ranges/to.h"
#include "kd/reflection_impl.h"
#include "kd/task_manager.h"

#include <memory>
#include <ranges>
#include <tuple>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers.hpp>

namespace tb::mdl
{

namespace
{

struct MaterialInfo
{
  std::string name;
  size_t width;
  size_t height;

  kdl_reflect_inline(MaterialInfo, name, width, height);
};

struct MaterialCollectionInfo
{
  std::filesystem::path path;
  std::vector<std::optional<MaterialInfo>> materials;

  kdl_reflect_inline(MaterialCollectionInfo, path, materials);
};

MaterialCollectionInfo makeMaterialCollectionInfo(
  const gl::MaterialCollection& materialCollection)
{
  const auto toMaterialInfo = [](const auto& material) -> std::optional<MaterialInfo> {
    if (const auto* texture = material.texture())
    {
      return MaterialInfo{
        material.name(),
        material.texture()->width(),
        material.texture()->height(),
      };
    }
    return std::nullopt;
  };

  return MaterialCollectionInfo{
    materialCollection.path(),
    materialCollection.materials() | std::views::transform(toMaterialInfo)
      | kdl::ranges::to<std::vector>()};
}

class MaterialCollectionsMatcher
  : public Catch::Matchers::MatcherBase<Result<std::vector<gl::MaterialCollection>>>
{
private:
  std::vector<MaterialCollectionInfo> m_expected;

public:
  explicit MaterialCollectionsMatcher(std::vector<MaterialCollectionInfo> expected)
    : m_expected{std::move(expected)}
  {
  }

  bool match(const Result<std::vector<gl::MaterialCollection>>& result) const override
  {
    return result | kdl::transform([&](const auto& materialCollections) {
             return std::ranges::equal(
               materialCollections | std::views::transform(makeMaterialCollectionInfo),
               m_expected);
           })
           | kdl::transform_error([](auto) { return false; }) | kdl::value();
  }

  std::string describe() const override
  {
    auto str = std::stringstream{};
    str << "\nmatches\n" << kdl::make_streamable(m_expected);
    return str.str();
  }
};

auto MatchesMaterialCollections(std::vector<MaterialCollectionInfo> expected)
{
  return MaterialCollectionsMatcher{std::move(expected)};
}

auto loadMaterialSync(
  const GameAssetSources& assetSources,
  const std::filesystem::path& materialPath,
  Logger& logger)
{
  return loadMaterial(
    assetSources, materialPath, createTextureResourceSync(assetSources), logger);
}

auto loadMaterialCollectionsSync(const GameAssetSources& assetSources, Logger& logger)
{
  return loadMaterialCollections(
    assetSources, createTextureResourceSync(assetSources), logger);
}

} // namespace

TEST_CASE("LoadMaterialCollections")
{
  SECTION("loadMaterial")
  {
    auto fs = fs::VirtualFileSystem{};
    auto logger = NullLogger{};

    const auto fixtureRoot = getFixtureRoot();

    auto taskManager = kdl::task_manager{};

    const auto testDir = fixtureRoot / "test/io/LoadMaterial/files";
    fs.mount("", std::make_unique<fs::DiskFileSystem>(testDir));

    const auto materialConfig = mdl::MaterialConfig{
      "textures",
      {".png", ".jpg"},
      "",
      std::nullopt,
      "scripts",
      {},
    };

    CHECK(loadMaterialSync(GameAssetSources{fs, materialConfig}, "material.jpg", logger));

    SECTION("find alternative file extensions")
    {
      CHECK(
        loadMaterialSync(GameAssetSources{fs, materialConfig}, "material.png", logger));
    }

    SECTION(
      "a `{`-prefixed name on a MIP texture extension eagerly sets "
      "Material::effectiveAlphaFunc, without resolving the texture resource")
    {
      const auto mipMaterialConfig = mdl::MaterialConfig{
        "textures",
        {".D"},
        "",
        std::nullopt,
        "scripts",
        {},
      };

      const auto assetSources = GameAssetSources{fs, mipMaterialConfig};

      // the resource is never loaded
      auto lazyCreateResource = [&](const auto&, auto textureLoader_) {
        return std::make_shared<gl::TextureResource>(
          [&, textureLoader = std::move(textureLoader_)]() {
            return textureLoader(assetSources);
          });
      };

      const auto material =
        loadMaterial(assetSources, "textures/{fence.D", lazyCreateResource, logger)
        | kdl::value();

      // the resource must still be unresolved, or the check below could also be
      // satisfied by Material::effectiveAlphaFunc()'s ImageAlphaDomain fallback
      CHECK(material.textureResource().get() == nullptr);
      CHECK(
        material.effectiveAlphaFunc()
        == gl::MaterialAlphaFunc{gl::MaterialAlphaFunc::Compare::GreaterEqual, 0.5f});
    }

    SECTION("a `{`-prefixed name on a non-MIP texture extension is not masked")
    {
      const auto assetSources = GameAssetSources{fs, materialConfig};

      // the resource is never loaded
      auto lazyCreateResource = [&](const auto&, auto textureLoader_) {
        return std::make_shared<gl::TextureResource>(
          [&, textureLoader = std::move(textureLoader_)]() {
            return textureLoader(assetSources);
          });
      };

      const auto material =
        loadMaterial(assetSources, "textures/{material.jpg", lazyCreateResource, logger)
        | kdl::value();

      CHECK(!material.effectiveAlphaFunc());
    }

    SECTION("passes the key and the loader of the texture to createResource")
    {
      auto env = fs::TestEnvironment{[](auto& e) { e.createDirectory("textures"); }};
      std::filesystem::copy_file(
        fixtureRoot
          / "test/mdl/LoadMaterialCollections/shaders/shader_with_image/textures/test/"
            "editor_image.jpg",
        env.dir() / "textures/image.jpg");

      const auto otherFs = fs::DiskFileSystem{env.dir()};
      const auto emptyFs = fs::VirtualFileSystem{};

      auto shader = Quake3Shader{};
      shader.shaderPath = "textures/shader";
      shader.editorImage = "textures/image.jpg";

      const auto assetSources =
        GameAssetSources{otherFs, materialConfig, std::nullopt, {shader}};
      const auto emptyAssetSources = GameAssetSources{emptyFs, materialConfig};

      using T = std::tuple<std::filesystem::path, TextureKey, size_t>;

      // a missing texture is replaced by the default texture, unless it's a shader image
      const auto [materialPath, expectedKey, expectedWidthIfMissing] =
        GENERATE(values<T>({
          {"textures/image.jpg",
           {"textures/image.jpg", TextureKind::MaterialTexture},
           32},
          {"textures/shader", {"textures/image.jpg", TextureKind::ShaderImage}, 0},
        }));

      CAPTURE(materialPath);

      auto keys = std::vector<TextureKey>{};
      auto widths = std::vector<size_t>{};

      const auto createTestResource = [&](const auto& key, auto textureLoader) {
        const auto loadWidth = [&](const auto& loaderAssetSources) {
          return textureLoader(loaderAssetSources)
                 | kdl::transform([](const auto& texture) { return texture.width(); })
                 | kdl::value_or(size_t(0));
        };

        keys.push_back(key);

        // the loader must read from the sources that it's called with
        widths.push_back(loadWidth(assetSources));
        widths.push_back(loadWidth(emptyAssetSources));

        return gl::createTextureResource(gl::Texture{1, 1});
      };

      const auto material =
        loadMaterial(assetSources, materialPath, createTestResource, logger)
        | kdl::value();

      CHECK(keys == std::vector{expectedKey});
      CHECK(widths == std::vector<size_t>{128, expectedWidthIfMissing});
      CHECK(material.texture()->width() == 1);
    }

    SECTION("a Quake 3 shader stage's alphaFunc sets Material::effectiveAlphaFunc")
    {
      auto shader = Quake3Shader{};
      shader.shaderPath = "material";
      shader.editorImage = "material";
      shader.addStage().alphaFunc =
        gl::MaterialAlphaFunc{gl::MaterialAlphaFunc::Compare::Greater, 0.0f};

      const auto material =
        loadMaterialSync(
          GameAssetSources{fs, materialConfig, std::nullopt, {shader}},
          "material",
          logger)
        | kdl::value();
      CHECK(
        material.effectiveAlphaFunc()
        == gl::MaterialAlphaFunc{gl::MaterialAlphaFunc::Compare::Greater, 0.0f});
    }

    SECTION("a Quake 3 shader's qer_alphaFunc alone sets Material::effectiveAlphaFunc")
    {
      auto shader = Quake3Shader{};
      shader.shaderPath = "material";
      shader.editorImage = "material";
      shader.qerAlphaFunc =
        gl::MaterialAlphaFunc{gl::MaterialAlphaFunc::Compare::GreaterEqual, 0.25f};

      const auto material =
        loadMaterialSync(
          GameAssetSources{fs, materialConfig, std::nullopt, {shader}},
          "material",
          logger)
        | kdl::value();
      CHECK(
        material.effectiveAlphaFunc()
        == gl::MaterialAlphaFunc{gl::MaterialAlphaFunc::Compare::GreaterEqual, 0.25f});
    }

    SECTION("a stage's alphaFunc wins over the shader's qer_alphaFunc")
    {
      auto shader = Quake3Shader{};
      shader.shaderPath = "material";
      shader.editorImage = "material";
      shader.qerAlphaFunc =
        gl::MaterialAlphaFunc{gl::MaterialAlphaFunc::Compare::GreaterEqual, 0.25f};
      shader.addStage().alphaFunc =
        gl::MaterialAlphaFunc{gl::MaterialAlphaFunc::Compare::Less, 0.5f};

      const auto material =
        loadMaterialSync(
          GameAssetSources{fs, materialConfig, std::nullopt, {shader}},
          "material",
          logger)
        | kdl::value();
      CHECK(
        material.effectiveAlphaFunc()
        == gl::MaterialAlphaFunc{gl::MaterialAlphaFunc::Compare::Less, 0.5f});
    }
  }

  SECTION("loadMaterialCollections")
  {
    auto fs = fs::VirtualFileSystem{};
    auto logger = NullLogger{};

    const auto fixtureRoot = getFixtureRoot();

    auto taskManager = kdl::task_manager{};

    SECTION("WAD file")
    {
      const auto wadPath =
        fixtureRoot / "test/mdl/LoadMaterialCollections/wads/cr8_czg.wad";
      fs.mount(
        "", std::make_unique<fs::DiskFileSystem>(fixtureRoot)); // to find the palette
      fs.mount("textures", fs::openFS<fs::WadFileSystem>(wadPath));

      const auto materialConfig = mdl::MaterialConfig{
        "textures",
        {".D"},
        "test/mdl/LoadMaterialCollections/palette.lmp",
        "wad",
        "",
        {},
      };
      const auto palette = loadPalette(fs, materialConfig.palette) | kdl::value();

      CHECK_THAT(
        loadMaterialCollectionsSync(
          GameAssetSources{fs, materialConfig, palette}, logger),
        MatchesMaterialCollections({
          {
            "cr8_czg.wad",
            {
              MaterialInfo{"blowjob_machine", 128, 128},
              MaterialInfo{"bongs2", 128, 128},
              MaterialInfo{"can-o-jam", 64, 64},
              MaterialInfo{"cap4can-o-jam", 64, 64},
              MaterialInfo{"coffin1", 128, 128},
              MaterialInfo{"coffin2", 128, 128},
              MaterialInfo{"cr8_czg_1", 64, 64},
              MaterialInfo{"cr8_czg_2", 64, 64},
              MaterialInfo{"cr8_czg_3", 64, 128},
              MaterialInfo{"cr8_czg_4", 64, 128},
              MaterialInfo{"cr8_czg_5", 64, 128},
              MaterialInfo{"crackpipes", 128, 128},
              MaterialInfo{"czg_backhole", 128, 128},
              MaterialInfo{"czg_fronthole", 128, 128},
              MaterialInfo{"dex_5", 128, 128},
              MaterialInfo{"eat_me", 64, 64},
              MaterialInfo{"for_sux-m-ass", 64, 64},
              MaterialInfo{"lasthopeofhuman", 128, 128},
              MaterialInfo{"polished_turd", 64, 64},
              MaterialInfo{"speedM_1", 128, 128},
              MaterialInfo{"u_get_this", 64, 64},
            },
          },
        }));

      SECTION("Multiple WAD files with name conflicts")
      {
        const auto additionalWadPath =
          fixtureRoot / "test/mdl/LoadMaterialCollections/wads/cr8_a_excerpt.wad";
        fs.mount("textures", fs::openFS<fs::WadFileSystem>(additionalWadPath));

        // Overriding is determined by load order: Wads that are loaded later override
        // materials from other wads that were loaded before. But the material collections
        // are sorted by name and not by load order!
        CHECK_THAT(
          loadMaterialCollectionsSync(
            GameAssetSources{fs, materialConfig, palette}, logger),
          MatchesMaterialCollections({
            {
              "cr8_a_excerpt.wad", // sorting does not depend on load order
              {
                MaterialInfo{"added", 128, 128},
                // overrides material from cr8_czg.wad
                MaterialInfo{"cr8_czg_1", 64, 128},
              },
            },
            {
              "cr8_czg.wad",
              {
                MaterialInfo{"blowjob_machine", 128, 128},
                MaterialInfo{"bongs2", 128, 128},
                MaterialInfo{"can-o-jam", 64, 64},
                MaterialInfo{"cap4can-o-jam", 64, 64},
                MaterialInfo{"coffin1", 128, 128},
                MaterialInfo{"coffin2", 128, 128},
                // overridden from cr8_a_excerpt.wad
                // MaterialInfo{"cr8_czg_1", 64, 64},
                MaterialInfo{"cr8_czg_2", 64, 64},
                MaterialInfo{"cr8_czg_3", 64, 128},
                MaterialInfo{"cr8_czg_4", 64, 128},
                MaterialInfo{"cr8_czg_5", 64, 128},
                MaterialInfo{"crackpipes", 128, 128},
                MaterialInfo{"czg_backhole", 128, 128},
                MaterialInfo{"czg_fronthole", 128, 128},
                MaterialInfo{"dex_5", 128, 128},
                MaterialInfo{"eat_me", 64, 64},
                MaterialInfo{"for_sux-m-ass", 64, 64},
                MaterialInfo{"lasthopeofhuman", 128, 128},
                MaterialInfo{"polished_turd", 64, 64},
                MaterialInfo{"speedM_1", 128, 128},
                MaterialInfo{"u_get_this", 64, 64},
              },
            },
          }));
      }
    }

    SECTION("Missing palette")
    {
      const auto wadPath =
        fixtureRoot / "test/mdl/LoadMaterialCollections/wads/cr8_a_excerpt.wad";
      const auto fallbackDir =
        fixtureRoot
        / "test/mdl/LoadMaterialCollections/shaders/shader_with_missing_image/fallback";

      // The fallback dir provides "__TB_empty.png", which replaces the textures that
      // cannot be loaded without the palette.
      fs.mount("", std::make_unique<fs::DiskFileSystem>(fallbackDir));
      fs.mount("textures", fs::openFS<fs::WadFileSystem>(wadPath));

      const auto materialConfig = mdl::MaterialConfig{
        "textures",
        {".D"},
        "",
        "wad",
        "",
        {},
      };

      auto testLogger = TestLogger{};

      CHECK_THAT(
        loadMaterialCollectionsSync(GameAssetSources{fs, materialConfig}, testLogger),
        MatchesMaterialCollections({
          {
            "cr8_a_excerpt.wad",
            {
              MaterialInfo{"added", 32, 32},
              MaterialInfo{"cr8_czg_1", 32, 32},
            },
          },
        }));

      // each texture that cannot be loaded is reported
      CHECK(testLogger.countMessages(LogLevel::Error) == 2);
    }

    SECTION("Quake 3 shaders")
    {
      SECTION("Linking shaders with images")
      {
        SECTION("Shader with image")
        {
          const auto testDir =
            fixtureRoot / "test/mdl/LoadMaterialCollections/shaders/shader_with_image";
          fs.mount("", std::make_unique<fs::DiskFileSystem>(testDir));

          const auto materialConfig = mdl::MaterialConfig{
            "textures",
            {".tga", ".png", ".jpg", ".jpeg"},
            "",
            std::nullopt,
            "scripts",
            {},
          };

          const auto shaders =
            loadShaders(fs, materialConfig, taskManager, logger) | kdl::value();

          CHECK_THAT(
            loadMaterialCollectionsSync(
              GameAssetSources{fs, materialConfig, std::nullopt, shaders}, logger),
            MatchesMaterialCollections({
              {
                "textures/test",
                {
                  MaterialInfo{"test/editor_image", 128, 128}, // generated for image file
                  MaterialInfo{"test/some_shader", 128, 128},  // loaded from shader file
                },
              },
            }));
        }

        SECTION("Shader overrides image of same name")
        {
          const auto testDir =
          fixtureRoot
          / "test/mdl/LoadMaterialCollections/shaders/"
            "shader_with_image_same_name";
          fs.mount("", std::make_unique<fs::DiskFileSystem>(testDir));

          const auto materialConfig = mdl::MaterialConfig{
            "textures",
            {".tga", ".png", ".jpg", ".jpeg"},
            "",
            std::nullopt,
            "scripts",
            {},
          };

          const auto shaders =
            loadShaders(fs, materialConfig, taskManager, logger) | kdl::value();

          CHECK_THAT(
            loadMaterialCollectionsSync(
              GameAssetSources{fs, materialConfig, std::nullopt, shaders}, logger),
            MatchesMaterialCollections({
              {
                "textures/test",
                {
                  MaterialInfo{"test/editor_image", 128, 128}, // generated for image file
                  MaterialInfo{"test/image_exists_with_editor_image", 128, 128},
                  MaterialInfo{"test/image_exists_without_editor_image", 64, 64},
                },
              },
            }));
        }

        SECTION("Shader with missing image file")
        {
          const auto testDir =
            fixtureRoot
            / "test/mdl/LoadMaterialCollections/shaders/shader_with_missing_image";
          const auto fallbackDir = testDir / "fallback";

          // We need to mount the fallback dir so that we can find "__TB_empty.png" which
          // is automatically used when no texture can be found for a shader.
          fs.mount("", std::make_unique<fs::DiskFileSystem>(fallbackDir));
          fs.mount("", std::make_unique<fs::DiskFileSystem>(testDir));

          const auto materialConfig = mdl::MaterialConfig{
            "textures",
            {".tga", ".png", ".jpg", ".jpeg"},
            "",
            std::nullopt,
            "scripts",
            {},
          };

          const auto shaders =
            loadShaders(fs, materialConfig, taskManager, logger) | kdl::value();

          CHECK_THAT(
            loadMaterialCollectionsSync(
              GameAssetSources{fs, materialConfig, std::nullopt, shaders}, logger),
            MatchesMaterialCollections({
              {
                "textures",
                {
                  MaterialInfo{"__TB_empty", 32, 32}, // generated for fallback image
                },
              },
              {
                "textures/test",
                {
                  MaterialInfo{"test/some_shader", 32, 32}, // loaded from shader file
                },
              },
            }));
        }
      }

      SECTION("Skip malformed shader files")
      {
        const auto testDir =
          fixtureRoot / "test/mdl/LoadMaterialCollections/shaders/malformed_shader";
        fs.mount("", std::make_unique<fs::DiskFileSystem>(testDir));

        const auto materialConfig = mdl::MaterialConfig{
          "textures",
          {".tga", ".png", ".jpg", ".jpeg"},
          "",
          std::nullopt,
          "scripts",
          {},
        };

        const auto shaders =
          loadShaders(fs, materialConfig, taskManager, logger) | kdl::value();

        CHECK_THAT(
          loadMaterialCollectionsSync(
            GameAssetSources{fs, materialConfig, std::nullopt, shaders}, logger),
          MatchesMaterialCollections({
            {
              "textures/test",
              {
                MaterialInfo{"test/editor_image", 128, 128}, // generated for image file
                MaterialInfo{"test/some_shader", 128, 128},  // loaded from shader file
              },
            },
          }));
      }

      SECTION("Find shader image")
      {
        const auto testDir =
          fixtureRoot / "test/mdl/LoadMaterialCollections/shaders/find_shader_image";
        const auto fallbackDir = testDir / "fallback";

        // We need to mount the fallback dir so that we can find "__TB_empty.png" which is
        // automatically used when no texture can be found for a shader.
        fs.mount("", std::make_unique<fs::DiskFileSystem>(fallbackDir));
        fs.mount("", std::make_unique<fs::DiskFileSystem>(testDir));

        const auto materialConfig = mdl::MaterialConfig{
          "textures",
          {".tga", ".png", ".jpg", ".jpeg"},
          "",
          std::nullopt,
          "scripts",
          {},
        };

        const auto shaders =
          loadShaders(fs, materialConfig, taskManager, logger) | kdl::value();

        CHECK_THAT(
          loadMaterialCollectionsSync(
            GameAssetSources{fs, materialConfig, std::nullopt, shaders}, logger),
          MatchesMaterialCollections({
            {
              "textures",
              {
                MaterialInfo{"__TB_empty", 32, 32}, // generated for fallback image
              },
            },
            {
              "textures/test",
              {
                MaterialInfo{"test/different_extension", 128, 128},
                MaterialInfo{"test/editor_image", 128, 128},
                MaterialInfo{"test/light_image", 128, 64},
                MaterialInfo{"test/missing_extension", 128, 128},
                MaterialInfo{"test/no_corresponding_image", 32, 32},
                MaterialInfo{"test/stage_map", 64, 128},
                MaterialInfo{"test/with_editor_image", 128, 128},
                MaterialInfo{"test/with_light_image", 128, 64},
                MaterialInfo{"test/with_shader_path", 64, 64},
                MaterialInfo{"test/with_stage_map", 64, 128},
              },
            },
          }));
      }
    }
  }
}

} // namespace tb::mdl
