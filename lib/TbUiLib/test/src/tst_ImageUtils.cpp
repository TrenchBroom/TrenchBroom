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
#include <QSize>

#include "TestEnvironment.h"
#include "ui/ImageUtils.h"

#include <tuple>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{

TEST_CASE("ImageUtils")
{
  SECTION("loadSVGPixmap")
  {
    SECTION("Scales the image to fit into the given size")
    {
      // the image is 200x100
      const auto imagePath = getFixtureRoot() / "test/ui/ImageUtils/200x100.svg";

      using T = std::tuple<int, int, int, int>;

      // clang-format off
      const auto
      [width, height, expectedWidth, expectedHeight] = GENERATE(values<T>({
      {200,   100,    200,           100},
      {50,    50,     50,            25},
      {400,   50,     100,           50},
      {400,   400,    400,           200},
      }));
      // clang-format on

      CAPTURE(width, height);

      const auto pixmap = loadSVGPixmap(imagePath, QSize{width, height});
      CHECK(pixmap.deviceIndependentSize().width() == expectedWidth);
      CHECK(pixmap.deviceIndependentSize().height() == expectedHeight);
      CHECK(pixmap.devicePixelRatio() == qApp->devicePixelRatio());
    }
  }
}

} // namespace tb::ui
