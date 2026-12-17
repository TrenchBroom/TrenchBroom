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

#include "PreferenceOverride.h"
#include "TestPreferenceStore.h"
#include "base/Preference.h"
#include "base/PreferenceManager.h"

#include "kd/invoke.h"

#include <memory>
#include <string>

#include <catch2/catch_test_macros.hpp>

namespace tb
{

TEST_CASE("PreferenceOverride")
{
  PreferenceManager::createInstance(std::make_unique<TestPreferenceStore>(), true);
  auto destroyInstance = kdl::invoke_later{[] { PreferenceManager::destroyInstance(); }};

  auto preference = Preference<std::string>{"Test/Preference", "default"};
  setPref(preference, "previous");

  SECTION("constructor sets the preference")
  {
    const auto preferenceOverride = PreferenceOverride{preference, "temporary"};

    CHECK(pref(preference) == "temporary");
  }

  SECTION("destructor restores the previous value")
  {
    {
      const auto preferenceOverride = PreferenceOverride{preference, "temporary"};
    }

    CHECK(pref(preference) == "previous");
  }
}

} // namespace tb
