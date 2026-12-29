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

#include "mdl/CatchConfig.h"
#include "mdl/PropertyDefinition.h"

#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("PropertyDefinition")
{
  SECTION("defaultValue")
  {
    SECTION("Flags")
    {
      const auto flags = std::vector<PropertyValueTypes::Flag>{
        {1, "flag1", ""},
        {2, "flag2", ""},
        {4, "flag3", ""},
      };

      const auto noFlagsOn =
        PropertyDefinition{"spawnflags", PropertyValueTypes::Flags{flags}, "", ""};
      const auto someFlagsOn =
        PropertyDefinition{"spawnflags", PropertyValueTypes::Flags{flags, 5}, "", ""};

      CHECK(PropertyDefinition::defaultValue(noFlagsOn) == "0");
      CHECK(PropertyDefinition::defaultValue(someFlagsOn) == "5");
    }
  }
}

} // namespace tb::mdl
