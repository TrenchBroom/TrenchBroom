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

#include <QAbstractItemView>
#include <QComboBox>
#include <QLineEdit>
#include <QtTest/QTest>

#include "mdl/AssetManager.h"
#include "mdl/EditorContext.h"
#include "mdl/EntityDefinitionManager.h"
#include "mdl/EntityNode.h"
#include "mdl/LayerNode.h" // IWYU pragma: keep
#include "mdl/Map.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"
#include "ui/SmartPropertyEditorManager.h"

#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

void pickItem(QComboBox& comboBox, const int index)
{
  comboBox.showPopup();
  comboBox.view()->setCurrentIndex(comboBox.model()->index(index, 0));
  QTest::keyClick(comboBox.view(), Qt::Key_Return);
}

} // namespace

TEST_CASE("SmartChoiceEditor")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();
  auto& map = document.map();

  map.assetManager().entityDefinitionManager().setDefinitions({
    {"item_key",
     {},
     "",
     {
       {"mdl",
        mdl::PropertyValueTypes::Choice{{
          {"progs/medieval.mdl", "Medieval key"},
          {"progs/base.mdl", "Base key"},
          {"progs/skin:1.mdl", "Key with colon"},
        }},
        "",
        ""},
     },
     mdl::PointEntityDefinition{}},
  });

  auto* entityNode = mdl::addNode(
    map,
    *map.editorContext().currentLayer(),
    std::make_unique<mdl::EntityNode>(mdl::Entity{{
      {"classname", "item_key"},
      {"mdl", "progs/medieval.mdl"},
    }}));
  mdl::selectNodes(map, {entityNode});

  auto manager = SmartPropertyEditorManager{document};
  manager.switchEditor("mdl", map.selection().allEntities());
  manager.show();

  auto* comboBox = manager.findChild<QComboBox*>("SmartChoiceEditor_ComboBox");
  REQUIRE(comboBox != nullptr);
  REQUIRE(comboBox->count() == 3);
  REQUIRE(comboBox->currentText() == "progs/medieval.mdl");

  // every value that the property takes on, including intermediate ones
  auto values = std::vector<std::string>{};
  const auto connection = document.documentDidChangeNotifier.connect(
    [&](auto&&...) { values.push_back(*entityNode->entity().property("mdl")); });

  SECTION("picking an item only sets its value")
  {
    pickItem(*comboBox, 1);

    CHECK(values == std::vector<std::string>{"progs/base.mdl"});
    CHECK(comboBox->currentText() == "progs/base.mdl");
  }

  SECTION("picking the current item does not set its label")
  {
    pickItem(*comboBox, 0);

    CHECK(values == std::vector<std::string>{"progs/medieval.mdl"});
    CHECK(comboBox->currentText() == "progs/medieval.mdl");
  }

  SECTION("picking an item whose value contains a colon")
  {
    pickItem(*comboBox, 2);

    CHECK(values == std::vector<std::string>{"progs/skin:1.mdl"});
  }

  SECTION("typing a custom value")
  {
    comboBox->lineEdit()->selectAll();
    QTest::keyClicks(comboBox->lineEdit(), "a:b");

    CHECK(values == std::vector<std::string>{"a", "a:", "a:b"});

    QTest::keyClick(comboBox->lineEdit(), Qt::Key_Return);

    CHECK(values.back() == "a:b");
    CHECK(comboBox->currentText() == "a:b");
  }

  SECTION("typing with keyboard focus")
  {
    manager.activateWindow();
    REQUIRE(QTest::qWaitForWindowActive(&manager));
    comboBox->lineEdit()->setFocus();
    REQUIRE(comboBox->lineEdit()->hasFocus());

    SECTION("keeps the focus and the cursor position")
    {
      comboBox->lineEdit()->setCursorPosition(0);
      QTest::keyClicks(comboBox->lineEdit(), "xy");

      CHECK(comboBox->lineEdit()->hasFocus());
      CHECK(comboBox->lineEdit()->cursorPosition() == 2);
      CHECK(values.back() == "xyprogs/medieval.mdl");
    }

    SECTION("accepting a completion only sets its value")
    {
      comboBox->lineEdit()->selectAll();
      QTest::keyClicks(comboBox->lineEdit(), "progs/b");

      CHECK(values.back() == "progs/b");
      CHECK(comboBox->currentText() == "progs/base.mdl : Base key");

      QTest::keyClick(comboBox->lineEdit(), Qt::Key_Return);

      CHECK(values.back() == "progs/base.mdl");
      CHECK(comboBox->currentText() == "progs/base.mdl");
    }
  }
}

} // namespace tb::ui
