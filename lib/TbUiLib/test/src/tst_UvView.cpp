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

// GCC 13 reports a false positive when moving the error out of a failed
// Result<gl::Texture>. It reports it in the included headers, so this must come before
// the includes.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

#include <QApplication>
#include <QShowEvent>

#include "gl/Material.h"
#include "gl/MaterialCollection.h"
#include "gl/ResourceManager.h"
#include "gl/TestGl.h"
#include "gl/TestUtils.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "mdl/AssetManager.h"
#include "mdl/BezierPatch.h"
#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/EditorContext.h"
#include "mdl/LayerNode.h" // IWYU pragma: keep
#include "mdl/Map.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Patches.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/PatchNode.h"
#include "mdl/WorldNode.h"
#include "ui/AppControllerFixture.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/InputEvent.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/PatchUvAdapter.h"
#include "ui/UvView.h"

#include "kd/ranges/to.h"
#include "kd/result.h"
#include "kd/vector_utils.h"

#include <memory>
#include <ranges>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

// The tests never really show the view because that requires OpenGL.
void sendShowEvent(QWidget& widget)
{
  auto event = QShowEvent{};
  QApplication::sendEvent(&widget, &event);
}

void drag(UvView& view, const vm::vec2f& start, const vm::vec2f& end)
{
  using Type = MouseEvent::Type;
  const auto button = MouseEvent::Button::Left;

  view.processEvent(MouseEvent{Type::Down, button, start.x(), start.y()});
  view.processEvent(MouseEvent{Type::DragStart, button, start.x(), start.y()});
  view.processEvent(MouseEvent{Type::Drag, button, end.x(), end.y()});
  view.processEvent(MouseEvent{Type::DragEnd, button, end.x(), end.y()});
  view.processEvent(MouseEvent{Type::Up, button, end.x(), end.y()});
}

} // namespace

TEST_CASE("UvView")
{
  auto appControllerFixture = AppControllerFixture{};
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();

  auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
  auto brush = builder.createCuboid(vm::bbox3d{256.0}, "material") | kdl::value();
  const auto topFaceIndex = *brush.findFace(vm::vec3d{0, 0, 1});

  auto* brushNode = mdl::addNode(
    map,
    *map.editorContext().currentLayer(),
    std::make_unique<mdl::BrushNode>(std::move(brush)));
  const auto faceHandle = mdl::BrushFaceHandle{*brushNode, topFaceIndex};

  auto view = UvView{
    appControllerFixture.appController(),
    document,
    std::make_unique<BrushFaceUvAdapter>()};

  SECTION("fits the zoom when it is shown if the target changed while it was hidden")
  {
    view.resize(320, 240);
    mdl::selectBrushFaces(map, {faceHandle});
    sendShowEvent(view);

    // the 512x512 face fits into the 240 points high view minus its margins of 24 points
    // at a zoom of 0.375, so 30 points are 80 units
    drag(view, {160, 120}, {190, 120});
    CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{-80, 0});
  }

  SECTION("keeps the zoom when it is shown again with the same target")
  {
    view.resize(320, 240);
    mdl::selectBrushFaces(map, {faceHandle});
    sendShowEvent(view);

    view.resize(640, 480);
    sendShowEvent(view);

    drag(view, {320, 240}, {350, 240});
    CHECK(faceHandle.face().uvAttributes().offset == vm::vec2f{-80, 0});
  }

  SECTION("patch")
  {
    // in texel coordinates, the control points are at 0, 64 and 128 along each axis
    // clang-format off
    auto* patchNode = mdl::addNode(map, *map.editorContext().currentLayer(), std::make_unique<mdl::PatchNode>(mdl::BezierPatch{3, 3, {
      {{0, 0, 0}, {0, 0}}, {{1, 0, 1}, {1, 0}}, {{2, 0, 0}, {2, 0}},
      {{0, 1, 1}, {0, 1}}, {{1, 1, 2}, {1, 1}}, {{2, 1, 1}, {2, 1}},
      {{0, 2, 0}, {0, 2}}, {{1, 2, 1}, {1, 2}}, {{2, 2, 0}, {2, 2}},
    }, "material"}));
    // clang-format on

    const auto uvCoords = [&]() {
      return patchNode->patch().controlPoints()
             | std::views::transform([](const auto& point) { return point.uvCoords; })
             | kdl::ranges::to<std::vector>();
    };
    const auto originalUvCoords = uvCoords();

    auto patchAdapter = std::make_unique<PatchUvAdapter>();
    const auto& adapter = *patchAdapter;
    auto patchView =
      UvView{appControllerFixture.appController(), document, std::move(patchAdapter)};

    // the patch fits into the 240 points high view minus its margins of 24 points at a
    // zoom of 1.5, so its corners are at 64, 24 and 256, 216
    patchView.resize(320, 240);
    mdl::selectNodes(map, {patchNode});
    sendShowEvent(patchView);

    SECTION("dragging a control point takes precedence over dragging the origin")
    {
      drag(patchView, {160, 120}, {184, 120});

      auto expectedUvCoords = originalUvCoords;
      expectedUvCoords[4] = {1.25, 1};
      CHECK(uvCoords() == expectedUvCoords);
      CHECK(adapter.selectedControlPoints() == kdl::flat_set<size_t>{4});
    }

    SECTION("dragging the patch moves all control points")
    {
      drag(patchView, {90, 50}, {114, 50});

      const auto expectedUvCoords =
        originalUvCoords
        | std::views::transform([](const auto& x) { return x + vm::vec2d{0.25, 0}; })
        | kdl::ranges::to<std::vector>();
      CHECK(uvCoords() == expectedUvCoords);
    }

    SECTION("dragging outside of the patch selects control points with a lasso")
    {
      drag(patchView, {40, 5}, {180, 60});

      CHECK(uvCoords() == originalUvCoords);
      CHECK(adapter.selectedControlPoints() == kdl::flat_set<size_t>{0, 1});
    }

    SECTION("fits the patch again when its texture is loaded")
    {
      auto textureResource = std::make_shared<gl::TextureResource>(
        []() -> Result<gl::Texture> { return gl::Texture{128, 64}; });
      map.resourceManager().addResource(textureResource);
      map.assetManager().materialManager().setMaterialCollections(
        kdl::vec_from(gl::MaterialCollection{
          kdl::vec_from(gl::Material{"wide_material", textureResource})}));
      mdl::setPatchMaterial(map, "wide_material");
      REQUIRE(patchNode->patch().material() != nullptr);

      auto gl = gl::TestGl{};
      gl::processResourcesSync(
        map.resourceManager(), gl::ProcessContext{gl, [](auto, auto) {}});
      REQUIRE(textureResource->isLoaded());

      // the patch has a size of 256x128 texels now, which fits at a zoom of 1
      drag(patchView, {160, 120}, {184, 120});

      auto expectedUvCoords = originalUvCoords;
      expectedUvCoords[4] = {1.1875, 1};
      CHECK(uvCoords() == expectedUvCoords);
    }
  }
}

} // namespace tb::ui

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
