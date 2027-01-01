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

#include <QApplication>
#include <QComboBox>
#include <QFileDialog>
#include <QTimer>

#include "TestEnvironment.h"
#include "base/Result.h"
#include "gl/GlManager.h"
#include "gl/Material.h"
#include "gl/MaterialCollection.h"
#include "gl/Resource.h"
#include "gl/ResourceManager.h"
#include "gl/TestGl.h"
#include "gl/TestUtils.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "mdl/AssetManager.h"
#include "mdl/BrushNode.h"
#include "mdl/Entity.h"
#include "mdl/EntityNode.h"
#include "mdl/EnvironmentConfig.h"
#include "mdl/GameConfigFixture.h"
#include "mdl/Grid.h"
#include "mdl/Map.h"
#include "mdl/MapFormat.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/PatchNode.h"
#include "mdl/TestFactory.h"
#include "ui/AppControllerFixture.h"
#include "ui/CatchConfig.h"
#include "ui/DisableNativeDialogs.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/MapWindow.h"
#include "ui/QPathUtils.h"

#include "kd/vector_utils.h"

#include <filesystem>
#include <memory>
#include <optional>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

/**
 * Shows the save dialog, cancels it and returns the path that was initially selected.
 */
std::optional<std::filesystem::path> initialSaveDialogPath(MapWindow& window)
{
  const auto disableNativeDialogs = DisableNativeDialogs{};

  auto path = std::optional<std::filesystem::path>{};
  QTimer::singleShot(0, &window, [&]() {
    if (auto* dialog = window.findChild<QFileDialog*>())
    {
      path = pathFromQString(dialog->selectedFiles().value(0));
      dialog->reject();
    }
  });

  window.saveDocumentAs();
  return path;
}

} // namespace

// Simple resource type for testing resource processing
struct TestResource
{
  void upload(gl::Gl&) const {}
  void drop(gl::Gl&) const {}
};

TEST_CASE("MapWindow")
{
  auto appControllerFixture = AppControllerFixture{};
  auto& appController = appControllerFixture.appController();

  auto document = MapDocument::createDocument(
                    appController.environmentConfig(),
                    mdl::QuakeGameInfo,
                    mdl::MapFormat::Valve,
                    vm::bbox3d{8192.0},
                    appController.taskManager(),
                    appController.glManager().resourceManager())
                  | kdl::value();

  auto window = MapWindow{appController, std::move(document)};

  SECTION("load resets grid size dropdown")
  {
    auto* gridChoice = window.findChild<QComboBox*>("MapWindow_GridChoice");
    REQUIRE(gridChoice != nullptr);

    const auto changedGridSize = 5;
    const auto changedGridIndex = changedGridSize - mdl::Grid::MinSize;
    const auto path = getFixtureRoot() / "test/ui/MapDocument/emptyValveMap.map";

    window.setGridSize(changedGridSize);
    QApplication::processEvents();

    REQUIRE(window.document().map().grid().size() == changedGridSize);
    REQUIRE(gridChoice->currentIndex() == changedGridIndex);

    REQUIRE(window.document().load(
      appController.environmentConfig(),
      mdl::QuakeGameInfo,
      mdl::MapFormat::Unknown,
      vm::bbox3d{8192.0},
      path));

    QApplication::processEvents();

    const auto loadedGridSize = window.document().map().grid().size();
    const auto loadedGridIndex = loadedGridSize - mdl::Grid::MinSize;

    CHECK(loadedGridSize != changedGridSize);
    CHECK(gridChoice->currentIndex() == loadedGridIndex);
    CHECK(gridChoice->currentData().toInt() == loadedGridSize);
  }

  SECTION("saveDocumentAs")
  {
    SECTION("suggests the documents folder for a new map")
    {
      CHECK(
        initialSaveDialogPath(window)
        == appController.environmentConfig().documentsFolderPath / "unnamed.map");
    }

    SECTION("suggests the current path for a saved map")
    {
      const auto path = getFixtureRoot() / "test/ui/MapDocument/emptyValveMap.map";
      REQUIRE(window.document().load(
        appController.environmentConfig(),
        mdl::QuakeGameInfo,
        mdl::MapFormat::Unknown,
        vm::bbox3d{8192.0},
        path));

      CHECK(initialSaveDialogPath(window) == path);
    }
  }

  SECTION("canReloadAssets returns false when resources need processing")
  {
    using TestResourceT = gl::Resource<TestResource>;

    // Verify initial state: no resources pending processing
    REQUIRE(!appController.glManager().resourceManager().needsProcessing());
    CHECK(window.canReloadAssets());

    // Add a resource that needs processing
    auto testResource = std::make_shared<TestResourceT>(
      []() { return Result<TestResource>{TestResource{}}; });
    appController.glManager().resourceManager().addResource(testResource);

    REQUIRE(appController.glManager().resourceManager().needsProcessing());
    CHECK(!window.canReloadAssets());

    // Process all resources synchronously
    auto testGl = gl::TestGl{};
    const auto processContext = gl::ProcessContext{testGl, [](auto, auto) {}};
    gl::processResourcesSync(appController.glManager().resourceManager(), processContext);

    REQUIRE(!appController.glManager().resourceManager().needsProcessing());
    CHECK(window.canReloadAssets());
  }

  SECTION("canRevealMaterial")
  {
    auto& map = window.document().map();

    auto& materialManager = map.assetManager().materialManager();
    materialManager.setMaterialCollections(kdl::vec_from(gl::MaterialCollection{
      kdl::vec_from(
        gl::Material{"material_1", gl::createTextureResource(gl::Texture{16, 16})},
        gl::Material{"material_2", gl::createTextureResource(gl::Texture{16, 16})}),
    }));

    auto* brushNode1 = mdl::addNode(
      map, mdl::parentForNodes(map), mdl::createBrushNode(map, "material_1"));
    auto* brushNode2 = mdl::addNode(
      map, mdl::parentForNodes(map), mdl::createBrushNode(map, "material_2"));
    auto* patchNode =
      mdl::addNode(map, mdl::parentForNodes(map), mdl::createPatchNode("material_1"));

    SECTION("nothing is selected")
    {
      CHECK(!window.canRevealMaterial());
    }

    SECTION("a point entity is selected")
    {
      auto* entityNode = mdl::addNode(
        map, mdl::parentForNodes(map), std::make_unique<mdl::EntityNode>(mdl::Entity{}));
      mdl::selectNodes(map, {entityNode});

      CHECK(!window.canRevealMaterial());
    }

    SECTION("a brush is selected")
    {
      mdl::selectNodes(map, {brushNode1});
      CHECK(window.canRevealMaterial());
    }

    SECTION("brushes with different materials are selected")
    {
      mdl::selectNodes(map, {brushNode1, brushNode2});
      CHECK(!window.canRevealMaterial());
    }

    SECTION("a patch is selected")
    {
      mdl::selectNodes(map, {patchNode});
      CHECK(window.canRevealMaterial());
    }

    SECTION("a brush and a patch with the same material are selected")
    {
      mdl::selectNodes(map, {brushNode1, patchNode});
      CHECK(window.canRevealMaterial());
    }

    SECTION("a brush and a patch with different materials are selected")
    {
      mdl::selectNodes(map, {brushNode2, patchNode});
      CHECK(!window.canRevealMaterial());
    }
  }
}

} // namespace tb::ui