/*
 Copyright (C) 2027 Kristian Duske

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

#include <QAbstractSpinBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QString>
#include <QWidget>

#include "ui/DrawShapeToolExtensionPages.h"
#include "ui/DrawShapeToolParameters.h"
#include "ui/MapDocument.h"
#include "ui/MapDocumentFixture.h"

#include "kd/contracts.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{

namespace
{

// Replaces the text in the same way as pasting does, that is, subject to validation
void pasteText(QAbstractSpinBox& spinBox, const QString& text)
{
  auto* lineEdit = spinBox.findChild<QLineEdit*>();
  contract_assert(lineEdit != nullptr);

  lineEdit->selectAll();
  lineEdit->insert(text);
}

} // namespace

TEST_CASE("DrawShapeToolExtensionPages")
{
  auto fixture = MapDocumentFixture{};
  auto& document = fixture.create();

  auto parameters = DrawShapeToolParameters{};
  auto parent = QWidget{};

  SECTION("createDrawShapeToolExtensionPages")
  {
    const auto pages = createDrawShapeToolExtensionPages(document, parameters, &parent);

    SECTION("pasting a thickness updates all thickness boxes")
    {
      auto* archPage = parent.findChild<DrawShapeToolArchShapeExtensionPage*>();
      auto* cylinderPage = parent.findChild<DrawShapeToolCylinderShapeExtensionPage*>();
      REQUIRE(archPage != nullptr);
      REQUIRE(cylinderPage != nullptr);

      const auto* boxName = "DrawShapeToolExtensionPage_ThicknessBox";
      auto* archBox = archPage->findChild<QDoubleSpinBox*>(boxName);
      auto* cylinderBox = cylinderPage->findChild<QDoubleSpinBox*>(boxName);
      REQUIRE(archBox != nullptr);
      REQUIRE(cylinderBox != nullptr);

      const auto thickness = GENERATE(1, 128, 129, 1024);
      const auto pasteIntoArchBox = GENERATE(true, false);
      CAPTURE(thickness, pasteIntoArchBox);

      pasteText(pasteIntoArchBox ? *archBox : *cylinderBox, QString::number(thickness));

      CHECK(parameters.thickness() == double(thickness));
      CHECK(archBox->value() == double(thickness));
      CHECK(cylinderBox->value() == double(thickness));
    }

    SECTION("pasting invalid values into the spin boxes of any page")
    {
      const auto* text =
        GENERATE("", "0", "-1", "129", "1025", "99999999999", "nan", "a");
      CAPTURE(text);

      for (auto* page : pages)
      {
        for (auto* spinBox : page->findChildren<QAbstractSpinBox*>())
        {
          pasteText(*spinBox, text);
          spinBox->interpretText();
          CHECK(spinBox->hasAcceptableInput());
        }
      }
    }
  }
}

} // namespace tb::ui
