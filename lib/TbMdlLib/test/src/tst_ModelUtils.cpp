/*
 Copyright (C) 2021 Kristian Duske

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

#include "mdl/BezierPatch.h"
#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/Entity.h"
#include "mdl/EntityNode.h"
#include "mdl/Group.h"
#include "mdl/GroupNode.h"
#include "mdl/Layer.h"
#include "mdl/LayerNode.h"
#include "mdl/LockState.h"
#include "mdl/MapFormat.h"
#include "mdl/ModelUtils.h"
#include "mdl/PatchNode.h"
#include "mdl/TestUtils.h"
#include "mdl/WorldNode.h"

#include "kd/result.h"

#include "vm/bbox.h"
#include "vm/mat_ext.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

namespace tb::mdl
{
using namespace Catch::Matchers;

TEST_CASE("ModelUtils")
{
  SECTION("findContainingLayer")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    auto* layerNode = &worldNode.addChild(std::make_unique<LayerNode>(Layer{"layer"}));
    auto* groupNode = &layerNode->addChild(std::make_unique<GroupNode>(Group{"group"}));
    auto* entityNode = &groupNode->addChild(std::make_unique<EntityNode>(Entity{}));
    auto* brushNode = &groupNode->addChild(std::make_unique<BrushNode>(
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()));

    // clang-format off
    auto* patchNode = &layerNode->addChild(std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"}));
    // clang-format on


    CHECK(findContainingLayer(worldNode) == nullptr);
    CHECK(findContainingLayer(*layerNode) == layerNode);
    CHECK(findContainingLayer(*groupNode) == layerNode);
    CHECK(findContainingLayer(*entityNode) == layerNode);
    CHECK(findContainingLayer(*brushNode) == layerNode);
    CHECK(findContainingLayer(*patchNode) == layerNode);
  }

  SECTION("findContainingGroup")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    const auto layerNode = std::make_unique<LayerNode>(Layer{"layer"});
    auto* outerGroupNode =
      &worldNode.defaultLayer()->addChild(std::make_unique<GroupNode>(Group{"outer"}));
    auto* innerGroupNode =
      &outerGroupNode->addChild(std::make_unique<GroupNode>(Group{"inner"}));
    auto* entityNode = &innerGroupNode->addChild(std::make_unique<EntityNode>(Entity{}));
    auto* brushNode = &innerGroupNode->addChild(std::make_unique<BrushNode>(
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()));

    // clang-format off
    auto* patchNode = &outerGroupNode->addChild(std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"}));
    // clang-format on


    CHECK(findContainingGroup(worldNode) == nullptr);
    CHECK(findContainingGroup(*layerNode) == nullptr);
    CHECK(findContainingGroup(*outerGroupNode) == nullptr);
    CHECK(findContainingGroup(*innerGroupNode) == outerGroupNode);
    CHECK(findContainingGroup(*entityNode) == innerGroupNode);
    CHECK(findContainingGroup(*brushNode) == innerGroupNode);
    CHECK(findContainingGroup(*patchNode) == outerGroupNode);
  }

  SECTION("findContainingEntity")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    auto* layerNode = &worldNode.addChild(std::make_unique<LayerNode>(Layer{"layer"}));
    auto* groupNode = &layerNode->addChild(std::make_unique<GroupNode>(Group{"group"}));
    auto* entityNode = &groupNode->addChild(std::make_unique<EntityNode>(Entity{}));
    auto* structuralBrushNode = &groupNode->addChild(std::make_unique<BrushNode>(
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()));
    auto* entityBrushNode = &entityNode->addChild(std::make_unique<BrushNode>(
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()));

    // clang-format off
    auto* structuralPatchNode = &groupNode->addChild(std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"}));
    auto* entityPatchNode = &entityNode->addChild(std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"}));
    // clang-format on


    CHECK(findContainingEntity(worldNode) == nullptr);
    CHECK(findContainingEntity(*layerNode) == nullptr);
    CHECK(findContainingEntity(*groupNode) == nullptr);
    CHECK(findContainingEntity(*entityNode) == nullptr);
    CHECK(findContainingEntity(*structuralBrushNode) == &worldNode);
    CHECK(findContainingEntity(*structuralPatchNode) == &worldNode);
    CHECK(findContainingEntity(*entityBrushNode) == entityNode);
    CHECK(findContainingEntity(*entityPatchNode) == entityNode);
  }

  SECTION("findOutermostClosedGroup")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    const auto layerNode = std::make_unique<LayerNode>(Layer{"layer"});
    auto* outerGroupNode =
      &worldNode.defaultLayer()->addChild(std::make_unique<GroupNode>(Group{"outer"}));
    auto* innerGroupNode =
      &outerGroupNode->addChild(std::make_unique<GroupNode>(Group{"inner"}));
    auto* entityNode = &innerGroupNode->addChild(std::make_unique<EntityNode>(Entity{}));
    auto* brushNode = &innerGroupNode->addChild(std::make_unique<BrushNode>(
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()));

    // clang-format off
    auto* patchNode = &outerGroupNode->addChild(std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"}));
    // clang-format on


    SECTION("All groups closed")
    {
      CHECK(findOutermostClosedGroup(worldNode) == nullptr);
      CHECK(findOutermostClosedGroup(*layerNode) == nullptr);
      CHECK(findOutermostClosedGroup(*outerGroupNode) == nullptr);
      CHECK(findOutermostClosedGroup(*innerGroupNode) == outerGroupNode);
      CHECK(findOutermostClosedGroup(*entityNode) == outerGroupNode);
      CHECK(findOutermostClosedGroup(*brushNode) == outerGroupNode);
      CHECK(findOutermostClosedGroup(*patchNode) == outerGroupNode);
    }

    SECTION("Outer group open")
    {
      outerGroupNode->open();

      CHECK(findOutermostClosedGroup(worldNode) == nullptr);
      CHECK(findOutermostClosedGroup(*layerNode) == nullptr);
      CHECK(findOutermostClosedGroup(*outerGroupNode) == nullptr);
      CHECK(findOutermostClosedGroup(*innerGroupNode) == nullptr);
      CHECK(findOutermostClosedGroup(*entityNode) == innerGroupNode);
      CHECK(findOutermostClosedGroup(*brushNode) == innerGroupNode);
      CHECK(findOutermostClosedGroup(*patchNode) == nullptr);
    }

    SECTION("Both groups open")
    {
      outerGroupNode->open();
      innerGroupNode->open();

      CHECK(findOutermostClosedGroup(worldNode) == nullptr);
      CHECK(findOutermostClosedGroup(*layerNode) == nullptr);
      CHECK(findOutermostClosedGroup(*outerGroupNode) == nullptr);
      CHECK(findOutermostClosedGroup(*innerGroupNode) == nullptr);
      CHECK(findOutermostClosedGroup(*entityNode) == nullptr);
      CHECK(findOutermostClosedGroup(*brushNode) == nullptr);
      CHECK(findOutermostClosedGroup(*patchNode) == nullptr);
    }
  }

  SECTION("collectTouchingNodes")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    auto layerNode = LayerNode{Layer{"layer"}};
    auto groupNode = GroupNode{Group{"outer"}};
    auto entityNode = EntityNode{Entity{}};
    auto brushNode = BrushNode{
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()};
    auto patchNode = PatchNode{BezierPatch{
      3,
      3,
      {{{0, 0, 0}},
       {{1, 0, 1}},
       {{2, 0, 0}},
       {{0, 1, 1}},
       {{1, 1, 2}},
       {{2, 1, 1}},
       {{0, 2, 0}},
       {{1, 2, 1}},
       {{2, 2, 0}}},
      "material"}};

    groupNode.addChild(std::make_unique<EntityNode>(Entity{}));

    auto touchesAll = BrushNode{
      BrushBuilder{mapFormat, worldBounds}.createCube(24.0, "material") | kdl::value()};
    REQUIRE_FALSE(touchesAll.intersects(worldNode));
    REQUIRE_FALSE(touchesAll.intersects(layerNode));
    REQUIRE(touchesAll.intersects(groupNode));
    REQUIRE(touchesAll.intersects(entityNode));
    REQUIRE(touchesAll.intersects(brushNode));
    REQUIRE(touchesAll.intersects(patchNode));

    auto touchesNothing = BrushNode{touchesAll.brush()};
    transformNode(
      touchesNothing, vm::translation_matrix(vm::vec3d{128, 0, 0}), worldBounds);
    REQUIRE_FALSE(touchesNothing.intersects(worldNode));
    REQUIRE_FALSE(touchesNothing.intersects(layerNode));
    REQUIRE_FALSE(touchesNothing.intersects(groupNode));
    REQUIRE_FALSE(touchesNothing.intersects(entityNode));
    REQUIRE_FALSE(touchesNothing.intersects(brushNode));
    REQUIRE_FALSE(touchesNothing.intersects(patchNode));

    auto touchesBrush = BrushNode{touchesAll.brush()};
    transformNode(touchesBrush, vm::translation_matrix(vm::vec3d{24, 0, 0}), worldBounds);
    REQUIRE_FALSE(touchesBrush.intersects(worldNode));
    REQUIRE_FALSE(touchesBrush.intersects(layerNode));
    REQUIRE_FALSE(touchesBrush.intersects(groupNode));
    REQUIRE_FALSE(touchesBrush.intersects(entityNode));
    REQUIRE(touchesBrush.intersects(brushNode));
    REQUIRE_FALSE(touchesBrush.intersects(patchNode));

    const auto allNodes = std::vector<Node*>{
      &worldNode, &layerNode, &groupNode, &entityNode, &brushNode, &patchNode};

    CHECK_THAT(
      collectTouchingNodes(allNodes, {&touchesAll}),
      Equals(std::vector<Node*>{&groupNode, &entityNode, &brushNode, &patchNode}));

    CHECK_THAT(
      collectTouchingNodes(allNodes, {&touchesNothing}), Equals(std::vector<Node*>{}));

    CHECK_THAT(
      collectTouchingNodes(allNodes, {&touchesBrush}),
      Equals(std::vector<Node*>{&brushNode}));

    CHECK_THAT(
      collectTouchingNodes(allNodes, {&touchesBrush, &touchesAll}),
      Equals(std::vector<Node*>{&groupNode, &entityNode, &brushNode, &patchNode}));
  }

  SECTION("collectContainedNodes")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    auto layerNode = LayerNode{Layer{"layer"}};
    auto groupNode = GroupNode{Group{"outer"}};
    auto entityNode = EntityNode{Entity{}};
    auto brushNode = BrushNode{
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()};
    auto patchNode = PatchNode{BezierPatch{
      3,
      3,
      {{{0, 0, 0}},
       {{1, 0, 1}},
       {{2, 0, 0}},
       {{0, 1, 1}},
       {{1, 1, 2}},
       {{2, 1, 1}},
       {{0, 2, 0}},
       {{1, 2, 1}},
       {{2, 2, 0}}},
      "material"}};

    groupNode.addChild(std::make_unique<EntityNode>(Entity{}));

    auto containsAll = BrushNode{
      BrushBuilder{mapFormat, worldBounds}.createCube(128.0, "material") | kdl::value()};
    REQUIRE_FALSE(containsAll.contains(worldNode));
    REQUIRE_FALSE(containsAll.contains(layerNode));
    REQUIRE(containsAll.contains(groupNode));
    REQUIRE(containsAll.contains(entityNode));
    REQUIRE(containsAll.contains(brushNode));
    REQUIRE(containsAll.contains(patchNode));

    auto containsNothing = BrushNode{containsAll.brush()};
    transformNode(
      containsNothing, vm::translation_matrix(vm::vec3d{-64, 0, 0}), worldBounds);
    REQUIRE_FALSE(containsNothing.contains(worldNode));
    REQUIRE_FALSE(containsNothing.contains(layerNode));
    REQUIRE_FALSE(containsNothing.contains(groupNode));
    REQUIRE_FALSE(containsNothing.contains(entityNode));
    REQUIRE_FALSE(containsNothing.contains(brushNode));
    REQUIRE_FALSE(containsNothing.contains(patchNode));

    auto containsPatch = BrushNode{
      BrushBuilder{mapFormat, worldBounds}.createCube(8.0, "material") | kdl::value()};
    REQUIRE_FALSE(containsPatch.contains(worldNode));
    REQUIRE_FALSE(containsPatch.contains(layerNode));
    REQUIRE_FALSE(containsPatch.contains(groupNode));
    REQUIRE_FALSE(containsPatch.contains(entityNode));
    REQUIRE_FALSE(containsPatch.contains(brushNode));
    REQUIRE(containsPatch.contains(patchNode));

    const auto allNodes = std::vector<Node*>{
      &worldNode, &layerNode, &groupNode, &entityNode, &brushNode, &patchNode};

    CHECK_THAT(
      collectContainedNodes(allNodes, {&containsAll}),
      Equals(std::vector<Node*>{&groupNode, &entityNode, &brushNode, &patchNode}));

    CHECK_THAT(
      collectContainedNodes(allNodes, {&containsNothing}), Equals(std::vector<Node*>{}));

    CHECK_THAT(
      collectContainedNodes(allNodes, {&containsPatch}),
      Equals(std::vector<Node*>{&patchNode}));

    CHECK_THAT(
      collectContainedNodes(allNodes, {&containsPatch, &containsAll}),
      Equals(std::vector<Node*>{&groupNode, &entityNode, &brushNode, &patchNode}));
  }

  SECTION("collectSelectedNodes")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    worldNode.addChild(std::make_unique<LayerNode>(Layer{"layer"}));
    auto* outerGroupNode =
      &worldNode.defaultLayer()->addChild(std::make_unique<GroupNode>(Group{"outer"}));
    auto* innerGroupNode =
      &outerGroupNode->addChild(std::make_unique<GroupNode>(Group{"inner"}));
    innerGroupNode->addChild(std::make_unique<EntityNode>(Entity{}));
    auto* brushNode = &innerGroupNode->addChild(std::make_unique<BrushNode>(
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()));

    // clang-format off
    auto* patchNode = &outerGroupNode->addChild(std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"}));
    // clang-format on


    /*
    worldNode
    + defaultLayer
      + outerGroupNode
        + innerGroupNode
          + entityNode
          + brushNode
        + patchNode
    + layerNode
    */
    CHECK_THAT(collectSelectedNodes({&worldNode}), UnorderedEquals(std::vector<Node*>{}));

    brushNode->select();
    patchNode->select();

    CHECK_THAT(
      collectSelectedNodes({&worldNode}),
      UnorderedEquals(std::vector<Node*>{brushNode, patchNode}));

    CHECK_THAT(
      collectSelectedNodes({outerGroupNode}),
      UnorderedEquals(std::vector<Node*>{brushNode, patchNode}));

    CHECK_THAT(
      collectSelectedNodes({innerGroupNode}),
      UnorderedEquals(std::vector<Node*>{brushNode}));

    CHECK_THAT(
      collectSelectedNodes({innerGroupNode, patchNode}),
      UnorderedEquals(std::vector<Node*>{brushNode, patchNode}));

    CHECK_THAT(
      collectSelectedNodes({outerGroupNode, innerGroupNode}),
      UnorderedEquals(std::vector<Node*>{brushNode, patchNode}));

    innerGroupNode->select();
    CHECK_THAT(
      collectSelectedNodes({outerGroupNode, innerGroupNode}),
      UnorderedEquals(std::vector<Node*>{innerGroupNode, brushNode, patchNode}));
  }

  SECTION("collectSelectableNodes")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    worldNode.addChild(std::make_unique<LayerNode>(Layer{"layer"}));
    auto* outerGroupNode =
      &worldNode.defaultLayer()->addChild(std::make_unique<GroupNode>(Group{"outer"}));
    auto* innerGroupNode =
      &outerGroupNode->addChild(std::make_unique<GroupNode>(Group{"inner"}));
    auto* entityNode = &innerGroupNode->addChild(std::make_unique<EntityNode>(Entity{}));
    auto* brushNode = &innerGroupNode->addChild(std::make_unique<BrushNode>(
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()));

    // clang-format off
    auto* patchNode = &outerGroupNode->addChild(std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"}));
    // clang-format on


    auto editorContext = EditorContext{};

    CHECK_THAT(collectSelectableNodes({}, editorContext), Equals(std::vector<Node*>{}));

    CHECK_THAT(
      collectSelectableNodes({&worldNode}, editorContext),
      Equals(std::vector<Node*>{outerGroupNode}));

    editorContext.pushGroup(*outerGroupNode);
    CHECK_THAT(
      collectSelectableNodes({&worldNode}, editorContext),
      Equals(std::vector<Node*>{innerGroupNode, patchNode}));

    editorContext.pushGroup(*innerGroupNode);
    CHECK_THAT(
      collectSelectableNodes({&worldNode}, editorContext),
      Equals(std::vector<Node*>{outerGroupNode}));

    CHECK_THAT(
      collectSelectableNodes({&worldNode, innerGroupNode}, editorContext),
      Equals(std::vector<Node*>{outerGroupNode, entityNode, brushNode}));
  }

  SECTION("collectSelectedBrushFaces")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    SECTION("Face selection")
    {
      auto* brushNode = &worldNode.defaultLayer()->addChild(std::make_unique<BrushNode>(
        BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material")
        | kdl::value()));

      brushNode->selectFace(0);
      brushNode->selectFace(1);

      CHECK_THAT(
        collectSelectedBrushFaces({&worldNode}),
        UnorderedEquals(
          std::vector<BrushFaceHandle>{{*brushNode, 0u}, {*brushNode, 1u}}));
    }

    SECTION("Node selection")
    {
      auto* selectedBrushNode =
        &worldNode.defaultLayer()->addChild(std::make_unique<BrushNode>(
          BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material")
          | kdl::value()));
      worldNode.defaultLayer()->addChild(std::make_unique<BrushNode>(
        BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material")
        | kdl::value()));

      selectedBrushNode->select();

      CHECK(collectSelectedBrushFaces({&worldNode}).empty());
    }
  }

  SECTION("collectSelectableBrushFaces")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};
    auto* selectableBrushNode =
      &worldNode.defaultLayer()->addChild(std::make_unique<BrushNode>(
        BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material")
        | kdl::value()));
    auto* unselectableBrushNode =
      &worldNode.defaultLayer()->addChild(std::make_unique<BrushNode>(
        BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material")
        | kdl::value()));

    unselectableBrushNode->setLockState(LockState::Locked);

    auto editorContext = EditorContext{};

    CHECK_THAT(
      collectSelectableBrushFaces({&worldNode}, editorContext),
      UnorderedEquals(toHandles(*selectableBrushNode)));
  }

  SECTION("computeLogicalBounds")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    auto* layerNode = &worldNode.addChild(std::make_unique<LayerNode>(Layer{"layer"}));
    auto* outerGroupNode =
      &worldNode.defaultLayer()->addChild(std::make_unique<GroupNode>(Group{"outer"}));
    auto* innerGroupNode =
      &outerGroupNode->addChild(std::make_unique<GroupNode>(Group{"inner"}));
    auto* entityNode = &innerGroupNode->addChild(std::make_unique<EntityNode>(Entity{}));
    auto* brushNode = &innerGroupNode->addChild(std::make_unique<BrushNode>(
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()));

    // clang-format off
    auto* patchNode = &outerGroupNode->addChild(std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"}));
    // clang-format on


    transformNode(*brushNode, vm::translation_matrix(vm::vec3d{64, 0, 0}), worldBounds);

    CHECK(computeLogicalBounds({&worldNode}) == vm::bbox3d{});
    CHECK(computeLogicalBounds({layerNode}) == vm::bbox3d{});
    CHECK(
      computeLogicalBounds({entityNode})
      == vm::bbox3d{vm::vec3d{-8, -8, -8}, vm::vec3d{8, 8, 8}});
    CHECK(
      computeLogicalBounds({brushNode})
      == vm::bbox3d{vm::vec3d{32, -32, -32}, vm::vec3d{96, 32, 32}});
    CHECK(
      computeLogicalBounds({patchNode})
      == vm::bbox3d{vm::vec3d{0, 0, 0}, vm::vec3d{2, 2, 2}});
    CHECK(
      computeLogicalBounds({entityNode, brushNode})
      == vm::bbox3d{vm::vec3d{-8, -32, -32}, vm::vec3d{96, 32, 32}});
  }

  SECTION("computePhysicalBounds")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    auto* layerNode = &worldNode.addChild(std::make_unique<LayerNode>(Layer{"layer"}));
    auto* outerGroupNode =
      &worldNode.defaultLayer()->addChild(std::make_unique<GroupNode>(Group{"outer"}));
    auto* innerGroupNode =
      &outerGroupNode->addChild(std::make_unique<GroupNode>(Group{"inner"}));
    auto* entityNode = &innerGroupNode->addChild(std::make_unique<EntityNode>(Entity{}));
    auto* brushNode = &innerGroupNode->addChild(std::make_unique<BrushNode>(
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()));

    // clang-format off
    auto* patchNode = &outerGroupNode->addChild(std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"}));
    // clang-format on


    transformNode(*brushNode, vm::translation_matrix(vm::vec3d{64, 0, 0}), worldBounds);

    CHECK(computePhysicalBounds({&worldNode}) == vm::bbox3d{});
    CHECK(computePhysicalBounds({layerNode}) == vm::bbox3d{});
    CHECK(
      computePhysicalBounds({entityNode})
      == vm::bbox3d{vm::vec3d{-8, -8, -8}, vm::vec3d{8, 8, 8}});
    CHECK(
      computePhysicalBounds({brushNode})
      == vm::bbox3d{vm::vec3d{32, -32, -32}, vm::vec3d{96, 32, 32}});
    CHECK(
      computePhysicalBounds({patchNode})
      == vm::bbox3d{vm::vec3d{0, 0, 0}, vm::vec3d{2, 2, 1}});
    CHECK(
      computePhysicalBounds({entityNode, brushNode})
      == vm::bbox3d{vm::vec3d{-8, -32, -32}, vm::vec3d{96, 32, 32}});
  }

  SECTION("filterNodes")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Quake3;

    auto worldNode = WorldNode{{}, {}, mapFormat};

    auto layerNode = LayerNode{Layer{"layer"}};
    auto groupNode = GroupNode{Group{"outer"}};
    auto entityNode = EntityNode{Entity{}};
    auto brushNode = BrushNode{
      BrushBuilder{mapFormat, worldBounds}.createCube(64.0, "material") | kdl::value()};
    auto patchNode = PatchNode{BezierPatch{
      3,
      3,
      {{{0, 0, 0}},
       {{1, 0, 1}},
       {{2, 0, 0}},
       {{0, 1, 1}},
       {{1, 1, 2}},
       {{2, 1, 1}},
       {{0, 2, 0}},
       {{1, 2, 1}},
       {{2, 2, 0}}},
      "material"}};

    SECTION("Filter brush nodes")
    {
      CHECK(
        filterBrushNodes(
          {&worldNode, &layerNode, &groupNode, &entityNode, &brushNode, &patchNode})
        == std::vector<BrushNode*>{&brushNode});
    }

    SECTION("Filter entity nodes")
    {
      CHECK(
        filterEntityNodes(
          {&worldNode, &layerNode, &groupNode, &entityNode, &brushNode, &patchNode})
        == std::vector<EntityNode*>{&entityNode});
    }
  }

  SECTION("collectConnectedCoplanarFaces")
  {
    constexpr auto worldBounds = vm::bbox3d{8192.0};
    constexpr auto mapFormat = MapFormat::Standard;
    const auto builder = BrushBuilder{mapFormat, worldBounds};

    auto worldNode = WorldNode{{}, {}, mapFormat};
    auto editorContext = EditorContext{};

    // The flood finds adjacent brushes by querying the world's node tree by bounds rather
    // than scanning the whole map.
    const auto& nodeTree = worldNode.nodeTree();

    // Boxes are 64 tall sitting on z=0, so every top face lands on the same plane (z=64).
    // Laying them out in xy makes the coplanar regions easy to reason about.
    const auto boxBounds = [&](const vm::bbox3d& bounds) {
      auto* node = &worldNode.defaultLayer()->addChild(std::make_unique<BrushNode>(
        builder.createCuboid(bounds, "material") | kdl::value()));
      return node;
    };

    const auto box =
      [&](const double x0, const double y0, const double x1, const double y1) {
        return boxBounds(vm::bbox3d{{x0, y0, 0}, {x1, y1, 64}});
      };

    const auto topFace = [](auto* node) {
      return BrushFaceHandle{*node, *node->brush().findFace(vm::vec3d{0, 0, 1})};
    };

    SECTION("Single cube selects only the clicked face")
    {
      auto* a = box(0, 0, 64, 64);
      const auto region =
        collectConnectedCoplanarFaces(topFace(a), editorContext, nodeTree);
      CHECK_THAT(region, UnorderedEquals(std::vector<BrushFaceHandle>{topFace(a)}));
    }

    SECTION("Two boxes sharing a wall select both coplanar top faces")
    {
      auto* a = box(0, 0, 64, 64);
      auto* b = box(64, 0, 128, 64);
      const auto region =
        collectConnectedCoplanarFaces(topFace(a), editorContext, nodeTree);
      CHECK_THAT(
        region, UnorderedEquals(std::vector<BrushFaceHandle>{topFace(a), topFace(b)}));
    }

    SECTION("Three boxes in a row select all three top faces")
    {
      auto* a = box(0, 0, 64, 64);
      auto* b = box(64, 0, 128, 64);
      auto* c = box(128, 0, 192, 64);

      const auto region =
        collectConnectedCoplanarFaces(topFace(a), editorContext, nodeTree);
      CHECK_THAT(
        region,
        UnorderedEquals(
          std::vector<BrushFaceHandle>{topFace(a), topFace(b), topFace(c)}));
    }

    SECTION("Traversal stops at a perpendicular face")
    {
      auto* a = box(0, 0, 64, 64);
      // A wall standing on a's +Y edge: it shares that edge but its faces are
      // perpendicular to a's top face, so none of them are coplanar.
      boxBounds(vm::bbox3d{{0, 64, 64}, {64, 128, 128}});

      const auto region =
        collectConnectedCoplanarFaces(topFace(a), editorContext, nodeTree);

      CHECK_THAT(region, UnorderedEquals(std::vector<BrushFaceHandle>{topFace(a)}));
    }

    SECTION("T-junction with partial edge overlap is connected")
    {
      auto* a = box(0, 0, 64, 64);
      // b touches only part of a's +X edge (y in [16, 48]).
      auto* b = box(64, 16, 128, 48);
      const auto region =
        collectConnectedCoplanarFaces(topFace(a), editorContext, nodeTree);
      CHECK_THAT(
        region, UnorderedEquals(std::vector<BrushFaceHandle>{topFace(a), topFace(b)}));
    }

    SECTION("Vertex-only contact is not connected")
    {
      auto* a = box(0, 0, 64, 64);
      // b touches a only at the single corner (64, 64).
      box(64, 64, 128, 128);
      const auto region =
        collectConnectedCoplanarFaces(topFace(a), editorContext, nodeTree);
      CHECK_THAT(region, UnorderedEquals(std::vector<BrushFaceHandle>{topFace(a)}));
    }

    SECTION("A gap between coplanar faces is not connected")
    {
      auto* a = box(0, 0, 64, 64);
      // b is coplanar but separated from a by a 16 unit gap.
      box(80, 0, 144, 64);
      const auto region =
        collectConnectedCoplanarFaces(topFace(a), editorContext, nodeTree);
      CHECK_THAT(region, UnorderedEquals(std::vector<BrushFaceHandle>{topFace(a)}));
    }

    SECTION("A hidden or locked brush does not bridge the region")
    {
      auto* a = box(0, 0, 64, 64);
      auto* b = box(64, 0, 128, 64);
      auto* c = box(128, 0, 192, 64);

      // With b selectable the whole row is connected.
      CHECK_THAT(
        collectConnectedCoplanarFaces(topFace(a), editorContext, nodeTree),
        UnorderedEquals(
          std::vector<BrushFaceHandle>{topFace(a), topFace(b), topFace(c)}));

      // Locking b makes it unselectable, so it neither gets selected nor bridges a to c.
      b->setLockState(LockState::Locked);
      const auto region =
        collectConnectedCoplanarFaces(topFace(a), editorContext, nodeTree);
      CHECK_THAT(region, UnorderedEquals(std::vector<BrushFaceHandle>{topFace(a)}));
    }

    SECTION("A far-away coplanar cluster is not selected")
    {
      auto* a = box(0, 0, 64, 64);
      auto* b = box(64, 0, 128, 64);

      // c and far form their own connected, coplanar cluster far across the map; the
      // chain back to the a-b row is broken by a wide gap.
      auto* c = box(4096, 0, 4160, 64);
      auto* far = box(4160, 0, 4224, 64);

      // Flooding from that cluster selects far, so it is a face that would be selected if
      // the flood ever reached it.
      CHECK_THAT(
        collectConnectedCoplanarFaces(topFace(c), editorContext, nodeTree),
        UnorderedEquals(std::vector<BrushFaceHandle>{topFace(c), topFace(far)}));

      // Flooding from the a-b row never crosses the gap, so far stays out of the region.
      CHECK_THAT(
        collectConnectedCoplanarFaces(topFace(a), editorContext, nodeTree),
        UnorderedEquals(std::vector<BrushFaceHandle>{topFace(a), topFace(b)}));
    }
  }
}

} // namespace tb::mdl
