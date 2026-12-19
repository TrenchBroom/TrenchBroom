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
#include "el/Expression.h"
#include "el/ParseExpression.h"
#include "gl/Material.h"
#include "gl/MaterialCollection.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "mdl/AssetManager.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushNode.h"
#include "mdl/DecalDefinition.h"
#include "mdl/Entity.h"
#include "mdl/EntityDefinition.h"
#include "mdl/EntityDefinitionManager.h"
#include "mdl/EntityNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Nodes.h"
#include "mdl/MaterialManager.h"
#include "mdl/WorldNode.h"
#include "render/EntityDecalRenderer.h"
#include "render/RenderBatch.h"

#include "kd/result.h"
#include "kd/vector_utils.h"

#include "vm/bbox.h"

#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::render
{
namespace
{

// The alpha func threshold identifies the material in the draw calls.
gl::MaterialCollection makeDecalMaterialCollection(const float alphaFuncThreshold)
{
  auto material = gl::Material{"decal", gl::createTextureResource(gl::Texture{16, 16})};
  material.setAlphaFunc(gl::MaterialAlphaFunc::Compare::GreaterEqual, alphaFuncThreshold);
  return gl::MaterialCollection{kdl::vec_from(std::move(material))};
}

} // namespace

TEST_CASE("EntityDecalRenderer")
{
  using namespace mdl::EntityPropertyKeys;

  auto fixture = FaceRenderFixture{};
  auto& renderContext = fixture.renderContext;

  auto mapFixture = mdl::MapFixture{};
  auto& map = mapFixture.create();

  auto& entityDefinitionManager = map.assetManager().entityDefinitionManager();
  entityDefinitionManager.setDefinitions({
    {"decal_entity",
     Color{},
     "",
     {},
     mdl::PointEntityDefinition{
       vm::bbox3d{8.0},
       {},
       mdl::DecalDefinition{
         el::parseExpression(el::ParseMode::Strict, "{ texture: texture }").value()},
     }},
    {"point_entity",
     Color{},
     "",
     {},
     mdl::PointEntityDefinition{vm::bbox3d{8.0}, {}, {}}},
  });

  auto& materialManager = map.assetManager().materialManager();
  materialManager.setMaterialCollections(
    kdl::vec_from(makeDecalMaterialCollection(0.1f)));

  auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
  auto brushNodePtr = std::make_unique<mdl::BrushNode>(
    builder.createCuboid(vm::bbox3d{32.0}, "material") | kdl::value());

  // the entity's bounds intersect the top face of the brush
  auto entityNodePtr = std::make_unique<mdl::EntityNode>(mdl::Entity{{
    {Classname, "decal_entity"},
    {Origin, "0 0 32"},
    {"texture", "decal"},
  }});
  auto* entityNode = entityNodePtr.get();

  mdl::addNodes(
    map,
    mdl::parentForNodes(map),
    kdl::vec_from<std::unique_ptr<mdl::Node>>(
      std::move(brushNodePtr), std::move(entityNodePtr)));

  auto renderer = EntityDecalRenderer{map};
  renderer.updateNode(*entityNode);

  // returns the alpha func thresholds of the materials that were drawn
  const auto render = [&]() {
    fixture.gl.drawnThresholds.clear();

    auto batch = RenderBatch{fixture.vboManager};
    renderer.render(renderContext, batch);
    batch.render(renderContext);

    return fixture.gl.drawnThresholds;
  };

  REQUIRE(render() == std::vector<GLfloat>{0.1f});

  SECTION("invalidate")
  {
    SECTION("uses the current materials")
    {
      materialManager.clear();
      materialManager.setMaterialCollections(
        kdl::vec_from(makeDecalMaterialCollection(0.2f)));

      renderer.invalidate();
      CHECK(render() == std::vector<GLfloat>{0.2f});
    }

    SECTION("removes the decal of an entity that doesn't specify one anymore")
    {
      // like reloading the assets, this doesn't tell the renderer
      entityNode->setDefinition(entityDefinitionManager.definition("point_entity"));

      renderer.invalidate();
      CHECK(render().empty());
    }

    SECTION("adds the decal of an entity that specifies one now")
    {
      entityNode->setDefinition(entityDefinitionManager.definition("point_entity"));
      renderer.updateNode(*entityNode);
      REQUIRE(render().empty());

      // like reloading the assets, this doesn't tell the renderer
      entityNode->setDefinition(entityDefinitionManager.definition("decal_entity"));

      renderer.invalidate();
      CHECK(render() == std::vector<GLfloat>{0.1f});
    }
  }
}

} // namespace tb::render
