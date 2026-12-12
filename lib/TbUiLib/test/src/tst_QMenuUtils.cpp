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
#include <QMenu>
#include <QScreen>
#include <QString>
#include <QVariant>

#include "ui/CatchConfig.h"
#include "ui/QMenuUtils.h"

#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

void addActions(QMenu& menu, const size_t count)
{
  for (size_t i = 0; i < count; ++i)
  {
    menu.addAction(QString::number(i + 1));
  }
}

std::vector<QString> getTexts(const QMenu& menu)
{
  auto result = std::vector<QString>{};
  for (const auto* action : menu.actions())
  {
    result.push_back(action->text());
  }
  return result;
}

std::vector<std::vector<QString>> getSubMenuTexts(const QMenu& menu)
{
  auto result = std::vector<std::vector<QString>>{};
  for (const auto* action : menu.actions())
  {
    if (const auto* subMenu = action->menu())
    {
      result.push_back(getTexts(*subMenu));
    }
  }
  return result;
}

QString makeTitle(const QString& first, const QString& last)
{
  return first + " " + QChar{0x2013} + " " + last;
}

} // namespace

TEST_CASE("QMenuUtils")
{
  SECTION("maxMenuSize")
  {
    const auto* screen = QApplication::primaryScreen();
    REQUIRE(screen != nullptr);

    const auto maxHeight = screen->availableGeometry().height() * 9 / 10;
    const auto maxSize = maxMenuSize(*screen);

    auto menu = QMenu{};
    addActions(menu, maxSize);
    CHECK(menu.sizeHint().height() <= maxHeight);

    addActions(menu, 1);
    CHECK(menu.sizeHint().height() > maxHeight);
  }

  SECTION("splitMenu")
  {
    using T = std::vector<std::vector<QString>>;

    auto menu = QMenu{};

    SECTION("empty menu")
    {
      splitMenu(menu, 4);
      CHECK(menu.isEmpty());
    }

    SECTION("menu with the maximum size is not split")
    {
      addActions(menu, 4);
      splitMenu(menu, 4);

      CHECK(getTexts(menu) == std::vector<QString>{"1", "2", "3", "4"});
      CHECK(getSubMenuTexts(menu).empty());
    }

    SECTION("menu that exceeds the maximum size by one")
    {
      addActions(menu, 5);
      splitMenu(menu, 4);

      CHECK(
        getTexts(menu) == std::vector<QString>{makeTitle("1", "3"), makeTitle("4", "5")});
      CHECK(getSubMenuTexts(menu) == T{{"1", "2", "3"}, {"4", "5"}});
    }

    SECTION("actions are distributed evenly")
    {
      addActions(menu, 9);
      splitMenu(menu, 4);

      CHECK(
        getTexts(menu)
        == std::vector<QString>{
          makeTitle("1", "3"), makeTitle("4", "6"), makeTitle("7", "9")});
      CHECK(
        getSubMenuTexts(menu) == T{{"1", "2", "3"}, {"4", "5", "6"}, {"7", "8", "9"}});
    }

    SECTION("moved actions keep their data and can be triggered")
    {
      auto triggered = std::vector<QString>{};
      for (const auto* text : {"a", "b", "c"})
      {
        auto* action = menu.addAction(text);
        action->setData(QString{text} + "_data");
        QObject::connect(action, &QAction::triggered, action, [&triggered, action]() {
          triggered.push_back(action->data().toString());
        });
      }

      splitMenu(menu, 2);
      REQUIRE(getSubMenuTexts(menu) == T{{"a", "b"}, {"c"}});

      for (const auto* subMenuAction : menu.actions())
      {
        for (auto* action : subMenuAction->menu()->actions())
        {
          action->trigger();
        }
      }

      CHECK(triggered == std::vector<QString>{"a_data", "b_data", "c_data"});
    }
  }
}

} // namespace tb::ui
