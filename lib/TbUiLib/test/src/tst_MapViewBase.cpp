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

#include <QAction>
#include <QApplication>
#include <QLineEdit>
#include <QMenu>
#include <QString>
#include <QTest>
#include <QTimer>
#include <QWidgetAction>

#include "base/Result.h"
#include "gl/GlManager.h"
#include "mdl/AssetManager.h"
#include "mdl/EntityDefinition.h"
#include "mdl/EntityDefinitionManager.h"
#include "mdl/EntityNode.h"
#include "mdl/GameConfigFixture.h"
#include "mdl/Map.h"
#include "mdl/MapFormat.h"
#include "ui/AppControllerFixture.h"
#include "ui/CatchConfig.h"
#include "ui/MapDocument.h"
#include "ui/MapView3D.h"
#include "ui/MapWindow.h"
#include "ui/TestUtils.h"

#include <algorithm>
#include <functional>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

/**
 * Opens the context menu of the given view, passes it to the given function, and closes
 * it again.
 */
void withContextMenu(MapViewBase& view, const std::function<void(QMenu&)>& function)
{
  waitUntilApplicationIsActive();

  QTimer::singleShot(0, &view, [&]() {
    if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget()))
    {
      function(*menu);
      while (auto* popup = QApplication::activePopupWidget())
      {
        popup->close();
      }
    }
  });
  view.showPopupMenuLater();
}

QAction* findAction(const QMenu& menu, const std::vector<QString>& path)
{
  const auto* currentMenu = &menu;
  QAction* result = nullptr;
  for (const auto& text : path)
  {
    const auto actions = currentMenu ? currentMenu->actions() : QList<QAction*>{};
    const auto iAction = std::ranges::find(actions, text, &QAction::text);
    if (iAction == actions.end())
    {
      return nullptr;
    }
    result = *iAction;
    currentMenu = result->menu();
  }
  return result;
}

std::vector<QString> getTexts(const QAction* menuAction)
{
  auto result = std::vector<QString>{};
  if (menuAction && menuAction->menu())
  {
    for (const auto* action : menuAction->menu()->actions())
    {
      if (action->isVisible() && !qobject_cast<const QWidgetAction*>(action))
      {
        result.push_back(action->text());
      }
    }
  }
  return result;
}

} // namespace

TEST_CASE("MapViewBase")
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
  auto& map = window.document().map();

  auto* view = window.findChild<MapView3D*>();
  REQUIRE(view != nullptr);

  SECTION("context menu")
  {
    const auto pointDefinition = mdl::PointEntityDefinition{vm::bbox3d{16.0}, {}, {}};
    map.assetManager().entityDefinitionManager().setDefinitions({
      {"monster_dog", {}, "", {}, pointDefinition},
      {"monster_ogre", {}, "", {}, pointDefinition},
      {"monster_ogre_boss", {}, "", {}, pointDefinition},
      {"monster_ogre_marksman", {}, "", {}, pointDefinition},
      {"monster_zombie", {}, "", {}, pointDefinition},
      {"func_detail", {}, "", {}},
      {"func_detail_illusionary", {}, "", {}},
      {"func_detail_wall", {}, "", {}},
      {"func_wall", {}, "", {}},
    });

    SECTION("entity definitions are grouped by prefix")
    {
      auto monsterTexts = std::vector<QString>{};
      auto ogreTexts = std::vector<QString>{};
      auto funcTexts = std::vector<QString>{};
      auto detailTexts = std::vector<QString>{};

      withContextMenu(*view, [&](auto& menu) {
        monsterTexts = getTexts(findAction(menu, {"Create Point Entity", "Monster"}));
        ogreTexts =
          getTexts(findAction(menu, {"Create Point Entity", "Monster", "ogre"}));
        funcTexts = getTexts(findAction(menu, {"Create Brush Entity", "Func"}));
        detailTexts =
          getTexts(findAction(menu, {"Create Brush Entity", "Func", "detail"}));
      });

      CHECK(monsterTexts == std::vector<QString>{"dog", "ogre", "zombie"});
      CHECK(ogreTexts == std::vector<QString>{"ogre", "ogre_boss", "ogre_marksman"});
      CHECK(funcTexts == std::vector<QString>{"detail", "wall"});
      CHECK(
        detailTexts
        == std::vector<QString>{"detail", "detail_illusionary", "detail_wall"});
    }

    SECTION("filter shows matching entity definitions of all categories")
    {
      map.assetManager().entityDefinitionManager().setDefinitions({
        {"worldspawn", {}, "", {}},
        {"func_door", {}, "", {}},
        {"item_key", {}, "", {}, pointDefinition},
        {"monster_dog", {}, "", {}, pointDefinition},
        {"monster_ogre", {}, "", {}, pointDefinition},
        {"trigger_monster", {}, "", {}, pointDefinition},
      });

      auto texts = std::vector<QString>{};
      withContextMenu(*view, [&](auto& menu) {
        auto* createAction = findAction(menu, {"Create Point Entity"});
        menu.setActiveAction(createAction);

        if (
          auto* searchBox =
            createAction->menu()->template findChild<QLineEdit*>("FilterMenu_SearchBox"))
        {
          QTest::keyClicks(searchBox, "o");
          texts = getTexts(createAction);
          QTest::keyClicks(searchBox, "gre");
          QTest::keyClick(searchBox, Qt::Key_Return);
        }
      });

      CHECK(
        texts == std::vector<QString>{"monster_dog", "monster_ogre", "trigger_monster"});

      REQUIRE(map.selection().entities.size() == 1);
      CHECK(map.selection().entities.front()->entity().classname() == "monster_ogre");
    }

    SECTION("grouped entity definitions can be used to create entities")
    {
      withContextMenu(*view, [&](auto& menu) {
        if (
          auto* action =
            findAction(menu, {"Create Point Entity", "Monster", "ogre", "ogre_marksman"}))
        {
          action->trigger();
        }
      });

      REQUIRE(map.selection().entities.size() == 1);
      CHECK(
        map.selection().entities.front()->entity().classname()
        == "monster_ogre_marksman");
    }
  }
}

} // namespace tb::ui
