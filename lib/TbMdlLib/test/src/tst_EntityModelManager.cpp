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
#include "base/Logger.h"
#include "fs/DiskFileSystem.h"
#include "fs/TestEnvironment.h"
#include "fs/VirtualFileSystem.h"
#include "gl/CreateResource.h"
#include "gl/Material.h"
#include "gl/MockGl.h"
#include "gl/Resource.h"
#include "gl/TestGl.h"
#include "gl/TestUtils.h"
#include "gl/Texture.h"
#include "gl/VboManager.h"
#include "mdl/AssetSources.h"
#include "mdl/EntityModel.h"
#include "mdl/EntityModelManager.h"
#include "mdl/GameConfig.h"
#include "mdl/ModelSpecification.h"
#include "mdl/Palette.h"
#include "mdl/Quake3Shader.h"

#include "kd/result.h"

#include <chrono>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <tuple>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

namespace tb::mdl
{

TEST_CASE("EntityModelManager")
{
  auto logger = TestLogger{};
  auto fileSystem = fs::DiskFileSystem{getFixtureRoot() / "test/mdl/LoadMdlModel"};
  const auto materialConfig = MaterialConfig{"", {}, "palette.lmp", {}, "", {}};
  const auto palette = loadPalette(fileSystem, "palette.lmp") | kdl::value();

  const auto assetSources =
    std::make_shared<const GameAssetSources>(fileSystem, materialConfig, palette);

  SECTION("model")
  {
    auto manager = EntityModelManager{gl::createResourceSync<EntityModelData>, logger};
    manager.reload(assetSources);

    SECTION("returns nullptr for an empty path")
    {
      CHECK(manager.model({}) == nullptr);
    }

    SECTION("loads a valid model")
    {
      const auto* model = manager.model("armor.mdl");
      REQUIRE(model != nullptr);
      CHECK(model->data() != nullptr);
    }

    SECTION("returns the same model instance on subsequent calls")
    {
      const auto* model1 = manager.model("armor.mdl");
      const auto* model2 = manager.model("armor.mdl");
      CHECK(model1 == model2);
    }

    SECTION("loads a model that requires the palette with the palette")
    {
      const auto* model = manager.model("armor.mdl");
      REQUIRE(model != nullptr);
      REQUIRE(model->data() != nullptr);

      // armor.mdl's skins are 128x128 and can only be decoded with the palette
      const auto* skin = model->data()->surfaces().front().skin(0u);
      REQUIRE(skin != nullptr);
      REQUIRE(skin->texture() != nullptr);
      CHECK(skin->texture()->width() == 128u);
    }

    SECTION("loads a model that requires the palette if the palette is missing")
    {
      auto managerWithoutPalette =
        EntityModelManager{gl::createResourceSync<EntityModelData>, logger};
      managerWithoutPalette.reload(
        std::make_shared<const GameAssetSources>(fileSystem, materialConfig));

      const auto* model = managerWithoutPalette.model("armor.mdl");
      REQUIRE(model != nullptr);
      REQUIRE(model->data() != nullptr);

      // armor.mdl's 128x128 skins are replaced by the 32x32 default texture
      const auto& surface = model->data()->surfaces().front();
      REQUIRE(surface.skinCount() == 3u);

      // NOLINTNEXTLINE(misc-const-correctness)
      for (size_t i = 0; i < surface.skinCount(); ++i)
      {
        CHECK(surface.skin(i)->texture()->width() == 32u);
      }

      // each skin that requires the missing palette is reported
      CHECK(logger.countMessages(LogLevel::Error) == 3);
    }

    SECTION("loads materials that require the palette with the palette")
    {
      // an ASE model whose material is a Quake 2 WAL texture
      auto env = fs::TestEnvironment{};
      env.createFile("wal_material.ase", R"(*3DSMAX_ASCIIEXPORT	200
*MATERIAL_LIST	{
	*MATERIAL_COUNT	1
	*MATERIAL	0	{
		*MATERIAL_NAME	"lavatest.wal"
	}
}
*GEOMOBJECT	{
	*NODE_NAME	"triangle"
	*MESH	{
		*TIMEVALUE	0
		*MESH_NUMVERTEX	3
		*MESH_NUMFACES	1
		*MESH_VERTEX_LIST	{
			*MESH_VERTEX	0	0.0	0.0	0.0
			*MESH_VERTEX	1	1.0	0.0	0.0
			*MESH_VERTEX	2	0.0	1.0	0.0
		}
		*MESH_FACE_LIST	{
			*MESH_FACE	0	A:	0	B:	1	C:	2	AB:	1	BC:	1	CA:	1	*MESH_SMOOTHING	0	*MESH_MTLID	0
		}
		*MESH_NUMTVERTEX	3
		*MESH_TVERTLIST	{
			*MESH_TVERT	0	0.0	0.0	0.0
			*MESH_TVERT	1	1.0	0.0	0.0
			*MESH_TVERT	2	0.0	1.0	0.0
		}
		*MESH_NUMTVFACES	1
		*MESH_TFACELIST	{
			*MESH_TFACE	0	0	1	2
		}
	}
	*MATERIAL_REF	0
}
)");

      auto quake2FileSystem = fs::VirtualFileSystem{};
      quake2FileSystem.mount(
        "",
        std::make_unique<fs::DiskFileSystem>(
          getFixtureRoot() / "test/mdl/LoadWalTexture"));
      quake2FileSystem.mount("", std::make_unique<fs::DiskFileSystem>(env.dir()));

      const auto quake2Palette =
        loadPalette(quake2FileSystem, "colormap.pcx") | kdl::value();
      auto quake2Manager =
        EntityModelManager{gl::createResourceSync<EntityModelData>, logger};
      quake2Manager.reload(std::make_shared<const GameAssetSources>(
        quake2FileSystem, materialConfig, quake2Palette));

      const auto* model = quake2Manager.model("wal_material.ase");
      REQUIRE(model != nullptr);
      REQUIRE(model->data() != nullptr);

      // the WAL texture is 64*64
      const auto* texture = model->data()->surfaces().front().skin(0)->texture();
      REQUIRE(texture != nullptr);
      CHECK(texture->width() == 64u);
    }

    SECTION("loads materials with the shaders")
    {
      const auto quake3FileSystem =
        fs::DiskFileSystem{getFixtureRoot() / "test/mdl/LoadMd3Model/bfg"};

      auto quake3MaterialConfig = materialConfig;
      quake3MaterialConfig.extensions = {".tga", ".jpg"};

      auto shader = Quake3Shader{};
      shader.shaderPath = "models/weapons2/bfg/LDAbfg";
      shader.culling = Quake3Shader::Culling::None;

      using T = std::tuple<std::vector<Quake3Shader>, gl::MaterialCulling>;

      const auto [shaders, expectedCulling] = GENERATE_COPY(values<T>({
        {std::vector<Quake3Shader>{}, gl::MaterialCulling::Default},
        {std::vector{shader}, gl::MaterialCulling::None},
      }));

      CAPTURE(shaders);

      auto quake3Manager =
        EntityModelManager{gl::createResourceSync<EntityModelData>, logger};
      quake3Manager.reload(std::make_shared<const GameAssetSources>(
        quake3FileSystem, quake3MaterialConfig, std::nullopt, shaders));

      const auto* model = quake3Manager.model("models/weapons2/bfg/bfg.md3");
      REQUIRE(model != nullptr);
      REQUIRE(model->data() != nullptr);

      const auto* surface = model->data()->surface("x_bfg");
      REQUIRE(surface != nullptr);

      const auto* skin = surface->skin("models/weapons2/bfg/LDAbfg");
      REQUIRE(skin != nullptr);
      CHECK(skin->culling() == expectedCulling);
    }

    SECTION("loads a model whose data is null if the underlying file does not exist")
    {
      // model() always returns a non-null EntityModel; the load failure only surfaces
      // once the (synchronously loaded) data resource is inspected.
      const auto* model = manager.model("does_not_exist.mdl");
      REQUIRE(model != nullptr);
      CHECK(model->data() == nullptr);
    }
  }

  SECTION("frame")
  {
    auto manager = EntityModelManager{gl::createResourceSync<EntityModelData>, logger};
    manager.reload(assetSources);

    SECTION("returns nullptr for a model that does not exist")
    {
      CHECK(manager.frame({"does_not_exist.mdl", 0, 0}) == nullptr);
    }

    SECTION("returns the frame for a valid model")
    {
      CHECK(manager.frame({"armor.mdl", 0, 0}) != nullptr);
    }

    SECTION("returns nullptr for an invalid frame index")
    {
      CHECK(manager.frame({"armor.mdl", 0, 99}) == nullptr);
    }
  }

  SECTION("renderer")
  {
    auto manager = EntityModelManager{gl::createResourceSync<EntityModelData>, logger};
    manager.reload(assetSources);

    const auto spec = ModelSpecification{"armor.mdl", 0, 0};

    SECTION("returns nullptr for a model that does not exist")
    {
      CHECK(manager.renderer(ModelSpecification{"does_not_exist.mdl", 0, 0}) == nullptr);
    }

    SECTION("builds a renderer for a valid model")
    {
      CHECK(manager.renderer(spec) != nullptr);
    }

    SECTION("returns the same renderer instance on subsequent calls")
    {
      auto* renderer1 = manager.renderer(spec);
      auto* renderer2 = manager.renderer(spec);
      CHECK(renderer1 == renderer2);
    }

    SECTION("falls back to skin 0 for an out-of-range skin index")
    {
      // armor.mdl has 3 skins; an out-of-range index is not an error, it just falls
      // back to skin 0 (see EntityModelData::buildRenderer).
      CHECK(manager.renderer(ModelSpecification{"armor.mdl", 99, 0}) != nullptr);
    }

    SECTION("returns nullptr for an invalid frame index and caches the failure")
    {
      // armor.mdl has only 1 frame.
      const auto badSpec = ModelSpecification{"armor.mdl", 0, 99};
      CHECK(manager.renderer(badSpec) == nullptr);

      // second call takes the cached-mismatch path instead of trying to build again
      CHECK(manager.renderer(badSpec) == nullptr);
    }
  }

  SECTION("reload")
  {
    const auto md3Path = std::filesystem::path{"models/weapons2/bfg/bfg.md3"};
    const auto mdlPath = std::filesystem::path{"armor.mdl"};
    const auto md3Spec = ModelSpecification{md3Path, 0, 0};
    const auto mdlSpec = ModelSpecification{mdlPath, 0, 0};

    // has the same name as the corresponding material of the model
    const auto shaderPath = std::filesystem::path{"models/weapons2/bfg/LDAbfg"};

    auto env = fs::TestEnvironment{[&](auto& e) {
      std::filesystem::copy(
        getFixtureRoot() / "test/mdl/LoadMd3Model/bfg",
        e.dir(),
        std::filesystem::copy_options::recursive);
      std::filesystem::copy_file(
        getFixtureRoot() / "test/mdl/LoadMdlModel/armor.mdl", e.dir() / mdlPath);
    }};

    auto envFileSystem = fs::DiskFileSystem{env.dir()};

    auto envMaterialConfig = materialConfig;
    envMaterialConfig.extensions = {".tga", ".jpg"};

    const auto makeShader = [](const auto& path, const auto culling) {
      auto shader = Quake3Shader{};
      shader.shaderPath = path;
      shader.culling = culling;
      return shader;
    };

    const auto shader = makeShader(shaderPath, Quake3Shader::Culling::None);

    const auto makeAssetSources = [&](
                                    auto sourcesPalette,
                                    std::vector<Quake3Shader> shaders) {
      return std::make_shared<const GameAssetSources>(
        envFileSystem, envMaterialConfig, std::move(sourcesPalette), std::move(shaders));
    };

    const auto touch = [&](const auto& path) {
      std::filesystem::last_write_time(
        env.dir() / path,
        std::filesystem::last_write_time(env.dir() / path) + std::chrono::seconds{1});
    };

    SECTION("models are loaded from the new sources")
    {
      auto manager = EntityModelManager{gl::createResourceSync<EntityModelData>, logger};
      manager.reload(assetSources);
      manager.reload(
        std::make_shared<const GameAssetSources>(fileSystem, materialConfig));

      const auto* model = manager.model("armor.mdl");
      REQUIRE(model != nullptr);
      REQUIRE(model->data() != nullptr);

      // without the palette, armor.mdl's 128x128 skins are replaced by the 32x32 default
      // texture
      const auto* skin = model->data()->surfaces().front().skin(0u);
      REQUIRE(skin != nullptr);
      REQUIRE(skin->texture() != nullptr);
      CHECK(skin->texture()->width() == 32u);
    }

    SECTION("if models were loaded before")
    {
      auto manager = EntityModelManager{gl::createResourceSync<EntityModelData>, logger};
      manager.reload(makeAssetSources(palette, {shader}));

      const auto resourceId = [&](const auto& path) {
        return manager.model(path)->dataResource().id();
      };

      const auto* md3Model = manager.model(md3Path);
      REQUIRE(md3Model->data() != nullptr);

      const auto* mdlModel = manager.model(mdlPath);
      REQUIRE(mdlModel->data() != nullptr);

      const auto md3Id = resourceId(md3Path);
      const auto mdlId = resourceId(mdlPath);

      auto* md3Renderer = manager.renderer(md3Spec);
      REQUIRE(md3Renderer != nullptr);

      auto* mdlRenderer = manager.renderer(mdlSpec);
      REQUIRE(mdlRenderer != nullptr);

      SECTION("keeps models if nothing has changed")
      {
        // load everything again, but with the same contents
        REQUIRE(envFileSystem.reload().is_success());
        manager.reload(makeAssetSources(
          loadPalette(fileSystem, "palette.lmp") | kdl::value(),
          {makeShader(shaderPath, Quake3Shader::Culling::None)}));

        CHECK(manager.model(md3Path) == md3Model);
        CHECK(manager.model(mdlPath) == mdlModel);
        CHECK(resourceId(md3Path) == md3Id);
        CHECK(resourceId(mdlPath) == mdlId);
        CHECK(manager.renderer(md3Spec) == md3Renderer);
        CHECK(manager.renderer(mdlSpec) == mdlRenderer);
      }

      SECTION("removes a model if its file was modified")
      {
        touch(mdlPath);
        manager.reload(makeAssetSources(palette, {shader}));

        CHECK(resourceId(mdlPath) != mdlId);
        CHECK(manager.model(mdlPath)->data() != nullptr);

        CHECK(resourceId(md3Path) == md3Id);
        CHECK(manager.renderer(md3Spec) == md3Renderer);
      }

      SECTION("removes a model if its file was deleted")
      {
        REQUIRE(env.remove(mdlPath));
        REQUIRE(envFileSystem.reload().is_success());
        manager.reload(makeAssetSources(palette, {shader}));

        CHECK(resourceId(mdlPath) != mdlId);
        CHECK(manager.model(mdlPath)->data() == nullptr);
        CHECK(manager.renderer(mdlSpec) == nullptr);
        CHECK(resourceId(md3Path) == md3Id);
      }

      SECTION("removes a model if one of its skins was modified")
      {
        const auto skin = GENERATE("LDAbfg.tga", "LDAbfg_z.jpg");
        CAPTURE(skin);

        touch(md3Path.parent_path() / skin);
        manager.reload(makeAssetSources(palette, {shader}));

        CHECK(resourceId(md3Path) != md3Id);
        CHECK(resourceId(mdlPath) == mdlId);
      }

      SECTION("removes a model if one of its skins was missing and is added")
      {
        const auto skinPath = env.dir() / md3Path.parent_path() / "LDAbfg_z.jpg";
        const auto tempPath = env.dir() / "LDAbfg_z.jpg";

        std::filesystem::rename(skinPath, tempPath);
        REQUIRE(envFileSystem.reload().is_success());
        manager.reload(makeAssetSources(palette, {shader}));

        const auto idWithoutSkin = resourceId(md3Path);
        REQUIRE(idWithoutSkin != md3Id);

        manager.reload(makeAssetSources(palette, {shader}));
        REQUIRE(resourceId(md3Path) == idWithoutSkin);

        std::filesystem::rename(tempPath, skinPath);
        REQUIRE(envFileSystem.reload().is_success());
        manager.reload(makeAssetSources(palette, {shader}));

        CHECK(resourceId(md3Path) != idWithoutSkin);
      }

      SECTION("removes a model if a shader that it uses has changed")
      {
        using T = std::vector<Quake3Shader>;

        const auto shaders = GENERATE_COPY(
          // the shader was modified
          T{makeShader(shaderPath, Quake3Shader::Culling::Back)},
          // the shader was removed
          T{},
          // a shader was added for a skin that had no shader
          T{
            shader,
            makeShader(shaderPath.string() + "_z", Quake3Shader::Culling::None),
          });
        CAPTURE(shaders);

        manager.reload(makeAssetSources(palette, shaders));

        CHECK(resourceId(md3Path) != md3Id);
        CHECK(resourceId(mdlPath) == mdlId);
      }

      SECTION("keeps models if a shader that they don't use has changed")
      {
        manager.reload(makeAssetSources(
          palette,
          {
            makeShader("models/other", Quake3Shader::Culling::None),
            shader,
          }));

        CHECK(resourceId(md3Path) == md3Id);
        CHECK(resourceId(mdlPath) == mdlId);
      }

      SECTION("removes models if the palette has changed")
      {
        const auto otherPalette =
          makePalette(std::vector<unsigned char>(768, 0), PaletteColorFormat::Rgb)
          | kdl::value();
        const auto newPalette =
          GENERATE_COPY(std::optional<Palette>{}, std::optional<Palette>{otherPalette});

        manager.reload(makeAssetSources(newPalette, {shader}));

        CHECK(resourceId(mdlPath) != mdlId);
      }

      SECTION("removes models that could not be loaded")
      {
        const auto missingPath = std::filesystem::path{"does_not_exist.mdl"};
        const auto missingId = resourceId(missingPath);

        manager.reload(makeAssetSources(palette, {shader}));

        CHECK(resourceId(missingPath) != missingId);
      }

      SECTION("removes the renderers of models that were removed")
      {
        // neither of the renderers was prepared yet
        touch(md3Path);
        manager.reload(makeAssetSources(palette, {shader}));

        auto gl = gl::MockGl{};
        gl::installVboSupport(gl);

        auto genBuffersCount = 0;
        gl.onGenBuffers = [&, genBuffers = gl.onGenBuffers](const auto n, auto* buffers) {
          ++genBuffersCount;
          genBuffers(n, buffers);
        };

        auto vboManager = gl::VboManager{};

        // only prepares the remaining renderer, which has one buffer
        manager.prepare(gl, vboManager);
        CHECK(genBuffersCount == 1);

        CHECK(manager.renderer(mdlSpec) == mdlRenderer);
        CHECK(manager.renderer(md3Spec) != nullptr);

        // the buffers must be freed before the VBO manager is destroyed
        manager.clear();
        vboManager.destroyPendingVbos(gl);
      }

      SECTION("forgets invalid frame indices of models that were removed")
      {
        // the model only has one frame
        const auto badSpec = ModelSpecification{mdlPath, 0, 99};
        REQUIRE(manager.renderer(badSpec) == nullptr);

        const auto errorCount = logger.countMessages(LogLevel::Error);
        REQUIRE(manager.renderer(badSpec) == nullptr);
        REQUIRE(logger.countMessages(LogLevel::Error) == errorCount);

        touch(mdlPath);
        manager.reload(makeAssetSources(palette, {shader}));

        REQUIRE(manager.renderer(badSpec) == nullptr);
        CHECK(logger.countMessages(LogLevel::Error) == errorCount + 1);
      }
    }

    SECTION("removes models that aren't loaded yet")
    {
      auto manager = EntityModelManager{
        [](auto loader) {
          return std::make_shared<EntityModelDataResource>(std::move(loader));
        },
        logger};
      manager.reload(makeAssetSources(palette, {shader}));

      const auto unloadedId = manager.model(mdlPath)->dataResource().id();
      manager.reload(makeAssetSources(palette, {shader}));

      CHECK(manager.model(mdlPath)->dataResource().id() != unloadedId);
    }

    SECTION("waits for models that are being loaded")
    {
      const auto modifyFile = GENERATE(true, false);
      CAPTURE(modifyFile);

      auto gl = gl::TestGl{};
      const auto processContext = gl::ProcessContext{gl, [](auto, auto) {}};

      auto manager = EntityModelManager{
        [&](auto originalLoader) {
          auto resource = std::make_shared<EntityModelDataResource>(
            [&, loader = std::move(originalLoader)]() {
              auto result = loader();

              if (modifyFile)
              {
                touch(mdlPath);
              }
              return result;
            });

          // a deferred task only runs when its future is waited for, so the model is
          // loaded while reload waits for it
          resource->process(
            [](auto task) { return std::async(std::launch::deferred, std::move(task)); },
            processContext);
          return resource;
        },
        logger};
      manager.reload(makeAssetSources(palette, {shader}));

      const auto* loadingModel = manager.model(mdlPath);
      const auto loadingId = loadingModel->dataResource().id();
      REQUIRE(std::holds_alternative<gl::ResourceLoading<EntityModelData>>(
        loadingModel->dataResource().state()));

      manager.reload(makeAssetSources(palette, {shader}));

      const auto isSameModel = manager.model(mdlPath)->dataResource().id() == loadingId;
      CHECK(isSameModel != modifyFile);
    }
  }

  SECTION("clear allows a model to be reloaded")
  {
    auto manager = EntityModelManager{gl::createResourceSync<EntityModelData>, logger};
    manager.reload(assetSources);

    const auto* modelBeforeClear = manager.model("armor.mdl");
    REQUIRE(modelBeforeClear != nullptr);
    REQUIRE(modelBeforeClear->data() != nullptr);

    manager.clear();

    const auto* modelAfterClear = manager.model("armor.mdl");
    CHECK(modelAfterClear != nullptr);
    CHECK(modelAfterClear->data() != nullptr);
  }

  SECTION("clear creates new resources for models that are requested again")
  {
    // the resource manager keeps resources alive until they are dropped
    auto resources = std::vector<std::shared_ptr<EntityModelDataResource>>{};

    auto manager = EntityModelManager{
      [&](auto resourceLoader) {
        auto resource = gl::createResourceSync(std::move(resourceLoader));
        resources.push_back(resource);
        return resource;
      },
      logger};
    manager.reload(assetSources);

    const auto id = manager.model("armor.mdl")->dataResource().id();
    manager.clear();

    CHECK(manager.model("armor.mdl")->dataResource().id() != id);
  }

  SECTION("findEntityModelsByTextureResourceId")
  {
    auto manager = EntityModelManager{gl::createResourceSync<EntityModelData>, logger};
    manager.reload(assetSources);

    const auto* model = manager.model("armor.mdl");
    REQUIRE(model != nullptr);
    const auto id = model->dataResource().id();

    CHECK_THAT(
      manager.findEntityModelsByTextureResourceId({id}),
      Catch::Matchers::Equals(std::vector<const EntityModel*>{model}));
    CHECK(manager.findEntityModelsByTextureResourceId({}).empty());
  }
}

} // namespace tb::mdl
