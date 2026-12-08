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

#include "kd/struct_io.h"

#include <chrono>
#include <ostream>

namespace tb::fs
{

std::ostream& operator<<(std::ostream& lhs, const DiskFileStamp& rhs)
{
  // The representation of file_time_type is not necessarily streamable, and converting it
  // to nanoseconds can overflow because its epoch is implementation defined.
  const auto lastWriteTime = std::chrono::duration_cast<std::chrono::microseconds>(
    rhs.lastWriteTime.time_since_epoch());

  kdl::struct_stream{lhs} << "DiskFileStamp"
                          << "path" << rhs.path << "lastWriteTime"
                          << lastWriteTime.count() << "size" << rhs.size;
  return lhs;
}

} // namespace tb::fs
