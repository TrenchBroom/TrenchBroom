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

#include "fs/DiskFileSystem.h"
#include "fs/File.h"
#include "fs/FileSystemRecord.h"
#include "fs/PathInfo.h"
#include "fs/PathMatcher.h"
#include "fs/RecordingFileSystem.h"
#include "fs/TestEnvironment.h"
#include "fs/TestFileSystem.h"
#include "fs/TraversalMode.h"
#include "fs/VirtualFileSystem.h"

#include "kd/result.h"

#include <chrono>
#include <filesystem>
#include <memory>

#include <catch2/catch_test_macros.hpp>

namespace tb::fs
{

namespace
{

/**
 * Changes the modification time of a file right after it was opened.
 */
class ModifyingFileSystem : public DiskFileSystem
{
public:
  using DiskFileSystem::DiskFileSystem;

protected:
  Result<std::shared_ptr<File>> doOpenFile(
    const std::filesystem::path& path) const override
  {
    auto result = DiskFileSystem::doOpenFile(path);

    const auto absPath = m_root / path;
    std::filesystem::last_write_time(
      absPath, std::filesystem::last_write_time(absPath) + std::chrono::seconds{1});
    return result;
  }
};

} // namespace

TEST_CASE("FileSystemRecord")
{
  auto env = TestEnvironment{[](auto& e) {
    e.createDirectory("dir");
    e.createDirectory("dir/nested");
    e.createDirectory("other");
    e.createFile("dir/file.txt", "some content");
    e.createFile("other/file.txt", "some other content");
  }};

  auto overridingEnv = TestEnvironment{[](auto& e) {
    e.createDirectory("dir");
    e.createFile("dir/file.txt", "some content");
  }};

  auto vfs = VirtualFileSystem{};
  vfs.mount("", std::make_unique<DiskFileSystem>(env.dir()));

  auto record = FileSystemRecord{};
  const auto fs = RecordingFileSystem{vfs, record};

  SECTION("isUpToDate")
  {
    SECTION("an empty record is up to date")
    {
      CHECK(record.isUpToDate(vfs));
    }

    SECTION("when a file was opened")
    {
      REQUIRE(fs.openFile("dir/file.txt").is_success());
      REQUIRE(record.isUpToDate(vfs));

      SECTION("the record is up to date if the file system is reloaded")
      {
        REQUIRE(vfs.reload().is_success());
        CHECK(record.isUpToDate(vfs));
      }

      SECTION("the record is up to date if the file system is mounted again")
      {
        vfs.unmountAll();
        CHECK(!record.isUpToDate(vfs));

        vfs.mount("", std::make_unique<DiskFileSystem>(env.dir()));
        CHECK(record.isUpToDate(vfs));
      }

      SECTION("the record is up to date if other files change")
      {
        env.createFileAtomically("other/file.txt", "changed other content");
        env.createFile("dir/new_file.txt", "new content");
        REQUIRE(vfs.reload().is_success());

        CHECK(record.isUpToDate(vfs));
      }

      SECTION("the record is outdated if the file is modified")
      {
        env.createFileAtomically("dir/file.txt", "same length!");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }

      SECTION("the record is outdated if the file is removed")
      {
        env.remove("dir/file.txt");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }

      SECTION("the record is outdated while the file is overridden by another file")
      {
        const auto id =
          vfs.mount("", std::make_unique<DiskFileSystem>(overridingEnv.dir()));
        CHECK(!record.isUpToDate(vfs));

        vfs.unmount(id);
        CHECK(record.isUpToDate(vfs));
      }

      SECTION("the record is outdated if the file is replaced by a directory")
      {
        env.remove("dir/file.txt");
        env.createDirectory("dir/file.txt");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }
    }

    SECTION("when a file was modified right after it was opened")
    {
      const auto modifyingFs = ModifyingFileSystem{env.dir()};
      REQUIRE(
        RecordingFileSystem{modifyingFs, record}.openFile("dir/file.txt").is_success());

      CHECK(!record.isUpToDate(modifyingFs));
    }

    SECTION("when a file was modified before it was opened again")
    {
      REQUIRE(fs.openFile("dir/file.txt").is_success());
      env.createFileAtomically("dir/file.txt", "changed content");
      REQUIRE(fs.openFile("dir/file.txt").is_success());

      CHECK(!record.isUpToDate(vfs));
    }

    SECTION("when a file could not be opened")
    {
      REQUIRE(fs.openFile("dir/missing.txt").is_error());
      CHECK(record.isUpToDate(vfs));

      SECTION("the record is outdated if the file is added")
      {
        env.createFile("dir/missing.txt", "new content");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }
    }

    SECTION("when a path was looked up")
    {
      REQUIRE(fs.pathInfo("dir/file.txt") == PathInfo::File);
      REQUIRE(fs.pathInfo("dir/missing.txt") == PathInfo::Unknown);
      REQUIRE(record.isUpToDate(vfs));

      SECTION("the record is up to date if the file is modified")
      {
        env.createFileAtomically("dir/file.txt", "changed content");
        REQUIRE(vfs.reload().is_success());

        CHECK(record.isUpToDate(vfs));
      }

      SECTION("the record is outdated if an existing file is removed")
      {
        env.remove("dir/file.txt");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }

      SECTION("the record is outdated if a missing file is added")
      {
        env.createFile("dir/missing.txt", "new content");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }
    }

    SECTION("when a directory was searched")
    {
      REQUIRE(fs.find("dir", TraversalMode::Flat, makeExtensionPathMatcher({".txt"}))
                .is_success());
      REQUIRE(record.isUpToDate(vfs));

      SECTION("the record is up to date if files in other directories are added")
      {
        env.createFile("other/new_file.txt", "new content");
        env.createFile("dir/nested/new_file.txt", "new content");
        REQUIRE(vfs.reload().is_success());

        CHECK(record.isUpToDate(vfs));
      }

      SECTION("the record is outdated if a file is added")
      {
        env.createFile("dir/new_file.txt", "new content");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }

      SECTION("the record is outdated if a file that doesn't match is added")
      {
        // the path matcher cannot be recorded
        env.createFile("dir/new_file.map", "new content");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }

      SECTION("the record is outdated if a file is removed")
      {
        env.remove("dir/file.txt");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }
    }

    SECTION("when a directory was searched recursively")
    {
      REQUIRE(fs.find("dir", TraversalMode::Recursive).is_success());
      REQUIRE(record.isUpToDate(vfs));

      SECTION("the record is outdated if a nested file is added")
      {
        env.createFile("dir/nested/new_file.txt", "new content");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }
    }

    SECTION("when a missing directory was searched")
    {
      REQUIRE(fs.find("missing", TraversalMode::Flat).is_error());
      CHECK(record.isUpToDate(vfs));

      SECTION("the record is outdated if the directory is added")
      {
        env.createDirectory("missing");
        REQUIRE(vfs.reload().is_success());

        CHECK(!record.isUpToDate(vfs));
      }
    }

    SECTION("when a file without a stamp was opened")
    {
      const auto testFs = TestFileSystem{
        Entry{DirectoryEntry{"", {FileEntry{"file", makeObjectFile(1)}}}}, {}};
      REQUIRE(testFs.fileStamp("file") == std::nullopt);

      const auto recordingTestFs = RecordingFileSystem{testFs, record};
      REQUIRE(recordingTestFs.openFile("file").is_success());

      CHECK(!record.isUpToDate(testFs));
    }
  }
}

} // namespace tb::fs
