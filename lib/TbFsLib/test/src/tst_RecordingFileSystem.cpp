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

#include "Matchers.h"
#include "fs/DiskFileSystem.h"
#include "fs/File.h"
#include "fs/FileSystemMetadata.h"
#include "fs/FileSystemRecord.h"
#include "fs/PathInfo.h"
#include "fs/PathMatcher.h"
#include "fs/RecordingFileSystem.h"
#include "fs/TestEnvironment.h"
#include "fs/TestFileSystem.h"
#include "fs/TraversalMode.h"

#include "kd/result.h"

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>

#include <catch2/catch_test_macros.hpp>

namespace tb::fs
{

TEST_CASE("RecordingFileSystem")
{
  auto record = FileSystemRecord{};

  SECTION("forwards to the other file system")
  {
    auto env = TestEnvironment{[](auto& e) {
      e.createDirectory("dir");
      e.createFile("dir/file.txt", "some content");
      e.createFile("dir/file.map", "some map");
    }};

    const auto diskFs = DiskFileSystem{env.dir()};
    const auto fs = RecordingFileSystem{diskFs, record};

    SECTION("makeAbsolute")
    {
      CHECK(fs.makeAbsolute("dir/file.txt") == diskFs.makeAbsolute("dir/file.txt"));
    }

    SECTION("pathInfo")
    {
      CHECK(fs.pathInfo("dir") == PathInfo::Directory);
      CHECK(fs.pathInfo("dir/file.txt") == PathInfo::File);
      CHECK(fs.pathInfo("does_not_exist") == PathInfo::Unknown);
    }

    SECTION("fileStamp")
    {
      REQUIRE(diskFs.fileStamp("dir/file.txt") != std::nullopt);
      CHECK(fs.fileStamp("dir/file.txt") == diskFs.fileStamp("dir/file.txt"));
      CHECK(fs.fileStamp("does_not_exist") == std::nullopt);
    }

    SECTION("find")
    {
      CHECK_THAT(
        fs.find("dir", TraversalMode::Flat),
        MatchesPathsResult({"dir/file.txt", "dir/file.map"}));
      CHECK_THAT(
        fs.find("dir", TraversalMode::Flat, makeExtensionPathMatcher({".map"})),
        MatchesPathsResult({"dir/file.map"}));
      CHECK(
        fs.find("does_not_exist", TraversalMode::Flat)
        == diskFs.find("does_not_exist", TraversalMode::Flat));
    }

    SECTION("openFile")
    {
      const auto file = fs.openFile("dir/file.txt") | kdl::value();
      CHECK(file->reader().readString(file->size()) == "some content");
      CHECK(fs.openFile("does_not_exist") == diskFs.openFile("does_not_exist"));
    }
  }

  SECTION("metadata")
  {
    const auto metadata = std::unordered_map<std::string, FileSystemMetadata>{
      {"key", FileSystemMetadata{std::filesystem::path{"/some/path"}}},
    };
    const auto testFs = TestFileSystem{
      Entry{DirectoryEntry{"", {FileEntry{"file", makeObjectFile(1)}}}}, metadata};
    const auto fs = RecordingFileSystem{testFs, record};

    CHECK_THAT(fs.metadata("file", "key"), MatchesPointer(metadata.at("key")));
    CHECK(fs.metadata("file", "other_key") == nullptr);
  }

  SECTION("reload returns an error")
  {
    const auto testFs = TestFileSystem{Entry{DirectoryEntry{"", {}}}, {}};
    auto fs = RecordingFileSystem{testFs, record};

    CHECK(fs.reload().is_error());
  }
}

} // namespace tb::fs
