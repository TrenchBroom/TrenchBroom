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
#include <QScreen>
#include <QString>
#include <QStyle>
#include <QTest>
#include <QWidgetAction>

#include "ui/CatchConfig.h"
#include "ui/FilterMenu.h"
#include "ui/TestUtils.h"

#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

std::vector<QString> getTexts(const QMenu& menu)
{
  auto result = std::vector<QString>{};
  for (const auto* action : menu.actions())
  {
    if (action->isVisible() && !qobject_cast<const QWidgetAction*>(action))
    {
      result.push_back(action->text());
    }
  }
  return result;
}

QString getActiveText(const QMenu& menu)
{
  return menu.activeAction() ? menu.activeAction()->text() : QString{};
}

} // namespace

TEST_CASE("FilterMenu")
{
  using T = std::vector<QString>;

  waitUntilApplicationIsActive();

  auto triggered = T{};

  auto menu = FilterMenu{};
  auto* itemMenu = menu.addMenu("Item");
  itemMenu->addAction("health");
  auto* armorMenu = itemMenu->addMenu("armor");
  armorMenu->addAction("armor1");
  menu.addMenu("Light")->addAction("torch");
  menu.addMenu("Monster")->addAction("dog");

  const auto addFilterAction = [&](const QString& text) {
    auto* action = new QAction{text, &menu};
    QObject::connect(
      action, &QAction::triggered, &menu, [&, text]() { triggered.push_back(text); });
    menu.addFilterAction(action);
    return action;
  };

  addFilterAction("item_health");
  addFilterAction("light_torch");
  addFilterAction("monster_dog");
  addFilterAction("monster_knight");
  addFilterAction("monster_knight_axe");
  addFilterAction("monster_knight_sword");

  auto* searchBox = menu.findChild<QLineEdit*>("FilterMenu_SearchBox");
  REQUIRE(searchBox != nullptr);

  const auto regularTexts = T{"Item", "Light", "Monster"};
  const auto knightTexts =
    T{"monster_knight", "monster_knight_axe", "monster_knight_sword"};

  // Key presses are sent to the focus widget of the active popup
  const auto getKeyReceiver = []() {
    auto* popup = QApplication::activePopupWidget();
    return popup->focusWidget() ? popup->focusWidget() : popup;
  };
  const auto typeKeys = [&](const QString& keys) {
    for (const auto& key : keys)
    {
      QTest::keyClicks(getKeyReceiver(), key);
    }
  };
  const auto pressKey = [&](const Qt::Key key) {
    QTest::keyClick(getKeyReceiver(), key);
  };

  SECTION("without a filter")
  {
    menu.popup(QPoint{0, 0});
    REQUIRE(menu.isVisible());

    SECTION("shows the regular actions and focuses the search box")
    {
      CHECK(getTexts(menu) == regularTexts);
      CHECK(menu.activeAction() == nullptr);
      CHECK(QApplication::focusWidget() == searchBox);
    }

    SECTION("return does nothing")
    {
      pressKey(Qt::Key_Return);
      CHECK(menu.isVisible());
      CHECK(triggered.empty());
    }

    SECTION("escape closes the menu")
    {
      pressKey(Qt::Key_Escape);
      CHECK(!menu.isVisible());
      CHECK(triggered.empty());
    }

    SECTION("right and left open and close a submenu")
    {
      pressKey(Qt::Key_Down);
      CHECK(getActiveText(menu) == "Item");

      pressKey(Qt::Key_Right);
      CHECK(itemMenu->isVisible());

      pressKey(Qt::Key_Left);
      CHECK(!itemMenu->isVisible());
      CHECK(menu.isVisible());
      CHECK(QApplication::focusWidget() == searchBox);

      typeKeys("kni");
      CHECK(getTexts(menu) == knightTexts);
    }
  }

  SECTION("typing while a submenu is open closes it and sets the filter")
  {
    menu.popup(QPoint{0, 0});
    REQUIRE(menu.isVisible());

    menu.setActiveAction(itemMenu->menuAction());
    REQUIRE(itemMenu->isVisible());

    SECTION("submenu")
    {
      REQUIRE(QApplication::activePopupWidget() == itemMenu);
    }

    SECTION("nested submenu")
    {
      itemMenu->setActiveAction(armorMenu->menuAction());
      REQUIRE(QApplication::activePopupWidget() == armorMenu);
    }

    typeKeys("kni");
    CHECK(QApplication::activePopupWidget() == &menu);
    CHECK(searchBox->text() == "kni");
    CHECK(getTexts(menu) == knightTexts);
    CHECK(getActiveText(menu) == "monster_knight");
    CHECK(QApplication::focusWidget() == searchBox);
  }

  SECTION("typing while a submenu is open keeps the first match selected")
  {
    menu.popup(QPoint{0, 0});
    menu.setActiveAction(itemMenu->menuAction());
    REQUIRE(itemMenu->isVisible());

    typeKeys("kni");
    REQUIRE(getActiveText(menu) == "monster_knight");

    // QMenu changes the active action after this delay
    QTest::qWait(
      menu.style()->styleHint(QStyle::SH_Menu_SubMenuSloppyCloseTimeout, nullptr, &menu)
      + 200);
    CHECK(getActiveText(menu) == "monster_knight");
    CHECK(!itemMenu->isVisible());
  }

  SECTION("with a filter")
  {
    menu.popup(QPoint{0, 0});
    REQUIRE(menu.isVisible());

    typeKeys("KNI");

    SECTION("shows the matching filter actions and selects the first")
    {
      CHECK(getTexts(menu) == knightTexts);
      CHECK(getActiveText(menu) == "monster_knight");
    }

    SECTION("shows actions that match all words")
    {
      typeKeys(" mon sw");
      CHECK(getTexts(menu) == T{"monster_knight_sword"});
    }

    SECTION("shows nothing if no action matches")
    {
      typeKeys("x");
      CHECK(getTexts(menu).empty());

      pressKey(Qt::Key_Return);
      CHECK(menu.isVisible());
      CHECK(triggered.empty());
    }

    SECTION("ignores a filter that consists of spaces")
    {
      searchBox->clear();
      typeKeys(" ");
      CHECK(getTexts(menu) == regularTexts);
      CHECK(menu.activeAction() == nullptr);
    }

    SECTION("keeps its width while typing")
    {
      const auto width = menu.width();
      searchBox->setText("item");
      CHECK(menu.width() == width);
    }

    SECTION("shows the regular actions when the filter is removed")
    {
      searchBox->clear();
      CHECK(getTexts(menu) == regularTexts);
      CHECK(menu.activeAction() == nullptr);
    }

    SECTION("shows the regular actions when it is opened again")
    {
      menu.close();
      menu.popup(QPoint{0, 0});

      CHECK(searchBox->text().isEmpty());
      CHECK(getTexts(menu) == regularTexts);
      CHECK(QApplication::focusWidget() == searchBox);
    }

    SECTION("return triggers the first match")
    {
      pressKey(Qt::Key_Return);
      CHECK(triggered == T{"monster_knight"});
      CHECK(!menu.isVisible());
    }

    SECTION("up and down select an action while the search box keeps the focus")
    {
      pressKey(Qt::Key_Down);
      CHECK(getActiveText(menu) == "monster_knight_axe");
      CHECK(QApplication::focusWidget() == searchBox);

      pressKey(Qt::Key_Down);
      CHECK(getActiveText(menu) == "monster_knight_sword");

      pressKey(Qt::Key_Up);
      CHECK(getActiveText(menu) == "monster_knight_axe");

      pressKey(Qt::Key_Return);
      CHECK(triggered == T{"monster_knight_axe"});
    }
  }

  SECTION("disabled filter actions cannot be triggered")
  {
    addFilterAction("func_door")->setEnabled(false);
    menu.popup(QPoint{0, 0});

    typeKeys("func");
    REQUIRE(getTexts(menu) == T{"func_door"});

    pressKey(Qt::Key_Return);
    CHECK(triggered.empty());
  }

  SECTION("stays on the screen if there are many matches")
  {
    for (int i = 0; i < 100; ++i)
    {
      addFilterAction(QString{"trigger_%1"}.arg(i));
    }

    const auto screenGeometry = menu.screen()->availableGeometry();
    menu.popup(QPoint{0, screenGeometry.bottom() - menu.sizeHint().height() - 10});
    REQUIRE(screenGeometry.contains(menu.geometry()));

    const auto regularGeometry = menu.geometry();
    REQUIRE(regularGeometry.top() > screenGeometry.center().y());

    typeKeys("t");
    CHECK(getTexts(menu).size() > 100);
    CHECK(menu.height() > regularGeometry.height());
    // On Windows, menus can cover the task bar
    CHECK(menu.screen()->geometry().contains(menu.geometry()));

    typeKeys("rigger_42");
    CHECK(getTexts(menu) == T{"trigger_42"});
    CHECK(menu.pos() == regularGeometry.topLeft());

    searchBox->clear();
    CHECK(menu.geometry() == regularGeometry);
  }
}

} // namespace tb::ui
