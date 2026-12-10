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
 along with TrenchBroom. If not, see <http://www.gnu.org/licenses/>.
 */


#include "Matchers.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/Entity.h"
#include "mdl/EntityNode.h"
#include "mdl/Grid.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_CopyPaste.h"
#include "mdl/Map_Geometry.h"
#include "mdl/Map_Groups.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/Matchers.h"
#include "mdl/NodeHandleManager.h"
#include "mdl/NodeHandles.h"
#include "mdl/TestFactory.h"
#include "mdl/TestUtils.h"
#include "mdl/UvCoordSystem.h"
#include "mdl/WorldNode.h"

#include "kd/ranges/to.h"
#include "kd/ranges/zip_view.h"

#include "vm/approx.h"
#include "vm/vec_io.h" // IWYU pragma: keep

#include <ranges>
#include <tuple>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::mdl
{
using namespace Catch::Matchers;

namespace
{

bool checkPlanePointsIntegral(const auto* brushNode)
{
  return std::ranges::all_of(brushNode->brush().faces(), [](const auto& face) {
    return std::ranges::all_of(face.points(), pointExactlyIntegral);
  });
}

bool checkVerticesIntegral(const auto* brushNode)
{
  return std::ranges::all_of(
    brushNode->brush().vertexPositions(),
    [](const auto& position) { return pointExactlyIntegral(position); });
}

bool checkBoundsIntegral(const auto* brush)
{
  return pointExactlyIntegral(brush->logicalBounds().min)
         && pointExactlyIntegral(brush->logicalBounds().max);
}

bool checkBrushIntegral(const auto* brush)
{
  return checkPlanePointsIntegral(brush) && checkVerticesIntegral(brush)
         && checkBoundsIntegral(brush);
}

void checkTransformation(
  const Node& node, const Node& original, const vm::mat4x4d& transformation)
{
  CHECK(node.physicalBounds() == original.physicalBounds().transform(transformation));

  REQUIRE(node.childCount() == original.childCount());
  for (const auto& [nodeChild, originalChild] :
       kdl::views::zip(node.children(), original.children()))
  {
    checkTransformation(*nodeChild, *originalChild, transformation);
  }
}

bool hasEmptyName(const std::vector<std::string>& names)
{
  return std::ranges::any_of(names, [](const auto& s) { return s.empty(); });
}

} // namespace

TEST_CASE("Map_Geometry")
{
  auto fixture = MapFixture{};

  SECTION("transformSelection")
  {
    auto& map = fixture.create();

    GIVEN("A node to transform")
    {
      using CreateNode = std::function<std::unique_ptr<Node>(const Map&)>;

      const auto createNode = GENERATE_COPY(
        CreateNode{[](const auto& m) -> std::unique_ptr<Node> {
          auto groupNode = std::make_unique<GroupNode>(Group{"group"});
          groupNode->addChildren(kdl::vec_from<std::unique_ptr<Node>>(
            createBrushNode(m),
            createPatchNode(),
            std::make_unique<EntityNode>(Entity{})));
          return groupNode;
        }},
        CreateNode{[](const auto&) -> std::unique_ptr<Node> {
          return std::make_unique<EntityNode>(Entity{});
        }},
        CreateNode{[](const auto& m) -> std::unique_ptr<Node> {
          auto entityNode = std::make_unique<EntityNode>(Entity{});
          entityNode->addChildren(
            kdl::vec_from<std::unique_ptr<Node>>(createBrushNode(m), createPatchNode()));
          return entityNode;
        }},
        CreateNode{
          [](const auto& m) -> std::unique_ptr<Node> { return createBrushNode(m); }},
        CreateNode{
          [](const auto&) -> std::unique_ptr<Node> { return createPatchNode(); }});

      auto nodePtr = createNode(map);
      auto* node = nodePtr.get();
      CAPTURE(node->name());

      addNode(map, parentForNodes(map), std::move(nodePtr));

      const auto originalNode = node->cloneRecursively(map.worldBounds());
      const auto transformation = vm::translation_matrix(vm::vec3d{1, 2, 3});

      WHEN("The node is transformed")
      {
        selectNodes(map, {node});
        transformSelection(map, "Transform Nodes", transformation);

        THEN("The transformation was applied to the node and its children")
        {
          checkTransformation(*node, *originalNode.get(), transformation);
        }

        AND_WHEN("The transformation is undone")
        {
          map.undoCommand();

          THEN("The node is back in its original state")
          {
            checkTransformation(*node, *originalNode.get(), vm::mat4x4d::identity());
          }

          AND_WHEN("The transformation is redone")
          {
            map.redoCommand();

            THEN("The transformation is applied again")
            {
              checkTransformation(*node, *originalNode.get(), transformation);
            }
          }
        }
      }
    }

    GIVEN("A group containing a brush entity")
    {
      // https://github.com/TrenchBroom/TrenchBroom/issues/1715

      auto* brushNode1 = addNode(map, parentForNodes(map), createBrushNode(map));

      auto* entityNode =
        addNode(map, parentForNodes(map), std::make_unique<EntityNode>(Entity{}));
      reparentNodes(map, {{entityNode, {brushNode1}}});

      selectNodes(map, {brushNode1});

      auto* groupNode = groupSelectedNodes(map, "test");
      REQUIRE(groupNode->selected());

      WHEN("The group is transformed")
      {
        REQUIRE(transformSelection(
          map, "Translate", vm::translation_matrix(vm::vec3d{16, 0, 0})));

        THEN("The entity does not have any empty property keys")
        {
          CHECK(!hasEmptyName(entityNode->entity().propertyKeys()));

          AND_WHEN("The transformation is undone")
          {
            map.undoCommand();

            THEN("The entity still doesn't have any empty property keys")
            {
              CHECK(!hasEmptyName(entityNode->entity().propertyKeys()));
            }
          }
        }
      }
    }

    GIVEN("Two linked groups")
    {
      // https://github.com/TrenchBroom/TrenchBroom/issues/3784

      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

      const auto box = vm::bbox3d{{0, 0, 0}, {64, 64, 64}};

      auto* brushNode1 = addNode(
        map,
        parentForNodes(map),
        std::make_unique<BrushNode>(
          builder.createCuboid(box, "material") | kdl::value()));
      selectNodes(map, {brushNode1});

      auto* group = groupSelectedNodes(map, "testGroup");
      selectNodes(map, {group});

      auto* linkedGroup = createLinkedDuplicate(map);
      deselectAll(map);
      selectNodes(map, {linkedGroup});
      REQUIRE_THAT(
        map.selection().nodes, UnorderedEquals(std::vector<Node*>{linkedGroup}));

      auto* linkedBrushNode = dynamic_cast<BrushNode*>(linkedGroup->children()[0]);
      REQUIRE(linkedBrushNode != nullptr);

      WHEN("One of the groups is transformed with aligment lock off")
      {
        map.editorContext().setAlignmentLock(false);

        const auto delta = vm::vec3d{0.125, 0, 0};
        REQUIRE(translateSelection(map, delta));

        THEN("The brushes in both linked groups have alignment lock forced on")
        {
          auto getUvCoords =
            [](auto* brushNode, const vm::vec3d& normal) -> std::vector<vm::vec2f> {
            const BrushFace& face =
              brushNode->brush().face(*brushNode->brush().findFace(normal));
            return face.vertexPositions()
                   | std::views::transform([&](auto x) { return face.uvCoords(x); })
                   | kdl::ranges::to<std::vector>();
          };

          // Brushes in linked groups should have alignment lock forced on
          CHECK(uvListsEqual(
            getUvCoords(brushNode1, vm::vec3d{0, 0, 1}),
            getUvCoords(linkedBrushNode, vm::vec3d{0, 0, 1})));
        }
      }
    }

    SECTION("selected vertices that the transformation doesn't move")
    {
      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
      auto* brushNode = addNode(
        map,
        parentForNodes(map),
        std::make_unique<BrushNode>(
          builder.createCuboid(vm::bbox3d{{-32, -32, -32}, {32, 32, 32}}, "material")
          | kdl::value()));
      selectNodes(map, {brushNode});

      map.nodeHandles().addHandles<VertexHandle>(*brushNode);
      map.nodeHandles().selectHandles<VertexHandle>(std::vector<VertexHandle>{
        {{-32, -32, 32}},
        {{-32, 32, 32}},
        {{32, -32, 32}},
        {{32, 32, 32}},
      });

      REQUIRE(map.undoCommandName());
      const auto undoCommandName = *map.undoCommandName();

      // scales along Z, keeping the plane of the selected vertices fixed
      const auto transformation = vm::translation_matrix(vm::vec3d{0, 0, 32})
                                  * vm::scaling_matrix(vm::vec3d{1, 1, 2})
                                  * vm::translation_matrix(vm::vec3d{0, 0, -32});

      CHECK(transformSelection(map, "Transform Objects", transformation));
      CHECK(*map.undoCommandName() == undoCommandName);
      CHECK(brushNode->logicalBounds() == vm::bbox3d{{-32, -32, -32}, {32, 32, 32}});
    }
  }

  SECTION("translateSelection")
  {
    auto& map = fixture.create();

    GIVEN("An entity")
    {
      auto* entityNode =
        addNode(map, parentForNodes(map), std::make_unique<EntityNode>(Entity{}));
      selectNodes(map, {entityNode});

      WHEN("The entity is translated")
      {
        translateSelection(map, {1, 2, 3});
        THEN("It is transformed accordingly")
        {
          const auto* originValue =
            entityNode->entity().property(EntityPropertyKeys::Origin);
          REQUIRE(originValue != nullptr);
          CHECK(*originValue == "1 2 3");
        }
      }
    }
  }

  SECTION("rotateSelection")
  {
    auto& map = fixture.create();

    SECTION("objects")
    {
      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

      auto brushNode1Ptr = std::make_unique<BrushNode>(
        builder.createCuboid(vm::bbox3d{{0, 0, 0}, {30, 31, 31}}, "material")
        | kdl::value());
      auto* brushNode1 = brushNode1Ptr.get();
      auto brushNode2Ptr = std::make_unique<BrushNode>(
        builder.createCuboid(vm::bbox3d{{30, 0, 0}, {31, 31, 31}}, "material")
        | kdl::value());
      auto* brushNode2 = brushNode2Ptr.get();

      REQUIRE(checkBrushIntegral(brushNode1));
      REQUIRE(checkBrushIntegral(brushNode2));

      SECTION("two brushes")
      {
        addNodes(
          map,
          parentForNodes(map),
          kdl::vec_from<std::unique_ptr<Node>>(
            std::move(brushNode1Ptr), std::move(brushNode2Ptr)));
        selectNodes(map, {brushNode1, brushNode2});

        const auto boundsCenter = map.selectionBounds()->center();
        CHECK(boundsCenter == vm::vec3d{15.5, 15.5, 15.5});

        // 90 degrees CCW about the Z axis through the center of the selection
        rotateSelection(map, boundsCenter, vm::vec3d{0, 0, 1}, vm::to_radians(90.0));

        CHECK(checkBrushIntegral(brushNode1));
        CHECK(checkBrushIntegral(brushNode2));

        const auto brush1ExpectedBounds = vm::bbox3d{{0, 0, 0}, {31, 30, 31}};
        const auto brush2ExpectedBounds = vm::bbox3d{{0, 30, 0}, {31, 31, 31}};

        // these should be exactly integral
        CHECK(brushNode1->logicalBounds() == brush1ExpectedBounds);
        CHECK(brushNode2->logicalBounds() == brush2ExpectedBounds);
      }

      SECTION("brush entity")
      {

        auto* entityNode = addNode(
          map,
          parentForNodes(map),
          std::make_unique<EntityNode>(Entity{{
            {"classname", "func_door"},
            {"angle", "45"},
          }}));
        addNodes(
          map,
          *entityNode,
          kdl::vec_from<std::unique_ptr<Node>>(
            std::move(brushNode1Ptr), std::move(brushNode2Ptr)));

        REQUIRE(*entityNode->entity().property("angle") == "45");

        SECTION("Rotating some brushes, but not all")
        {
          selectNodes(map, {brushNode1});
          rotateSelection(
            map,
            map.selectionBounds()->center(),
            vm::vec3d{0, 0, 1},
            vm::to_radians(90.0));

          CHECK(*entityNode->entity().property("angle") == "45");
        }

        SECTION("Rotating all brushes")
        {
          selectNodes(map, {brushNode1, brushNode2});
          rotateSelection(
            map,
            map.selectionBounds()->center(),
            vm::vec3d{0, 0, 1},
            vm::to_radians(90.0));

          CHECK(*entityNode->entity().property("angle") == "135");
        }

        SECTION("Rotating grouped brush entity")
        {
          selectNodes(map, {entityNode});
          auto* groupNode = groupSelectedNodes(map, "some_name");

          deselectAll(map);
          selectNodes(map, {groupNode});
          rotateSelection(
            map,
            map.selectionBounds()->center(),
            vm::vec3d{0, 0, 1},
            vm::to_radians(90.0));

          CHECK(*entityNode->entity().property("angle") == "135");
        }
      }
    }

    SECTION("vertices")
    {
      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};


      auto* brushNode = addNode(
        map,
        parentForNodes(map),
        std::make_unique<BrushNode>(
          builder.createCuboid(vm::bbox3d{{-32, -32, -32}, {32, 32, 32}}, "material")
          | kdl::value()));
      selectNodes(map, {brushNode});

      auto& vertexHandles = map.nodeHandles();
      vertexHandles.addHandles<VertexHandle>(*brushNode);
      vertexHandles.selectHandles<VertexHandle>(std::vector<VertexHandle>{
        {{-32, -32, 32}},
        {{-32, 32, 32}},
        {{32, -32, 32}},
        {{32, 32, 32}},
      });

      rotateSelection(map, {0, 0, 0}, {0, 0, 1}, vm::to_radians(45.0));

      const auto e = vm::constants<double>::almost_zero();
      const auto x = 45.254833995939407;

      CHECK(brushNode->brush().hasVertex({-x, 0, +32}, e));
      CHECK(brushNode->brush().hasVertex({+x, 0, +32}, e));
      CHECK(brushNode->brush().hasVertex({0, -x, +32}, e));
      CHECK(brushNode->brush().hasVertex({0, +x, +32}, e));

      CHECK(brushNode->brush().hasVertex({-32, -32, -32}, e));
      CHECK(brushNode->brush().hasVertex({-32, +32, -32}, e));
      CHECK(brushNode->brush().hasVertex({+32, -32, -32}, e));
      CHECK(brushNode->brush().hasVertex({+32, +32, -32}, e));
    }

    SECTION("Rotating a group containing a brush entity")
    {
      // https://github.com/TrenchBroom/TrenchBroom/issues/1754

      auto* brushNode1 = addNode(map, parentForNodes(map), createBrushNode(map));

      auto* entityNode =
        addNode(map, parentForNodes(map), std::make_unique<EntityNode>(Entity{}));
      reparentNodes(map, {{entityNode, {brushNode1}}});

      selectNodes(map, {brushNode1});

      auto* groupNode = groupSelectedNodes(map, "test");
      CHECK(groupNode->selected());

      CHECK(!entityNode->entity().hasProperty("origin"));
      CHECK(rotateSelection(map, vm::vec3d{0, 0, 0}, vm::vec3d{0, 0, 1}, 10));
      CHECK(!entityNode->entity().hasProperty("origin"));

      map.undoCommand();

      CHECK(!entityNode->entity().hasProperty("origin"));
    }

    SECTION("Undoing a rotation removes angle key")
    {

      auto* entityNode = addNode(
        map,
        parentForNodes(map),
        std::make_unique<EntityNode>(Entity{{
          {EntityPropertyKeys::Classname, "test"},
        }}));
      CHECK(!entityNode->entity().hasProperty("angle"));

      selectNodes(map, {entityNode});
      rotateSelection(map, vm::vec3d{0, 0, 0}, vm::vec3d{0, 0, 1}, vm::to_radians(15.0));
      CHECK(entityNode->entity().hasProperty("angle"));
      CHECK(*entityNode->entity().property("angle") == "15");

      map.undoCommand();
      CHECK(!entityNode->entity().hasProperty("angle"));
    }
  }

  SECTION("scaleSelection")
  {
    auto& map = fixture.create();
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

    const auto initialBBox = vm::bbox3d{{-100, -100, -100}, {100, 100, 100}};
    const auto doubleBBox = vm::bbox3d{2.0 * initialBBox.min, 2.0 * initialBBox.max};
    const auto invalidBBox = vm::bbox3d{{0, -100, -100}, {0, 100, 100}};


    auto* brushNode = addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(
        builder.createCuboid(initialBBox, "material") | kdl::value()));
    selectNodes(map, {brushNode});

    REQUIRE(brushNode->logicalBounds().size() == vm::vec3d{200, 200, 200});
    REQUIRE(
      brushNode->brush().face(*brushNode->brush().findFace(vm::vec3d{0, 0, 1})).boundary()
      == vm::plane3d{100, vm::vec3d{0, 0, 1}});

    SECTION("single brush")
    {
      // attempting an invalid scale has no effect
      CHECK(!scaleSelection(map, initialBBox, invalidBBox));
      CHECK(brushNode->logicalBounds().size() == vm::vec3d{200, 200, 200});
      CHECK(
        brushNode->brush()
          .face(*brushNode->brush().findFace(vm::vec3d{0, 0, 1}))
          .boundary()
        == vm::plane3d{100, vm::vec3d{0, 0, 1}});

      CHECK(scaleSelection(map, initialBBox, doubleBBox));
      CHECK(brushNode->logicalBounds().size() == vm::vec3d{400, 400, 400});
      CHECK(
        brushNode->brush()
          .face(*brushNode->brush().findFace(vm::vec3d{0, 0, 1}))
          .boundary()
        == vm::plane3d{200, vm::vec3d{0, 0, 1}});
    }

    SECTION("in group")
    {
      [[maybe_unused]] auto* group = groupSelectedNodes(map, "my group");

      // attempting an invalid scale has no effect
      CHECK(!scaleSelection(map, initialBBox, invalidBBox));
      CHECK(brushNode->logicalBounds().size() == vm::vec3d{200, 200, 200});

      CHECK(scaleSelection(map, initialBBox, doubleBBox));
      CHECK(brushNode->logicalBounds().size() == vm::vec3d{400, 400, 400});
    }

    SECTION("with off center origin")
    {
      const auto origin = vm::vec3d{50, 0, 0};
      CHECK(scaleSelection(map, origin, vm::vec3d{2, 1, 1}));
      CHECK(
        brushNode->logicalBounds() == vm::bbox3d{{-250, -100, -100}, {150, 100, 100}});
    }
  }

  SECTION("shearSelection")
  {
    auto& map = fixture.create();
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

    SECTION("cube")
    {
      const auto initialBBox = vm::bbox3d{{100, 100, 100}, {200, 200, 200}};


      auto* brushNode = addNode(
        map,
        parentForNodes(map),
        std::make_unique<BrushNode>(
          builder.createCuboid(initialBBox, "material") | kdl::value()));
      selectNodes(map, {brushNode});

      CHECK_THAT(
        brushNode->brush().vertexPositions(),
        UnorderedEquals(std::vector<vm::vec3d>{
          // bottom face
          {100, 100, 100},
          {200, 100, 100},
          {200, 200, 100},
          {100, 200, 100},
          // top face
          {100, 100, 200},
          {200, 100, 200},
          {200, 200, 200},
          {100, 200, 200},
        }));

      // Shear the -Y face by (50, 0, 0). That means the verts with Y=100 will get
      // sheared.
      CHECK(shearSelection(map, initialBBox, vm::vec3d{0, -1, 0}, vm::vec3d{50, 0, 0}));

      CHECK_THAT(
        brushNode->brush().vertexPositions(),
        UnorderedEquals(std::vector<vm::vec3d>{
          // bottom face
          {150, 100, 100},
          {250, 100, 100},
          {200, 200, 100},
          {100, 200, 100},
          // top face
          {150, 100, 200},
          {250, 100, 200},
          {200, 200, 200},
          {100, 200, 200},
        }));
    }

    SECTION("pillar")
    {
      const auto initialBBox = vm::bbox3d{{0, 0, 0}, {100, 100, 400}};


      auto* brushNode = addNode(
        map,
        parentForNodes(map),
        std::make_unique<BrushNode>(
          builder.createCuboid(initialBBox, "material") | kdl::value()));
      selectNodes(map, {brushNode});

      CHECK_THAT(
        brushNode->brush().vertexPositions(),
        UnorderedEquals(std::vector<vm::vec3d>{
          // bottom face
          {0, 0, 0},
          {100, 0, 0},
          {100, 100, 0},
          {0, 100, 0},
          // top face
          {0, 0, 400},
          {100, 0, 400},
          {100, 100, 400},
          {0, 100, 400},
        }));

      // Shear the +Z face by (50, 0, 0). That means the verts with Z=400 will get
      // sheared.
      CHECK(shearSelection(map, initialBBox, vm::vec3d{0, 0, 1}, vm::vec3d{50, 0, 0}));

      CHECK_THAT(
        brushNode->brush().vertexPositions(),
        UnorderedEquals(std::vector<vm::vec3d>{
          // bottom face
          {0, 0, 0},
          {100, 0, 0},
          {100, 100, 0},
          {0, 100, 0},
          // top face
          {50, 0, 400},
          {150, 0, 400},
          {150, 100, 400},
          {50, 100, 400},
        }));
    }
  }

  SECTION("flipSelection")
  {
    auto& map = fixture.create();
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

    auto brushNode1Ptr = std::make_unique<BrushNode>(
      builder.createCuboid(vm::bbox3d{{0, 0, 0}, {30, 31, 31}}, "material")
      | kdl::value());
    auto* brushNode1 = brushNode1Ptr.get();
    auto brushNode2Ptr = std::make_unique<BrushNode>(
      builder.createCuboid(vm::bbox3d{{30, 0, 0}, {31, 31, 31}}, "material")
      | kdl::value());
    auto* brushNode2 = brushNode2Ptr.get();

    CHECK(checkBrushIntegral(brushNode1));
    CHECK(checkBrushIntegral(brushNode2));

    addNode(map, parentForNodes(map), std::move(brushNode1Ptr));
    addNode(map, parentForNodes(map), std::move(brushNode2Ptr));

    selectNodes(map, {brushNode1, brushNode2});

    const auto boundsCenter = map.selectionBounds()->center();
    CHECK(boundsCenter == vm::approx{vm::vec3d{15.5, 15.5, 15.5}});

    flipSelection(map, boundsCenter, vm::axis::x);

    CHECK(checkBrushIntegral(brushNode1));
    CHECK(checkBrushIntegral(brushNode2));

    CHECK(brushNode1->logicalBounds() == vm::bbox3d{{1, 0, 0}, {31, 31, 31}});
    CHECK(brushNode2->logicalBounds() == vm::bbox3d{{0, 0, 0}, {1, 31, 31}});
  }

  SECTION("transformationBounds")
  {
    auto& map = fixture.create();
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

    // a pyramid stump
    auto* brushNode = addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(
        builder.createBrush(
          std::vector<vm::vec3d>{
            {-32, -32, -32},
            {-32, 32, -32},
            {32, -32, -32},
            {32, 32, -32},
            {-16, -16, 32},
            {-16, 16, 32},
            {16, -16, 32},
            {16, 16, 32},
          },
          "material")
        | kdl::value()));

    SECTION("nothing selected")
    {
      CHECK(transformationBounds(map) == std::nullopt);
    }

    SECTION("no vertices selected")
    {
      selectNodes(map, {brushNode});

      CHECK(transformationBounds(map) == vm::bbox3d{{-32, -32, -32}, {32, 32, 32}});
    }

    SECTION("vertices selected")
    {
      selectNodes(map, {brushNode});
      map.nodeHandles().addHandles<VertexHandle>(*brushNode);

      using T = std::tuple<std::vector<VertexHandle>, vm::bbox3d>;

      // along the axes where the vertices have no extent, the bounds extend to the
      // farther side of the selection bounds
      const auto [verticesToSelect, expectedBounds] = GENERATE(values<T>({
        {
          {{{-32, -32, -32}}, {{16, 16, 32}}},
          {{-32, -32, -32}, {16, 16, 32}},
        },
        {
          {{{-16, -16, 32}}, {{-16, 16, 32}}, {{16, -16, 32}}, {{16, 16, 32}}},
          {{-16, -16, -32}, {16, 16, 32}},
        },
        {
          {{{16, -16, 32}}, {{16, 16, 32}}},
          {{-32, -16, -32}, {16, 16, 32}},
        },
        {
          {{{16, 16, 32}}},
          {{-32, -32, -32}, {16, 16, 32}},
        },
        {
          {{{-16, -16, 32}}},
          {{-16, -16, -32}, {32, 32, 32}},
        },
      }));

      CAPTURE(VertexHandle::getPositions(verticesToSelect));

      map.nodeHandles().selectHandles<VertexHandle>(verticesToSelect);

      CHECK(transformationBounds(map) == expectedBounds);
    }

    SECTION("vertices of one of several selected brushes selected")
    {
      auto* otherBrushNode = addNode(
        map,
        parentForNodes(map),
        std::make_unique<BrushNode>(
          builder.createCuboid(vm::bbox3d{{64, 64, 64}, {128, 128, 128}}, "material")
          | kdl::value()));

      selectNodes(map, {brushNode, otherBrushNode});
      map.nodeHandles().addHandles<VertexHandle>(*brushNode);
      map.nodeHandles().addHandles<VertexHandle>(*otherBrushNode);

      map.nodeHandles().selectHandles<VertexHandle>(std::vector<VertexHandle>{
        {{-16, -16, 32}},
        {{-16, 16, 32}},
        {{16, -16, 32}},
        {{16, 16, 32}},
      });

      // the other brush contains none of the selected vertices, so the bounds don't
      // extend to it
      CHECK(transformationBounds(map) == vm::bbox3d{{-16, -16, -32}, {16, 16, 32}});
    }
  }

  SECTION("transformVertices")
  {
    auto& map = fixture.create();
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};


    auto* brushNode = addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(
        builder.createCuboid(vm::bbox3d{{-32, -32, -32}, {32, 32, 32}}, "material")
        | kdl::value()));
    selectNodes(map, {brushNode});

    SECTION("no vertex gets deleted")
    {
      REQUIRE(
        transformVertices(
          map,
          {
            {-32, -32, 32},
            {-32, 32, 32},
            {32, -32, 32},
            {32, 32, 32},
          },
          vm::translation_matrix(vm::vec3d{0, 0, 32}))
        == TransformVerticesResult{true, true});

      CHECK(brushNode->brush().hasVertex({-32, -32, 64}));
      CHECK(brushNode->brush().hasVertex({-32, 32, 64}));
      CHECK(brushNode->brush().hasVertex({32, -32, 64}));
      CHECK(brushNode->brush().hasVertex({32, 32, 64}));

      CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
      CHECK(brushNode->brush().hasVertex({32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({32, 32, -32}));

      SECTION("Undo and redo")
      {
        map.undoCommand();

        CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
        CHECK(brushNode->brush().hasVertex({-32, 32, 32}));
        CHECK(brushNode->brush().hasVertex({32, -32, 32}));
        CHECK(brushNode->brush().hasVertex({32, 32, 32}));
        CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
        CHECK(brushNode->brush().hasVertex({32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({32, 32, -32}));

        map.redoCommand();

        CHECK(brushNode->brush().hasVertex({-32, -32, 64}));
        CHECK(brushNode->brush().hasVertex({-32, 32, 64}));
        CHECK(brushNode->brush().hasVertex({32, -32, 64}));
        CHECK(brushNode->brush().hasVertex({32, 32, 64}));
        CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
        CHECK(brushNode->brush().hasVertex({32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({32, 32, -32}));
      }
    }

    SECTION("all vertices get deleted")
    {
      REQUIRE(
        transformVertices(
          map, {{32, 32, 32}}, vm::translation_matrix(vm::vec3d{-32, -32, -32}))
        == TransformVerticesResult{true, false});

      REQUIRE(brushNode->brush().vertexCount() == 7);
      CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, 32}));
      CHECK(brushNode->brush().hasVertex({32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
      CHECK(brushNode->brush().hasVertex({32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({32, 32, -32}));
    }
  }

  SECTION("transformEdges")
  {
    auto& map = fixture.create();
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};


    auto* brushNode = addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(
        builder.createCuboid(vm::bbox3d{{-32, -32, -32}, {32, 32, 32}}, "material")
        | kdl::value()));
    selectNodes(map, {brushNode});

    SECTION("Edge transform is valid")
    {
      REQUIRE(transformEdges(
        map,
        {{{32, -32, 32}, {32, 32, 32}}},
        vm::translation_matrix(vm::vec3d{0, 0, 32})));

      CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, 32}));
      CHECK(brushNode->brush().hasVertex({32, -32, 64}));
      CHECK(brushNode->brush().hasVertex({32, 32, 64}));
      CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
      CHECK(brushNode->brush().hasVertex({32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({32, 32, -32}));

      SECTION("undo and redo")
      {
        map.undoCommand();

        CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
        CHECK(brushNode->brush().hasVertex({-32, 32, 32}));
        CHECK(brushNode->brush().hasVertex({32, -32, 32}));
        CHECK(brushNode->brush().hasVertex({32, 32, 32}));
        CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
        CHECK(brushNode->brush().hasVertex({32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({32, 32, -32}));

        map.redoCommand();

        CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
        CHECK(brushNode->brush().hasVertex({-32, 32, 32}));
        CHECK(brushNode->brush().hasVertex({32, -32, 64}));
        CHECK(brushNode->brush().hasVertex({32, 32, 64}));
        CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
        CHECK(brushNode->brush().hasVertex({32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({32, 32, -32}));
      }
    }

    SECTION("Edge transform is invalid")
    {
      REQUIRE(!transformEdges(
        map,
        {{{32, -32, 32}, {32, 32, 32}}},
        vm::translation_matrix(vm::vec3d{-32, 0, -32})));

      CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, 32}));
      CHECK(brushNode->brush().hasVertex({32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({32, 32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
      CHECK(brushNode->brush().hasVertex({32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({32, 32, -32}));
    }

    SECTION("Edge not found")
    {
      REQUIRE(transformEdges(
        map, {{{1, 2, 3}, {4, 5, 6}}}, vm::translation_matrix(vm::vec3d{-32, 0, -32})));

      CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, 32}));
      CHECK(brushNode->brush().hasVertex({32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({32, 32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
      CHECK(brushNode->brush().hasVertex({32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({32, 32, -32}));
    }
  }

  SECTION("transformFaces")
  {
    auto& map = fixture.create();
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};


    auto* brushNode = addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(
        builder.createCuboid(vm::bbox3d{{-32, -32, -32}, {32, 32, 32}}, "material")
        | kdl::value()));
    selectNodes(map, {brushNode});

    SECTION("Face transform is valid")
    {
      REQUIRE(transformFaces(
        map,
        {{
          {-32, -32, 32},
          {32, -32, 32},
          {32, 32, 32},
          {-32, 32, 32},
        }},
        vm::translation_matrix(vm::vec3d{0, 0, 32})));

      CHECK(brushNode->brush().hasVertex({-32, -32, 64}));
      CHECK(brushNode->brush().hasVertex({-32, 32, 64}));
      CHECK(brushNode->brush().hasVertex({32, -32, 64}));
      CHECK(brushNode->brush().hasVertex({32, 32, 64}));
      CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
      CHECK(brushNode->brush().hasVertex({32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({32, 32, -32}));

      SECTION("undo and redo")
      {
        map.undoCommand();

        CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
        CHECK(brushNode->brush().hasVertex({-32, 32, 32}));
        CHECK(brushNode->brush().hasVertex({32, -32, 32}));
        CHECK(brushNode->brush().hasVertex({32, 32, 32}));
        CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
        CHECK(brushNode->brush().hasVertex({32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({32, 32, -32}));

        map.redoCommand();

        CHECK(brushNode->brush().hasVertex({-32, -32, 64}));
        CHECK(brushNode->brush().hasVertex({-32, 32, 64}));
        CHECK(brushNode->brush().hasVertex({32, -32, 64}));
        CHECK(brushNode->brush().hasVertex({32, 32, 64}));
        CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
        CHECK(brushNode->brush().hasVertex({32, -32, -32}));
        CHECK(brushNode->brush().hasVertex({32, 32, -32}));
      }
    }

    SECTION("Face transform is invalid")
    {
      REQUIRE(!transformFaces(
        map,
        {{
          {-32, -32, 32},
          {32, -32, 32},
          {32, 32, 32},
          {-32, 32, 32},
        }},
        vm::translation_matrix(vm::vec3d{0, 0, -128})));

      CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, 32}));
      CHECK(brushNode->brush().hasVertex({32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({32, 32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
      CHECK(brushNode->brush().hasVertex({32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({32, 32, -32}));
    }

    SECTION("Face not found")
    {
      REQUIRE(transformFaces(
        map,
        {{{1, 2, 3}, {4, 5, 6}, {7, 8, 9}}},
        vm::translation_matrix(vm::vec3d{-32, 0, -32})));

      CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, 32}));
      CHECK(brushNode->brush().hasVertex({32, -32, 32}));
      CHECK(brushNode->brush().hasVertex({32, 32, 32}));
      CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
      CHECK(brushNode->brush().hasVertex({32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({32, 32, -32}));
    }
  }

  SECTION("addVertex")
  {
    auto& map = fixture.create();
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};


    auto* brushNode = addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(
        builder.createCuboid(vm::bbox3d{{-32, -32, -32}, {32, 32, 32}}, "material")
        | kdl::value()));
    selectNodes(map, {brushNode});

    SECTION("Vertex can be added")
    {
      REQUIRE(addVertex(map, {0, 0, 64}));

      CHECK(brushNode->brush().vertexCount() == 9);
      CHECK(brushNode->brush().hasVertex({0, 0, 64}));

      SECTION("Undo and redo")
      {
        map.undoCommand();

        CHECK(brushNode->brush().vertexCount() == 8);
        CHECK(!brushNode->brush().hasVertex({0, 0, 64}));

        map.redoCommand();

        CHECK(brushNode->brush().vertexCount() == 9);
        CHECK(brushNode->brush().hasVertex({0, 0, 64}));
      }
    }

    SECTION("Vertex cannot be added")
    {
      REQUIRE(!addVertex(map, {0, 0, 0}));

      CHECK(brushNode->brush().vertexCount() == 8);
    }
  }

  SECTION("removeVertices")
  {
    auto& map = fixture.create();
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};


    auto* brushNode = addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(
        builder.createCuboid(vm::bbox3d{{-32, -32, -32}, {32, 32, 32}}, "material")
        | kdl::value()));
    selectNodes(map, {brushNode});

    SECTION("Remove single vertex")
    {
      REQUIRE(removeVertices(map, "Remove vertex", {{32, 32, 32}}));

      CHECK(brushNode->brush().vertexCount() == 7);
      CHECK(!brushNode->brush().hasVertex({32, 32, 32}));

      SECTION("Undo and redo")
      {
        map.undoCommand();

        CHECK(brushNode->brush().vertexCount() == 8);
        CHECK(brushNode->brush().hasVertex({32, 32, 32}));

        map.redoCommand();

        CHECK(brushNode->brush().vertexCount() == 7);
        CHECK(!brushNode->brush().hasVertex({32, 32, 32}));
      }
    }

    SECTION("Remove multiple vertices")
    {
      REQUIRE(removeVertices(
        map,
        "Remove vertex",
        {
          {32, 32, 32},
          {32, -32, 32},
          {-32, 32, 32},
        }));

      CHECK(brushNode->brush().vertexCount() == 5);
      CHECK(brushNode->brush().hasVertex({32, 32, -32}));
      CHECK(brushNode->brush().hasVertex({32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, -32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, 32, -32}));
      CHECK(brushNode->brush().hasVertex({-32, -32, 32}));
    }

    SECTION("Vertices cannot be removed")
    {
      REQUIRE(!removeVertices(
        map,
        "Remove vertex",
        {
          {32, 32, 32},
          {32, -32, 32},
          {-32, 32, 32},
          {-32, -32, 32},
        }));

      CHECK(brushNode->brush().vertexCount() == 8);
    }
  }

  SECTION("snapVertices")
  {
    auto& map = fixture.create();

    SECTION("Don't crash when snapping vertices")
    {
      // see https://github.com/TrenchBroom/TrenchBroom/issues/2244
      selectAllNodes(map);
      removeSelectedNodes(map);

      const auto brush = R"(
// Game: Quake
// Format: Standard
// entity 0
{
"classname" "worldspawn"
// brush 0
{
( -96 -0 116 ) ( -96 -64 116 ) ( -96 -64 172 ) karch1 -0 -0 -0 1 1
( -96 -0 172 ) ( -96 -64 172 ) ( -116 -64 144 ) karch1 -84 176 -0 1 1
( -116 -64 144 ) ( -96 -64 116 ) ( -96 -0 116 ) karch_sup6 2 -64 -0 1 1
( -96 -0 116 ) ( -96 -0 172 ) ( -116 -0 144 ) karch1 -0 -0 -0 1 1
( -96 -64 172 ) ( -96 -64 116 ) ( -116 -64 144 ) karch1 -0 -0 -0 1 1
}
})";
      paste(map, brush);
      selectAllNodes(map);

      CHECK(map.selection().brushes.size() == 1u);
      CHECK_NOTHROW(snapVertices(map, map.grid().actualSize()));
    }

    SECTION("Linked groups")
    {
      // https://github.com/TrenchBroom/TrenchBroom/issues/3768

      auto* brushNode = addNode(map, parentForNodes(map), createBrushNode(map));
      selectNodes(map, {brushNode});

      auto* groupNode = groupSelectedNodes(map, "test");
      REQUIRE(groupNode != nullptr);

      auto* linkedGroupNode = createLinkedDuplicate(map);
      REQUIRE(linkedGroupNode != nullptr);

      deselectAll(map);

      SECTION("Can't snap to grid with both groups selected")
      {
        selectNodes(map, {groupNode, linkedGroupNode});

        CHECK(
          transformSelection(map, "", vm::translation_matrix(vm::vec3d{0.5, 0.5, 0})));

        // This could generate conflicts, because what snaps one group could misalign
        // another group in the link set. So, just reject the change.
        CHECK(!snapVertices(map, 16));
      }
    }
  }

  SECTION("csgConvexMerge")
  {
    SECTION("Merge two brushes")
    {
      auto& map = fixture.create();
      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

      auto* entityNode =
        addNode(map, parentForNodes(map), std::make_unique<EntityNode>(Entity{}));

      auto* brushNode1 = addNode(
        map,
        *entityNode,
        std::make_unique<BrushNode>(
          builder.createCuboid(vm::bbox3d{{0, 0, 0}, {32, 64, 64}}, "material")
          | kdl::value()));
      auto* brushNode2 = addNode(
        map,
        parentForNodes(map),
        std::make_unique<BrushNode>(
          builder.createCuboid(vm::bbox3d{{32, 0, 0}, {64, 64, 64}}, "material")
          | kdl::value()));
      CHECK(entityNode->children().size() == 1u);

      selectNodes(map, {brushNode1, brushNode2});
      CHECK(csgConvexMerge(map));
      REQUIRE(entityNode->children().size() == 1u);

      auto* brushNode3 = entityNode->children().front();
      CHECK(brushNode3->logicalBounds() == vm::bbox3d{{0, 0, 0}, {64, 64, 64}});
    }

    SECTION("Merge two faces")
    {
      auto& map = fixture.create();
      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

      auto* entityNode =
        addNode(map, parentForNodes(map), std::make_unique<EntityNode>(Entity{}));

      auto* brushNode1 = addNode(
        map,
        *entityNode,
        std::make_unique<BrushNode>(
          builder.createCuboid(vm::bbox3d{{0, 0, 0}, {32, 64, 64}}, "material")
          | kdl::value()));
      auto* brushNode2 = addNode(
        map,
        parentForNodes(map),
        std::make_unique<BrushNode>(
          builder.createCuboid(vm::bbox3d{{32, 0, 0}, {64, 64, 64}}, "material")
          | kdl::value()));
      REQUIRE(entityNode->children().size() == 1u);

      const auto oFace1Index = brushNode1->brush().findFace(vm::vec3d{-1, 0, 0});
      const auto oFace2Index = brushNode2->brush().findFace(vm::vec3d{+1, 0, 0});

      REQUIRE(oFace1Index);
      REQUIRE(oFace2Index);

      selectBrushFaces(map, {{*brushNode1, *oFace1Index}, {*brushNode2, *oFace2Index}});
      CHECK(csgConvexMerge(map));

      // added to the parent of the first brush, original brush is not deleted
      REQUIRE(entityNode->children().size() == 2u);

      auto* brushNode3 = entityNode->children().back();

      // check our assumption about the order of the entities' children
      REQUIRE(brushNode3 != brushNode1);
      REQUIRE(brushNode3 != brushNode2);

      const auto face1Verts = brushNode1->brush().face(*oFace1Index).vertexPositions();
      const auto face2Verts = brushNode2->brush().face(*oFace2Index).vertexPositions();

      const auto bounds =
        vm::merge(*vm::bbox3d::build(face1Verts), *vm::bbox3d::build(face2Verts));

      CHECK(brushNode3->logicalBounds() == bounds);
    }

    SECTION("Merged faces keep the points of the faces whose planes they lie on")
    {
      auto& map = fixture.create();
      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

      auto* entityNode =
        addNode(map, parentForNodes(map), std::make_unique<EntityNode>(Entity{}));

      auto* brushNode1 = addNode(
        map,
        *entityNode,
        std::make_unique<BrushNode>(
          builder.createCuboid(vm::bbox3d{{0, 0, 0}, {32, 64, 64}}, "material")
          | kdl::value()));
      auto* brushNode2 = addNode(
        map,
        *entityNode,
        std::make_unique<BrushNode>(
          builder.createCuboid(vm::bbox3d{{32, 0, 0}, {64, 64, 64}}, "material")
          | kdl::value()));

      const auto brush1 = brushNode1->brush();
      const auto brush2 = brushNode2->brush();

      SECTION("Merging brushes")
      {
        selectNodes(map, {brushNode1, brushNode2});
      }

      SECTION("Merging faces")
      {
        selectBrushFaces(
          map,
          {{*brushNode1, *brush1.findFace(vm::vec3d{-1, 0, 0})},
           {*brushNode2, *brush2.findFace(vm::vec3d{+1, 0, 0})}});
      }

      REQUIRE(csgConvexMerge(map));
      REQUIRE(map.selection().brushes.size() == 1u);

      const auto& merged = map.selection().brushes.front()->brush();
      REQUIRE(merged.faceCount() == 6u);

      for (const auto& face : merged.faces())
      {
        CAPTURE(face.boundary());

        if (const auto faceIndex1 = brush1.findFace(face.boundary()))
        {
          CHECK(face.points() == brush1.face(*faceIndex1).points());
        }
        else
        {
          const auto faceIndex2 = brush2.findFace(face.boundary());
          REQUIRE(faceIndex2);
          CHECK(face.points() == brush2.face(*faceIndex2).points());
        }
      }
    }

    SECTION("Texture alignment")
    {
      auto& map = fixture.create({.mapFormat = MapFormat::Valve});
      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

      auto* entityNode =
        addNode(map, parentForNodes(map), std::make_unique<EntityNode>(Entity{}));

      const auto texAlignmentSnapshot =
        UvCoordSystemSnapshot{vm::vec3d{1, 0, 0}, vm::vec3d{0, 1, 0}};

      auto brush1 = builder.createCuboid(vm::bbox3d{{0, 0, 0}, {32, 64, 64}}, "material")
                    | kdl::value();
      brush1.face(*brush1.findFace(vm::vec3d{0, 0, 1}))
        .restoreUvCoordSystemSnapshot(texAlignmentSnapshot);

      auto brush2 = builder.createCuboid(vm::bbox3d{{32, 0, 0}, {64, 64, 64}}, "material")
                    | kdl::value();
      brush2.face(*brush2.findFace(vm::vec3d{0, 0, 1}))
        .restoreUvCoordSystemSnapshot(texAlignmentSnapshot);


      auto* brushNode1 =
        addNode(map, *entityNode, std::make_unique<BrushNode>(std::move(brush1)));
      auto* brushNode2 =
        addNode(map, *entityNode, std::make_unique<BrushNode>(std::move(brush2)));
      CHECK(entityNode->children().size() == 2u);

      selectNodes(map, {brushNode1, brushNode2});
      CHECK(csgConvexMerge(map));
      CHECK(entityNode->children().size() == 1u);

      auto* brushNode3 = static_cast<BrushNode*>(entityNode->children()[0]);
      const auto& brush3 = brushNode3->brush();

      const auto& top = brush3.face(*brush3.findFace(vm::vec3d{0, 0, 1}));
      CHECK(top.uAxis() == vm::vec3d{1, 0, 0});
      CHECK(top.vAxis() == vm::vec3d{0, 1, 0});
    }

    SECTION("Regression tests")
    {
      // A merge of these brushes previously crashed due to floating point imprecision
      // when computing the convex hull of their combined vertices.
      auto& map = fixture.load(
        "test/mdl/Map/csgConvexMergeCrash.map",
        {.mapFormat = MapFormat::Valve, .worldBounds = vm::bbox3d{32768.0}});

      REQUIRE(map.editorContext().currentLayer()->childCount() == 119);

      selectAllNodes(map);
      CHECK(csgConvexMerge(map));

      REQUIRE(map.editorContext().currentLayer()->childCount() == 1);
      auto* result =
        dynamic_cast<BrushNode*>(map.editorContext().currentLayer()->children()[0]);
      REQUIRE(result);
      CHECK(result->brush().fullySpecified());
    }
  }

  SECTION("csgSubtract")
  {
    SECTION("Subtract multiple brushes")
    {
      auto& map = fixture.create();
      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

      auto* entityNode =
        addNode(map, parentForNodes(map), std::make_unique<EntityNode>(Entity{}));

      auto subtrahendNode1Ptr = std::make_unique<BrushNode>(
        builder.createCuboid(
          vm::bbox3d{vm::vec3d{0, 0, 0}, vm::vec3d{32, 32, 64}}, "material")
        | kdl::value());
      auto* subtrahendNode1 = subtrahendNode1Ptr.get();
      auto subtrahendNode2Ptr = std::make_unique<BrushNode>(
        builder.createCuboid(
          vm::bbox3d{vm::vec3d{32, 32, 0}, vm::vec3d{64, 64, 64}}, "material")
        | kdl::value());
      auto* subtrahendNode2 = subtrahendNode2Ptr.get();

      addNodes(
        map,
        *entityNode,
        kdl::vec_from<std::unique_ptr<Node>>(
          std::make_unique<BrushNode>(
            builder.createCuboid(
              vm::bbox3d{vm::vec3d{0, 0, 0}, vm::vec3d{64, 64, 64}}, "material")
            | kdl::value()),
          std::move(subtrahendNode1Ptr),
          std::move(subtrahendNode2Ptr)));
      CHECK(entityNode->children().size() == 3u);

      // we want to compute minuend - {subtrahendNode1, subtrahendNode2}
      selectNodes(map, {subtrahendNode1, subtrahendNode2});
      CHECK(csgSubtract(map));
      CHECK(entityNode->children().size() == 2u);

      auto* remainderNode1 = dynamic_cast<BrushNode*>(entityNode->children()[0]);
      auto* remainderNode2 = dynamic_cast<BrushNode*>(entityNode->children()[1]);
      CHECK(remainderNode1 != nullptr);
      CHECK(remainderNode2 != nullptr);

      const auto expectedBBox1 = vm::bbox3d{vm::vec3d{0, 32, 0}, vm::vec3d{32, 64, 64}};
      const auto expectedBBox2 = vm::bbox3d{vm::vec3d{32, 0, 0}, vm::vec3d{64, 32, 64}};

      if (remainderNode1->logicalBounds() != expectedBBox1)
      {
        std::swap(remainderNode1, remainderNode2);
      }

      CHECK(remainderNode1->logicalBounds() == expectedBBox1);
      CHECK(remainderNode2->logicalBounds() == expectedBBox2);
    }

    SECTION("Undo restores selection")
    {
      auto& map = fixture.create();
      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

      auto* entityNode =
        addNode(map, parentForNodes(map), std::make_unique<EntityNode>(Entity{}));

      auto* subtrahend1 = addNode(
        map,
        *entityNode,
        std::make_unique<BrushNode>(
          builder.createCuboid(
            vm::bbox3d{vm::vec3d{0, 0, 0}, vm::vec3d{64, 64, 64}}, "material")
          | kdl::value()));

      selectNodes(map, {subtrahend1});
      CHECK(csgSubtract(map));
      CHECK(entityNode->children().size() == 0u);
      CHECK(!map.selection().hasNodes());

      // check that the selection is restored after undo
      map.undoCommand();

      CHECK(map.selection().hasOnlyBrushes());
      CHECK_THAT(map.selection().brushes, Equals(std::vector<BrushNode*>{subtrahend1}));
    }

    SECTION("Texture alignment")
    {
      auto& map = fixture.create({.mapFormat = MapFormat::Valve});

      const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

      auto* entityNode =
        addNode(map, parentForNodes(map), std::make_unique<EntityNode>(Entity{}));

      const auto texAlignmentSnapshot =
        UvCoordSystemSnapshot{vm::vec3d{1, 0, 0}, vm::vec3d{0, 1, 0}};

      auto brush1 = builder.createCuboid(
                      vm::bbox3d{vm::vec3d{0, 0, 0}, vm::vec3d{64, 64, 64}}, "material")
                    | kdl::value();
      auto brush2 = builder.createCuboid(
                      vm::bbox3d{vm::vec3d{0, 0, 0}, vm::vec3d{64, 64, 32}}, "material")
                    | kdl::value();
      brush2.face(*brush2.findFace(vm::vec3d{0, 0, 1}))
        .restoreUvCoordSystemSnapshot(texAlignmentSnapshot);


      addNode(map, *entityNode, std::make_unique<BrushNode>(std::move(brush1)));
      auto* brushNode2 =
        addNode(map, *entityNode, std::make_unique<BrushNode>(std::move(brush2)));
      CHECK(entityNode->children().size() == 2u);

      // we want to compute brush1 - brush2
      selectNodes(map, {brushNode2});
      CHECK(csgSubtract(map));
      CHECK(entityNode->children().size() == 1u);

      auto* brushNode3 = static_cast<BrushNode*>(entityNode->children()[0]);
      const auto& brush3 = brushNode3->brush();

      CHECK(
        brushNode3->logicalBounds()
        == vm::bbox3d{vm::vec3d{0, 0, 32}, vm::vec3d{64, 64, 64}});

      // the material alignment from the top of brush2 should have transferred
      // to the bottom face of brush3
      const auto& top = brush3.face(*brush3.findFace(vm::vec3d{0, 0, -1}));
      CHECK(top.uAxis() == vm::vec3d{1, 0, 0});
      CHECK(top.vAxis() == vm::vec3d{0, 1, 0});
    }

    SECTION("Regression tests")
    {
      auto& map = fixture.load(
        "test/mdl/Map/csgSubtractFailure.map", {.mapFormat = MapFormat::Valve});

      REQUIRE(map.editorContext().currentLayer()->childCount() == 2);
      auto* subtrahendNode =
        dynamic_cast<BrushNode*>(map.editorContext().currentLayer()->children()[1]);
      REQUIRE(subtrahendNode);
      REQUIRE(subtrahendNode->brush().findFace("clip").has_value());

      // select the second object in the default layer (a clip brush) and subtract
      selectNodes(map, {subtrahendNode});
      CHECK(csgSubtract(map));

      REQUIRE(map.editorContext().currentLayer()->childCount() == 1);
      auto* result =
        dynamic_cast<BrushNode*>(map.editorContext().currentLayer()->children()[0]);

      CHECK_THAT(
        result->brush().vertexPositions(),
        UnorderedApproxVecMatches(
          std::vector<vm::vec3d>{
            {-2852, 372, 248},
            {-2854, 372, 256},
            {-2854, 364, 256},
            {-2852, 364, 248},
            {-2840, 372, 248},
            {-2843.2, 372, 256},
            {-2843.2, 364, 256},
            {-2840, 364, 248}},
          0.001));
    }
  }

  SECTION("csgHollow")
  {
    auto& map =
      fixture.load("test/mdl/Map/csgHollow.map", {.mapFormat = MapFormat::Valve});

    REQUIRE(map.editorContext().currentLayer()->childCount() == 2);
    REQUIRE(!map.modified());

    SECTION("A brush too small to be hollowed doesn't block the command")
    {
      selectAllNodes(map);
      CHECK(csgHollow(map));

      // One cube is too small to hollow, so it's left untouched.
      // The other is hollowed into 6 brushes.
      CHECK(map.editorContext().currentLayer()->childCount() == 7);
      CHECK(map.modified());
    }

    SECTION("If no brushes are hollowed, the transaction isn't committed")
    {
      auto* smallBrushNode = map.editorContext().currentLayer()->children()[0];
      selectNodes(map, {smallBrushNode});

      CHECK(!csgHollow(map));
      CHECK(map.editorContext().currentLayer()->childCount() == 2);
      CHECK(!map.modified());
    }
  }

  SECTION("extrudeBrushes")
  {
    auto& map = fixture.create();
    const auto builder = BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};

    auto brushNode1Ptr = std::make_unique<BrushNode>(
      builder.createCuboid(vm::bbox3d{{-64, -32, -32}, {0, 32, 32}}, "material")
      | kdl::value());
    auto* brushNode1 = brushNode1Ptr.get();

    auto brushNode2Ptr = std::make_unique<BrushNode>(
      builder.createCuboid(vm::bbox3d{{0, -32, -32}, {64, 32, 32}}, "material")
      | kdl::value());
    auto* brushNode2 = brushNode2Ptr.get();

    addNodes(
      map,
      parentForNodes(map),
      kdl::vec_from<std::unique_ptr<Node>>(
        std::move(brushNode1Ptr), std::move(brushNode2Ptr)));
    selectNodes(map, {brushNode1, brushNode2});

    SECTION("Extrude one brush")
    {
      REQUIRE(extrudeBrushes(
        map,
        {
          {
            {-64, -32, +32},
            {0, -32, +32},
            {0, +32, +32},
            {-64, +32, +32},
          },
        },
        {0, 0, 32}));

      CHECK(brushNode1->physicalBounds() == vm::bbox3d{{-64, -32, -32}, {0, +32, +64}});
      CHECK(brushNode2->physicalBounds() == vm::bbox3d{{0, -32, -32}, {+64, +32, +32}});

      SECTION("Undo and redo")
      {
        map.undoCommand();
        CHECK(brushNode1->physicalBounds() == vm::bbox3d{{-64, -32, -32}, {0, 32, 32}});
        CHECK(brushNode2->physicalBounds() == vm::bbox3d{{0, -32, -32}, {+64, +32, +32}});

        map.redoCommand();
        CHECK(brushNode1->physicalBounds() == vm::bbox3d{{-64, -32, -32}, {0, +32, +64}});
        CHECK(brushNode2->physicalBounds() == vm::bbox3d{{0, -32, -32}, {+64, +32, +32}});
      }
    }

    SECTION("Extrude two brushes")
    {
      REQUIRE(extrudeBrushes(
        map,
        {
          {
            {-64, -32, +32},
            {0, -32, +32},
            {0, +32, +32},
            {-64, +32, +32},
          },
          {
            {0, -32, +32},
            {+64, -32, +32},
            {+64, +32, +32},
            {0, +32, +32},
          },
        },
        {0, 0, 32}));

      CHECK(brushNode1->physicalBounds() == vm::bbox3d{{-64, -32, -32}, {0, +32, +64}});
      CHECK(brushNode2->physicalBounds() == vm::bbox3d{{0, -32, -32}, {+64, +32, +64}});
    }
  }
}

} // namespace tb::mdl
