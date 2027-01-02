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
 along with TrenchBroom. If not, see <http:www.gnu.org/licenses/>.
 */

#include "Observer.h"
#include "TestEnvironment.h"
#include "TestLogger.h"
#include "base/Logger.h"
#include "fs/TestEnvironment.h"
#include "gl/Material.h"
#include "gl/MaterialCollection.h"
#include "gl/Resource.h"
#include "gl/ResourceManager.h"
#include "gl/TestGl.h"
#include "gl/TestUtils.h"
#include "mdl/AssetManager.h"
#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/Entity.h"
#include "mdl/EntityDefinition.h"
#include "mdl/EntityDefinitionManager.h"
#include "mdl/EntityModel.h"
#include "mdl/EntityModelManager.h"
#include "mdl/EntityNode.h"
#include "mdl/GameConfigFixture.h"
#include "mdl/GameInfo.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Assets.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Map_CopyPaste.h"
#include "mdl/Map_Entities.h"
#include "mdl/Map_Geometry.h"
#include "mdl/Map_Groups.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/Matchers.h"
#include "mdl/MaterialManager.h"
#include "mdl/PasteType.h"
#include "mdl/Tag.h"
#include "mdl/TagManager.h"
#include "mdl/TagMatcher.h"
#include "mdl/TestFactory.h"
#include "mdl/TestUtils.h"
#include "mdl/WorldNode.h"
#include "version/Version.h"

#include "kd/vector_utils.h"

#include "vm/vec_io.h" // IWYU pragma: keep

#include <fmt/format.h>

#include <algorithm>
#include <filesystem>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_predicate.hpp>
#include <catch2/matchers/catch_matchers_quantifiers.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

namespace tb::mdl
{
using namespace Catch::Matchers;

namespace
{

class TestCallback : public TagMatcherCallback
{
private:
  size_t m_option;

public:
  explicit TestCallback(const size_t option)
    : m_option{option}
  {
  }

