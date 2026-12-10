/*
 Copyright (C) 2023 Kristian Duske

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
#include "fs/DiskIO.h"
#include "fs/File.h"
#include "fs/FileSystemMetadata.h"
#include "fs/PathInfo.h"
#include "fs/TestEnvironment.h"
#include "fs/TestFileSystem.h"
#include "fs/TraversalMode.h"
#include "fs/VirtualFileSystem.h"

#include "kd/ranges/concat_view.h"
#include "kd/ranges/repeat_view.h"
#include "kd/ranges/to.h"
#include "kd/result.h"

#include <fmt/format.h>
#include <fmt/std.h>

#include <optional>
#include <thread>
#include <tuple>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::fs
{

TEST_CASE("VirtualFileSystem")
{
  SECTION("reload")
  {
    // TestFileSystem has no mutable backing state to observe a reload against, so this
    // uses real DiskFileSystem mounts to confirm reload() propagates to every mount
    // point, not just the first one.
    auto env1 = TestEnvironment{[](auto& e) { e.createDirectory("dir"); }};
    auto env2 = TestEnvironment{[](auto& e) { e.createDirectory("dir"); }};

    auto vfs = VirtualFileSystem{};
    vfs.mount("fs1", std::make_unique<DiskFileSystem>(env1.dir()));
    vfs.mount("fs2", std::make_unique<DiskFileSystem>(env2.dir()));

    CHECK(vfs.pathInfo("fs1/newFile.txt") == fs::PathInfo::Unknown);
    CHECK(vfs.pathInfo("fs2/newFile.txt") == fs::PathInfo::Unknown);

    // bypass the mounted DiskFileSystems and mutate their backing directories directly
    env1.createFile("newFile.txt", "content1");
    env2.createFile("newFile.txt", "content2");

    // the mounted DiskFileSystems' caches are stale until reload() is called
    CHECK(vfs.pathInfo("fs1/newFile.txt") == fs::PathInfo::Unknown);
    CHECK(vfs.pathInfo("fs2/newFile.txt") == fs::PathInfo::Unknown);

    CHECK(vfs.reload() == Result<void>{});
    CHECK(vfs.pathInfo("fs1/newFile.txt") == fs::PathInfo::File);
    CHECK(vfs.pathInfo("fs2/newFile.txt") == fs::PathInfo::File);
  }

  SECTION("concurrent reload/mount/unmount vs. reads")
  {
    using ThreadFunc = std::function<void()>;

    // Runs mount()/unmount() from one thread concurrently with pathInfo()/find()/
    // openFile() from other threads on the same VirtualFileSystem. Not a deterministic
    // assertion of absence-of-race (that's what running this under -DTB_ENABLE_TSAN=ON is
    // for) - this just exercises the pattern under contention, with a fixed iteration
    // count so it terminates (a lock-ordering bug here would hang or crash rather than
    // fail an assertion).
    //
    // The writer also reloads the mounted DiskFileSystem, so that its cache lock is
    // exercised together with VirtualFileSystem's mount-point lock.
    auto env = TestEnvironment{[](auto& e) {
      e.createDirectory("dir");
      e.createFile("dir/file.txt", "some content");
    }};

    auto vfs = VirtualFileSystem{};
    vfs.mount("", std::make_unique<DiskFileSystem>(env.dir()));

    constexpr auto numReaderThreads = 4;
    constexpr auto numIterations = 500;

    auto writer = ThreadFunc{[&]() {
      for (auto i = 0; i < numIterations; ++i)
      {
        std::ignore = vfs.reload();

        auto fs = std::make_unique<DiskFileSystem>(env.dir());
        const auto id = vfs.mount("mnt", std::move(fs));
        vfs.unmount(id);
      }
    }};

    auto reader = ThreadFunc{[&]() {
      for (auto i = 0; i < numIterations; ++i)
      {
        static_cast<void>(vfs.pathInfo("dir"));
        static_cast<void>(vfs.find("dir", fs::TraversalMode::Flat));
        static_cast<void>(vfs.openFile("dir/file.txt"));
      }
    }};

    auto threads =
      kdl::views::concat(
        std::views::single(writer), kdl::views::repeat(reader, numReaderThreads))
      | std::views::transform([](auto func) { return std::thread{std::move(func)}; })
      | kdl::ranges::to<std::vector>();

    for (auto& thread : threads)
    {
      thread.join();
    }

    // the mount()/unmount() pairs in the writer thread should have left the original
    // mount point as the only one remaining
    CHECK(vfs.pathInfo("dir") == fs::PathInfo::Directory);
  }

  SECTION("makeAbsolute")
  {
    SECTION("for a path that resolves but does not exist")
    {
      // DiskFileSystem::makeAbsolute succeeds for any path that doesn't escape the
      // root, regardless of whether it actually exists, so this exercises the branch
      // where makeAbsolute succeeds on a mount but pathInfo on that same mount is
      // Unknown
      auto env = TestEnvironment{};

      auto vfs = VirtualFileSystem{};
      vfs.mount("", std::make_unique<DiskFileSystem>(env.dir()));

      CHECK(
        vfs.makeAbsolute("does_not_exist.txt")
        == Result<std::filesystem::path>{Error{fmt::format(
          "Failed to make absolute path of {}",
          std::filesystem::path{"does_not_exist.txt"})}});
    }

    SECTION("when the mounted file system itself fails")
    {
      // the suffix handed to the mounted file system can still start with ".." (the
      // mount point match is purely a component-wise prefix check on the raw path),
      // and DiskFileSystem::makeAbsolute rejects any path starting with "..", so this
      // exercises the branch where makeAbsolute on the mount fails outright, not just
      // where it succeeds for a path that doesn't exist
      auto env = TestEnvironment{};

      auto vfs = VirtualFileSystem{};
      vfs.mount("sub", std::make_unique<DiskFileSystem>(env.dir()));

      CHECK(
        vfs.makeAbsolute("sub/../foo")
        == Result<std::filesystem::path>{Error{fmt::format(
          "Failed to make absolute path of {}", std::filesystem::path{"sub/../foo"})}});
    }
  }

  SECTION("unmount and unmountAll")
  {
    auto env = TestEnvironment{[](auto& e) { e.createDirectory("dir"); }};

    auto vfs = VirtualFileSystem{};
    const auto id1 = vfs.mount("mnt1", std::make_unique<DiskFileSystem>(env.dir()));
    const auto id2 = vfs.mount("mnt2", std::make_unique<DiskFileSystem>(env.dir()));

    CHECK(id1 != id2);
    CHECK_FALSE(id1 == id2);

    SECTION("unmount")
    {
      CHECK(vfs.pathInfo("mnt1/dir") == fs::PathInfo::Directory);

      CHECK(vfs.unmount(id1));
      CHECK(vfs.pathInfo("mnt1/dir") == fs::PathInfo::Unknown);
      CHECK(vfs.pathInfo("mnt2/dir") == fs::PathInfo::Directory);

      // id1 is no longer mounted, so unmounting it again must fail rather than
      // removing some other mount point
      CHECK(!vfs.unmount(id1));
      CHECK(vfs.pathInfo("mnt2/dir") == fs::PathInfo::Directory);
    }

    SECTION("unmountAll")
    {
      vfs.unmountAll();
      CHECK(vfs.pathInfo("mnt1/dir") == fs::PathInfo::Unknown);
      CHECK(vfs.pathInfo("mnt2/dir") == fs::PathInfo::Unknown);
    }
  }

  SECTION("fileStamp")
  {
    auto env1 = TestEnvironment{[](auto& e) {
      e.createFile("both.txt", "1");
      e.createFile("only1.txt", "1");
      e.createFile("shadowed", "1");
    }};
    auto env2 = TestEnvironment{[](auto& e) {
      e.createFile("both.txt", "2");
      e.createDirectory("shadowed");
    }};

    const auto stamp = [](const auto& env, const auto& filename) {
      return std::optional<FileStamp>{Disk::fileStamp(env.dir() / filename)};
    };

    auto vfs = VirtualFileSystem{};
    CHECK(vfs.fileStamp("both.txt") == std::nullopt);

    vfs.mount("", std::make_unique<DiskFileSystem>(env1.dir()));
    vfs.mount("mnt", std::make_unique<DiskFileSystem>(env2.dir()));

    CHECK(vfs.fileStamp("both.txt") == stamp(env1, "both.txt"));
    CHECK(vfs.fileStamp("shadowed") == stamp(env1, "shadowed"));
    CHECK(vfs.fileStamp("mnt/both.txt") == stamp(env2, "both.txt"));
    CHECK(vfs.fileStamp("mnt/only1.txt") == std::nullopt);
    CHECK(vfs.fileStamp("mnt") == std::nullopt);
    CHECK(vfs.fileStamp("does_not_exist.txt") == std::nullopt);

    // now env2 overrides env1
    vfs.mount("", std::make_unique<DiskFileSystem>(env2.dir()));

    CHECK(vfs.fileStamp("both.txt") == stamp(env2, "both.txt"));
    CHECK(vfs.fileStamp("only1.txt") == stamp(env1, "only1.txt"));

    // the file is overridden by a directory
    CHECK(vfs.fileStamp("shadowed") == std::nullopt);
  }

  auto vfs = VirtualFileSystem{};

  SECTION("if nothing is mounted")
  {
    SECTION("makeAbsolute")
    {
      CHECK(
        vfs.makeAbsolute("")
        == Result<std::filesystem::path>{Error{
          fmt::format("Failed to make absolute path of {}", std::filesystem::path{""})}});
      CHECK(
        vfs.makeAbsolute("foo/bar")
        == Result<std::filesystem::path>{Error{fmt::format(
          "Failed to make absolute path of {}", std::filesystem::path{"foo/bar"})}});
    }

    SECTION("pathInfo")
    {
      CHECK(vfs.pathInfo("") == fs::PathInfo::Unknown);
      CHECK(vfs.pathInfo("foo/bar") == fs::PathInfo::Unknown);
    }

    SECTION("find")
    {
      CHECK(
        vfs.find("", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{Error{fmt::format(
          "Path {} does not denote a directory", std::filesystem::path{""})}});
      CHECK(
        vfs.find("foo/bar", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{Error{fmt::format(
          "Path {} does not denote a directory", std::filesystem::path{"foo/bar"})}});
      ;
    }

    SECTION("openFile")
    {
      CHECK(
        vfs.openFile("")
        == Result<std::shared_ptr<File>>{
          Error{fmt::format("{} not found", std::filesystem::path{""})}});
      CHECK(
        vfs.openFile("foo")
        == Result<std::shared_ptr<File>>{
          Error{fmt::format("{} not found", std::filesystem::path{"foo"})}});
      CHECK(
        vfs.openFile("foo/bar")
        == Result<std::shared_ptr<File>>{
          Error{fmt::format("{} not found", std::filesystem::path{"foo/bar"})}});
    }
  }

  SECTION("with a file system mounted at the root")
  {
    auto foo_bar_baz = makeObjectFile(1);
    auto bar_foo = makeObjectFile(2);
    auto md = std::unordered_map<std::string, FileSystemMetadata>{
      {"key1", FileSystemMetadata{std::filesystem::path{"/some/path"}}},
    };

    vfs.mount(
      "",
      std::make_unique<TestFileSystem>(
        Entry{DirectoryEntry{
          "",
          {
            DirectoryEntry{
              "foo",
              {
                DirectoryEntry{
                  "bar",
                  {
                    FileEntry{"baz", foo_bar_baz},
                  }},
              }},
            DirectoryEntry{
              "bar",
              {
                FileEntry{"foo", bar_foo},
              }},
          }}},
        md));

    SECTION("makeAbsolute")
    {
      CHECK(vfs.makeAbsolute("") == "/");
      CHECK(vfs.makeAbsolute("foo") == "/foo");
      CHECK(vfs.makeAbsolute("foo/bar") == "/foo/bar");
    }

    SECTION("pathInfo")
    {
      CHECK(vfs.pathInfo("") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo/bar") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo/bar/baz") == fs::PathInfo::File);
      CHECK(vfs.pathInfo("foo/baz") == fs::PathInfo::Unknown);
    }

    SECTION("metadata")
    {
      CHECK_THAT(vfs.metadata("", "key1"), MatchesPointer(md.at("key1")));
      CHECK_THAT(vfs.metadata("foo", "key1"), MatchesPointer(md.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar", "key1"), MatchesPointer(md.at("key1")));
      CHECK(vfs.metadata("foo/bar", "key2") == nullptr);
      CHECK(vfs.metadata("does/not/exist", "key1") == nullptr);
    }

    SECTION("find")
    {
      CHECK(
        vfs.find("", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "bar",
        }});
      CHECK(
        vfs.find("foo", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar",
        }});
      CHECK(
        vfs.find("foo/bar", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar/baz",
        }});
      CHECK(
        vfs.find("", fs::TraversalMode::Recursive)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "foo/bar",
          "foo/bar/baz",
          "bar",
          "bar/foo",
        }});
      CHECK(
        vfs.find("", TraversalMode{0})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "bar",
        }});
      CHECK(
        vfs.find("", TraversalMode{1})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "foo/bar",
          "bar",
          "bar/foo",
        }});
      CHECK(
        vfs.find("foo", TraversalMode{1})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar",
          "foo/bar/baz",
        }});
      CHECK(
        vfs.find("foo/bar", TraversalMode{1})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar/baz",
        }});
    }

    SECTION("openFile")
    {
      CHECK(vfs.openFile("foo/bar/baz") == Result<std::shared_ptr<File>>{foo_bar_baz});
      CHECK(vfs.openFile("bar/foo") == Result<std::shared_ptr<File>>{bar_foo});
    }
  }

  SECTION("with two file systems mounted at the root")
  {
    auto foo_bar_baz = makeObjectFile(1);
    auto bar_foo = makeObjectFile(2);
    auto bar_bat_fs1 = makeObjectFile(3);
    auto bar_bat_fs2 = makeObjectFile(4);
    auto bar_cat = makeObjectFile(5);

    auto md_fs1 = std::unordered_map<std::string, FileSystemMetadata>{
      {"key1", FileSystemMetadata{std::filesystem::path{"/some/path"}}},
    };
    auto md_fs2 = std::unordered_map<std::string, FileSystemMetadata>{
      {"key1", FileSystemMetadata{std::filesystem::path{"/some/other/path"}}},
      {"key2", FileSystemMetadata{std::filesystem::path{"/yet_another/path"}}},
    };

    vfs.mount(
      "",
      std::make_unique<TestFileSystem>(
        Entry{DirectoryEntry{
          "",
          {
            DirectoryEntry{
              "foo",
              {
                DirectoryEntry{
                  "bar",
                  {
                    FileEntry{"baz", foo_bar_baz},
                  }},
              }},
            DirectoryEntry{
              "bar",
              {
                FileEntry{"foo", bar_foo},
                FileEntry{"bat", bar_bat_fs1},
                FileEntry{"cat", nullptr},
              }},
          }}},
        md_fs1,
        "/fs1"));
    vfs.mount(
      "",
      std::make_unique<TestFileSystem>(
        Entry{DirectoryEntry{
          "",
          {
            DirectoryEntry{
              "bar",
              {
                FileEntry{"bat", bar_bat_fs2},
                FileEntry{"baz", nullptr},
                DirectoryEntry{"cat", {}},
              }},
            DirectoryEntry{
              "baz",
              {
                FileEntry{"foo", nullptr},
              }},
          }}},
        md_fs2,
        "/fs2"));

    SECTION("makeAbsolute")
    {
      CHECK(vfs.makeAbsolute("") == "/fs2/");
      CHECK(vfs.makeAbsolute("foo") == "/fs1/foo");
      CHECK(vfs.makeAbsolute("foo/bar") == "/fs1/foo/bar");
      CHECK(vfs.makeAbsolute("bar") == "/fs2/bar");
      CHECK(vfs.makeAbsolute("bar/foo") == "/fs1/bar/foo");
      CHECK(vfs.makeAbsolute("bar/bat") == "/fs2/bar/bat");
      CHECK(vfs.makeAbsolute("bar/baz") == "/fs2/bar/baz");
      CHECK(vfs.makeAbsolute("bar/cat") == "/fs2/bar/cat");
      CHECK(vfs.makeAbsolute("baz") == "/fs2/baz");
      CHECK(vfs.makeAbsolute("baz/foo") == "/fs2/baz/foo");
    }

    SECTION("pathInfo")
    {
      CHECK(vfs.pathInfo("") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo/bar") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo/bar/baz") == fs::PathInfo::File);
      CHECK(vfs.pathInfo("bar") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("bar/foo") == fs::PathInfo::File);
      CHECK(vfs.pathInfo("bar/bat") == fs::PathInfo::File);
      CHECK(vfs.pathInfo("bar/baz") == fs::PathInfo::File);
      CHECK(vfs.pathInfo("baz") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("bar/foo") == fs::PathInfo::File);
      CHECK(vfs.pathInfo("bar/baz") == fs::PathInfo::File);
      CHECK(vfs.pathInfo("bar/cat") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("bat") == fs::PathInfo::Unknown);
      CHECK(vfs.pathInfo("bar/dat") == fs::PathInfo::Unknown);
      CHECK(vfs.pathInfo("bat/foo") == fs::PathInfo::Unknown);
    }

    SECTION("metadata")
    {
      CHECK_THAT(vfs.metadata("", "key1"), MatchesPointer(md_fs2.at("key1")));
      CHECK_THAT(vfs.metadata("bar/foo", "key1"), MatchesPointer(md_fs1.at("key1")));
      CHECK(vfs.metadata("bar/foo", "key2") == nullptr);
      CHECK_THAT(vfs.metadata("bar/bat", "key1"), MatchesPointer(md_fs2.at("key1")));
      CHECK_THAT(vfs.metadata("bar/bat", "key2"), MatchesPointer(md_fs2.at("key2")));
      CHECK_THAT(vfs.metadata("bar/baz", "key1"), MatchesPointer(md_fs2.at("key1")));
      CHECK_THAT(vfs.metadata("bar/baz", "key2"), MatchesPointer(md_fs2.at("key2")));
    }

    SECTION("find")
    {
      CHECK(
        vfs.find("", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "bar",
          "baz",
        }});
      CHECK(
        vfs.find("foo", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar",
        }});
      CHECK(
        vfs.find("foo/bar", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{
          std::vector<std::filesystem::path>{"foo/bar/baz"}});
      CHECK(
        vfs.find("bar", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "bar/foo",
          "bar/bat",
          "bar/baz",
          "bar/cat",
        }});
      CHECK(
        vfs.find("", fs::TraversalMode::Recursive)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "foo/bar",
          "foo/bar/baz",
          "bar/foo",
          "bar",
          "bar/bat",
          "bar/baz",
          "bar/cat",
          "baz",
          "baz/foo",
        }});
      CHECK(
        vfs.find("", TraversalMode{0})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "bar",
          "baz",
        }});
      CHECK(
        vfs.find("", TraversalMode{1})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "foo/bar",
          "bar/foo",
          "bar",
          "bar/bat",
          "bar/baz",
          "bar/cat",
          "baz",
          "baz/foo",
        }});
      CHECK(
        vfs.find("bar", TraversalMode{1})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "bar/foo",
          "bar/bat",
          "bar/baz",
          "bar/cat",
        }});
    }

    SECTION("openFile")
    {
      CHECK(vfs.openFile("foo/bar/baz") == Result<std::shared_ptr<File>>{foo_bar_baz});
      CHECK(vfs.openFile("bar/foo") == Result<std::shared_ptr<File>>{bar_foo});
      CHECK(vfs.openFile("bar/bat") == Result<std::shared_ptr<File>>{bar_bat_fs2});
      CHECK(
        vfs.openFile("bar/cat")
        == Result<std::shared_ptr<File>>{
          Error{fmt::format("{} not found", std::filesystem::path{"bar/cat"})}});
    }
  }

  SECTION("with two file systems mounted at different mount points")
  {
    auto foo_bar_baz = makeObjectFile(1);
    auto bar_foo = makeObjectFile(2);

    auto md_fs1 = std::unordered_map<std::string, FileSystemMetadata>{
      {"key1", FileSystemMetadata{std::filesystem::path{"/some/path"}}},
    };
    auto md_fs2 = std::unordered_map<std::string, FileSystemMetadata>{
      {"key1", FileSystemMetadata{std::filesystem::path{"/some/other/path"}}},
      {"key2", FileSystemMetadata{std::filesystem::path{"/yet_another/path"}}},
    };


    vfs.mount(
      "foo",
      std::make_unique<TestFileSystem>(
        Entry{DirectoryEntry{
          "",
          {
            DirectoryEntry{
              "bar",
              {
                FileEntry{"baz", foo_bar_baz},
              }},
          }}},
        md_fs1,
        "/fs1"));
    vfs.mount(
      "bar",
      std::make_unique<TestFileSystem>(
        Entry{DirectoryEntry{
          "",
          {
            FileEntry{"foo", bar_foo},
          }}},
        md_fs2,
        "/fs2"));

    SECTION("makeAbsolute")
    {
      CHECK(
        vfs.makeAbsolute("")
        == Result<std::filesystem::path>{Error{
          fmt::format("Failed to make absolute path of {}", std::filesystem::path{""})}});
      CHECK(vfs.makeAbsolute("foo/bar") == Result<std::filesystem::path>{"/fs1/bar"});
      CHECK(vfs.makeAbsolute("bar/foo") == Result<std::filesystem::path>{"/fs2/foo"});
    }

    SECTION("pathInfo")
    {
      CHECK(vfs.pathInfo("") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo/bar") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo/bar/baz") == fs::PathInfo::File);
      CHECK(vfs.pathInfo("bar") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("bar/foo") == fs::PathInfo::File);
      CHECK(vfs.pathInfo("baz") == fs::PathInfo::Unknown);
    }

    SECTION("metadata")
    {
      CHECK(vfs.metadata("", "key1") == nullptr);
      CHECK(vfs.metadata("baz", "key1") == nullptr);
      CHECK_THAT(vfs.metadata("foo", "key1"), MatchesPointer(md_fs1.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar", "key1"), MatchesPointer(md_fs1.at("key1")));
      CHECK_THAT(vfs.metadata("bar", "key2"), MatchesPointer(md_fs2.at("key2")));
      CHECK_THAT(vfs.metadata("bar/foo", "key2"), MatchesPointer(md_fs2.at("key2")));
    }

    SECTION("find")
    {
      CHECK(
        vfs.find("", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "bar",
        }});
      CHECK(
        vfs.find("foo", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar",
        }});
      CHECK(
        vfs.find("foo/bar", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar/baz",
        }});
      CHECK(
        vfs.find("bar", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "bar/foo",
        }});
      CHECK(
        vfs.find("", fs::TraversalMode::Recursive)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "foo/bar",
          "foo/bar/baz",
          "bar",
          "bar/foo",
        }});
      CHECK(
        vfs.find("", TraversalMode{1})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "foo/bar",
          "bar",
          "bar/foo",
        }});
      CHECK(
        vfs.find("foo", TraversalMode{1})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar",
          "foo/bar/baz",
        }});
      CHECK(
        vfs.find("foo/bar", TraversalMode{1})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar/baz",
        }});
    }

    SECTION("openFile")
    {
      CHECK(vfs.openFile("foo/bar/baz") == Result<std::shared_ptr<File>>{foo_bar_baz});
      CHECK(vfs.openFile("bar/foo") == Result<std::shared_ptr<File>>{bar_foo});
    }
  }

  SECTION("with two file systems mounted at nested mount points")
  {
    auto foo_bar_baz = makeObjectFile(1);
    auto foo_bar_foo = makeObjectFile(2);

    auto md_fs1 = std::unordered_map<std::string, FileSystemMetadata>{
      {"key1", FileSystemMetadata{std::filesystem::path{"/some/path"}}},
    };
    auto md_fs2 = std::unordered_map<std::string, FileSystemMetadata>{
      {"key1", FileSystemMetadata{std::filesystem::path{"/some/other/path"}}},
    };


    vfs.mount(
      "foo",
      std::make_unique<TestFileSystem>(
        Entry{DirectoryEntry{
          "",
          {
            DirectoryEntry{
              "bar",
              {
                FileEntry{"baz", foo_bar_baz},
              }},
          }}},
        md_fs1,
        "/fs1"));
    vfs.mount(
      "foo/bar",
      std::make_unique<TestFileSystem>(
        Entry{DirectoryEntry{
          "",
          {
            FileEntry{"foo", foo_bar_foo},
          }}},
        md_fs2,
        "/fs2"));

    SECTION("makeAbsolute")
    {
      CHECK(
        vfs.makeAbsolute("")
        == Result<std::filesystem::path>{Error{
          fmt::format("Failed to make absolute path of {}", std::filesystem::path{""})}});
      CHECK(vfs.makeAbsolute("foo/bar") == Result<std::filesystem::path>{"/fs2/"});
      CHECK(vfs.makeAbsolute("foo/bar/foo") == Result<std::filesystem::path>{"/fs2/foo"});
      CHECK(
        vfs.makeAbsolute("foo/bar/baz") == Result<std::filesystem::path>{"/fs1/bar/baz"});
    }

    SECTION("pathInfo")
    {
      CHECK(vfs.pathInfo("") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo/bar") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo/bar/foo") == fs::PathInfo::File);
      CHECK(vfs.pathInfo("foo/bar/baz") == fs::PathInfo::File);
    }

    SECTION("metadata")
    {
      CHECK(vfs.metadata("", "key1") == nullptr);
      CHECK(vfs.metadata("baz", "key1") == nullptr);
      CHECK_THAT(vfs.metadata("foo", "key1"), MatchesPointer(md_fs1.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar", "key1"), MatchesPointer(md_fs2.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar/foo", "key1"), MatchesPointer(md_fs2.at("key1")));
    }

    SECTION("find")
    {
      CHECK(
        vfs.find("", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
        }});
      CHECK(
        vfs.find("foo", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar",
        }});
      CHECK(
        vfs.find("foo/bar", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar/baz",
          "foo/bar/foo",
        }});
      CHECK(
        vfs.find("", fs::TraversalMode::Recursive)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar/baz",
          "foo",
          "foo/bar",
          "foo/bar/foo",
        }});
      CHECK(
        vfs.find("", TraversalMode{1})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "foo/bar",
        }});
      CHECK(
        vfs.find("foo", TraversalMode{0})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar",
        }});
    }

    SECTION("openFile")
    {
      CHECK(vfs.openFile("foo/bar/baz") == Result<std::shared_ptr<File>>{foo_bar_baz});
      CHECK(vfs.openFile("foo/bar/foo") == Result<std::shared_ptr<File>>{foo_bar_foo});
    }
  }

  SECTION("with two file systems mounted at nested mount points and overriding")
  {
    auto fs1_foo_bar_a = makeObjectFile(1);
    auto fs1_foo_bar_c = makeObjectFile(2);
    auto fs1_foo_bar_e = makeObjectFile(3);
    auto fs1_foo_bar_f = makeObjectFile(4);

    auto fs2_foo_bar_b = makeObjectFile(5);
    auto fs2_foo_bar_c = makeObjectFile(6);
    auto fs2_foo_bar_d = makeObjectFile(7);
    auto fs2_foo_bar_g = makeObjectFile(8);

    auto md_fs1 = std::unordered_map<std::string, FileSystemMetadata>{
      {"key1", FileSystemMetadata{std::filesystem::path{"/some/path"}}},
    };
    auto md_fs2 = std::unordered_map<std::string, FileSystemMetadata>{
      {"key1", FileSystemMetadata{std::filesystem::path{"/some/other/path"}}},
    };


    vfs.mount(
      "foo",
      std::make_unique<TestFileSystem>(
        Entry{DirectoryEntry{
          "",
          {
            DirectoryEntry{
              "bar",
              {
                FileEntry{"a", fs1_foo_bar_a},
                FileEntry{"c", fs1_foo_bar_c}, // overridden by fs2_foo_bar_c
                FileEntry{"e", fs1_foo_bar_e},
                FileEntry{"f", fs1_foo_bar_f}, // overridden by directory in fs2
                DirectoryEntry{"g", {}},       // overridden by fs2_foo_bar_g
              }},
          }}},
        md_fs1,
        "/fs1"));
    vfs.mount(
      "foo/bar",
      std::make_unique<TestFileSystem>(
        Entry{DirectoryEntry{
          "",
          {
            FileEntry{"b", fs2_foo_bar_b},
            FileEntry{"c", fs2_foo_bar_c}, // overrides fs1_foo_bar_c
            FileEntry{"d", fs2_foo_bar_d},
            DirectoryEntry{"f", {}},       // overrides fs1_foo_bar_f
            FileEntry{"g", fs2_foo_bar_g}, // overrides directory in fs1
          }}},
        md_fs2,
        "/fs2"));

    SECTION("pathInfo")
    {
      CHECK(vfs.pathInfo("foo/bar/f") == fs::PathInfo::Directory);
      CHECK(vfs.pathInfo("foo/bar/g") == fs::PathInfo::File);
    }

    SECTION("metadata")
    {
      CHECK_THAT(vfs.metadata("foo", "key1"), MatchesPointer(md_fs1.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar", "key1"), MatchesPointer(md_fs2.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar/a", "key1"), MatchesPointer(md_fs1.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar/b", "key1"), MatchesPointer(md_fs2.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar/c", "key1"), MatchesPointer(md_fs2.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar/d", "key1"), MatchesPointer(md_fs2.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar/e", "key1"), MatchesPointer(md_fs1.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar/f", "key1"), MatchesPointer(md_fs2.at("key1")));
      CHECK_THAT(vfs.metadata("foo/bar/g", "key1"), MatchesPointer(md_fs2.at("key1")));
    }

    SECTION("find")
    {
      CHECK(
        vfs.find("", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
        }});
      CHECK(
        vfs.find("foo", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar",
        }});
      CHECK(
        vfs.find("foo/bar", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar/a",
          "foo/bar/e",
          "foo/bar/b",
          "foo/bar/c",
          "foo/bar/d",
          "foo/bar/f",
          "foo/bar/g",
        }});
      CHECK(
        vfs.find("", fs::TraversalMode::Recursive)
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar/a",
          "foo/bar/e",
          "foo",
          "foo/bar",
          "foo/bar/b",
          "foo/bar/c",
          "foo/bar/d",
          "foo/bar/f",
          "foo/bar/g",
        }});
      CHECK(
        vfs.find("", TraversalMode{1})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo",
          "foo/bar",
        }});
      CHECK(
        vfs.find("foo", TraversalMode{0})
        == Result<std::vector<std::filesystem::path>>{std::vector<std::filesystem::path>{
          "foo/bar",
        }});

      // querying directly at "foo/bar/f" is a Directory overall (fs2's directory
      // wins), but fs1's own contribution to that same path is a File - its
      // findInMountedFileSystem call must skip it rather than trying to list the
      // contents of a file
      CHECK(
        vfs.find("foo/bar/f", fs::TraversalMode::Flat)
        == Result<std::vector<std::filesystem::path>>{
          std::vector<std::filesystem::path>{}});
    }

    SECTION("openFile")
    {
      CHECK(vfs.openFile("foo/bar/a") == Result<std::shared_ptr<File>>{fs1_foo_bar_a});
      CHECK(vfs.openFile("foo/bar/b") == Result<std::shared_ptr<File>>{fs2_foo_bar_b});
      CHECK(vfs.openFile("foo/bar/c") == Result<std::shared_ptr<File>>{fs2_foo_bar_c});
      CHECK(vfs.openFile("foo/bar/d") == Result<std::shared_ptr<File>>{fs2_foo_bar_d});
      CHECK(vfs.openFile("foo/bar/e") == Result<std::shared_ptr<File>>{fs1_foo_bar_e});
      CHECK(
        vfs.openFile("foo/bar/f")
        == Result<std::shared_ptr<File>>{
          Error{fmt::format("{} not found", std::filesystem::path{"foo/bar/f"})}});
      CHECK(vfs.openFile("foo/bar/g") == Result<std::shared_ptr<File>>{fs2_foo_bar_g});
    }
  }
}

TEST_CASE("WritableVirtualFileSystem")
{
  auto env = TestEnvironment{[](auto& e) {
    e.createDirectory("dir");
    e.createFile("existing.txt", "hello");
  }};

  auto wvfs = WritableVirtualFileSystem{
    VirtualFileSystem{}, std::make_unique<WritableDiskFileSystem>(env.dir())};

  SECTION("makeAbsolute")
  {
    CHECK(
      wvfs.makeAbsolute("existing.txt")
      == Result<std::filesystem::path>{env.dir() / "existing.txt"});
  }

  SECTION("reload")
  {
    CHECK(wvfs.reload().is_success());
  }

  SECTION("pathInfo")
  {
    CHECK(wvfs.pathInfo("existing.txt") == fs::PathInfo::File);
    CHECK(wvfs.pathInfo("dir") == fs::PathInfo::Directory);
    CHECK(wvfs.pathInfo("does_not_exist") == fs::PathInfo::Unknown);
  }

  SECTION("metadata")
  {
    // DiskFileSystem never sets metadata, so this just confirms the call is
    // forwarded without crashing
    CHECK(wvfs.metadata("existing.txt", "some_key") == nullptr);
  }

  SECTION("find")
  {
    CHECK_THAT(
      wvfs.find("", fs::TraversalMode::Flat),
      MatchesPathsResult({"dir", "existing.txt"}));
  }

  SECTION("fileStamp")
  {
    CHECK(
      wvfs.fileStamp("existing.txt")
      == std::optional<FileStamp>{Disk::fileStamp(env.dir() / "existing.txt")});
    CHECK(wvfs.fileStamp("does_not_exist") == std::nullopt);
  }

  SECTION("openFile")
  {
    const auto file = wvfs.openFile("existing.txt") | kdl::value();
    auto reader = file->reader();
    CHECK(reader.readString(reader.size()) == "hello");
  }

  SECTION("createFile")
  {
    REQUIRE(wvfs.createFile("new.txt", "new content").is_success());
    CHECK(wvfs.pathInfo("new.txt") == fs::PathInfo::File);

    const auto file = wvfs.openFile("new.txt") | kdl::value();
    auto reader = file->reader();
    CHECK(reader.readString(reader.size()) == "new content");
  }

  SECTION("createDirectory")
  {
    REQUIRE(wvfs.createDirectory("newDir") | kdl::value());
    CHECK(wvfs.pathInfo("newDir") == fs::PathInfo::Directory);
  }

  SECTION("deleteFile")
  {
    REQUIRE(wvfs.deleteFile("existing.txt") | kdl::value());
    CHECK(wvfs.pathInfo("existing.txt") == fs::PathInfo::Unknown);
  }

  SECTION("copyFile")
  {
    REQUIRE(wvfs.copyFile("existing.txt", "copy.txt").is_success());
    CHECK(wvfs.pathInfo("existing.txt") == fs::PathInfo::File);
    CHECK(wvfs.pathInfo("copy.txt") == fs::PathInfo::File);
  }

  SECTION("moveFile")
  {
    REQUIRE(wvfs.moveFile("existing.txt", "moved.txt").is_success());
    CHECK(wvfs.pathInfo("existing.txt") == fs::PathInfo::Unknown);
    CHECK(wvfs.pathInfo("moved.txt") == fs::PathInfo::File);
  }

  SECTION("renameDirectory")
  {
    REQUIRE(wvfs.renameDirectory("dir", "renamedDir").is_success());
    CHECK(wvfs.pathInfo("dir") == fs::PathInfo::Unknown);
    CHECK(wvfs.pathInfo("renamedDir") == fs::PathInfo::Directory);
  }
}

} // namespace tb::fs
