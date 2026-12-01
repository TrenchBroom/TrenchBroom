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

#include "base/Logger.h"
#include "fs/DiskFileSystem.h"
#include "fs/TestEnvironment.h"
#include "mdl/GameConfig.h"
#include "mdl/LoadShaders.h"
#include "mdl/Quake3Shader.h"

#include "kd/ranges/to.h"
#include "kd/result.h"
#include "kd/task_manager.h"

#include <filesystem>
#include <ranges>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("LoadShaders")
{
  const auto makeShader = [](const auto& path) {
    auto shader = Quake3Shader{};
    shader.shaderPath = path;
    return shader;
  };

  SECTION("loadShaders")
  {
    auto logger = NullLogger{};
    auto taskManager = kdl::task_manager{};

    auto env = fs::TestEnvironment{[](auto& e) {
      e.createDirectory("scripts");
      e.createFile("scripts/1.shader", "textures/a_b {} textures/a-b {} models/b {}");
      e.createFile("scripts/2.shader", "textures/a/a {} textures/a_b {} textures/a {}");
    }};
    const auto fs = fs::DiskFileSystem{env.dir()};

    auto materialConfig = MaterialConfig{};
    materialConfig.shaderSearchPath = "scripts";

    SECTION("returns the shaders sorted by path without duplicates")
    {
      const auto shaders =
        loadShaders(fs, materialConfig, taskManager, logger) | kdl::value();

      CHECK(
        (shaders | std::views::transform(&Quake3Shader::shaderPath)
         | kdl::ranges::to<std::vector>())
        == std::vector<std::filesystem::path>{
          "models/b",
          "textures/a",
          "textures/a/a",
          "textures/a-b",
          "textures/a_b",
        });
    }

    SECTION("returns no shaders if the search path doesn't exist")
    {
      materialConfig.shaderSearchPath = "does_not_exist";

      CHECK(
        loadShaders(fs, materialConfig, taskManager, logger)
        == Result<std::vector<Quake3Shader>>{std::vector<Quake3Shader>{}});
    }
  }

  SECTION("findShader")
  {
    const auto shaders = std::vector{
      makeShader("models/b"),
      makeShader("textures/a"),
      makeShader("textures/a/a"),
      makeShader("textures/a-b"),
      makeShader("textures/a_b"),
    };

    CHECK(findShader(shaders, "models/b") == &shaders[0]);
    CHECK(findShader(shaders, "textures/a") == &shaders[1]);
    CHECK(findShader(shaders, "textures/a/a") == &shaders[2]);
    CHECK(findShader(shaders, "textures/a-b") == &shaders[3]);
    CHECK(findShader(shaders, "textures/a_b") == &shaders[4]);

    // the extension is ignored
    CHECK(findShader(shaders, "textures/a.tga") == &shaders[1]);
    CHECK(findShader(shaders, "textures/a_b.jpg") == &shaders[4]);

    CHECK(findShader(shaders, "models/a") == nullptr);
    CHECK(findShader(shaders, "textures") == nullptr);
    CHECK(findShader(shaders, "textures/b") == nullptr);
    CHECK(findShader(shaders, "") == nullptr);
    CHECK(findShader({}, "textures/a") == nullptr);
  }
}

} // namespace tb::mdl
