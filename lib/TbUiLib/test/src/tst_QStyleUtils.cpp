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

#include <QIcon>
#include <QImage>
#include <QSize>
#include <QWidget>

#include "ui/ImageUtils.h"
#include "ui/QStyleUtils.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{

TEST_CASE("QStyleUtils")
{
  SECTION("setWindowIconTB")
  {
    SECTION("Provides common icon sizes without scaling")
    {
      const auto length = GENERATE(16, 24, 32, 48, 64, 128, 256);
      const auto size = QSize{length, length};

      CAPTURE(length);

      auto window = QWidget{};
      setWindowIconTB(&window);

      const auto image = window.windowIcon().pixmap(size).toImage();
      REQUIRE(!image.isNull());
      CHECK(image == loadSVGPixmap("AppIcon.svg", size).toImage());
    }
  }
}

} // namespace tb::ui
