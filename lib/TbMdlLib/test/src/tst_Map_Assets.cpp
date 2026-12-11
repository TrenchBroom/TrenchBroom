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

#include "Observer.h"
#include "TestEnvironment.h"
#include "base/Result.h"
#include "fs/TestEnvironment.h"
#include "gl/Material.h"
#include "gl/MaterialCollection.h"
#include "gl/Resource.h"
#include "gl/ResourceManager.h"
#include "gl/TestGl.h"
#include "gl/TestUtils.h"
#include "gl/Texture.h"
#include "mdl/AssetManager.h"
#include "mdl/BrushFace.h" // IWYU pragma: keep
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/EntityDefinition.h"
#include "mdl/EntityDefinitionManager.h"
#include "mdl/EntityModel.h"
#include "mdl/EntityModelManager.h"
#include "mdl/EntityNode.h"
#include "mdl/GameConfigFixture.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Assets.h"
#include "mdl/Map_Entities.h"
#include "mdl/MaterialManager.h"
#include "mdl/TestUtils.h"
#include "mdl/WorldNode.h"

#include "kd/flat_set.h"
#include "kd/path_utils.h"
#include "kd/ranges/to.h"

#include "vm/vec.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>

namespace tb::mdl
{
using namespace Catch::Matchers;

namespace
{

struct TestResource
{
  void upload(gl::Gl&) const {}
  void drop(gl::Gl&) const {}
};

} // namespace

TEST_CASE("Map_Assets")
{
  auto fixture = MapFixture{};

  SECTION("entityDefinitionFile")
  {
    using T = std::tuple<std::optional<std::string>, EntityDefinitionFileSpec>;

    const auto [entityProperty, expectedEntityDefinitionFileSpec] = GENERATE(values<T>({
      {std::nullopt, EntityDefinitionFileSpec::makeBuiltin("Quake.def")},
      {"", EntityDefinitionFileSpec::makeBuiltin("Quake.def")},
      {"asdf", EntityDefinitionFileSpec::makeBuiltin("Quake.def")},
      {"builtin:ad.fgd", EntityDefinitionFileSpec::makeBuiltin("ad.fgd")},
      {"builtin:Quake.def", EntityDefinitionFileSpec::makeBuiltin("Quake.def")},
      {"external:/Applications/Quake/Quake.fgd",
       EntityDefinitionFileSpec::makeExternal("/Applications/Quake/Quake.fgd")},
      {"external:\\Applications\\Quake\\Quake.fgd",
       EntityDefinitionFileSpec::makeExternal("/Applications/Quake/Quake.fgd")},
    }));

    CAPTURE(entityProperty);

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo.gameConfig.entityConfig.defFilePaths =
      std::vector<std::filesystem::path>{
        "Quake.def",
        "ad.fgd",
        "Quoth.fgd",
      };

    auto& map = fixture.create(fixtureConfig);

    if (entityProperty)
    {
      setEntityProperty(map, EntityPropertyKeys::TbEntityDefinitions, *entityProperty);
    }

    CHECK(entityDefinitionFile(map) == expectedEntityDefinitionFileSpec);
  }

  SECTION("setEntityDefinitionFile")
  {
    using T = std::tuple<EntityDefinitionFileSpec, std::string>;

    const auto [entityDefinitionFileSpec, expectedPropertyValue] = GENERATE(values<T>({
      {EntityDefinitionFileSpec::makeBuiltin("Quake.def"), "builtin:Quake.def"},
      {EntityDefinitionFileSpec::makeBuiltin("ad.fgd"), "builtin:ad.fgd"},
      {
        EntityDefinitionFileSpec::makeExternal("/Applications/Quake/Quake.fgd"),
        "external:/Applications/Quake/Quake.fgd",
      },
      {
        EntityDefinitionFileSpec::makeExternal(
          kdl::parse_path(std::string{R"(Applications\Quake\Quake.fgd)"})),
        "external:Applications/Quake/Quake.fgd",
      },
    }));

    CAPTURE(entityDefinitionFileSpec);

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo.gameConfig.entityConfig.defFilePaths =
      std::vector<std::filesystem::path>{
        "Quake.def",
        "ad.fgd",
        "Quoth.fgd",
      };

    auto& map = fixture.create(fixtureConfig);

    auto assetsWillChange = Observer<>{map.assetsWillChangeNotifier};
    auto assetsDidChange = Observer<>{map.assetsDidChangeNotifier};

    setEntityDefinitionFile(map, entityDefinitionFileSpec);

    CHECK(assetsWillChange.notifications == std::vector<std::tuple<>>{{}});
    CHECK(assetsDidChange.notifications == std::vector<std::tuple<>>{{}});

    const auto& worldNode = map.worldNode();
    const auto& entity = worldNode.entity();
    const auto* propertyValue = entity.property(EntityPropertyKeys::TbEntityDefinitions);

    REQUIRE(propertyValue);
    CHECK(*propertyValue == expectedPropertyValue);
  }

  SECTION("enabledMaterialCollections")
  {
    auto& map = fixture.create(Quake2FixtureConfig);

    REQUIRE(map.assetManager().materialManager().collections().size() == 3);

    const auto& worldNode = map.worldNode();

    SECTION("When no material collections are explicitly enabled")
    {
      REQUIRE(
        worldNode.entity().property(EntityPropertyKeys::TbEnabledMaterialCollections)
        == nullptr);

      CHECK(
        enabledMaterialCollections(map)
        == std::vector<std::filesystem::path>{
          "textures",
          "textures/e1m1",
          "textures/e1m1/f1",
        });
    }

    SECTION("When a material collection is explicitly enabled")
    {
      setEntityProperty(
        map,
        EntityPropertyKeys::TbEnabledMaterialCollections,
        "textures/e1m1;textures/e1m1/f1");

      CHECK(
        enabledMaterialCollections(map)
        == std::vector<std::filesystem::path>{
          "textures/e1m1",
          "textures/e1m1/f1",
        });
    }

    SECTION("Enabled material collections are sorted and unique")
    {
      setEntityProperty(
        map,
        EntityPropertyKeys::TbEnabledMaterialCollections,
        "textures/e1m1/f1;textures/e1m1;textures/e1m1");

      CHECK(
        enabledMaterialCollections(map)
        == std::vector<std::filesystem::path>{
          "textures/e1m1",
          "textures/e1m1/f1",
        });
    }

    SECTION("Unknown material collections are returned")
    {
      setEntityProperty(
        map,
        EntityPropertyKeys::TbEnabledMaterialCollections,
        "textures/unknown;textures/e1m1");

      CHECK(
        enabledMaterialCollections(map)
        == std::vector<std::filesystem::path>{
          "textures/e1m1",
          "textures/unknown",
        });
    }
  }

  SECTION("disabledMaterialCollections")
  {
    auto& map = fixture.create(Quake2FixtureConfig);

    REQUIRE(map.assetManager().materialManager().collections().size() == 3);

    const auto& worldNode = map.worldNode();

    SECTION("When no material collections are explicitly enabled")
    {
      REQUIRE(
        worldNode.entity().property(EntityPropertyKeys::TbEnabledMaterialCollections)
        == nullptr);

      CHECK(disabledMaterialCollections(map) == std::vector<std::filesystem::path>{});
    }

    SECTION("When a material collection is explicitly enabled")
    {
      setEntityProperty(
        map, EntityPropertyKeys::TbEnabledMaterialCollections, "textures/e1m1");

      CHECK(
        disabledMaterialCollections(map)
        == std::vector<std::filesystem::path>{"textures", "textures/e1m1/f1"});
    }
  }

  SECTION("Material collections are ordered naturally")
  {
    auto env = fs::TestEnvironment{};
    env.createDirectory("textures");
    for (const auto* name : {"tex10", "tex9", "tex2"})
    {
      env.createDirectory("textures/" + std::string{name});
      env.createFile("textures/" + std::string{name} + "/a.png", "a");
    }

    auto gameConfig = DefaultGameInfo.gameConfig;
    gameConfig.materialConfig.extensions = {".png"};
    gameConfig.materialConfig.palette = std::filesystem::path{};

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo = detail::makeGameInfoFixture(gameConfig, env.dir());

    auto& map = fixture.create(fixtureConfig);

    REQUIRE(map.assetManager().materialManager().collections().size() == 3);

    // A plain lexicographic sort would order these as tex10, tex2, tex9.
    CHECK(
      enabledMaterialCollections(map)
      == std::vector<std::filesystem::path>{
        "textures/tex2",
        "textures/tex9",
        "textures/tex10",
      });

    setEntityProperty(
      map, EntityPropertyKeys::TbEnabledMaterialCollections, "textures/tex9");

    CHECK(
      disabledMaterialCollections(map)
      == std::vector<std::filesystem::path>{
        "textures/tex2",
        "textures/tex10",
      });
  }

  SECTION("Nested material collections are ordered naturally")
  {
    // A digit run can never straddle a path separator, so natural order still compares
    // "tex2" against "tex10" directly even though they are followed by differently
    // numbered subfolders - nesting depth does not throw off the comparison.
    auto env = fs::TestEnvironment{};
    env.createDirectory("textures");
    for (const auto* name : {"tex10", "tex9", "tex2"})
    {
      env.createDirectory("textures/" + std::string{name});
      env.createFile("textures/" + std::string{name} + "/a.png", "a");
    }
    env.createDirectory("textures/tex10/folder2");
    env.createFile("textures/tex10/folder2/a.png", "a");
    env.createDirectory("textures/tex2/folder10");
    env.createFile("textures/tex2/folder10/a.png", "a");

    auto gameConfig = DefaultGameInfo.gameConfig;
    gameConfig.materialConfig.extensions = {".png"};
    gameConfig.materialConfig.palette = std::filesystem::path{};

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo = detail::makeGameInfoFixture(gameConfig, env.dir());

    auto& map = fixture.create(fixtureConfig);

    REQUIRE(map.assetManager().materialManager().collections().size() == 5);

    CHECK(
      enabledMaterialCollections(map)
      == std::vector<std::filesystem::path>{
        "textures/tex2",
        "textures/tex2/folder10",
        "textures/tex9",
        "textures/tex10",
        "textures/tex10/folder2",
      });
  }

  SECTION("setEnabledMaterialCollections")
  {
    auto& map = fixture.create(Quake2FixtureConfig);

    const auto collectionPaths =
      map.assetManager().materialManager().collections()
      | std::views::transform([](const auto& collection) { return collection.path(); })
      | kdl::ranges::to<std::vector>();

    REQUIRE(collectionPaths.size() == 3);

    const auto& worldNode = map.worldNode();

    const auto getEnabledMaterialCollections = [&] {
      return worldNode.entity().property(
        EntityPropertyKeys::TbEnabledMaterialCollections);
    };

    REQUIRE(!getEnabledMaterialCollections());

    SECTION("Enabling all collections resets the property")
    {
      setEnabledMaterialCollections(map, collectionPaths);
      REQUIRE(getEnabledMaterialCollections() == nullptr);
    }

    SECTION("Disabling all collections sets the property to an empty string")
    {
      setEnabledMaterialCollections(map, {});
      REQUIRE(getEnabledMaterialCollections() != nullptr);
      CHECK(*getEnabledMaterialCollections() == "");
    }

    SECTION("Setting a non-empty vector sets the property")
    {
      setEnabledMaterialCollections(map, {collectionPaths.front()});
      REQUIRE(getEnabledMaterialCollections());
      CHECK(*getEnabledMaterialCollections() == collectionPaths.front());
    }

    SECTION("Enabled material collections are sorted and unique")
    {
      setEnabledMaterialCollections(
        map, {"textures/e1m1/f1", "textures/e1m1", "textures/e1m1"});
      REQUIRE(getEnabledMaterialCollections());
      CHECK(*getEnabledMaterialCollections() == "textures/e1m1;textures/e1m1/f1");
    }
  }

  SECTION("setting wad property reloads collections from wad paths")
  {
    using T = std::tuple<std::string, std::vector<std::filesystem::path>>;

    const auto [wadPropertyValue, expectedMaterialCollections] = GENERATE(values<T>({
      {"cr8_czg.wad", {"cr8_czg.wad"}},
      {
        "cr8_czg.wad;folder/cr8_a_excerpt.wad",
        {"cr8_a_excerpt.wad", "cr8_czg.wad"},
      },
    }));

    CAPTURE(wadPropertyValue);

    auto& map = fixture.load("test/mdl/Map/emptyValveMap.map", QuakeFixtureConfig);

    CHECK(setEntityProperty(map, EntityPropertyKeys::Wad, wadPropertyValue));

    CHECK_THAT(
      map.assetManager().materialManager().collections()
        | std::views::transform([](const auto& collection) { return collection.path(); }),
      RangeEquals(expectedMaterialCollections));
  }

  SECTION("reloadAssets")
  {
    auto& map =
      fixture.load("test/mdl/Map/reloadMaterialCollectionsQ2.map", Quake2FixtureConfig);

    auto assetsWillChange = Observer<>{map.assetsWillChangeNotifier};
    auto assetsDidChange = Observer<>{map.assetsDidChangeNotifier};

    const auto faces = map.worldNode().defaultLayer()->children()
                       | std::views::transform([&](const auto* node) {
                           const auto* brushNode =
                             dynamic_cast<const mdl::BrushNode*>(node);
                           REQUIRE(brushNode);
                           return &brushNode->brush().faces().front();
                         })
                       | kdl::ranges::to<std::vector>();

    REQUIRE(faces.size() == 4);
    REQUIRE_THAT(
      faces
        | std::views::transform([](const auto* face) { return face->materialName(); }),
      RangeEquals(std::vector<std::string>{
        "b_pv_v1a1", "e1m1/b_pv_v1a2", "e1m1/f1/b_rc_v4", "lavatest"}));

    REQUIRE(std::ranges::none_of(
      faces, [](const auto* face) { return face->material() == nullptr; }));

    reloadAssets(map);
    CHECK(assetsWillChange.notifications == std::vector<std::tuple<>>{{}});
    CHECK(assetsDidChange.notifications == std::vector<std::tuple<>>{{}});

    CHECK(std::ranges::none_of(
      faces, [](const auto* face) { return face->material() == nullptr; }));
  }

  SECTION("reloadAssets picks up materials added to disk")
  {
    auto env = fs::TestEnvironment{};
    env.createDirectory("textures");
    env.createFile("textures/tex1.png", "tex1");

    auto gameConfig = DefaultGameInfo.gameConfig;
    gameConfig.materialConfig.extensions = {".png"};
    gameConfig.materialConfig.palette = std::filesystem::path{};

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo = detail::makeGameInfoFixture(gameConfig, env.dir());

    auto& map = fixture.create(fixtureConfig);

    REQUIRE(map.assetManager().materialManager().collections().size() == 1);
    REQUIRE(
      map.assetManager().materialManager().collections().front().materials().size() == 1);

    env.createFile("textures/tex2.png", "tex2");
    reloadAssets(map);

    REQUIRE(map.assetManager().materialManager().collections().size() == 1);
    CHECK(
      map.assetManager().materialManager().collections().front().materials().size() == 2);
  }

  SECTION("loads materials that don't require the palette if it is missing")
  {
    auto env = fs::TestEnvironment{};
    env.createDirectory("textures");
    env.createFile("textures/tex1.png", "tex1");

    auto gameConfig = DefaultGameInfo.gameConfig;
    gameConfig.materialConfig.extensions = {".png"};
    gameConfig.materialConfig.palette = "palette.lmp";

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo = detail::makeGameInfoFixture(gameConfig, env.dir());

    auto& map = fixture.create(fixtureConfig);

    REQUIRE(map.assetManager().materialManager().collections().size() == 1);
    CHECK(
      map.assetManager().materialManager().collections().front().materials().size() == 1);
  }

  SECTION("reloadAssets picks up a palette added to disk")
  {
    auto env = fs::TestEnvironment{};
    std::filesystem::copy_file(
      getFixtureRoot() / "test/mdl/Map/folder/cr8_a_excerpt.wad",
      env.dir() / "cr8_a_excerpt.wad");
    env.createDirectory("textures");
    std::filesystem::copy_file(
      getFixtureRoot()
        / "test/mdl/LoadMaterialCollections/shaders/shader_with_missing_image/fallback/"
          "textures/__TB_empty.png",
      env.dir() / "textures/__TB_empty.png");

    auto gameConfig = DefaultGameInfo.gameConfig;
    gameConfig.materialConfig.palette = "palette.lmp";
    gameConfig.materialConfig.property = "wad";

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo = detail::makeGameInfoFixture(gameConfig, env.dir());

    auto& map = fixture.create(fixtureConfig);
    REQUIRE(setEntityProperty(map, EntityPropertyKeys::Wad, "cr8_a_excerpt.wad"));

    const auto textureWidths = [&]() {
      return map.assetManager().materialManager().collections().front().materials()
             | std::views::transform([](const auto& material) {
                 const auto* texture = material.texture();
                 return texture ? texture->width() : size_t(0);
               })
             | kdl::ranges::to<std::vector>();
    };

    auto gl = gl::TestGl{};
    const auto processContext = gl::ProcessContext{gl, [](auto, auto) {}};
    gl::processResourcesSync(map.resourceManager(), processContext);

    // the materials are loaded, but they show the default texture without the palette
    REQUIRE(map.assetManager().materialManager().collections().size() == 1);
    REQUIRE(textureWidths() == std::vector<size_t>{32, 32});

    std::filesystem::copy_file(
      getFixtureRoot() / "test/mdl/Palette/palette.lmp", env.dir() / "palette.lmp");
    reloadAssets(map);
    gl::processResourcesSync(map.resourceManager(), processContext);

    REQUIRE(map.assetManager().materialManager().collections().size() == 1);
    CHECK(textureWidths() == std::vector<size_t>{128, 64});
  }

  SECTION("reloadAssets reloads entity models if the palette changes")
  {
    auto env = fs::TestEnvironment{};
    env.createDirectory("progs");
    std::filesystem::copy_file(
      getFixtureRoot() / "test/mdl/LoadMdlModel/armor.mdl",
      env.dir() / "progs/armor.mdl");

    env.createFile(
      "Test.fgd", R"(@PointClass model("progs/armor.mdl") = item_armor1 : "Armor" [])");

    auto gameConfig = DefaultGameInfo.gameConfig;
    gameConfig.materialConfig.palette = "palette.lmp";

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo = detail::makeGameInfoFixture(gameConfig, env.dir());

    auto& map = fixture.create(fixtureConfig);
    setEntityDefinitionFile(
      map, EntityDefinitionFileSpec::makeExternal(env.dir() / "Test.fgd"));

    const auto* definition =
      map.assetManager().entityDefinitionManager().definition("item_armor1");
    REQUIRE(definition != nullptr);

    auto* entityNode = createPointEntity(map, *definition, vm::vec3d{0, 0, 0});
    REQUIRE(entityNode != nullptr);

    auto gl = gl::TestGl{};
    const auto processContext = gl::ProcessContext{gl, [](auto, auto) {}};

    // load the model without the palette
    REQUIRE(entityNode->entity().model() != nullptr);
    gl::processResourcesSync(map.resourceManager(), processContext);

    std::filesystem::copy_file(
      getFixtureRoot() / "test/mdl/Palette/palette.lmp", env.dir() / "palette.lmp");
    reloadAssets(map);
    gl::processResourcesSync(map.resourceManager(), processContext);

    // the entity uses the model that was loaded with the palette
    const auto* model = entityNode->entity().model();
    REQUIRE(model != nullptr);
    CHECK(model == map.assetManager().entityModelManager().model("progs/armor.mdl"));

    REQUIRE(model->data() != nullptr);
    CHECK(model->data()->surfaces().front().skin(0)->texture()->width() == 128);
  }

  SECTION("reloadAssets only reloads textures that have changed")
  {
    const auto imagePath =
      getFixtureRoot()
      / "test/mdl/LoadMaterialCollections/shaders/shader_with_missing_image/fallback/"
        "textures/__TB_empty.png";
    const auto wadPath = getFixtureRoot() / "test/mdl/Map/folder/cr8_a_excerpt.wad";
    const auto otherWadPath = getFixtureRoot() / "test/mdl/Map/cr8_czg.wad";

    auto env = fs::TestEnvironment{[&](auto& e) {
      e.createDirectory("textures");
      e.createDirectory("scripts");
      std::filesystem::copy_file(imagePath, e.dir() / "textures/a.png");
      std::filesystem::copy_file(imagePath, e.dir() / "textures/b.png");
      std::filesystem::copy_file(wadPath, e.dir() / "wad1.wad");
      std::filesystem::copy_file(otherWadPath, e.dir() / "wad2.wad");
      std::filesystem::copy_file(
        getFixtureRoot() / "test/mdl/Palette/palette.lmp", e.dir() / "palette.lmp");
    }};

    auto gameConfig = DefaultGameInfo.gameConfig;
    gameConfig.materialConfig.extensions = {".png", ".D"};
    gameConfig.materialConfig.palette = "palette.lmp";
    gameConfig.materialConfig.property = "wad";
    gameConfig.materialConfig.shaderSearchPath = "scripts";

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo = detail::makeGameInfoFixture(gameConfig, env.dir());

    auto& map = fixture.create(fixtureConfig);
    REQUIRE(setEntityProperty(map, EntityPropertyKeys::Wad, "wad1.wad;wad2.wad"));

    auto gl = gl::TestGl{};
    const auto processContext = gl::ProcessContext{gl, [](auto, auto) {}};

    const auto touch = [&](const auto& path) {
      std::filesystem::last_write_time(
        env.dir() / path,
        std::filesystem::last_write_time(env.dir() / path) + std::chrono::seconds{1});
    };

    const auto resourceId = [&](const auto& name) {
      const auto* material = map.assetManager().materialManager().material(name);
      return material ? std::optional{material->textureResource().id()} : std::nullopt;
    };

    const auto isLoaded = [&](const auto& name) {
      const auto* material = map.assetManager().materialManager().material(name);
      return material && material->texture();
    };

    const auto isManaged = [&](const auto& id) {
      return std::ranges::any_of(
        map.resourceManager().resources(),
        [&](const auto* resource) { return resource->id() == *id; });
    };

    const auto idA = resourceId("a");
    const auto idB = resourceId("b");
    const auto idWad1 = resourceId("added");
    const auto idWad2 = resourceId("czg_backhole");

    REQUIRE(idA);
    REQUIRE(idB);
    REQUIRE(idWad1);
    REQUIRE(idWad2);

    SECTION("if the textures are being loaded")
    {
      // a deferred task only runs when its future is waited for, so the textures are
      // loaded while reloadAssets waits for them
      map.resourceManager().process(
        [](auto task) { return std::async(std::launch::deferred, std::move(task)); },
        processContext);

      reloadAssets(map);
      CHECK(resourceId("a") == idA);
      CHECK(resourceId("added") == idWad1);

      gl::processResourcesSync(map.resourceManager(), processContext);
      CHECK(isLoaded("a"));
      CHECK(isLoaded("added"));
    }

    SECTION("if the textures are loaded")
    {
      gl::processResourcesSync(map.resourceManager(), processContext);
      REQUIRE(isLoaded("a"));
      REQUIRE(isLoaded("added"));

      SECTION("keeps the textures if nothing has changed")
      {
        reloadAssets(map);

        CHECK(resourceId("a") == idA);
        CHECK(resourceId("b") == idB);
        CHECK(resourceId("added") == idWad1);
        CHECK(resourceId("czg_backhole") == idWad2);

        CHECK(isLoaded("a"));
        CHECK(isLoaded("added"));

        // they must not be dropped later, either
        gl::processResourcesSync(map.resourceManager(), processContext);
        CHECK(isLoaded("a"));
        CHECK(isLoaded("added"));
      }

      SECTION("reloads a file that was modified")
      {
        touch("textures/b.png");
        reloadAssets(map);

        CHECK(resourceId("a") == idA);
        CHECK(isLoaded("a"));
        CHECK(resourceId("added") == idWad1);

        CHECK(resourceId("b") != idB);
        CHECK(!isLoaded("b"));

        gl::processResourcesSync(map.resourceManager(), processContext);
        CHECK(isLoaded("b"));
        CHECK(!isManaged(idB));
      }

      SECTION("loads a file that was added")
      {
        std::filesystem::copy_file(imagePath, env.dir() / "textures/c.png");
        reloadAssets(map);

        CHECK(resourceId("a") == idA);
        CHECK(resourceId("c"));
      }

      SECTION("drops a texture if its file was deleted")
      {
        REQUIRE(env.remove("textures/b.png"));
        reloadAssets(map);

        CHECK(resourceId("a") == idA);
        CHECK(resourceId("b") == std::nullopt);

        gl::processResourcesSync(map.resourceManager(), processContext);
        CHECK(isManaged(idA));
        CHECK(!isManaged(idB));
      }

      SECTION("drops all textures if the materials cannot be loaded")
      {
        REQUIRE(setEntityProperty(map, EntityPropertyKeys::Wad, ""));
        std::filesystem::remove_all(env.dir() / "textures");
        reloadAssets(map);

        CHECK(map.assetManager().materialManager().collections().empty());

        gl::processResourcesSync(map.resourceManager(), processContext);
        CHECK(!isManaged(idA));
        CHECK(!isManaged(idWad1));
      }

      SECTION("reloads the textures of a wad that was modified")
      {
        touch("wad1.wad");
        reloadAssets(map);

        CHECK(resourceId("a") == idA);
        CHECK(resourceId("added") != idWad1);
        CHECK(resourceId("czg_backhole") == idWad2);
        CHECK(isLoaded("czg_backhole"));
      }

      SECTION("drops the textures of a wad that was removed")
      {
        REQUIRE(setEntityProperty(map, EntityPropertyKeys::Wad, "wad2.wad"));

        CHECK(resourceId("added") == std::nullopt);
        CHECK(resourceId("czg_backhole") == idWad2);

        gl::processResourcesSync(map.resourceManager(), processContext);
        CHECK(!isManaged(idWad1));
        CHECK(isManaged(idWad2));
      }

      SECTION("reloads all textures if the palette was modified")
      {
        env.createFile("palette.lmp", std::string(768, 'x'));
        reloadAssets(map);

        CHECK(resourceId("a") != idA);
        CHECK(resourceId("added") != idWad1);
      }

      SECTION("keeps all textures if the palette file was replaced by an equal one")
      {
        touch("palette.lmp");
        reloadAssets(map);

        CHECK(resourceId("a") == idA);
        CHECK(resourceId("added") == idWad1);
      }

      SECTION("updates materials without reloading their textures")
      {
        env.createFile(
          "scripts/test.shader",
          R"(
textures/s1
{
  qer_editorimage textures/a.png
  surfaceparm parm1
}

textures/s2
{
  qer_editorimage textures/a.png
}
)");
        reloadAssets(map);
        gl::processResourcesSync(map.resourceManager(), processContext);

        const auto shaderId = resourceId("s1");
        REQUIRE(shaderId);

        // the shaders share the texture because they use the same image
        CHECK(resourceId("s2") == shaderId);

        // materials without a shader don't share it because it's loaded differently
        CHECK(shaderId != idA);
        CHECK(resourceId("a") == idA);

        CHECK(
          map.assetManager().materialManager().material("s1")->surfaceParms()
          == kdl::flat_set<std::string>{"parm1"});

        env.createFileAtomically(
          "scripts/test.shader",
          R"(
textures/s1
{
  qer_editorimage textures/a.png
  surfaceparm parm2
}
)");
        reloadAssets(map);

        CHECK(resourceId("s1") == shaderId);
        CHECK(resourceId("s2") == std::nullopt);
        CHECK(isLoaded("s1"));
        CHECK(
          map.assetManager().materialManager().material("s1")->surfaceParms()
          == kdl::flat_set<std::string>{"parm2"});
      }
    }
  }

  SECTION("reloadAssets only reloads entity models that have changed")
  {
    auto env = fs::TestEnvironment{};
    env.createDirectory("progs");
    for (const auto* name : {"progs/a.mdl", "progs/b.mdl"})
    {
      std::filesystem::copy_file(
        getFixtureRoot() / "test/mdl/LoadMdlModel/armor.mdl", env.dir() / name);
    }
    std::filesystem::copy_file(
      getFixtureRoot() / "test/mdl/Palette/palette.lmp", env.dir() / "palette.lmp");

    env.createFile("Test.fgd", R"(
@PointClass model("progs/a.mdl") = item_a : "A" []
@PointClass model("progs/b.mdl") = item_b : "B" []
    )");

    auto gameConfig = DefaultGameInfo.gameConfig;
    gameConfig.materialConfig.palette = "palette.lmp";

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo = detail::makeGameInfoFixture(gameConfig, env.dir());

    auto& map = fixture.create(fixtureConfig);
    setEntityDefinitionFile(
      map, EntityDefinitionFileSpec::makeExternal(env.dir() / "Test.fgd"));

    const auto createEntity = [&](const auto& classname) {
      const auto* definition =
        map.assetManager().entityDefinitionManager().definition(classname);
      REQUIRE(definition != nullptr);
      return createPointEntity(map, *definition, vm::vec3d{0, 0, 0});
    };

    const auto* entityNodeA = createEntity("item_a");
    REQUIRE(entityNodeA->entity().model() != nullptr);

    const auto* entityNodeB = createEntity("item_b");
    REQUIRE(entityNodeB->entity().model() != nullptr);

    const auto idA = entityNodeA->entity().model()->dataResource().id();
    const auto idB = entityNodeB->entity().model()->dataResource().id();

    auto gl = gl::TestGl{};
    const auto processContext = gl::ProcessContext{gl, [](auto, auto) {}};

    SECTION("if the models are loaded")
    {
      gl::processResourcesSync(map.resourceManager(), processContext);
      REQUIRE(entityNodeA->entity().model()->data() != nullptr);
      REQUIRE(entityNodeB->entity().model()->data() != nullptr);

      const auto path = env.dir() / "progs/b.mdl";
      std::filesystem::last_write_time(
        path, std::filesystem::last_write_time(path) + std::chrono::seconds{1});

      reloadAssets(map);

      // the model is kept and still loaded
      REQUIRE(entityNodeA->entity().model() != nullptr);
      CHECK(entityNodeA->entity().model()->dataResource().id() == idA);
      CHECK(entityNodeA->entity().model()->data() != nullptr);

      // the model must be loaded again
      REQUIRE(entityNodeB->entity().model() != nullptr);
      CHECK(entityNodeB->entity().model()->dataResource().id() != idB);
      CHECK(entityNodeB->entity().model()->data() == nullptr);

      gl::processResourcesSync(map.resourceManager(), processContext);
      CHECK(entityNodeA->entity().model()->data() != nullptr);
      CHECK(entityNodeB->entity().model()->data() != nullptr);
    }

    SECTION("if the models are being loaded")
    {
      // a deferred task only runs when its future is waited for, so the models are
      // loaded while reloadAssets waits for them
      map.resourceManager().process(
        [](auto task) { return std::async(std::launch::deferred, std::move(task)); },
        processContext);

      reloadAssets(map);

      REQUIRE(entityNodeA->entity().model() != nullptr);
      CHECK(entityNodeA->entity().model()->dataResource().id() == idA);

      gl::processResourcesSync(map.resourceManager(), processContext);
      CHECK(entityNodeA->entity().model()->data() != nullptr);
      CHECK(entityNodeB->entity().model()->data() != nullptr);
    }
  }

  SECTION("reloadAssets picks up entity definition changes on disk")
  {
    const auto fgdFilename = "Test.fgd";

    auto env = fs::TestEnvironment{};
    env.createFile(fgdFilename, R"x(
@SolidClass = worldspawn : "World entity"
[
  message(string) : "Text on entering the world"
]
    )x");

    auto& map = fixture.create();

    setEntityDefinitionFile(
      map, EntityDefinitionFileSpec::makeExternal(env.dir() / fgdFilename));

    REQUIRE(
      entityDefinitionFile(map)
      == EntityDefinitionFileSpec::makeExternal(env.dir() / fgdFilename));
    REQUIRE(
      map.assetManager().entityDefinitionManager().definition("worldspawn") != nullptr);
    REQUIRE(
      map.assetManager().entityDefinitionManager().definition("info_player_start")
      == nullptr);

    env.createFile(fgdFilename, R"x(
@SolidClass = worldspawn : "World entity"
[
  message(string) : "Text on entering the world"
]
@PointClass = info_player_start : "Player start" []
    )x");

    reloadAssets(map);

    CHECK(
      map.assetManager().entityDefinitionManager().definition("worldspawn") != nullptr);
    CHECK(
      map.assetManager().entityDefinitionManager().definition("info_player_start")
      != nullptr);
  }

  SECTION("reloading assets waits for resources that are still loading")
  {
    using namespace std::chrono_literals;

    auto& map = fixture.create();

    auto loaderFinished = std::make_shared<std::atomic<bool>>(false);
    auto resource = std::make_shared<gl::Resource<TestResource>>([=]() {
      std::this_thread::sleep_for(50ms);
      *loaderFinished = true;
      return Result<TestResource>{TestResource{}};
    });
    map.resourceManager().addResource(resource);

    auto gl = gl::TestGl{};
    const auto processContext = gl::ProcessContext{gl, [](auto, auto) {}};
    const auto taskRunner = [](auto task) {
      return std::async(std::launch::async, std::move(task));
    };
    map.resourceManager().process(taskRunner, processContext);
    REQUIRE(std::holds_alternative<gl::ResourceLoading<TestResource>>(resource->state()));

    SECTION("reloadAssets")
    {
      reloadAssets(map);
    }

    SECTION("setEntityDefinitionFile")
    {
      setEntityDefinitionFile(map, EntityDefinitionFileSpec::makeExternal("Test.fgd"));
    }

    CHECK(*loaderFinished);
  }
}

} // namespace tb::mdl
