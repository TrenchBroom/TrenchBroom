/*
 Copyright 2023 Kristian Duske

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

#include "kd/functional.h"

#include <algorithm>
#include <concepts>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>

namespace kdl
{

TEST_CASE("functional")
{
  SECTION("logical_and")
  {
    const auto f1 = [](int a, int b, int) { return a == b; };
    const auto f2 = [](int, int b, int c) { return b == c; };

    SECTION("Lambdas")
    {
      const auto f1_and_f2 = logical_and(f1, f2);

      CHECK(f1_and_f2(1, 1, 1));
      CHECK(!f1_and_f2(1, 1, 2));
      CHECK(!f1_and_f2(1, 2, 2));
      CHECK(!f1_and_f2(1, 2, 3));
    }

    SECTION("std::function")
    {
      const auto f1_and_f2 = logical_and(std::function{f1}, std::function{f2});

      CHECK(f1_and_f2(1, 1, 1));
      CHECK(!f1_and_f2(1, 1, 2));
      CHECK(!f1_and_f2(1, 2, 2));
      CHECK(!f1_and_f2(1, 2, 3));
    }
  }

  SECTION("logical_or")
  {
    const auto f1 = [](int a, int b, int) { return a == b; };
    const auto f2 = [](int, int b, int c) { return b == c; };

    SECTION("Lambdas")
    {
      const auto f1_or_f2 = logical_or(f1, f2);

      CHECK(f1_or_f2(1, 1, 1));
      CHECK(f1_or_f2(1, 1, 2));
      CHECK(f1_or_f2(1, 2, 2));
      CHECK(!f1_or_f2(1, 2, 3));
    }

    SECTION("std::function")
    {
      const auto f1_or_f2 = logical_or(std::function{f1}, std::function{f2});

      CHECK(f1_or_f2(1, 1, 1));
      CHECK(f1_or_f2(1, 1, 2));
      CHECK(f1_or_f2(1, 2, 2));
      CHECK(!f1_or_f2(1, 2, 3));
    }
  }

  SECTION("logical_not")
  {
    const auto f = [](int a, int b) { return a == b; };

    SECTION("Lambdas")
    {
      const auto fn = logical_not(f);

      CHECK(!fn(1, 1));
      CHECK(fn(1, 2));
    }

    SECTION("std::function")
    {
      const auto fn = logical_not(std::function{f});

      CHECK(!fn(1, 1));
      CHECK(fn(1, 2));
    }
  }

  SECTION("is_not_null")
  {
    using is_not_null_type = decltype(is_not_null);

    static_assert(!std::predicate<is_not_null_type, int>);
    static_assert(!std::predicate<is_not_null_type, bool>);
    static_assert(!std::predicate<is_not_null_type, std::string>);
    static_assert(!std::predicate<is_not_null_type, std::string_view>);

    SECTION("pointers")
    {
      const auto i = 1;
      const int* const p = &i;
      const int* const n = nullptr;

      CHECK(is_not_null(p));
      CHECK(!is_not_null(n));
    }

    SECTION("smart pointers")
    {
      CHECK(is_not_null(std::make_unique<int>(1)));
      CHECK(!is_not_null(std::unique_ptr<int>{}));
      CHECK(is_not_null(std::make_shared<int>(1)));
      CHECK(!is_not_null(std::shared_ptr<int>{}));
    }

    SECTION("optionals")
    {
      CHECK(is_not_null(std::optional{1}));
      CHECK(!is_not_null(std::optional<int>{}));

      // only the optional is checked, not its value
      CHECK(is_not_null(std::optional{false}));
      CHECK(is_not_null(std::optional<int*>{nullptr}));
      CHECK(!is_not_null(std::optional<int*>{}));
      CHECK(is_not_null(std::optional<std::optional<int>>{std::in_place}));
    }
  }

  SECTION("deref")
  {
    using deref_type = decltype(deref);

    static_assert(!std::invocable<deref_type, int&>);

    SECTION("pointers")
    {
      static_assert(std::same_as<std::invoke_result_t<deref_type, int*>, int&>);
      static_assert(std::same_as<std::invoke_result_t<deref_type, int*&>, int&>);
      static_assert(
        std::same_as<std::invoke_result_t<deref_type, const int* const&>, const int&>);

      auto i = 1;
      CHECK(&deref(&i) == &i);

      auto* const p = &i;
      CHECK(&deref(p) == &i);
    }

    SECTION("smart pointers")
    {
      static_assert(
        std::same_as<std::invoke_result_t<deref_type, std::unique_ptr<int>&>, int&>);
      static_assert(
        std::
          same_as<std::invoke_result_t<deref_type, const std::unique_ptr<int>&>, int&>);
      static_assert(!std::invocable<deref_type, std::unique_ptr<int>>);
      static_assert(!std::invocable<deref_type, std::shared_ptr<int>>);

      const auto p = std::make_unique<int>(1);
      CHECK(&deref(p) == p.get());
    }

    SECTION("optionals")
    {
      static_assert(
        std::same_as<std::invoke_result_t<deref_type, std::optional<int>&>, int&>);
      static_assert(std::same_as<
                    std::invoke_result_t<deref_type, const std::optional<int>&>,
                    const int&>);
      static_assert(!std::invocable<deref_type, std::optional<int>>);
      static_assert(!std::invocable<deref_type, const std::optional<int>>);

      const auto o = std::optional{1};
      CHECK(&deref(o) == &*o);
    }
  }

  SECTION("is_not_null and deref in algorithms and views")
  {
    const auto o =
      std::vector<std::optional<int>>{std::optional{3}, std::nullopt, std::optional{1}};
    CHECK_THAT(
      o | std::views::filter(is_not_null) | std::views::transform(deref),
      Catch::Matchers::RangeEquals(std::vector<int>{3, 1}));

    const auto i = std::vector<int>{3, 1, 2};
    auto p = std::vector<const int*>{&i[0], &i[1], &i[2]};
    std::ranges::sort(p, std::ranges::less{}, deref);
    CHECK_THAT(
      p | std::views::transform(deref),
      Catch::Matchers::RangeEquals(std::vector<int>{1, 2, 3}));
  }
}

} // namespace kdl
