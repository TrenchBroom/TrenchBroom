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

// GCC 13 reports a false positive when moving the error out of a failed
// Result<gl::Texture>. It reports it in the included headers, so this must come before
// the includes.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

#include "fs/DiskFileSystem.h"
#include "fs/TestEnvironment.h"
#include "gl/Resource.h"
#include "gl/TestGl.h"
#include "gl/Texture.h"
#include "mdl/AssetCache.h"
#include "mdl/AssetSources.h"
#include "mdl/GameConfig.h"
#include "mdl/Palette.h"
#include "mdl/Quake3Shader.h"

#include "kd/result.h"

#include <chrono> // IWYU pragma: keep
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::mdl
{

TEST_CASE("AssetCache")
{
  using namespace std::chrono_literals;
  using Cache = AssetCache<std::string, gl::Texture>;
  using Keys = std::vector<std::string>;

  auto env = fs::TestEnvironment{[](auto& e) {
    e.createFile("a.png", "a");
    e.createFile("b.png", "b");
  }};

  auto fs = fs::DiskFileSystem{env.dir()};
  const auto materialConfig = MaterialConfig{};

  const auto makePalette = [](const unsigned char value) {
    return mdl::makePalette(
             std::vector<unsigned char>(768, value), PaletteColorFormat::Rgb)
           | kdl::value();
  };

  auto shader = Quake3Shader{};
  shader.shaderPath = "textures/shader";

  const auto assetSources = std::make_shared<const GameAssetSources>(
    fs, materialConfig, makePalette(0), std::vector{shader});

  const auto touch = [&](const std::filesystem::path& path) {
    std::filesystem::last_write_time(
      env.dir() / path, std::filesystem::last_write_time(env.dir() / path) + 1s);
  };

  // opens a file and uses nothing else
  const auto loader = [](const AssetSources& loaderAssetSources) {
    return loaderAssetSources.fileSystem().openFile("a.png")
           | kdl::transform([](const auto&) { return gl::Texture{16, 16}; });
  };

  auto cache = Cache{[](auto resourceLoader) {
    return std::make_shared<gl::Resource<gl::Texture>>(std::move(resourceLoader));
  }};

  auto resource = cache.resource("a", assetSources, loader);

  SECTION("resource")
  {
    SECTION("creates a resource that loads the asset from the sources")
    {
      REQUIRE(
        std::holds_alternative<gl::ResourceUnloaded<gl::Texture>>(resource->state()));

      resource->loadSync();
      CHECK(resource->get() != nullptr);
    }

    SECTION("returns the same resource for the same key")
    {
      CHECK(cache.resource("a", assetSources, loader) == resource);
      CHECK(cache.resource("b", assetSources, loader) != resource);
    }

    SECTION("doesn't check whether the resource is outdated")
    {
      resource->loadSync();
      touch("a.png");

      CHECK(cache.resource("a", assetSources, loader) == resource);
    }

    SECTION("creates a new resource if the previous one isn't used anymore")
    {
      const auto weakResource = std::weak_ptr{resource};
      resource.reset();

      // the cache doesn't keep the resource alive
      REQUIRE(weakResource.expired());

      const auto newResource = cache.resource("a", assetSources, loader);
      CHECK(newResource != nullptr);
      CHECK(cache.resource("a", assetSources, loader) == newResource);
    }
  }

  SECTION("removeOutdated")
  {
    SECTION("removes a resource that isn't loaded yet")
    {
      CHECK(cache.removeOutdated(*assetSources) == Keys{"a"});
      CHECK(cache.resource("a", assetSources, loader) != resource);
    }

    SECTION("if the resource is loaded")
    {
      resource->loadSync();

      const auto upload = GENERATE(true, false);
      CAPTURE(upload);

      auto gl = gl::TestGl{};
      if (upload)
      {
        resource->uploadSync(gl);
        REQUIRE(
          std::holds_alternative<gl::ResourceReady<gl::Texture>>(resource->state()));
      }

      SECTION("keeps the resource if nothing has changed")
      {
        REQUIRE(fs.reload().is_success());

        CHECK(cache.removeOutdated(*assetSources) == Keys{});
        CHECK(cache.resource("a", assetSources, loader) == resource);
      }

      SECTION("keeps the resource if another file was modified")
      {
        touch("b.png");
        env.createFile("c.png", "c");
        REQUIRE(fs.reload().is_success());

        CHECK(cache.removeOutdated(*assetSources) == Keys{});
      }

      SECTION("removes the resource if its file was modified")
      {
        touch("a.png");

        CHECK(cache.removeOutdated(*assetSources) == Keys{"a"});
        CHECK(cache.resource("a", assetSources, loader) != resource);
      }

      SECTION("removes the resource if its file was deleted")
      {
        REQUIRE(env.remove("a.png"));
        REQUIRE(fs.reload().is_success());

        CHECK(cache.removeOutdated(*assetSources) == Keys{"a"});
      }
    }

    SECTION("removes only resources that used the palette if the palette has changed")
    {
      const auto paletteLoader = [](const AssetSources& loaderAssetSources) {
        static_cast<void>(loaderAssetSources.palette());
        return Result<gl::Texture>{gl::Texture{16, 16}};
      };

      auto paletteResource = cache.resource("palette", assetSources, paletteLoader);
      resource->loadSync();
      paletteResource->loadSync();

      const auto otherAssetSources =
        GameAssetSources{fs, materialConfig, makePalette(1), std::vector{shader}};
      CHECK(cache.removeOutdated(otherAssetSources) == Keys{"palette"});
    }

    SECTION("removes only resources that used a shader if the shader has changed")
    {
      const auto shaderLoader = [](const AssetSources& loaderAssetSources) {
        static_cast<void>(loaderAssetSources.findShader("textures/shader"));
        return Result<gl::Texture>{gl::Texture{16, 16}};
      };

      auto shaderResource = cache.resource("shader", assetSources, shaderLoader);
      resource->loadSync();
      shaderResource->loadSync();

      auto changedShader = shader;
      changedShader.culling = Quake3Shader::Culling::None;

      const auto otherAssetSources = GameAssetSources{
        fs, materialConfig, assetSources->palette(), std::vector{changedShader}};
      CHECK(cache.removeOutdated(otherAssetSources) == Keys{"shader"});
    }

    SECTION("removes a resource that could not be loaded")
    {
      auto failingResource = cache.resource("failing", assetSources, [](const auto&) {
        return Result<gl::Texture>{Error{"some error"}};
      });
      resource->loadSync();
      failingResource->loadSync();
      REQUIRE(std::holds_alternative<gl::ResourceFailed>(failingResource->state()));

      CHECK(cache.removeOutdated(*assetSources) == Keys{"failing"});
    }

    SECTION("removes a resource that is being dropped")
    {
      auto gl = gl::TestGl{};
      resource->loadSync();
      resource->uploadSync(gl);
      resource->drop();
      REQUIRE(
        std::holds_alternative<gl::ResourceDropping<gl::Texture>>(resource->state()));

      CHECK(cache.removeOutdated(*assetSources) == Keys{"a"});
    }

    SECTION("removes a resource that was dropped")
    {
      resource->loadSync();
      resource->drop();
      REQUIRE(resource->isDropped());

      CHECK(cache.removeOutdated(*assetSources) == Keys{"a"});
    }

    SECTION("removes a resource that isn't used anymore")
    {
      resource->loadSync();
      cache.resource("b", assetSources, loader)->loadSync();

      CHECK(cache.removeOutdated(*assetSources) == Keys{"b"});
    }

    SECTION("waits for a resource that is being loaded")
    {
      const auto modifyFile = GENERATE(true, false);
      CAPTURE(modifyFile);

      auto loadingResource = cache.resource(
        "loading", assetSources, [&](const AssetSources& loaderAssetSources) {
          auto result = loader(loaderAssetSources);

          if (modifyFile)
          {
            touch("a.png");
          }
          return result;
        });

      // a deferred task only runs when its future is waited for, so the loader runs
      // while removeOutdated waits for the resource
      auto gl = gl::TestGl{};
      loadingResource->process(
        [](auto task) { return std::async(std::launch::deferred, std::move(task)); },
        gl::ProcessContext{gl, [](auto, auto) {}});
      REQUIRE(std::holds_alternative<gl::ResourceLoading<gl::Texture>>(
        loadingResource->state()));

      // the unloaded resource for "a" is always removed
      const auto expectedKeys = modifyFile ? Keys{"a", "loading"} : Keys{"a"};

      auto removedKeys = cache.removeOutdated(*assetSources);
      std::ranges::sort(removedKeys);
      CHECK(removedKeys == expectedKeys);
    }
  }

  SECTION("clear")
  {
    resource->loadSync();
    cache.clear();

    CHECK(cache.resource("a", assetSources, loader) != resource);
  }
}

} // namespace tb::mdl

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
