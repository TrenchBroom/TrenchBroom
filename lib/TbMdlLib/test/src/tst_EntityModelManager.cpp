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
#include "gl/Texture.h"
#include "mdl/AssetSources.h"
#include "mdl/EntityModel.h"
#include "mdl/EntityModelManager.h"
#include "mdl/GameConfig.h"
#include "mdl/ModelSpecification.h"
#include "mdl/Palette.h"
#include "mdl/Quake3Shader.h"

#include "kd/result.h"

#include <memory>
#include <optional>
#include <tuple>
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
