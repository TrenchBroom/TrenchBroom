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
#include "fs/DiskIO.h"
#include "fs/VirtualFileSystem.h"
#include "mdl/CatchConfig.h"
#include "mdl/LoadMdxModel.h"

#include "vm/bbox.h"
#include "vm/ray.h"
#include "vm/vec.h"

#include <optional>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("loadMdxModel")
{
  auto logger = NullLogger{};
  auto fs = fs::VirtualFileSystem{};

  SECTION("valid MDX model")
  {
    const auto path = getFixtureRoot() / "test/mdl/LoadMdxModel/cube.mdx";
    const auto file = fs::Disk::openFile(path) | kdl::value();

    auto reader = file->reader().buffer();
    loadMdxModel("cube", reader, fs, logger) | kdl::transform([](const auto& modelData) {
      CHECK(modelData.surfaceCount() == 1u);
      CHECK(modelData.frameCount() == 1u);

      const auto* frame = modelData.frame(0u);
      REQUIRE(frame != nullptr);
      CHECK(frame->name() == "frame1");

      const auto& surfaces = modelData.surfaces();
      const auto& surface = surfaces.front();
      CHECK(surface.skinCount() == 0u);
      CHECK(surface.frameCount() == 1u);
    }) | kdl::transform_error([](const auto& e) { FAIL(e.msg); });
  }

  SECTION("meshes")
  {
    // a model with a triangle fan of four vertices that covers a square at Z = 0 and a
    // triangle strip of three vertices at Z = 8, followed by the terminator and another
    // triangle fan that must be ignored
    const auto path = getFixtureRoot() / "test/mdl/LoadMdxModel/meshes.mdx";
    const auto file = fs::Disk::openFile(path) | kdl::value();

    auto reader = file->reader().buffer();
    loadMdxModel("model", reader, fs, logger) | kdl::transform([](const auto& modelData) {
      const auto* frame = modelData.frame(0u);
      REQUIRE(frame != nullptr);
      CHECK(frame->bounds() == vm::bbox3f{{0, 0, 0}, {30, 10, 8}});

      const auto down = vm::vec3f{0, 0, -1};
      CHECK(frame->intersect({{7, 1, 64}, down}) == 64.0f);
      CHECK(frame->intersect({{1, 7, 64}, down}) == 64.0f);
      CHECK(frame->intersect({{22, 2, 64}, down}) == 56.0f);
      CHECK(frame->intersect({{42, 2, 64}, down}) == std::nullopt);
    }) | kdl::transform_error([](const auto& e) { FAIL(e.msg); });
  }

  SECTION("missing terminator")
  {
    // a model with one triangle fan that isn't followed by the terminator
    const auto path = getFixtureRoot() / "test/mdl/LoadMdxModel/missing_terminator.mdx";
    const auto file = fs::Disk::openFile(path) | kdl::value();

    auto reader = file->reader().buffer();
    CHECK(
      loadMdxModel("model", reader, fs, logger)
      == Result<mdl::EntityModelData>{
        Error{"Position 48 is out of bounds for reader of size 44"}});
  }

  SECTION("no mesh commands")
  {
    // a model whose list of mesh commands is empty
    const auto path = getFixtureRoot() / "test/mdl/LoadMdxModel/no_mesh_commands.mdx";
    const auto file = fs::Disk::openFile(path) | kdl::value();

    auto reader = file->reader().buffer();
    CHECK(
      loadMdxModel("model", reader, fs, logger)
      == Result<mdl::EntityModelData>{
        Error{"Position 4 is out of bounds for reader of size 0"}});
  }

  SECTION("invalid MDX file")
  {
    const auto path = getFixtureRoot() / "test/mdl/LoadMdxModel/invalid.mdx";
    const auto file = fs::Disk::openFile(path) | kdl::value();

    auto reader = file->reader().buffer();
    CHECK(
      loadMdxModel("cube", reader, fs, logger)
      == Result<mdl::EntityModelData>{Error{"Unknown MDX model ident: 305419896"}});
  }
}

} // namespace tb::mdl
