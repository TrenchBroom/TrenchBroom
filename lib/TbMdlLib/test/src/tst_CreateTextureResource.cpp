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

#include "fs/VirtualFileSystem.h"
#include "gl/Resource.h"
#include "gl/Texture.h"
#include "mdl/AssetSources.h"
#include "mdl/CreateTextureResource.h"
#include "mdl/GameConfig.h"

#include <variant>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("CreateTextureResource")
{
  SECTION("createTextureResourceSync")
  {
    const auto key = TextureKey{"some/path", TextureKind::MaterialTexture};

    const auto fs = fs::VirtualFileSystem{};
    const auto materialConfig = MaterialConfig{};
    const auto assetSources = GameAssetSources{fs, materialConfig};
    const auto createResource = createTextureResourceSync(assetSources);

    SECTION("loads the texture from the given sources")
    {
      const AssetSources* usedAssetSources = nullptr;
      const auto resource = createResource(key, [&](const auto& loaderAssetSources) {
        usedAssetSources = &loaderAssetSources;
        return Result<gl::Texture>{gl::Texture{16, 32}};
      });

      CHECK(usedAssetSources == &assetSources);
      REQUIRE(resource->get() != nullptr);
      CHECK(resource->get()->width() == 16);
      CHECK(resource->get()->height() == 32);
    }

    SECTION("the resource has failed if the texture cannot be loaded")
    {
      const auto resource = createResource(
        key, [](const auto&) { return Result<gl::Texture>{Error{"some error"}}; });

      CHECK(
        resource->state()
        == gl::ResourceState<gl::Texture>{gl::ResourceFailed{"some error"}});
    }
  }
}

} // namespace tb::mdl
