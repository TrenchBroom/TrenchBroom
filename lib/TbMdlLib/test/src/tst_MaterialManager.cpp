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
#include "base/Logger.h"
#include "fs/DiskFileSystem.h"
#include "fs/TestEnvironment.h"
#include "gl/CreateResource.h"
#include "gl/Material.h"
#include "gl/MaterialCollection.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "mdl/AssetSources.h"
#include "mdl/GameConfig.h"
#include "mdl/MaterialManager.h"

#include "kd/ranges/contains.h"

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{
namespace
{

std::vector<gl::Material> makeMaterials(const std::vector<std::string>& names)
{
  auto result = std::vector<gl::Material>{};
  for (const auto& name : names)
  {
    result.emplace_back(name, gl::createTextureResource(gl::Texture{4, 4}));
  }
  return result;
}

} // namespace

TEST_CASE("MaterialManager")
{
  auto logger = NullLogger{};
  auto manager = MaterialManager{gl::createResourceSync<gl::Texture>, logger};

  SECTION("a fresh manager is empty")
  {
    CHECK(manager.materials().empty());
    CHECK(manager.collections().empty());
    CHECK(manager.material("a") == nullptr);
  }

  SECTION("setMaterialCollections")
  {
    SECTION("adds the collections and indexes their materials")
    {
      auto collections = std::vector<gl::MaterialCollection>{};
      collections.emplace_back(makeMaterials({"a", "b"}));
      collections.emplace_back(makeMaterials({"c"}));
      manager.setMaterialCollections(std::move(collections));

      CHECK(manager.collections().size() == 2u);
      CHECK(manager.materials().size() == 3u);

      REQUIRE(manager.material("a") != nullptr);
      CHECK(manager.material("a")->name() == "a");
      REQUIRE(manager.material("c") != nullptr);
      CHECK(manager.material("c")->name() == "c");
      CHECK(manager.material("nonexistent") == nullptr);

      CHECK(std::as_const(manager).material("b") != nullptr);
    }

    SECTION("material lookup is case-insensitive")
    {
      auto collections = std::vector<gl::MaterialCollection>{};
      collections.emplace_back(makeMaterials({"SomeMaterial"}));
      manager.setMaterialCollections(std::move(collections));

      REQUIRE(manager.material("somematerial") != nullptr);
      CHECK(manager.material("somematerial")->name() == "SomeMaterial");
    }

    SECTION("a material with the same name as an earlier one replaces it in the index")
    {
      auto collections = std::vector<gl::MaterialCollection>{};
      collections.emplace_back(makeMaterials({"a"}));
      collections.emplace_back(makeMaterials({"a"}));
      manager.setMaterialCollections(std::move(collections));

      // the later collection's material wins and shadows the earlier one entirely
      CHECK(manager.materials().size() == 1u);
      CHECK(manager.material("a") == manager.collections()[1].materialByIndex(0));
    }
  }

  SECTION("reload")
  {
    const auto imagePath =
      getFixtureRoot()
      / "test/mdl/LoadMaterialCollections/shaders/shader_with_missing_image/fallback/"
        "textures/__TB_empty.png";

    auto env = fs::TestEnvironment{[&](auto& e) {
      e.createDirectory("textures");
      std::filesystem::copy_file(imagePath, e.dir() / "textures/b.png");
      std::filesystem::copy_file(imagePath, e.dir() / "textures/c.png");
    }};

    const auto fs = fs::DiskFileSystem{env.dir()};
    const auto materialConfig = MaterialConfig{"textures", {".png"}, "", {}, "", {}};

    auto collections = std::vector<gl::MaterialCollection>{};
    collections.emplace_back(makeMaterials({"a"}));
    manager.setMaterialCollections(std::move(collections));

    SECTION("replaces the materials by those loaded from the sources")
    {
      manager.reload(std::make_shared<const GameAssetSources>(fs, materialConfig));

      CHECK(manager.collections().size() == 1u);
      CHECK(manager.material("a") == nullptr);
      CHECK(manager.material("b") != nullptr);
      CHECK(manager.material("c") != nullptr);
    }

    SECTION("removes all materials if the materials cannot be loaded")
    {
      const auto otherMaterialConfig =
        MaterialConfig{"does_not_exist", {".png"}, "", {}, "", {}};
      manager.reload(std::make_shared<const GameAssetSources>(fs, otherMaterialConfig));

      CHECK(manager.collections().empty());
      CHECK(manager.materials().empty());
    }

    SECTION("keeps the textures that haven't changed")
    {
      manager.reload(std::make_shared<const GameAssetSources>(fs, materialConfig));

      const auto* materialB = manager.material("b");
      const auto* materialC = manager.material("c");
      REQUIRE(materialB != nullptr);
      REQUIRE(materialC != nullptr);

      const auto idB = materialB->textureResource().id();
      const auto idC = materialC->textureResource().id();

      const auto pathC = env.dir() / "textures/c.png";
      std::filesystem::last_write_time(
        pathC, std::filesystem::last_write_time(pathC) + std::chrono::seconds{1});

      manager.reload(std::make_shared<const GameAssetSources>(fs, materialConfig));

      CHECK(manager.material("b")->textureResource().id() == idB);
      CHECK(manager.material("c")->textureResource().id() != idC);
    }
  }

  SECTION("clear removes all collections and materials")
  {
    auto collections = std::vector<gl::MaterialCollection>{};
    collections.emplace_back(makeMaterials({"a"}));
    manager.setMaterialCollections(std::move(collections));
    REQUIRE_FALSE(manager.materials().empty());

    manager.clear();
    CHECK(manager.materials().empty());
    CHECK(manager.collections().empty());
    CHECK(manager.material("a") == nullptr);
  }

  SECTION("findMaterialsByTextureResourceId")
  {
    SECTION("finds materials whose texture resource id is in the given list")
    {
      auto collections = std::vector<gl::MaterialCollection>{};
      collections.emplace_back(makeMaterials({"a", "b", "c"}));
      manager.setMaterialCollections(std::move(collections));

      const auto* materialA = manager.material("a");
      const auto* materialB = manager.material("b");
      REQUIRE(materialA != nullptr);
      REQUIRE(materialB != nullptr);

      const auto ids = std::vector<gl::ResourceId>{
        materialA->textureResource().id(), materialB->textureResource().id()};
      const auto found = manager.findMaterialsByTextureResourceId(ids);

      CHECK(found.size() == 2u);
      CHECK(kdl::ranges::contains(found, materialA));
      CHECK(kdl::ranges::contains(found, materialB));
    }

    SECTION("returns nothing for an unknown id")
    {
      auto collections = std::vector<gl::MaterialCollection>{};
      collections.emplace_back(makeMaterials({"a"}));
      manager.setMaterialCollections(std::move(collections));

      const auto otherResource = gl::createTextureResource(gl::Texture{4, 4});
      const auto found = manager.findMaterialsByTextureResourceId({otherResource->id()});

      CHECK(found.empty());
    }
  }
}

} // namespace tb::mdl
