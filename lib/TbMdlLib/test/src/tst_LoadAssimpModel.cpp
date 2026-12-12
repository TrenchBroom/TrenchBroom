/*
 Copyright (C) 2023 Daniel Walder
 Copyright (C) 2022 Kristian Duske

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
#include "mdl/CatchConfig.h"
#include "mdl/EntityModel.h"
#include "mdl/LoadAssimpModel.h"

#include "kd/ranges/contains.h"
#include "kd/ranges/stride_view.h"

#include "vm/approx.h"
#include "vm/bbox_io.h" // IWYU pragma: keep

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::mdl
{

TEST_CASE("loadAssimpModel")
{
  auto logger = NullLogger{};

  SECTION("cube")
  {
    const auto basePath = getFixtureRoot() / "test/mdl/LoadAssimpModel/cube";
    auto fs = fs::DiskFileSystem{basePath};

    SECTION("dae")
    {
      auto modelData = loadAssimpModel("cube.dae", fs, logger);
      REQUIRE(modelData);

      CHECK(modelData.value().frameCount() == 1);
      CHECK(modelData.value().surfaceCount() == 1);
      CHECK(modelData.value().surface(0u).skinCount() == 1);
    }

    SECTION("mdl")
    {
      auto modelData = loadAssimpModel("cube.mdl", fs, logger);
      REQUIRE(modelData);

      CHECK(modelData.value().surfaceCount() == 4);
      CHECK(modelData.value().surface(0).skinCount() == 1);
      CHECK(modelData.value().surface(1).skinCount() == 3);
      CHECK(modelData.value().surface(2).skinCount() == 1);
      CHECK(modelData.value().surface(3).skinCount() == 1);
      CHECK(modelData.value().frameCount() == 3);
    }
  }

  SECTION("pitch type")
  {
    const auto [modelPath, expectedPitchType] =
      GENERATE(table<std::filesystem::path, PitchType>({
        {"cube/cube.mdl", PitchType::MdlInverted},
        {"alignment/ase/cuboid.ase", PitchType::Normal},
        {"alignment/obj/cuboid.obj", PitchType::Normal},
        {"alignment/fbx/cuboid.fbx", PitchType::Normal},
        {"alignment/gltf/cuboid.gltf", PitchType::Normal},
        {"alignment/glb/cuboid.glb", PitchType::Normal},
      }));

    CAPTURE(modelPath);

    const auto basePath = getFixtureRoot() / "test/mdl/LoadAssimpModel";
    auto fs = fs::DiskFileSystem{basePath};

    auto modelData = loadAssimpModel(modelPath, fs, logger);
    REQUIRE(modelData);

    CHECK(modelData.value().pitchType() == expectedPitchType);
  }

  SECTION("alignment")
  {
    const auto modelPath = GENERATE(values<std::filesystem::path>({
      "ase/cuboid.ase", // exported with -X forward and +Z up
      "obj/cuboid.obj",
      "fbx/cuboid.fbx", // exported with scale 0.01
      "gltf/cuboid.gltf",
      "glb/cuboid.glb",
    }));

    CAPTURE(modelPath);

    const auto basePath = getFixtureRoot() / "test/mdl/LoadAssimpModel/alignment";
    auto fs = fs::DiskFileSystem{basePath};

    auto modelData = loadAssimpModel(modelPath, fs, logger);
    REQUIRE(modelData);

    REQUIRE(modelData.value().frameCount() == 1);
    REQUIRE(modelData.value().surfaceCount() == 1);
    REQUIRE(modelData.value().surface(0).skinCount() == 1);

    CHECK(vm::approx(modelData.value().bounds(0)) == vm::bbox3f{{0, 0, 0}, {2, 1, 3}});
  }

  SECTION("model with unreferenced vertex")
  {
    // The vertex at (8, 8, 8) does not belong to any face.
    const auto basePath =
      getFixtureRoot() / "test/mdl/LoadAssimpModel/unreferencedVertex";
    auto fs = fs::DiskFileSystem{basePath};

    auto modelData = loadAssimpModel("triangle.ply", fs, logger);
    REQUIRE(modelData);

    REQUIRE(modelData.value().frameCount() == 1);
    CHECK(vm::approx(modelData.value().bounds(0)) == vm::bbox3f{{0, 0, 0}, {0, 1, 1}});
  }

  SECTION("model with coincident vertices on different bones")
  {
    // Regression test for https://github.com/TrenchBroom/TrenchBroom/issues/5538: the
    // model has 50 quads that coincide in the reference pose. Each quad belongs to its
    // own bone, and the bones move the quads apart.
    const auto basePath =
      getFixtureRoot() / "test/mdl/LoadAssimpModel/coincidentVertices";
    auto fs = fs::DiskFileSystem{basePath};

    auto modelData = loadAssimpModel("small_particles.mdl", fs, logger);
    REQUIRE(modelData);

    REQUIRE(modelData.value().surfaceCount() == 1);
    REQUIRE(modelData.value().frameCount() == 1);
    CHECK(
      vm::approx(modelData.value().bounds(0), 0.001f)
      == vm::bbox3f{{-8.6661f, -12.5035f, -4.4962f}, {13.3247f, 10.4352f, 24.8940f}});
  }

  SECTION("model with additive texture")
  {
    const auto basePath = getFixtureRoot() / "test/mdl/LoadAssimpModel/additiveTexture";
    auto fs = fs::DiskFileSystem{basePath};

    auto modelData = loadAssimpModel("additive.mdl", fs, logger);
    REQUIRE(modelData);
    REQUIRE(modelData.value().surfaceCount() > 0);

    for (size_t i = 0; i < modelData.value().surfaceCount(); ++i)
    {
      const auto& surface = modelData.value().surface(i);
      REQUIRE(surface.skinCount() > 0);

      CHECK(
        surface.skin(0)->effectiveBlendFunc()
        == gl::MaterialBlendFunc{
          gl::MaterialBlendFunc::Enable::UseFactors, GL_ONE, GL_ONE});
    }
  }

  SECTION("model with mask texture")
  {
    const auto basePath =
      getFixtureRoot() / "test/mdl/LoadAssimpModel/uncompressedEmbeddedMaskedTexture";
    auto fs = std::make_shared<fs::DiskFileSystem>(basePath);

    auto modelData = loadAssimpModel("masked.mdl", *fs, logger);
    REQUIRE(modelData);

    const auto* texture = modelData.value().surface(0).skin(0)->texture();
    REQUIRE(texture != nullptr);

    const auto& buffers = texture->buffersIfLoaded();
    REQUIRE(!buffers.empty());

    const auto& image = buffers.front();
    REQUIRE(image.size() == 262144);

    const auto pixels = std::ranges::subrange{image.data(), image.data() + image.size()};
    const auto alphas = pixels | std::views::drop(3) | kdl::views::stride(4);

    const auto hasTransparentPixel = kdl::ranges::contains(alphas, 0);
    const auto hasOpaquePixel = kdl::ranges::contains(alphas, 255);

    CHECK(hasTransparentPixel);
    CHECK(hasOpaquePixel);

    // aiTexel carries real per-texel alpha alongside the chroma-key mask, so classify the
    // actual resulting buffer rather than assuming a binary cutout
    const auto hasIntermediateAlpha =
      std::ranges::any_of(alphas, [](const auto a) { return a != 0 && a != 255; });

    const auto* skin = modelData.value().surface(0).skin(0);
    if (hasIntermediateAlpha)
    {
      CHECK(texture->alphaDomain() == img::ImageAlphaDomain::Graduated);
      CHECK(!skin->effectiveAlphaFunc());
      CHECK(
        skin->effectiveBlendFunc().enable == gl::MaterialBlendFunc::Enable::UseFactors);
    }
    else
    {
      CHECK(texture->alphaDomain() == img::ImageAlphaDomain::Binary);
      CHECK(skin->effectiveAlphaFunc());
    }
  }

  SECTION("non ascii diffuse texture path")
  {
    const auto basePath =
      getFixtureRoot() / "test/mdl/LoadAssimpModel/nonAsciiTexturePath";
    auto fs = fs::DiskFileSystem{basePath};

    auto modelData = loadAssimpModel("non_ascii_texture_path.obj", fs, logger);
    REQUIRE(modelData);

    CHECK(modelData.value().frameCount() == 1);
    CHECK(modelData.value().surfaceCount() == 1);
    CHECK(modelData.value().surface(0).skinCount() == 1);
    CHECK(vm::approx(modelData.value().bounds(0)) == vm::bbox3f{{0, 0, 0}, {0, 1, 1}});
  }

  SECTION("malformed diffuse texture path")
  {
    const auto basePath =
      getFixtureRoot() / "test/mdl/LoadAssimpModel/malformedTexturePath";
    auto fs = fs::DiskFileSystem{basePath};

    auto modelData = loadAssimpModel("malformed_texture_path.obj", fs, logger);
    REQUIRE(modelData);

    CHECK(modelData.value().frameCount() == 1);
    CHECK(modelData.value().surfaceCount() == 1);
    CHECK(modelData.value().surface(0).skinCount() == 1);
    CHECK(vm::approx(modelData.value().bounds(0)) == vm::bbox3f{{0, 0, 0}, {0, 1, 1}});
  }

  SECTION("diffuse texture with wrong extension")
  {
    // Regression test for https://github.com/TrenchBroom/TrenchBroom/issues/4725: the
    // model refers to "texture.tga", but the actual file on the file system is a 5x5
    // "texture.png". The texture must still be found by matching the base name.
    const auto basePath =
      getFixtureRoot() / "test/mdl/LoadAssimpModel/wrongTextureExtension";
    auto fs = fs::DiskFileSystem{basePath};

    auto modelData = loadAssimpModel("model.obj", fs, logger);
    REQUIRE(modelData);

    REQUIRE(modelData.value().surfaceCount() == 1);
    REQUIRE(modelData.value().surface(0).skinCount() == 1);

    const auto* texture = modelData.value().surface(0).skin(0)->texture();
    REQUIRE(texture != nullptr);

    const auto& buffers = texture->buffersIfLoaded();
    REQUIRE(!buffers.empty());

    // A 5x5 RGBA texture has 5 * 5 * 4 bytes. This confirms that "texture.png" was
    // found and loaded instead of the 32x32 default fallback texture.
    CHECK(buffers.front().size() == 5 * 5 * 4);
  }
}

} // namespace tb::mdl
