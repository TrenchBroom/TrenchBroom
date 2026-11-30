/*
 Copyright (C) 2025 Kristian Duske

 Permission is hereby granted, free of charge, to any person obtaining a copy of this
 software and associated documentation files (the "Software"), to deal in the Software
 without restriction, including without limitation the rights to use, copy, modify, merge,
 publish, distribute, sublicense, and/or sell copies of the Software, and to permit
 persons to whom the Software is furnished to do so, subject to the following conditions:

 The above copyright notice and this permission notice shall be included in all copies or
 substantial portions of the Software.

 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED,
 INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR
 PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE
 FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
 OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 DEALINGS IN THE SOFTWARE.
*/

#include "kd/ranges/detail/movable_box.h"

#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace kdl::ranges::detail
{
namespace
{

// Copy constructible, but not assignable, like a lambda with a capture.
struct copy_constructible
{
  explicit copy_constructible(const int i)
    : value{i}
  {
  }

  copy_constructible(const copy_constructible& other) noexcept
    : value{other.value}
    , copy_count{other.copy_count + 1}
  {
  }

  copy_constructible& operator=(const copy_constructible&) = delete;

  int value;
  int copy_count = 0;
};

// Move constructible, but not assignable, like a lambda with a move-only capture.
struct move_constructible
{
  explicit move_constructible(const int i)
    : value{std::make_unique<int>(i)}
  {
  }

  move_constructible(move_constructible&&) = default;
  move_constructible& operator=(move_constructible&&) = delete;

  std::unique_ptr<int> value;
};

struct throwing_assignment
{
  throwing_assignment() = default;
  throwing_assignment(const throwing_assignment&) noexcept = default;

  throwing_assignment& operator=(const throwing_assignment&) noexcept(false)
  {
    return *this;
  }
};

} // namespace

TEST_CASE("movable_box")
{
  using copyable = std::vector<int>;
  using move_only = std::unique_ptr<int>;

  SECTION("copy constructor")
  {
    static_assert(std::is_copy_constructible_v<movable_box<copyable>>);
    static_assert(std::is_copy_constructible_v<movable_box<copy_constructible>>);
    static_assert(!std::is_copy_constructible_v<movable_box<move_only>>);
    static_assert(!std::is_copy_constructible_v<movable_box<move_constructible>>);

    const auto box = movable_box<copyable>{copyable{1, 2}};
    const auto copy = box;
    CHECK(*copy == copyable{1, 2});
    CHECK(*box == copyable{1, 2});
  }

  SECTION("move constructor")
  {
    const auto f = []() {};

    static_assert(std::is_move_constructible_v<movable_box<int>>);
    static_assert(std::is_move_constructible_v<movable_box<std::string>>);
    static_assert(std::is_move_constructible_v<movable_box<decltype(f)>>);
    static_assert(std::is_move_constructible_v<movable_box<move_only>>);
    static_assert(std::is_move_constructible_v<movable_box<move_constructible>>);

    auto box = movable_box<move_only>{std::make_unique<int>(1)};
    const auto moved = std::move(box);
    CHECK(**moved == 1);
  }

  SECTION("copy assignment")
  {
    static_assert(std::is_copy_assignable_v<movable_box<copyable>>);
    static_assert(std::is_copy_assignable_v<movable_box<copy_constructible>>);
    static_assert(!std::is_copy_assignable_v<movable_box<move_only>>);
    static_assert(!std::is_copy_assignable_v<movable_box<move_constructible>>);

    static_assert(std::is_nothrow_copy_assignable_v<movable_box<int>>);
    static_assert(std::is_nothrow_copy_assignable_v<movable_box<copy_constructible>>);
    static_assert(!std::is_nothrow_copy_assignable_v<movable_box<copyable>>);
    static_assert(!std::is_nothrow_copy_assignable_v<movable_box<throwing_assignment>>);

    SECTION("copyable type")
    {
      const auto source = movable_box<copyable>{copyable{1, 2}};
      const auto empty = movable_box<copyable>{std::nullopt};
      auto box = movable_box<copyable>{copyable{3}};

      CHECK(&(box = source) == &box);
      CHECK(*box == copyable{1, 2});
      CHECK(*source == copyable{1, 2});

      const auto& self = box;
      box = self;
      CHECK(*box == copyable{1, 2});

      box = empty;
      CHECK(!box.has_value());

      box = source;
      CHECK(*box == copyable{1, 2});
    }

    SECTION("type that is not assignable")
    {
      const auto source = movable_box<copy_constructible>{1};
      const auto empty = movable_box<copy_constructible>{std::nullopt};
      auto box = movable_box<copy_constructible>{2};

      CHECK(&(box = source) == &box);
      CHECK(box->value == 1);
      CHECK(source->value == 1);

      const auto& self = box;
      box = self;
      CHECK(box->value == 1);
      CHECK(box->copy_count == 1);

      box = empty;
      CHECK(!box.has_value());

      box = source;
      CHECK(box->value == 1);
    }
  }

  SECTION("move assignment")
  {
    const auto f = []() {};

    static_assert(std::is_move_assignable_v<movable_box<int>>);
    static_assert(std::is_move_assignable_v<movable_box<std::string>>);
    static_assert(std::is_move_assignable_v<movable_box<decltype(f)>>);
    static_assert(std::is_move_assignable_v<movable_box<move_only>>);
    static_assert(std::is_move_assignable_v<movable_box<move_constructible>>);

    static_assert(std::is_nothrow_move_assignable_v<movable_box<std::string>>);
    static_assert(std::is_nothrow_move_assignable_v<movable_box<move_only>>);
    static_assert(std::is_nothrow_move_assignable_v<movable_box<move_constructible>>);
    static_assert(!std::is_nothrow_move_assignable_v<movable_box<throwing_assignment>>);

    SECTION("copyable type")
    {
      auto source = movable_box<copyable>{copyable{1, 2}};
      const auto* data = source->data();
      auto box = movable_box<copyable>{copyable{3}};

      const auto& result = (box = std::move(source));
      CHECK(&result == &box);
      CHECK(*box == copyable{1, 2});
      CHECK(box->data() == data);

      box = movable_box<copyable>{std::nullopt};
      CHECK(!box.has_value());
    }

    SECTION("move-only type")
    {
      auto source = movable_box<move_only>{std::make_unique<int>(1)};
      auto box = movable_box<move_only>{std::make_unique<int>(2)};

      const auto& result = (box = std::move(source));
      CHECK(&result == &box);
      CHECK(**box == 1);

      box = movable_box<move_only>{std::nullopt};
      CHECK(!box.has_value());

      box = movable_box<move_only>{std::make_unique<int>(3)};
      CHECK(**box == 3);
    }

    SECTION("type that is not assignable")
    {
      auto source = movable_box<move_constructible>{1};
      auto box = movable_box<move_constructible>{2};

      const auto& result = (box = std::move(source));
      CHECK(&result == &box);
      CHECK(*box->value == 1);

      auto& self = box;
      box = std::move(self);
      CHECK(*box->value == 1);

      box = movable_box<move_constructible>{std::nullopt};
      CHECK(!box.has_value());

      box = movable_box<move_constructible>{3};
      CHECK(*box->value == 3);
    }
  }
}

} // namespace kdl::ranges::detail
