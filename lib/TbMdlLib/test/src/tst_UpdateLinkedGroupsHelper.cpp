/*
 Copyright (C) 2020 Kristian Duske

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

#include "base/NotifierConnection.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/Entity.h"
#include "mdl/EntityNode.h"
#include "mdl/Group.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/TestFactory.h"
#include "mdl/TestUtils.h"
#include "mdl/UpdateLinkedGroupsHelper.h"
#include "mdl/WorldNode.h"

#include "kd/memory_utils.h"
#include "kd/overload.h"
#include "kd/vector_utils.h"

#include <algorithm>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>

namespace tb::mdl
{
using namespace Catch::Matchers;

namespace
{
class TestNode : public EntityNode
{
private:
  bool& m_deleted;

public:
  TestNode(Entity entity, bool& deleted)
    : EntityNode{std::move(entity)}
    , m_deleted{deleted}
  {
    m_deleted = false;
  }

  ~TestNode() override { m_deleted = true; };
};


void setGroupName(GroupNode& groupNode, const std::string& name)
{
  auto group = groupNode.group();
  group.setName(name);
  groupNode.setGroup(std::move(group));
}

GroupNode* findGroupByName(Node& node, const std::string& name)
{
  const auto visitChildren = [&](auto&& lambda, Node& n) -> GroupNode* {
    for (auto* child : n.children())
    {
      if (auto* result = child->accept(lambda))
      {
        return result;
      }
    }
    return nullptr;
  };
  return node.accept(kdl::overload(
    [&](auto&& thisLambda, WorldNode& worldNode) -> GroupNode* {
      return visitChildren(thisLambda, worldNode);
    },
    [&](auto&& thisLambda, LayerNode& layerNode) -> GroupNode* {
      return visitChildren(thisLambda, layerNode);
    },
    [&](auto&& thisLambda, GroupNode& groupNode) -> GroupNode* {
      if (groupNode.name() == name)
      {
        return &groupNode;
      }
      return visitChildren(thisLambda, groupNode);
    },
    [](EntityNode&) -> GroupNode* { return nullptr; },
    [](BrushNode&) -> GroupNode* { return nullptr; },
    [](PatchNode&) -> GroupNode* { return nullptr; }));
}

} // namespace

TEST_CASE("checkLinkedGroupsToUpdate")
{
  auto groupNode1 = GroupNode{Group{"test"}};
  auto linkedGroupNode = GroupNode{Group{"test"}};
  setLinkId(groupNode1, "asdf");
  setLinkId(linkedGroupNode, "asdf");

  auto groupNode2 = GroupNode{Group{"test"}};
  setLinkId(groupNode2, "fdsa");

  CHECK(checkLinkedGroupsToUpdate({}));
  CHECK(checkLinkedGroupsToUpdate({&groupNode1}));
  CHECK(checkLinkedGroupsToUpdate({&groupNode1, &groupNode2}));
  CHECK(checkLinkedGroupsToUpdate({&linkedGroupNode, &groupNode2}));
  CHECK(!checkLinkedGroupsToUpdate({&groupNode1, &linkedGroupNode}));
}

TEST_CASE("UpdateLinkedGroupsHelper")
{
  // NOLINTNEXTLINE(misc-const-correctness)
  bool deleted = false;

  auto fixture = MapFixture{};
  auto& map = fixture.create();

  SECTION("Ownership")
  {
    auto groupNodePtr = std::make_unique<GroupNode>(Group{""});
    auto* groupNode = groupNodePtr.get();
    setLinkId(*groupNode, "asdf");

    groupNode->addChild(std::make_unique<TestNode>(Entity{}, deleted));

    auto linkedNodePtr =
      kdl::static_pointer_cast<GroupNode>(groupNode->cloneRecursively(map.worldBounds()));
    auto* linkedNode = linkedNodePtr.get();

    addNodes(
      map,
      parentForNodes(map),
      kdl::vec_from<std::unique_ptr<Node>>(
        std::move(groupNodePtr), std::move(linkedNodePtr)));

    SECTION("Helper takes ownership of replaced child nodes")
    {
      {
        auto helper = UpdateLinkedGroupsHelper{{linkedNode}};
        REQUIRE(helper.applyLinkedGroupUpdates(map));
      }
      CHECK(deleted);
    }

    SECTION("Helper relinquishes ownership of replaced child nodes when undoing updates")
    {
      {
        auto helper = UpdateLinkedGroupsHelper{{linkedNode}};
        REQUIRE(helper.applyLinkedGroupUpdates(map));
        helper.undoLinkedGroupUpdates(map);
      }
      CHECK(!deleted);
    }
  }

  SECTION("applyLinkedGroupUpdates")
  {
    SECTION("Sibling linked groups")
    {
      auto groupNodePtr = std::make_unique<GroupNode>(Group{"test"});
      auto* groupNode = groupNodePtr.get();
      setLinkId(*groupNode, "asdf");

      auto* brushNode = &groupNode->addChild(createBrushNode(map));

      auto linkedGroupNodePtr = kdl::static_pointer_cast<GroupNode>(
        groupNode->cloneRecursively(map.worldBounds()));
      auto* linkedGroupNode = linkedGroupNodePtr.get();

      REQUIRE(linkedGroupNode->children().size() == 1u);
      auto* linkedBrushNode =
        dynamic_cast<BrushNode*>(linkedGroupNode->children().front());
      REQUIRE(linkedBrushNode != nullptr);

      transformNode(
        *linkedGroupNode,
        vm::translation_matrix(vm::vec3d(32.0, 0.0, 0.0)),
        map.worldBounds());
      REQUIRE(
        linkedBrushNode->physicalBounds()
        == brushNode->physicalBounds().translate(vm::vec3d(32.0, 0.0, 0.0)));

      addNodes(
        map,
        parentForNodes(map),
        kdl::vec_from<std::unique_ptr<Node>>(
          std::move(groupNodePtr), std::move(linkedGroupNodePtr)));

      /*
      world
      +-defaultLayer
        +-groupNode
          +-brushNode
        +-linkedGroupNode (translated 32 0 0)
          +-linkedBrushNode (translated 32 0 0)
      */

      const auto originalBrushBounds = brushNode->physicalBounds();

      transformNode(
        *brushNode, vm::translation_matrix(vm::vec3d(0.0, 16.0, 0.0)), map.worldBounds());
      REQUIRE(
        brushNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(0.0, 16.0, 0.0)));

      /*
      world
      +-defaultLayer
        +-groupNode
          +-brushNode (translated 0 16 0)
        +-linkedGroupNode (translated 32 0 0)
          +-linkedBrushNode (translated 32 0 0)
      */

      // propagate changes
      auto helper = UpdateLinkedGroupsHelper{{groupNode}};
      REQUIRE(helper.applyLinkedGroupUpdates(map));

      /*
      world
      +-defaultLayer
        +-groupNode
          +-brushNode (translated 0 16 0)
        +-linkedGroupNode (translated 32 0 0)
          +-newLinkedBrushNode (translated 32 16 0)
      */

      // changes were propagated
      REQUIRE(linkedGroupNode->childCount() == 1u);
      CHECK(linkedBrushNode->parent() == nullptr);
      auto* newLinkedBrushNode = linkedGroupNode->children().front();
      CHECK(
        newLinkedBrushNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(32.0, 16.0, 0.0)));

      // undo change propagation
      helper.undoLinkedGroupUpdates(map);

      /*
      world
      +-defaultLayer
        +-groupNode
          +-brushNode (translated 0 16 0)
        +-linkedGroupNode (translated 32 0 0)
          +-linkedBrushNode (translated 32 0 0)
      */

      REQUIRE(linkedGroupNode->childCount() == 1u);
      CHECK_THAT(
        linkedGroupNode->children(), RangeEquals(std::vector<Node*>{linkedBrushNode}));
      CHECK(linkedBrushNode->parent() == linkedGroupNode);
      CHECK(
        linkedBrushNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(32.0, 0.0, 0.0)));
    }

    SECTION("Nested linked groups")
    {
      auto outerGroupNodePtr = std::make_unique<GroupNode>(Group{"outerGroupNode"});
      auto* outerGroupNode = outerGroupNodePtr.get();
      setLinkId(*outerGroupNode, "outerGroupNode");

      auto* innerGroupNode =
        &outerGroupNode->addChild(std::make_unique<GroupNode>(Group{"innerGroupNode"}));
      setLinkId(*innerGroupNode, "innerGroupNode");

      auto* brushNode = &innerGroupNode->addChild(createBrushNode(map));

      addNode(map, parentForNodes(map), std::move(outerGroupNodePtr));

      // create a linked group of the inner group node so that cloning the outer group
      // node will create a linked clone of the inner group node
      auto linkedInnerGroupNodePtr = kdl::static_pointer_cast<GroupNode>(
        innerGroupNode->cloneRecursively(map.worldBounds()));
      auto* linkedInnerGroupNode = linkedInnerGroupNodePtr.get();
      setGroupName(*linkedInnerGroupNode, "linkedInnerGroupNode");
      REQUIRE(linkedInnerGroupNode->linkId() == innerGroupNode->linkId());

      auto linkedOuterGroupNodePtr = kdl::static_pointer_cast<GroupNode>(
        outerGroupNode->cloneRecursively(map.worldBounds()));
      auto* linkedOuterGroupNode = linkedOuterGroupNodePtr.get();
      setGroupName(*linkedOuterGroupNode, "linkedOuterGroupNode");
      REQUIRE(linkedOuterGroupNode->linkId() == outerGroupNode->linkId());

      auto* nestedLinkedInnerGroupNode =
        static_cast<GroupNode*>(linkedOuterGroupNode->children().front());
      setGroupName(*nestedLinkedInnerGroupNode, "nestedLinkedInnerGroupNode");
      REQUIRE(nestedLinkedInnerGroupNode->linkId() == innerGroupNode->linkId());

      addNodes(
        map,
        parentForNodes(map),
        kdl::vec_from<std::unique_ptr<Node>>(
          std::move(linkedInnerGroupNodePtr), std::move(linkedOuterGroupNodePtr)));

      /*
      world
      +-defaultLayer
        +-outerGroupNode--------+
          +-innerGroupNode------|-------+
            +-brushNode         |       |
        +-linkedInnerGroupNode--|-------+
          +-linkedBrushNode     |       |
        +-linkedOuterGroupNode--+       |
          +-nestedLinkedInnerGroupNode--+
            +-nestedLinkedBrushNode
      */

      const auto originalBrushBounds = brushNode->physicalBounds();

      transformNode(
        *linkedOuterGroupNode,
        vm::translation_matrix(vm::vec3d(32.0, 0.0, 0.0)),
        map.worldBounds());

      REQUIRE(
        linkedOuterGroupNode->group().transformation()
        == vm::translation_matrix(vm::vec3d(32.0, 0.0, 0.0)));
      REQUIRE(
        linkedOuterGroupNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(32.0, 0.0, 0.0)));

      REQUIRE(
        nestedLinkedInnerGroupNode->group().transformation()
        == vm::translation_matrix(vm::vec3d(32.0, 0.0, 0.0)));
      REQUIRE(
        nestedLinkedInnerGroupNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(32.0, 0.0, 0.0)));

      auto* nestedLinkedBrushNode = nestedLinkedInnerGroupNode->children().front();
      REQUIRE(
        nestedLinkedBrushNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(32.0, 0.0, 0.0)));

      /*
      world
      +-defaultLayer
        +-outerGroupNode
          +-innerGroupNode
            +-brushNode
        +-linkedInnerGroupNode
          +-linkedBrushNode
        +-linkedOuterGroupNode (translated 32 0 0)
          +-nestedLinkedInnerGroupNode (translated 32 0 0)
            +-nestedLinkedBrushNode (translated 32 0 0)
      */

      transformNode(
        *innerGroupNode,
        vm::translation_matrix(vm::vec3d(0.0, 16.0, 0.0)),
        map.worldBounds());

      REQUIRE(
        innerGroupNode->group().transformation()
        == vm::translation_matrix(vm::vec3d(0.0, 16.0, 0.0)));
      REQUIRE(
        innerGroupNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(0.0, 16.0, 0.0)));
      REQUIRE(
        brushNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(0.0, 16.0, 0.0)));

      /*
      world
      +-defaultLayer
        +-outerGroupNode
          +-innerGroupNode (translated 0 16 0)
            +-brushNode (translated 0 16 0)
        +-linkedInnerGroupNode
          +-linkedBrushNode
        +-linkedOuterGroupNode (translated 32 0 0)
          +-nestedLinkedInnerGroupNode (translated 32 0 0)
            +-nestedLinkedBrushNode (translated 32 0 0)
      */

      transformNode(
        *brushNode, vm::translation_matrix(vm::vec3d(0.0, 0.0, 8.0)), map.worldBounds());

      REQUIRE(
        brushNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(0.0, 16.0, 8.0)));

      /*
      world
      +-defaultLayer
        +-outerGroupNode
          +-innerGroupNode (translated 0 16 0)
            +-brushNode (translated 0 16 8)
        +-linkedInnerGroupNode
          +-linkedBrushNode
        +-linkedOuterGroupNode (translated 32 0 0)
          +-nestedLinkedInnerGroupNode (translated 32 0 0)
            +-nestedLinkedBrushNode (translated 32 0 0)
      */

      SECTION("First propagate changes to innerGroupNode, then outerGroupNode")
      {
        auto helper1 = UpdateLinkedGroupsHelper{{innerGroupNode}};
        CHECK(helper1.applyLinkedGroupUpdates(map));

        /*
        world
        +-defaultLayer
          +-outerGroupNode
            +-innerGroupNode (translated 0 16 0)
              +-brushNode (translated 0 16 8)
          +-linkedInnerGroupNode
            +-newLinkedBrushNode (translated 0 0 8)
          +-linkedOuterGroupNode (translated 32 0 0)
            +-nestedLinkedInnerGroupNode (translated 32 0 0)
              +-newNestedLinkedBrushNode (translated 32 0 8)
        */

        REQUIRE(linkedInnerGroupNode->childCount() == 1u);

        auto* newLinkedBrushNode = linkedInnerGroupNode->children().front();
        CHECK(
          newLinkedBrushNode->physicalBounds()
          == originalBrushBounds.translate(vm::vec3d(0.0, 0.0, 8.0)));

        REQUIRE(nestedLinkedInnerGroupNode != nullptr);
        CHECK(
          nestedLinkedInnerGroupNode->group().transformation()
          == vm::translation_matrix(vm::vec3d(32.0, 0.0, 0.0)));
        CHECK(
          nestedLinkedInnerGroupNode->physicalBounds()
          == originalBrushBounds.translate(vm::vec3d(32.0, 0.0, 8.0)));
        REQUIRE(nestedLinkedInnerGroupNode->childCount() == 1u);

        auto* newNestedLinkedBrushNode = nestedLinkedInnerGroupNode->children().front();
        CHECK(
          newNestedLinkedBrushNode->physicalBounds()
          == originalBrushBounds.translate(vm::vec3d(32.0, 0.0, 8.0)));

        auto helper2 = UpdateLinkedGroupsHelper{{outerGroupNode}};
        CHECK(helper2.applyLinkedGroupUpdates(map));

        // see end of test for assertions of final state
      }

      SECTION("First propagate changes to outerGroupNode, then innerGroupNode")
      {
        auto helper1 = UpdateLinkedGroupsHelper{{outerGroupNode}};
        REQUIRE(helper1.applyLinkedGroupUpdates(map));

        /*
        world
        +-defaultLayer
          +-outerGroupNode
            +-innerGroupNode (translated 0 16 0)
              +-brushNode (translated 0 16 8)
          +-linkedInnerGroupNode
            +-linkedBrushNode
          +-linkedOuterGroupNode (translated 32 0 0)
            +-newNestedLinkedInnerGroupNode (translated 32 16 0)
              +-newNestedLinkedBrushNode (translated 32 16 8)
        */

        CHECK(
          linkedOuterGroupNode->group().transformation()
          == vm::translation_matrix(vm::vec3d(32.0, 0.0, 0.0)));

        auto* newNestedLinkedInnerGroupNode =
          findGroupByName(map.worldNode(), "nestedLinkedInnerGroupNode");
        CHECK(
          newNestedLinkedInnerGroupNode->group().transformation()
          == vm::translation_matrix(vm::vec3d(32.0, 16.0, 0.0)));
        CHECK(
          newNestedLinkedInnerGroupNode->physicalBounds()
          == originalBrushBounds.translate(vm::vec3d(32.0, 16.0, 8.0)));
        REQUIRE(newNestedLinkedInnerGroupNode->childCount() == 1u);

        auto* newNestedLinkedBrushNode =
          newNestedLinkedInnerGroupNode->children().front();
        CHECK(
          newNestedLinkedBrushNode->physicalBounds()
          == originalBrushBounds.translate(vm::vec3d(32.0, 16.0, 8.0)));

        auto helper2 = UpdateLinkedGroupsHelper{{innerGroupNode}};
        REQUIRE(helper2.applyLinkedGroupUpdates(map));

        // see end of test for assertions of final state
      }

      SECTION("Propagate both changes at once")
      {
        auto groupNodes = std::vector<GroupNode*>{outerGroupNode, innerGroupNode};
        std::ranges::sort(groupNodes);

        // The following code generates both permutations of the group nodes
        const auto permute = GENERATE(true, false);
        if (permute)
        {
          std::next_permutation(std::begin(groupNodes), std::end(groupNodes));
        }

        auto* linkedBrushNode = linkedInnerGroupNode->children().front();

        auto removedNodes = std::vector<Node*>{};
        auto addedNodes = std::vector<Node*>{};

        auto notifierConnection = NotifierConnection{};
        notifierConnection += map.nodesWillBeRemovedNotifier.connect(
          [&](const auto& nodes) { kdl::vec_append(removedNodes, nodes); });
        notifierConnection += map.nodesWereAddedNotifier.connect(
          [&](const auto& nodes) { kdl::vec_append(addedNodes, nodes); });

        auto helper = UpdateLinkedGroupsHelper{groupNodes};
        REQUIRE(helper.applyLinkedGroupUpdates(map));

        // nestedLinkedInnerGroupNode is replaced together with its parent, so its
        // children are not replaced separately
        CHECK_THAT(
          removedNodes,
          UnorderedRangeEquals(
            std::vector<Node*>{linkedBrushNode, nestedLinkedInnerGroupNode}));
        CHECK_THAT(
          addedNodes,
          UnorderedRangeEquals(std::vector<Node*>{
            linkedInnerGroupNode->children().front(),
            linkedOuterGroupNode->children().front(),
          }));
      }

      /*
      world
      +-defaultLayer
        +-outerGroupNode
          +-innerGroupNode (translated 0 16 0)
            +-brushNode (translated 0 16 8)
        +-linkedInnerGroupNode
          +-newLinkedBrushNode (translated 0 0 8)
        +-linkedOuterGroupNode (translated 32 0 0)
          +-newNestedLinkedInnerGroupNode (translated 32 16 8)
            +-newLinkedBrushNode (translated 32 16 8)
      */

      REQUIRE(linkedInnerGroupNode->childCount() == 1u);

      auto* newLinkedBrushNode = linkedInnerGroupNode->children().front();
      CHECK(
        newLinkedBrushNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(0.0, 0.0, 8.0)));

      CHECK(
        linkedOuterGroupNode->group().transformation()
        == vm::translation_matrix(vm::vec3d(32.0, 0.0, 0.0)));

      auto* newNestedLinkedInnerGroupNode =
        findGroupByName(map.worldNode(), "nestedLinkedInnerGroupNode");
      REQUIRE(newNestedLinkedInnerGroupNode != nullptr);
      CHECK(
        newNestedLinkedInnerGroupNode->group().transformation()
        == vm::translation_matrix(vm::vec3d(32.0, 16.0, 0.0)));
      CHECK(
        newNestedLinkedInnerGroupNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(32.0, 16.0, 8.0)));
      REQUIRE(newNestedLinkedInnerGroupNode->childCount() == 1u);

      auto* newNestedLinkedBrushNode = newNestedLinkedInnerGroupNode->children().front();
      CHECK(
        newNestedLinkedBrushNode->physicalBounds()
        == originalBrushBounds.translate(vm::vec3d(32.0, 16.0, 8.0)));
    }
  }
}

} // namespace tb::mdl
