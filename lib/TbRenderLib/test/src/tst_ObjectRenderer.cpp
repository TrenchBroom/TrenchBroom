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

#include "FaceRenderFixture.h"
#include "base/Logger.h"
#include "gl/CreateResource.h"
#include "gl/Material.h"
#include "gl/Texture.h"
#include "mdl/BezierPatch.h"
#include "mdl/EditorContext.h"
#include "mdl/EntityModelManager.h"
#include "mdl/PatchNode.h"
#include "render/BrushRenderer.h"
#include "render/ObjectRenderer.h"
#include "render/RenderBatch.h"
#include "render/RenderContext.h"

#include <catch2/catch_test_macros.hpp>

namespace tb::render
{

TEST_CASE("ObjectRenderer")
{
  auto fixture = FaceRenderFixture{};
  auto& renderContext = fixture.renderContext;
  renderContext.setShowEdges(false);

  auto logger = NullLogger{};
  auto entityModelManager = mdl::EntityModelManager{
    [](auto resourceLoader) { return gl::createResourceSync(std::move(resourceLoader)); },
    logger};
  auto editorContext = mdl::EditorContext{};

  auto renderer =
    ObjectRenderer{logger, entityModelManager, editorContext, BrushRenderer::NoFilter{}};

  SECTION("setTransparencyAlpha")
  {
    SECTION("does not make patches with an opaque material transparent")
    {
      auto material = gl::Material{"material", createTextureResource(gl::Texture{4, 4})};

      // clang-format off
      auto patchNode = mdl::PatchNode{mdl::BezierPatch{3, 3, {
        {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
        {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
        {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"}};
      // clang-format on
      patchNode.setMaterial(&material);

      renderer.setTransparencyAlpha(0.4f);
      renderer.addNode(patchNode);

      auto batch = RenderBatch{fixture.vboManager};
      renderer.renderOpaque(renderContext, batch);
      batch.render(renderContext);

      REQUIRE(fixture.gl.drawCallCount == 1);
      CHECK(fixture.gl.capturedAlphas.back() == 1.0f);
    }
  }
}

} // namespace tb::render
