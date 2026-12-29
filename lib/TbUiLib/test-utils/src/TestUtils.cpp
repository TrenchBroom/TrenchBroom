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

#include "ui/TestUtils.h"

#include <QGuiApplication>
#include <QTest>
#include <QWidget>

namespace tb::ui
{

void waitUntilApplicationIsActive()
{
  const auto isActive = []() {
    return QGuiApplication::applicationState() == Qt::ApplicationActive;
  };

  if (QGuiApplication::platformName() == "cocoa" && !isActive())
  {
    // The application only becomes active if it has a visible window
    auto window = QWidget{};
    window.show();
    [[maybe_unused]] const auto success = QTest::qWaitFor(isActive, 5000);
  }
}

} // namespace tb::ui
