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
#include <QColor>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPalette>
#include <QPixmap>
#include <QStringList>
#include <QStyle>
#include <QStyleFactory>
#include <QWidget>
#include <QtTest/QTest>

#include "mdl/BrushNode.h"
#include "mdl/EditorContext.h"
#include "mdl/Entity.h"
#include "mdl/EntityNode.h"
#include "mdl/Group.h"
#include "mdl/GroupNode.h"
#include "mdl/Map.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/Node.h"
#include "mdl/Selection.h"
#include "mdl/TestFactory.h"
#include "ui/AppControllerFixture.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/SearchHelpPopup.h"
#include "ui/SearchPanel.h"

#include <memory>
#include <tuple>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{

namespace
{

// a single, non-incremental query evaluation -- bypasses per-keystroke intermediate
// states, which legitimately change the selection along the way for fuzzy (Tier-1) text,
// so tests that only care about one query's own effect use this instead of
// QTest::keyClicks
void setQueryText(QLineEdit& searchBox, const QString& text)
{
  searchBox.setText(text);
  emit searchBox.textEdited(text);
}

} // namespace

TEST_CASE("SearchPanel")
{
  auto appControllerFixture = AppControllerFixture{};
  auto& appController = appControllerFixture.appController();

  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();

  auto* playerStart = mdl::addNode(
    map,
    mdl::parentForNodes(map),
    std::make_unique<mdl::EntityNode>(mdl::Entity{{{"classname", "info_player_start"}}}));

  auto* detailEntity = mdl::addNode(
    map,
    mdl::parentForNodes(map),
    std::make_unique<mdl::EntityNode>(mdl::Entity{{{"classname", "func_detail"}}}));

  auto* combatGroup = mdl::addNode(
    map,
    mdl::parentForNodes(map),
    std::make_unique<mdl::GroupNode>(mdl::Group{"Combat"}));

  mdl::addNode(map, *combatGroup, mdl::createBrushNode(map));

  auto panel = SearchPanel{appController, document};
  panel.resize(400, 40);
  panel.show();
  QApplication::processEvents();

  auto* searchBox = panel.findChild<QLineEdit*>("SearchPanel_SearchBox");
  REQUIRE(searchBox != nullptr);
  searchBox->setFocus();

  auto* popup = panel.findChild<SearchHelpPopup*>();
  REQUIRE(popup != nullptr);

  SECTION("a query typed keystroke by keystroke runs once typing pauses")
  {
    QTest::keyClicks(searchBox, R"(classname == "info_player_start")");
    CHECK(map.selection().nodes == std::vector<mdl::Node*>{});

    // the search runs 500ms after the last keystroke, but the timer can fire much later
    // on a busy machine
    REQUIRE(QTest::qWaitFor([&] { return map.selection().hasNodes(); }, 5000));

    CHECK(map.selection().nodes == std::vector<mdl::Node*>{playerStart});
    CHECK(popup->status() == "1 object selected");
  }

  SECTION("a pending search runs immediately when the search box loses focus")
  {
    QTest::keyClicks(searchBox, R"(classname == "info_player_start")");
    REQUIRE(map.selection().nodes == std::vector<mdl::Node*>{});

    emit qApp->focusChanged(searchBox, nullptr);
    CHECK(map.selection().nodes == std::vector<mdl::Node*>{playerStart});
  }

  SECTION("return runs the pending search immediately")
  {
    setQueryText(*searchBox, "Combat");
    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(map.selection().nodes == std::vector<mdl::Node*>{combatGroup});
  }

  SECTION("return runs the search again after it has run")
  {
    setQueryText(*searchBox, "Combat");
    QTest::keyClick(searchBox, Qt::Key_Return);
    REQUIRE(map.selection().nodes == std::vector<mdl::Node*>{combatGroup});

    mdl::deselectAll(map);
    mdl::selectNodes(map, {playerStart});

    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(map.selection().nodes == std::vector<mdl::Node*>{combatGroup});
  }

  SECTION("fuzzy text selects an entity by classname")
  {
    setQueryText(*searchBox, "func_detail");
    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(map.selection().nodes == std::vector<mdl::Node*>{detailEntity});
  }

  SECTION("emptying the search box deselects everything")
  {
    setQueryText(*searchBox, "Combat");
    QTest::keyClick(searchBox, Qt::Key_Return);
    REQUIRE(map.selection().nodes == std::vector<mdl::Node*>{combatGroup});

    setQueryText(*searchBox, "");
    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(map.selection().nodes == std::vector<mdl::Node*>{});
  }

  SECTION("a search box containing only whitespace deselects everything")
  {
    mdl::selectNodes(map, {playerStart});

    setQueryText(*searchBox, " ");
    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(map.selection().nodes == std::vector<mdl::Node*>{});
    CHECK(popup->status().isEmpty());
  }

  SECTION("whitespace around the search text is ignored")
  {
    // not a valid query, so this is text to search for
    setQueryText(*searchBox, " func_* ");
    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(map.selection().nodes == std::vector<mdl::Node*>{detailEntity});
  }

  SECTION("a query that matches nothing deselects everything and says so")
  {
    mdl::selectNodes(map, {playerStart});

    setQueryText(*searchBox, R"(classname ==)");
    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(map.selection().nodes == std::vector<mdl::Node*>{});
    CHECK(popup->status() == "'classname ==' did not match anything");
  }

  SECTION("the status shows the search text as it is, even if it looks like HTML")
  {
    setQueryText(*searchBox, "center.x < a && center.y > b");
    QTest::keyClick(searchBox, Qt::Key_Return);

    auto* statusLabel = popup->findChild<QLabel*>("SearchHelpPopup_StatusLabel");
    REQUIRE(statusLabel != nullptr);
    CHECK(statusLabel->text() == "'center.x < a && center.y > b' did not match anything");
    CHECK(statusLabel->textFormat() == Qt::PlainText);
  }

  SECTION("a query that matches several objects reports how many")
  {
    setQueryText(*searchBox, R"(classname like "*_*")");
    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(popup->status() == "2 objects selected");
  }

  SECTION("clearing the search box clears the status and deselects everything")
  {
    mdl::selectNodes(map, {playerStart});

    setQueryText(*searchBox, R"(classname ==)");
    QTest::keyClick(searchBox, Qt::Key_Return);
    REQUIRE(!popup->status().isEmpty());

    setQueryText(*searchBox, "");
    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(popup->status().isEmpty());
    CHECK(map.selection().nodes == std::vector<mdl::Node*>{});
  }

  SECTION("a search leaves the selection alone while the current tool blocks it")
  {
    mdl::selectNodes(map, {playerStart});
    map.editorContext().setBlockSelection(true);

    setQueryText(*searchBox, "Combat");
    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(map.selection().nodes == std::vector<mdl::Node*>{playerStart});
    CHECK(popup->status() == "The current tool prevents changing the selection");

    setQueryText(*searchBox, "");
    QTest::keyClick(searchBox, Qt::Key_Return);

    CHECK(map.selection().nodes == std::vector<mdl::Node*>{playerStart});
  }

  SECTION("the popup links to the query language section of the manual")
  {
    auto* helpLabel = popup->findChild<QLabel*>("SearchHelpPopup_HelpLabel");
    REQUIRE(helpLabel != nullptr);
    CHECK(helpLabel->text().contains(R"(<a href="query_language">)"));
  }

  SECTION("clicking the popup doesn't take the focus from the search box")
  {
    // whether clicking a window activates it depends on the platform, so this can only
    // check that the popup's window refuses to be activated
    CHECK(popup->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus));
  }

  SECTION("the popup is shown while the search box has focus")
  {
    // emitted directly because whether the test window becomes active, and hence
    // whether setFocus changes the application's focus widget, depends on the platform
    emit qApp->focusChanged(nullptr, searchBox);
    CHECK(popup->isVisible());

    emit qApp->focusChanged(searchBox, &panel);
    CHECK(!popup->isVisible());

    emit qApp->focusChanged(&panel, searchBox);
    REQUIRE(popup->isVisible());

    emit qApp->focusChanged(searchBox, nullptr);
    CHECK(!popup->isVisible());
  }

  SECTION("the panel is expanded while the search box has focus or is not empty")
  {
    emit qApp->focusChanged(searchBox, nullptr);
    REQUIRE(!panel.expanded());

    emit qApp->focusChanged(nullptr, searchBox);
    CHECK(panel.expanded());

    emit qApp->focusChanged(searchBox, nullptr);
    CHECK(!panel.expanded());

    searchBox->setText("Combat");
    CHECK(panel.expanded());

    emit qApp->focusChanged(nullptr, searchBox);
    emit qApp->focusChanged(searchBox, nullptr);
    CHECK(panel.expanded());

    searchBox->clear();
    CHECK(!panel.expanded());
  }

  SECTION("escape hides the popup until the search box gets focus again")
  {
    emit qApp->focusChanged(nullptr, searchBox);
    REQUIRE(popup->isVisible());

    QTest::keyClick(searchBox, Qt::Key_Escape);
    CHECK(!popup->isVisible());

    QTest::keyClicks(searchBox, "light");
    CHECK(!popup->isVisible());

    emit qApp->focusChanged(searchBox, nullptr);
    emit qApp->focusChanged(nullptr, searchBox);
    CHECK(popup->isVisible());
  }

  SECTION("typing a name shows the words that complete it")
  {
    emit qApp->focusChanged(nullptr, searchBox);
    REQUIRE(popup->isVisible());

    QTest::keyClicks(searchBox, "c");
    CHECK(popup->completions() == QStringList{"center", "classname"});

    QTest::keyClicks(searchBox, "la");
    CHECK(popup->completions() == QStringList{"classname"});

    // nothing is left to complete
    QTest::keyClicks(searchBox, "ssname");
    CHECK(popup->completions().isEmpty());

    QTest::keyClicks(searchBox, " ");
    CHECK(popup->completions().isEmpty());

    QTest::keyClicks(searchBox, "i");
    CHECK(popup->completions() == QStringList{"in", "intersects", "is"});
  }

  SECTION("a name that is already complete is not offered while it is edited")
  {
    emit qApp->focusChanged(nullptr, searchBox);

    searchBox->setText("classame");
    searchBox->setCursorPosition(5);

    QTest::keyClicks(searchBox, "n");
    REQUIRE(searchBox->text() == "classname");
    CHECK(popup->completions().isEmpty());

    QTest::keyClick(searchBox, Qt::Key_Backspace);
    REQUIRE(searchBox->text() == "classame");
    CHECK(popup->completions() == QStringList{"classname"});
  }

  SECTION("keys are offered after a dot before a name is begun")
  {
    emit qApp->focusChanged(nullptr, searchBox);

    QTest::keyClicks(searchBox, "center.");
    CHECK(popup->completions() == QStringList{"x", "y", "z"});

    QTest::keyClicks(searchBox, " ");
    CHECK(popup->completions() == QStringList{"x", "y", "z"});
  }

  SECTION("words are only offered after a range operator once a name is begun")
  {
    emit qApp->focusChanged(nullptr, searchBox);

    QTest::keyClicks(searchBox, "[1..");
    CHECK(popup->completions().isEmpty());

    QTest::keyClicks(searchBox, "c");
    CHECK(popup->completions() == QStringList{"center", "classname"});
  }

  SECTION("the property keys of the map's entities are offered after properties")
  {
    mdl::addNode(
      map,
      mdl::parentForNodes(map),
      std::make_unique<mdl::EntityNode>(mdl::Entity{{
        {"classname", "trigger_once"},
        {"target", "door1"},
      }}));

    // the keys are collected when the search box gets focus
    emit qApp->focusChanged(nullptr, searchBox);

    QTest::keyClicks(searchBox, "properties.");
    CHECK(popup->completions().contains("target"));

    QTest::keyClicks(searchBox, "ta");
    CHECK(popup->completions() == QStringList{"target"});
  }

  SECTION("up and down select the completions")
  {
    emit qApp->focusChanged(nullptr, searchBox);
    QTest::keyClicks(searchBox, "c");
    REQUIRE(popup->completions() == QStringList{"center", "classname"});
    REQUIRE(popup->selectedCompletion().isEmpty());

    // there is nothing before the first completion
    QTest::keyClick(searchBox, Qt::Key_Up);
    CHECK(popup->selectedCompletion().isEmpty());

    QTest::keyClick(searchBox, Qt::Key_Down);
    CHECK(popup->selectedCompletion() == "center");

    QTest::keyClick(searchBox, Qt::Key_Down);
    CHECK(popup->selectedCompletion() == "classname");

    QTest::keyClick(searchBox, Qt::Key_Down);
    CHECK(popup->selectedCompletion() == "classname");

    QTest::keyClick(searchBox, Qt::Key_Up);
    CHECK(popup->selectedCompletion() == "center");

    QTest::keyClick(searchBox, Qt::Key_Up);
    CHECK(popup->selectedCompletion() == "center");

    CHECK(searchBox->text() == "c");
  }

  SECTION("the selected completion is drawn as if the list had focus")
  {
    emit qApp->focusChanged(nullptr, searchBox);
    QTest::keyClicks(searchBox, "c");
    QTest::keyClick(searchBox, Qt::Key_Down);
    REQUIRE(popup->selectedCompletion() == "center");

    auto* completionList =
      popup->findChild<QListWidget*>("SearchHelpPopup_CompletionList");
    REQUIRE(completionList != nullptr);

    // the style and the palette depend on the platform, so use ones that are known to
    // draw active and inactive selections differently
    auto* style = QStyleFactory::create("Fusion");
    style->setParent(completionList);
    completionList->setStyle(style);

    auto palette = completionList->palette();
    palette.setColor(QPalette::Active, QPalette::Highlight, Qt::red);
    palette.setColor(QPalette::Inactive, QPalette::Highlight, Qt::blue);
    completionList->setPalette(palette);

    const auto image = completionList->viewport()->grab().toImage();
    const auto itemCenter =
      completionList->visualItemRect(completionList->item(0)).center();
    CHECK(
      image.pixelColor(itemCenter * image.devicePixelRatio()).rgb()
      == QColor{Qt::red}.rgb());
  }

  SECTION("keys with modifiers don't select or insert a completion")
  {
    using T = std::tuple<Qt::Key, Qt::KeyboardModifier>;

    const auto [key, modifier] = GENERATE(values<T>({
      {Qt::Key_Up, Qt::ShiftModifier},
      {Qt::Key_Up, Qt::ControlModifier},
      {Qt::Key_Up, Qt::AltModifier},
      {Qt::Key_Down, Qt::ShiftModifier},
      {Qt::Key_Down, Qt::ControlModifier},
      {Qt::Key_Down, Qt::AltModifier},
      {Qt::Key_Tab, Qt::ControlModifier},
    }));

    CAPTURE(key, modifier);

    emit qApp->focusChanged(nullptr, searchBox);
    QTest::keyClicks(searchBox, "n");
    REQUIRE(popup->completions() == QStringList{"name", "normal", "null"});

    QTest::keyClick(searchBox, Qt::Key_Down);
    QTest::keyClick(searchBox, Qt::Key_Down);
    REQUIRE(popup->selectedCompletion() == "normal");

    // depending on the platform, some of these keys move the cursor, which updates the
    // completions and leaves none selected
    QTest::keyClick(searchBox, key, modifier);
    CHECK(popup->selectedCompletion() != "name");
    CHECK(popup->selectedCompletion() != "null");
    CHECK(searchBox->text() == "n");
  }

  SECTION("return with a modifier runs the search even if a completion is selected")
  {
    const auto modifier =
      GENERATE(Qt::ShiftModifier, Qt::ControlModifier, Qt::AltModifier);

    CAPTURE(modifier);

    emit qApp->focusChanged(nullptr, searchBox);
    QTest::keyClicks(searchBox, "ce");
    QTest::keyClick(searchBox, Qt::Key_Down);
    REQUIRE(popup->selectedCompletion() == "center");

    QTest::keyClick(searchBox, Qt::Key_Return, modifier);
    CHECK(searchBox->text() == "ce");
    CHECK(popup->completions().isEmpty());
    CHECK(popup->status() == "'ce' did not match anything");
  }

  SECTION("the keypad modifier doesn't affect the completion keys")
  {
    emit qApp->focusChanged(nullptr, searchBox);
    QTest::keyClicks(searchBox, "c");
    REQUIRE(popup->completions() == QStringList{"center", "classname"});

    // on macOS, the arrow keys always have this modifier
    QTest::keyClick(searchBox, Qt::Key_Down, Qt::KeypadModifier);
    CHECK(popup->selectedCompletion() == "center");

    QTest::keyClick(searchBox, Qt::Key_Down, Qt::KeypadModifier);
    CHECK(popup->selectedCompletion() == "classname");

    QTest::keyClick(searchBox, Qt::Key_Up, Qt::KeypadModifier);
    CHECK(popup->selectedCompletion() == "center");

    QTest::keyClick(searchBox, Qt::Key_Enter, Qt::KeypadModifier);
    CHECK(searchBox->text() == "center");
  }

  SECTION("tab inserts the first completion in place of the name around the cursor")
  {
    emit qApp->focusChanged(nullptr, searchBox);
    QTest::keyClicks(searchBox, "visible && loc");
    QTest::keyClick(searchBox, Qt::Key_Left);
    REQUIRE(popup->completions() == QStringList{"locked"});

    QTest::keyClick(searchBox, Qt::Key_Tab);
    CHECK(searchBox->text() == "visible && locked");
    CHECK(searchBox->cursorPosition() == 17);
    CHECK(popup->completions().isEmpty());
  }

  SECTION("return inserts the selected completion instead of running the search")
  {
    emit qApp->focusChanged(nullptr, searchBox);
    QTest::keyClicks(searchBox, "c");
    QTest::keyClick(searchBox, Qt::Key_Down);
    QTest::keyClick(searchBox, Qt::Key_Down);
    REQUIRE(popup->selectedCompletion() == "classname");

    QTest::keyClick(searchBox, Qt::Key_Return);
    CHECK(searchBox->text() == "classname");
    CHECK(popup->completions().isEmpty());
    CHECK(popup->status().isEmpty());
  }

  SECTION("return runs the search if no completion is selected")
  {
    emit qApp->focusChanged(nullptr, searchBox);
    QTest::keyClicks(searchBox, "ce");
    REQUIRE(popup->completions() == QStringList{"center"});

    QTest::keyClick(searchBox, Qt::Key_Return);
    CHECK(searchBox->text() == "ce");
    CHECK(popup->completions().isEmpty());
    CHECK(popup->status() == "'ce' did not match anything");
  }

  SECTION("clicking a completion inserts it")
  {
    emit qApp->focusChanged(nullptr, searchBox);
    QTest::keyClicks(searchBox, "c");
    QApplication::processEvents();

    auto* completionList =
      popup->findChild<QListWidget*>("SearchHelpPopup_CompletionList");
    REQUIRE(completionList != nullptr);
    REQUIRE(completionList->count() == 2);

    const auto itemCenter =
      completionList->visualItemRect(completionList->item(1)).center();
    QTest::mouseClick(completionList->viewport(), Qt::LeftButton, {}, itemCenter);

    CHECK(searchBox->text() == "classname");
    CHECK(popup->completions().isEmpty());
  }

  SECTION("an inserted completion is searched for once typing pauses")
  {
    emit qApp->focusChanged(nullptr, searchBox);
    setQueryText(*searchBox, "classname == 'info_player_start' && vis");
    REQUIRE(popup->completions() == QStringList{"visible"});

    // let the search for the text as typed run first
    REQUIRE(QTest::qWaitFor([&] { return !popup->status().isEmpty(); }, 5000));
    REQUIRE(map.selection().nodes == std::vector<mdl::Node*>{});

    QTest::keyClick(searchBox, Qt::Key_Tab);
    REQUIRE(searchBox->text() == "classname == 'info_player_start' && visible");

    REQUIRE(QTest::qWaitFor([&] { return map.selection().hasNodes(); }, 5000));
    CHECK(map.selection().nodes == std::vector<mdl::Node*>{playerStart});
  }

  SECTION("escape hides the completions before it hides the popup")
  {
    const auto modifier = GENERATE(Qt::NoModifier, Qt::ShiftModifier);

    CAPTURE(modifier);

    emit qApp->focusChanged(nullptr, searchBox);
    QTest::keyClicks(searchBox, "c");
    REQUIRE(!popup->completions().isEmpty());

    QTest::keyClick(searchBox, Qt::Key_Escape, modifier);
    CHECK(popup->completions().isEmpty());
    CHECK(popup->isVisible());

    QTest::keyClick(searchBox, Qt::Key_Escape, modifier);
    CHECK(!popup->isVisible());
  }

  SECTION("the popup follows the search box when a widget containing it moves")
  {
    auto container = QWidget{};
    container.resize(600, 40);

    auto* containedPanel = new SearchPanel{appController, document, &container};
    containedPanel->resize(400, 40);
    container.show();
    QApplication::processEvents();

    auto* containedSearchBox =
      containedPanel->findChild<QLineEdit*>("SearchPanel_SearchBox");
    auto* containedPopup = containedPanel->findChild<SearchHelpPopup*>();

    emit qApp->focusChanged(nullptr, containedSearchBox);
    REQUIRE(containedPopup->isVisible());

    containedPanel->move(100, 0);
    QApplication::processEvents();

    CHECK(
      containedPopup->pos()
      == containedSearchBox->mapToGlobal(QPoint{0, containedSearchBox->height()}));
  }
}

} // namespace tb::ui
