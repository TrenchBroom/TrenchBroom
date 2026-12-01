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

#pragma once

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <variant>

namespace tb::fs
{

/**
 * Identifies the state of a file on the disk.
 *
 * If two stamps differ, then the file may have been modified between the times at which
 * the stamps were taken. This includes a file that was replaced with an older file.
 */
struct DiskFileStamp
{
  std::filesystem::path path;
  std::filesystem::file_time_type lastWriteTime;
  std::uintmax_t size;

  friend bool operator==(const DiskFileStamp& lhs, const DiskFileStamp& rhs) = default;
};

std::ostream& operator<<(std::ostream& lhs, const DiskFileStamp& rhs);

using FileStamp = std::variant<DiskFileStamp>;

} // namespace tb::fs
