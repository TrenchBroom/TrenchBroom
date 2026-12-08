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

#include "fs/FileStamp.h"

#include <chrono>
#include <filesystem>

#include <catch2/catch_test_macros.hpp>

namespace tb::fs
{
using namespace std::chrono_literals;

TEST_CASE("DiskFileStamp")
{
  SECTION("operator==")
  {
    const auto time = std::filesystem::file_time_type{} + 10h;
    const auto stamp = DiskFileStamp{"some/path", time, 1};

    CHECK(stamp == DiskFileStamp{"some/path", time, 1});
    CHECK(stamp != DiskFileStamp{"other/path", time, 1});
    CHECK(stamp != DiskFileStamp{"some/path", time + 1ms, 1});
    CHECK(stamp != DiskFileStamp{"some/path", time - 1ms, 1});
    CHECK(stamp != DiskFileStamp{"some/path", time, 2});
  }
}

} // namespace tb::fs