  size_t selectOption(const std::vector<std::string>&) override { return m_option; }
};

} // namespace

TEST_CASE("Map")
{
  auto environmentConfig = EnvironmentConfig{};

  SECTION("persistent")
  {
    auto fixture = MapFixture{};

    SECTION("A newly created map is transient")
    {
      auto& map = fixture.create();

      CHECK(!map.persistent());
    }

    SECTION("A loaded map is persistent")
    {
      auto env = fs::TestEnvironment{};

      const auto filename = "test.map";
      env.createFile(filename, R"(// Game: Test
// Format: Valve
// entity 0
{
"classname" "worldspawn"
}
// entity 1
{
"name" "entity1"
}
)");

      const auto path = env.dir() / filename;
      auto& map = fixture.load(path, QuakeFixtureConfig);

      CHECK(map.persistent());

      SECTION("If the backing file is deleted, the map is transient again")
      {
        REQUIRE(env.remove(filename));

        CHECK(!map.persistent());
      }
    }
  }

  SECTION("modified")
  {
    auto fixture = MapFixture{};

    auto& map = fixture.create();
    CHECK(!map.modified());

    addNode(
      map, parentForNodes(map), std::make_unique<EntityNode>(Entity{{{"key", "value"}}}));

    CHECK(map.modified());

    SECTION("Saving resets the modified flag")
    {
      auto env = fs::TestEnvironment{};
      REQUIRE(map.saveAs(env.dir() / "test.map"));

      CHECK(!map.modified());
    }
  }

  SECTION("saveTo writes the expected generator string")
  {
    auto fixture = MapFixture{};
    auto& map = fixture.create();

    auto env = fs::TestEnvironment{};
    REQUIRE(map.saveTo(env.dir() / "test.map"));

    const auto expectedGenerator =
      fmt::format("// Generator: TrenchBroom {} (Build {})", VERSION_STR, BUILD_ID_STR);
    CHECK_THAT(env.loadFile("test.map"), ContainsSubstring(expectedGenerator));
  }

  SECTION("saveAs reloads the assets if the map's folder changes")
  {
    auto env = fs::TestEnvironment{};
    env.createDirectory("folder1");
    env.createDirectory("folder2");
    std::filesystem::copy_file(
      getFixtureRoot() / "test/mdl/Map/folder/cr8_a_excerpt.wad",
      env.dir() / "folder2/cr8_a_excerpt.wad");

    env.createFile(
      "Test.fgd", R"(@PointClass model("progs/armor.mdl") = item_armor1 : "Armor" [])");

    auto fixture = MapFixture{};
    auto& map = fixture.create(QuakeFixtureConfig);
    REQUIRE(setEntityProperty(map, EntityPropertyKeys::Wad, "cr8_a_excerpt.wad"));
    REQUIRE(map.assetManager().materialManager().collections().empty());

    setEntityDefinitionFile(
      map, EntityDefinitionFileSpec::makeExternal(env.dir() / "Test.fgd"));

    const auto* definition =
      map.assetManager().entityDefinitionManager().definition("item_armor1");
    REQUIRE(definition != nullptr);

    auto* entityNode = createPointEntity(map, *definition, vm::vec3d{0, 0, 0});
    REQUIRE(entityNode != nullptr);

    auto assetsDidChange = Observer<>{map.assetsDidChangeNotifier};

    // the first save moves the new map into folder1
    REQUIRE(map.saveAs(env.dir() / "folder1/test.map"));
    REQUIRE(assetsDidChange.notifications == std::vector<std::tuple<>>{{}});
    REQUIRE(map.assetManager().materialManager().collections().empty());

    assetsDidChange.reset();

    SECTION("Saving in place doesn't reload the assets")
    {
      REQUIRE(map.save());
      CHECK(assetsDidChange.notifications.empty());
    }

    SECTION("Saving to the same folder doesn't reload the assets")
    {
      REQUIRE(map.saveAs(env.dir() / "folder1/other.map"));
      CHECK(assetsDidChange.notifications.empty());
    }

    SECTION("Saving to another folder reloads the assets")
    {
      REQUIRE(map.saveAs(env.dir() / "folder2/test.map"));
      CHECK(assetsDidChange.notifications == std::vector<std::tuple<>>{{}});

      REQUIRE(map.assetManager().materialManager().collections().size() == 1);
      CHECK(
        map.assetManager().materialManager().collections().front().path()
        == "cr8_a_excerpt.wad");

      // the entity uses the reloaded model
      REQUIRE(entityNode->entity().model() != nullptr);
      CHECK(
        entityNode->entity().model()
        == map.assetManager().entityModelManager().model("progs/armor.mdl"));
    }
  }

  SECTION("selection")
  {
    auto fixture = MapFixture{};
    auto& map = fixture.create();

    SECTION("brushFaces")
    {
      auto brushNodePtr = createBrushNode(map);
      auto* brushNode = brushNodePtr.get();
      CHECK(brushNode->logicalBounds().center() == vm::vec3d{0, 0, 0});

      addNode(map, parentForNodes(map), std::move(brushNodePtr));

      const auto topFaceIndex = brushNode->brush().findFace(vm::vec3d{0, 0, 1});
      REQUIRE(topFaceIndex);

      // select the top face
      selectBrushFaces(map, {{*brushNode, *topFaceIndex}});
      CHECK_THAT(
        map.selection().brushFaces,
        Equals(std::vector<mdl::BrushFaceHandle>{{*brushNode, *topFaceIndex}}));

      // deselect it
      deselectBrushFaces(map, {{*brushNode, *topFaceIndex}});
      CHECK_THAT(map.selection().brushFaces, Equals(std::vector<mdl::BrushFaceHandle>{}));

      // select the brush
      selectNodes(map, {brushNode});
      CHECK_THAT(
        map.selection().brushes, Equals(std::vector<mdl::BrushNode*>{brushNode}));

      // translate the brush
      translateSelection(map, vm::vec3d{10.0, 0.0, 0.0});
      CHECK(brushNode->logicalBounds().center() == vm::vec3d{10.0, 0.0, 0.0});

      // Start undoing changes

      map.undoCommand();
      CHECK(brushNode->logicalBounds().center() == vm::vec3d{0, 0, 0});
      CHECK_THAT(
        map.selection().brushes, Equals(std::vector<mdl::BrushNode*>{brushNode}));
      CHECK_THAT(map.selection().brushFaces, Equals(std::vector<mdl::BrushFaceHandle>{}));

      map.undoCommand();
      CHECK_THAT(map.selection().brushes, Equals(std::vector<mdl::BrushNode*>{}));
      CHECK_THAT(map.selection().brushFaces, Equals(std::vector<mdl::BrushFaceHandle>{}));

      map.undoCommand();
      CHECK_THAT(
        map.selection().brushFaces,
        Equals(std::vector<mdl::BrushFaceHandle>{{*brushNode, *topFaceIndex}}));
    }

    SECTION("allEntities")
    {
      GIVEN("A document with multiple entity nodes in various configurations")
      {
        auto topLevelEntityNodePtr = std::make_unique<EntityNode>(Entity{});
        auto* topLevelEntityNode = topLevelEntityNodePtr.get();

        auto emptyGroupNodePtr = std::make_unique<GroupNode>(Group{"empty"});
        auto* emptyGroupNode = emptyGroupNodePtr.get();
        auto groupNodeWithEntityPtr = std::make_unique<GroupNode>(Group{"group"});
        auto* groupNodeWithEntity = groupNodeWithEntityPtr.get();
        auto* groupedEntityNode =
          &groupNodeWithEntity->addChild(std::make_unique<EntityNode>(Entity{}));

        auto topLevelBrushNodePtr = createBrushNode(map);
        auto* topLevelBrushNode = topLevelBrushNodePtr.get();
        auto topLevelPatchNodePtr = createPatchNode();
        auto* topLevelPatchNode = topLevelPatchNodePtr.get();

        auto topLevelBrushEntityNodePtr = std::make_unique<EntityNode>(Entity{});
        auto* topLevelBrushEntityNode = topLevelBrushEntityNodePtr.get();
        auto* brushEntityBrushNode =
          &topLevelBrushEntityNode->addChild(createBrushNode(map));
        auto* brushEntityPatchNode =
          &topLevelBrushEntityNode->addChild(createPatchNode());

        addNodes(
          map,
          parentForNodes(map),
          kdl::vec_from<std::unique_ptr<Node>>(
            std::move(topLevelEntityNodePtr),
            std::move(topLevelBrushEntityNodePtr),
            std::move(topLevelBrushNodePtr),
            std::move(topLevelPatchNodePtr),
            std::move(emptyGroupNodePtr),
            std::move(groupNodeWithEntityPtr)));

        deselectAll(map);

        WHEN("Nothing is selected")
        {
          THEN("The world node is returned")
          {
            CHECK_THAT(
              map.selection().allEntities(),
              UnorderedEquals(std::vector<EntityNodeBase*>{&map.worldNode()}));
          }
        }

        WHEN("A top level brush node is selected")
        {
          selectNodes(map, {topLevelBrushNode});

          THEN("The world node is returned")
          {
            CHECK_THAT(
              map.selection().allEntities(),
              UnorderedEquals(std::vector<EntityNodeBase*>{&map.worldNode()}));
          }
        }

        WHEN("A top level patch node is selected")
        {
          selectNodes(map, {topLevelPatchNode});

          THEN("The world node is returned")
          {
            CHECK_THAT(
              map.selection().allEntities(),
              UnorderedEquals(std::vector<EntityNodeBase*>{&map.worldNode()}));
          }
        }

        WHEN("An empty group node is selected")
        {
          selectNodes(map, {emptyGroupNode});

          THEN("Worldspawn is returned")
          {
            CHECK_THAT(
              map.selection().allEntities(),
              UnorderedEquals(std::vector<EntityNodeBase*>{&map.worldNode()}));
          }
        }

        WHEN("A group node containing an entity node is selected")
        {
          selectNodes(map, {groupNodeWithEntity});

          THEN("The grouped entity node is returned")
          {
            CHECK_THAT(
              map.selection().allEntities(),
              UnorderedEquals(std::vector<EntityNodeBase*>{groupedEntityNode}));
          }

          AND_WHEN("A top level entity node is selected")
          {
            selectNodes(map, {topLevelEntityNode});

            THEN("The top level entity node and the grouped entity node are returned")
            {
              CHECK_THAT(
                map.selection().allEntities(),
                UnorderedEquals(
                  std::vector<EntityNodeBase*>{groupedEntityNode, topLevelEntityNode}));
            }
          }
        }

        WHEN("An empty top level entity node is selected")
        {
          selectNodes(map, {topLevelEntityNode});

          THEN("That entity node is returned")
          {
            CHECK_THAT(
              map.selection().allEntities(),
              UnorderedEquals(std::vector<EntityNodeBase*>{topLevelEntityNode}));
          }
        }

        WHEN("A node in a brush entity node is selected")
        {
          using SelectNodes =
            std::function<std::tuple<Node*, Node*>(BrushNode*, PatchNode*)>;

          const auto selectBrushNode =
            SelectNodes{[](auto* brushNode, auto* patchNode) -> std::tuple<Node*, Node*> {
              return {brushNode, patchNode};
            }};
          const auto selectPatchNode =
            SelectNodes{[](auto* brushNode, auto* patchNode) -> std::tuple<Node*, Node*> {
              return {patchNode, brushNode};
            }};
          const auto selectNodes = GENERATE_COPY(selectBrushNode, selectPatchNode);

          const auto [nodeToSelect, otherNode] =
            selectNodes(brushEntityBrushNode, brushEntityPatchNode);

          CAPTURE(nodeToSelect->name(), otherNode->name());

          mdl::selectNodes(map, {nodeToSelect});

          THEN("The containing entity node is returned")
          {
            CHECK_THAT(
              map.selection().allEntities(),
              UnorderedEquals(std::vector<EntityNodeBase*>{topLevelBrushEntityNode}));
          }

          AND_WHEN("Another node in the same entity node is selected")
          {
            mdl::selectNodes(map, {otherNode});

            THEN("The containing entity node is returned only once")
            {
              CHECK_THAT(
                map.selection().allEntities(),
                UnorderedEquals(std::vector<EntityNodeBase*>{topLevelBrushEntityNode}));
            }
          }

          AND_WHEN("A top level entity node is selected")
          {
            mdl::selectNodes(map, {topLevelEntityNode});

            THEN("The top level entity node and the brush entity node are returned")
            {
              CHECK_THAT(
                map.selection().allEntities(),
                UnorderedEquals(std::vector<EntityNodeBase*>{
                  topLevelBrushEntityNode, topLevelEntityNode}));
            }
          }
        }
      }
    }

    SECTION("allBrushes")
    {
      auto& defaultLayerNode = *map.worldNode().defaultLayer();
      auto* brushNodeInDefaultLayer =
        addNode(map, defaultLayerNode, createBrushNode(map, "brushNodeInDefaultLayer"));
      auto* brushEntityNode =
        addNode(map, defaultLayerNode, std::make_unique<EntityNode>(Entity{}));
      addNode(map, defaultLayerNode, std::make_unique<EntityNode>(Entity{}));
      auto* outerGroupNode = addNode(
        map, defaultLayerNode, std::make_unique<GroupNode>(Group{"outerGroupNode"}));
      auto* customLayerNode = addNode(
        map, map.worldNode(), std::make_unique<LayerNode>(Layer{"customLayerNode"}));

      auto* brushNodeInCustomLayer =
        addNode(map, *customLayerNode, createBrushNode(map, "brushNodeInCustomLayer"));
      auto* innerGroupNode = addNode(
        map, *outerGroupNode, std::make_unique<GroupNode>(Group{"outerGroupNode"}));
      auto* brushNodeInGroup =
        addNode(map, *outerGroupNode, createBrushNode(map, "brushNodeInGroup"));
      auto* brushNodeInEntity =
        addNode(map, *brushEntityNode, createBrushNode(map, "brushNodeInEntity"));

      auto* brushNodeInNestedGroup =
        addNode(map, *innerGroupNode, createBrushNode(map, "brushNodeInNestedGroup"));

      // the nodes are recreated for every generated value, so the generator yields
      // indices into this vector instead of the nodes themselves
      const auto allBrushNodes = std::vector<BrushNode*>{
        brushNodeInDefaultLayer,
        brushNodeInCustomLayer,
        brushNodeInEntity,
        brushNodeInGroup,
        brushNodeInNestedGroup,
      };

      using T = std::vector<size_t>;
      const auto indices = GENERATE(values<T>({{}, {0}, {0, 1}, {0, 1, 2}, {3}, {3, 4}}));

      const auto brushNodes =
        indices
        | std::views::transform([&](const auto index) { return allBrushNodes[index]; })
        | kdl::ranges::to<std::vector>();

      selectNodes(map, kdl::vec_static_cast<Node*>(brushNodes));

      CHECK_THAT(map.selection().allBrushes(), UnorderedEquals(brushNodes));
    }
  }

  SECTION("setGamePath reloads the entity models")
  {
    auto env = fs::TestEnvironment{};
    env.createDirectory("game1");
    env.createDirectory("game2/progs");
    std::filesystem::copy_file(
      getFixtureRoot() / "test/mdl/LoadMdlModel/armor.mdl",
      env.dir() / "game2/progs/armor.mdl");
    std::filesystem::copy_file(
      getFixtureRoot() / "test/mdl/Palette/palette.lmp", env.dir() / "game2/palette.lmp");
    env.createFile(
      "Test.fgd", R"(@PointClass model("progs/armor.mdl") = item_armor1 : "Armor" [])");

    auto gameConfig = DefaultGameInfo.gameConfig;
    gameConfig.materialConfig.palette = "palette.lmp";

    auto fixtureConfig = MapFixtureConfig{};
    fixtureConfig.gameInfo = detail::makeGameInfoFixture(gameConfig, env.dir() / "game1");

    auto fixture = MapFixture{};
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

    // the first game path doesn't contain the model
    gl::processResourcesSync(map.resourceManager(), processContext);
    REQUIRE(entityNode->entity().model() != nullptr);
    REQUIRE(entityNode->entity().model()->data() == nullptr);

    map.setGamePath(env.dir() / "game2");
    gl::processResourcesSync(map.resourceManager(), processContext);

    // the entity uses the model loaded from the second game path
    const auto* model = entityNode->entity().model();
    REQUIRE(model != nullptr);
    CHECK(model == map.assetManager().entityModelManager().model("progs/armor.mdl"));
    CHECK(model->data() != nullptr);
  }

  SECTION("setGamePath reloads the shaders once")
  {
    auto taskManager = createTestTaskManager();
    auto resourceManager = gl::ResourceManager{};
    auto logger = TestLogger{};

    auto gameInfo = DefaultGameInfo;
    gameInfo.gameConfig.materialConfig.shaderSearchPath = "scripts";
    gameInfo.gamePathPreference.defaultValue =
      getFixtureRoot() / "test/mdl/LoadMd3Model/armor";

    Map::createMap(
      environmentConfig,
      gameInfo,
      gameInfo.gamePathPreference.defaultValue,
      MapFormat::Standard,
      vm::bbox3d{8192.0},
      *taskManager,
      resourceManager,
      logger)
      | kdl::transform([&](auto map) {
          const auto warnCountBefore = logger.countMessages(LogLevel::Warn);

          map->setGamePath(
            getFixtureRoot()
            / "test/mdl/LoadMaterialCollections/shaders/malformed_shader");

          // the materials and the models share the shaders, so the malformed shader file
          // is reported only once
          CHECK(logger.countMessages(LogLevel::Warn) == warnCountBefore + 1);
        })
      | kdl::transform_error([](const auto& e) { FAIL(e.msg); });
  }

  SECTION("updates face tags when textures with embedded defaults are loaded")
  {
    const auto LavaFlag = 8;

    auto fixtureConfig = Quake2FixtureConfig;
    fixtureConfig.gameInfo.gameConfig.smartTags = {
      SmartTag{"lava", {}, std::make_unique<ContentFlagsTagMatcher>(LavaFlag)},
    };

    auto fixture = MapFixture{};
    auto& map = fixture.create(fixtureConfig);

    auto* brushNode = addNode(map, parentForNodes(map), createBrushNode(map, "lavatest"));
    REQUIRE(brushNode != nullptr);

    const auto& lavaTag = map.tagManager().smartTag("lava");
    const auto hasLavaTag = [&](const auto& face) { return face.hasTag(lavaTag); };

    // the lava contents flag is embedded in the texture, which isn't loaded yet
    REQUIRE(brushNode->brush().face(0).material() != nullptr);
    REQUIRE(brushNode->brush().face(0).material()->texture() == nullptr);
    REQUIRE(std::ranges::none_of(brushNode->brush().faces(), hasLavaTag));

    auto gl = gl::TestGl{};
    gl::processResourcesSync(
      map.resourceManager(), gl::ProcessContext{gl, [](auto, auto) {}});

    CHECK(std::ranges::all_of(brushNode->brush().faces(), hasLavaTag));
  }

  SECTION("Duplicate and Copy / Paste behave identically")
  {
    auto fixture = MapFixture{};
    auto& map = fixture.create();

    enum class Mode
    {
      CopyPaste,
      Duplicate,
    };

    const auto mode = GENERATE(Mode::CopyPaste, Mode::Duplicate);

    const auto duplicateOrCopyPaste = [&]() {
      switch (mode)
      {
      case Mode::CopyPaste:
        REQUIRE(paste(map, serializeSelectedNodes(map)) == PasteType::Node);
        break;
      case Mode::Duplicate:
        duplicateSelectedNodes(map);
        break;
        switchDefault();
      }
    };

    CAPTURE(mode);

    SECTION("Grouped nodes")
    {
      auto entityNodePtr = std::make_unique<EntityNode>(Entity{});
      auto* entityNode = entityNodePtr.get();
      auto* brushNode = &entityNode->addChild(createBrushNode(map));

      addNode(map, parentForNodes(map), std::move(entityNodePtr));
      selectNodes(map, {entityNode});

      auto* groupNode = groupSelectedNodes(map, "test");
      REQUIRE(groupNode != nullptr);

      SECTION("If the group is not linked")
      {
        openGroup(map, *groupNode);

        selectNodes(map, {brushNode});
        duplicateOrCopyPaste();

        const auto* brushNodeCopy = map.selection().brushes.at(0u);
        CHECK(brushNodeCopy->linkId() != brushNode->linkId());

        const auto* entityNodeCopy =
          dynamic_cast<const EntityNode*>(brushNodeCopy->entity());
        REQUIRE(entityNodeCopy != nullptr);
        CHECK(entityNodeCopy->linkId() != entityNode->linkId());
      }

      SECTION("If the group is linked")
      {
        const auto* linkedGroupNode = createLinkedDuplicate(map);
        REQUIRE(linkedGroupNode != nullptr);
        REQUIRE_THAT(*linkedGroupNode, MatchesNode(*groupNode));

        deselectAll(map);
        selectNodes(map, {groupNode});
        openGroup(map, *groupNode);

        selectNodes(map, {entityNode});
        duplicateOrCopyPaste();

        const auto* brushNodeCopy = map.selection().brushes.at(0u);
        CHECK(brushNodeCopy->linkId() != brushNode->linkId());

        const auto* entityNodeCopy =
          dynamic_cast<const EntityNode*>(brushNodeCopy->entity());
        REQUIRE(entityNodeCopy != nullptr);
        CHECK(entityNodeCopy->linkId() != entityNode->linkId());
      }
    }

    SECTION("Linked group")
    {
      auto* brushNode = addNode(map, parentForNodes(map), createBrushNode(map));
      selectNodes(map, {brushNode});

      auto* groupNode = groupSelectedNodes(map, "test");
      REQUIRE(groupNode != nullptr);

      auto* linkedGroupNode = createLinkedDuplicate(map);
      REQUIRE(linkedGroupNode->linkId() == groupNode->linkId());

      duplicateOrCopyPaste();

      auto* groupNodeCopy = map.selection().groups.at(0u);
      CHECK(groupNodeCopy->linkId() == groupNode->linkId());
    }

    SECTION("Nodes in a linked group")
    {
      auto* brushNode = addNode(map, parentForNodes(map), createBrushNode(map));
      selectNodes(map, {brushNode});

      auto* groupNode = groupSelectedNodes(map, "test");
      REQUIRE(groupNode != nullptr);

      auto* linkedGroupNode = createLinkedDuplicate(map);
      REQUIRE(linkedGroupNode->linkId() == groupNode->linkId());

      openGroup(map, *groupNode);

      selectNodes(map, {brushNode});
      duplicateOrCopyPaste();

      auto* brushNodeCopy = map.selection().brushes.at(0u);
      CHECK(brushNodeCopy->linkId() != brushNode->linkId());
    }

    SECTION("Groups in a linked group")
    {
      auto* brushNode = addNode(map, parentForNodes(map), createBrushNode(map));
      selectNodes(map, {brushNode});

      auto* innerGroupNode = groupSelectedNodes(map, "inner");
      REQUIRE(innerGroupNode != nullptr);

      auto* outerGroupNode = groupSelectedNodes(map, "outer");
      REQUIRE(outerGroupNode != nullptr);

      auto* linkedOuterGroupNode = createLinkedDuplicate(map);
      REQUIRE(linkedOuterGroupNode->linkId() == outerGroupNode->linkId());

      const auto linkedInnerGroupNode = getChildAs<GroupNode>(*linkedOuterGroupNode);
      REQUIRE(linkedInnerGroupNode->linkId() == innerGroupNode->linkId());

      openGroup(map, *outerGroupNode);

      selectNodes(map, {innerGroupNode});
      duplicateOrCopyPaste();

      auto* innerGroupNodeCopy = map.selection().groups.at(0u);
      CHECK(innerGroupNodeCopy->linkId() == innerGroupNode->linkId());
    }

    SECTION("Nested groups")
    {
      auto* innerBrushNode = addNode(map, parentForNodes(map), createBrushNode(map));
      selectNodes(map, {innerBrushNode});

      auto* groupNode = groupSelectedNodes(map, "test");
      REQUIRE(groupNode != nullptr);

      auto* outerBrushNode = addNode(map, parentForNodes(map), createBrushNode(map));

      deselectAll(map);
      selectNodes(map, {groupNode, outerBrushNode});
      auto* outerGroupNode = groupSelectedNodes(map, "outer");

      deselectAll(map);
      selectNodes(map, {outerGroupNode});

      duplicateOrCopyPaste();

      const auto* outerGroupNodeCopy = map.selection().groups.at(0u);
      const auto [groupNodeCopy, outerBrushNodeCopy] =
        getChildrenAs<GroupNode, BrushNode>(*outerGroupNodeCopy);

      CHECK(groupNodeCopy->linkId() != groupNode->linkId());
      CHECK(outerBrushNodeCopy->linkId() != outerBrushNode->linkId());
    }

    SECTION("Nested linked groups")
    {
      /*
      outerGroupNode  this node is duplicated
        innerGroupNode
          innerBrushNode
        linkedInnerGroupNode
          linkedInnerBrushNode
        outerBrushNode
      */

      auto* innerBrushNode = addNode(map, parentForNodes(map), createBrushNode(map));
      selectNodes(map, {innerBrushNode});

      auto* innerGroupNode = groupSelectedNodes(map, "inner");
      REQUIRE(innerGroupNode != nullptr);

      deselectAll(map);
      selectNodes(map, {innerGroupNode});

      auto* linkedInnerGroupNode = createLinkedDuplicate(map);
      REQUIRE(linkedInnerGroupNode->linkId() == innerGroupNode->linkId());

      const auto linkedInnerBrushNode = getChildAs<BrushNode>(*linkedInnerGroupNode);

      auto* outerBrushNode = addNode(map, parentForNodes(map), createBrushNode(map));

      deselectAll(map);
      selectNodes(map, {innerGroupNode, linkedInnerGroupNode, outerBrushNode});
      auto* outerGroupNode = groupSelectedNodes(map, "outer");

      deselectAll(map);
      selectNodes(map, {outerGroupNode});

      duplicateOrCopyPaste();

      const auto* outerGroupNodeCopy = map.selection().groups.at(0);
      REQUIRE(outerGroupNodeCopy != nullptr);
      REQUIRE(outerGroupNodeCopy->childCount() == 3u);

      const auto [innerGroupNodeCopy, linkedInnerGroupNodeCopy, outerBrushNodeCopy] =
        getChildrenAs<GroupNode, GroupNode, BrushNode>(*outerGroupNodeCopy);

      const auto innerBrushNodeCopy = getChildAs<BrushNode>(*innerGroupNodeCopy);

      const auto linkedInnerBrushNodeCopy =
        getChildAs<BrushNode>(*linkedInnerGroupNodeCopy);

      CHECK(innerGroupNodeCopy->linkId() == innerGroupNode->linkId());
      CHECK(linkedInnerGroupNodeCopy->linkId() == linkedInnerGroupNode->linkId());
      CHECK(innerBrushNodeCopy->linkId() == innerBrushNode->linkId());
      CHECK(linkedInnerBrushNodeCopy->linkId() == linkedInnerBrushNode->linkId());
      CHECK(outerBrushNodeCopy->linkId() != outerBrushNode->linkId());
    }
  }
}

} // namespace tb::mdl
