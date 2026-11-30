/*
 Copyright (C) 2026 Kristian Duske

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

#include "kd/ranges/as_rvalue_view.h"
#include "kd/ranges/generate_view.h"
#include "kd/ranges/to.h"

#include <array>
#include <concepts>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>

namespace kdl
{
namespace
{

int forty_two()
{
  return 42;
}

template <typename F>
concept can_generate = requires { typename ranges::generate_view<F>; };

} // namespace

TEST_CASE("generate")
{
  SECTION("required types")
  {
    SECTION("function returning a value")
    {
      auto r = views::generate([] { return 1; });

      using range_type = decltype(r);
      static_assert(std::ranges::view<range_type>);
      static_assert(std::ranges::input_range<range_type>);
      static_assert(!std::ranges::forward_range<range_type>);
      static_assert(!std::ranges::range<const range_type>);
      static_assert(!std::ranges::borrowed_range<range_type>);

      static_assert(std::same_as<std::ranges::range_value_t<range_type>, int>);
      static_assert(std::same_as<std::ranges::range_reference_t<range_type>, int&>);
      static_assert(
        std::same_as<std::ranges::range_rvalue_reference_t<range_type>, int&&>);

      using iterator_type = decltype(r.begin());
      static_assert(
        std::same_as<iterator_type::iterator_concept, std::input_iterator_tag>);
      static_assert(std::movable<iterator_type>);
      static_assert(!std::is_copy_constructible_v<iterator_type>);
      static_assert(!std::is_copy_assignable_v<iterator_type>);

      static_assert(std::same_as<decltype(r.end()), std::unreachable_sentinel_t>);
    }

    SECTION("function returning a const value")
    {
      using range_type = ranges::generate_view<const std::string (*)()>;

      static_assert(std::ranges::input_range<range_type>);
      static_assert(std::same_as<std::ranges::range_value_t<range_type>, std::string>);
      static_assert(
        std::same_as<std::ranges::range_reference_t<range_type>, std::string&>);
    }

    SECTION("function returning an lvalue reference")
    {
      using range_type = ranges::generate_view<const int& (*)()>;

      static_assert(std::ranges::input_range<range_type>);
      static_assert(std::same_as<std::ranges::range_value_t<range_type>, int>);
      static_assert(std::same_as<std::ranges::range_reference_t<range_type>, const int&>);
    }

    SECTION("function returning an rvalue reference")
    {
      using range_type = ranges::generate_view<int && (*)()>;

      static_assert(std::ranges::input_range<range_type>);
      static_assert(std::same_as<std::ranges::range_value_t<range_type>, int>);
      static_assert(std::same_as<std::ranges::range_reference_t<range_type>, int&&>);
    }

    SECTION("unsupported functions")
    {
      static_assert(can_generate<int (*)()>);
      static_assert(!can_generate<void (*)()>);
      static_assert(!can_generate<int (*)(int)>);
      static_assert(!can_generate<int (&)()>);
      static_assert(!can_generate<int>);
    }
  }

  SECTION("functions")
  {
    SECTION("stateful lambda")
    {
      CHECK_THAT(
        views::generate([i = 0]() mutable { return i++; }) | std::views::take(4)
          | ranges::to<std::vector>(),
        Catch::Matchers::RangeEquals(std::vector<int>{0, 1, 2, 3}));
    }

    SECTION("lambda capturing by reference")
    {
      auto i = 0;
      const auto next = [&] { return i++; };

      CHECK_THAT(
        views::generate(next) | std::views::take(2) | ranges::to<std::vector>(),
        Catch::Matchers::RangeEquals(std::vector<int>{0, 1}));
      CHECK_THAT(
        views::generate(next) | std::views::take(2) | ranges::to<std::vector>(),
        Catch::Matchers::RangeEquals(std::vector<int>{2, 3}));
    }

    SECTION("lambda with a move-only capture")
    {
      auto f = [p = std::make_unique<int>(1)] { return (*p)++; };

      CHECK_THAT(
        views::generate(std::move(f)) | std::views::take(3) | ranges::to<std::vector>(),
        Catch::Matchers::RangeEquals(std::vector<int>{1, 2, 3}));
    }

    SECTION("free function")
    {
      CHECK_THAT(
        views::generate(forty_two) | std::views::take(2) | ranges::to<std::vector>(),
        Catch::Matchers::RangeEquals(std::vector<int>{42, 42}));
    }

    SECTION("default constructed function")
    {
      const auto f = [] { return 1; };
      auto r = ranges::generate_view<std::remove_const_t<decltype(f)>>{};

      CHECK(*r.begin() == 1);
    }
  }

  SECTION("results")
  {
    SECTION("references")
    {
      auto a = std::array{1, 2, 3};
      auto r = views::generate([&, i = 0u]() mutable -> int& { return a[i++]; });

      auto it = r.begin();
      CHECK(&*it == &a[0]);
      CHECK(&*it == &a[0]);

      ++it;
      CHECK(&*it == &a[1]);
      *it = 5;
      CHECK(a == std::array{1, 5, 3});
    }

    SECTION("rvalue references")
    {
      auto s = std::string{"some string that is too long to be stored inline"};
      auto r = views::generate([&]() -> std::string&& { return std::move(s); });

      const auto moved = std::string{*r.begin()};
      CHECK(moved == "some string that is too long to be stored inline");
      CHECK(s.empty());
    }

    SECTION("cached values can be modified")
    {
      auto r = views::generate([] { return std::string{"a"}; });

      auto it = r.begin();
      *it += "b";
      CHECK(*it == "ab");

      ++it;
      CHECK(*it == "a");
    }

    SECTION("move-only values")
    {
      auto v = views::generate([i = 0]() mutable { return std::make_unique<int>(i++); })
               | std::views::take(3) | views::as_rvalue | ranges::to<std::vector>();

      REQUIRE(v.size() == 3);
      CHECK(*v[0] == 0);
      CHECK(*v[1] == 1);
      CHECK(*v[2] == 2);
    }
  }

  SECTION("function calls")
  {
    auto calls = 0;
    const auto next = [&] { return calls++; };
    auto r = views::generate(next);

    SECTION("begin does not call the function")
    {
      [[maybe_unused]] const auto it = r.begin();
      CHECK(calls == 0);
    }

    SECTION("the function is called once per element")
    {
      auto it = r.begin();
      CHECK(*it == 0);
      CHECK(*it == 0);
      CHECK(calls == 1);

      ++it;
      CHECK(calls == 1);
      CHECK(*it == 1);
      CHECK(calls == 2);

      it++;
      CHECK(calls == 2);
      CHECK(*it == 2);
      CHECK(calls == 3);
    }

    SECTION("the function is called for skipped elements")
    {
      auto it = r.begin();
      ++it;
      ++it;
      CHECK(calls == 2);
      CHECK(*it == 2);
      CHECK(calls == 3);
    }

    SECTION("moving an iterator keeps its position")
    {
      auto it1 = r.begin();
      CHECK(*it1 == 0);

      auto it2 = std::move(it1);
      CHECK(*it2 == 0);

      it2 = r.begin();
      CHECK(*it2 == 0);
      CHECK(calls == 1);
    }

    SECTION("take does not call the function for elements past the last one")
    {
      CHECK_THAT(
        views::generate(next) | std::views::take(3) | ranges::to<std::vector>(),
        Catch::Matchers::RangeEquals(std::vector<int>{0, 1, 2}));
      CHECK(calls == 3);
    }

    SECTION("take_while does not call the function past the first mismatch")
    {
      CHECK_THAT(
        views::generate(next) | std::views::take_while([](const auto i) { return i < 3; })
          | ranges::to<std::vector>(),
        Catch::Matchers::RangeEquals(std::vector<int>{0, 1, 2}));
      CHECK(calls == 4);
    }

    SECTION("drop calls the function for the dropped elements")
    {
      CHECK_THAT(
        views::generate(next) | std::views::drop(2) | std::views::take(2)
          | ranges::to<std::vector>(),
        Catch::Matchers::RangeEquals(std::vector<int>{2, 3}));
      CHECK(calls == 4);
    }

    SECTION("filter calls the function once per element")
    {
      CHECK_THAT(
        views::generate(next)
          | std::views::filter([](const auto i) { return i % 2 == 1; })
          | std::views::take(2) | ranges::to<std::vector>(),
        Catch::Matchers::RangeEquals(std::vector<int>{1, 3}));
    }
  }

  SECTION("moving a view")
  {
    auto r1 = views::generate([i = 0]() mutable { return i++; });
    CHECK(*r1.begin() == 0);

    auto r2 = std::move(r1);
    CHECK(*r2.begin() == 1);

    r1 = std::move(r2);
    CHECK(*r1.begin() == 2);
  }

  SECTION("exceptions")
  {
    auto fail = true;
    auto r = views::generate([&] {
      if (std::exchange(fail, false))
      {
        throw std::runtime_error{"error"};
      }
      return 1;
    });

    auto it = r.begin();
    CHECK_THROWS_AS(*it, std::runtime_error);
    CHECK(*it == 1);
  }

  SECTION("terminating when the function returns an empty optional")
  {
    const auto next = [i = 0]() mutable {
      return i < 3 ? std::optional{i++} : std::nullopt;
    };

    CHECK_THAT(
      views::generate(next)
        | std::views::take_while([](const auto& o) { return o.has_value(); })
        | std::views::transform([](const auto& o) { return *o; })
        | ranges::to<std::vector>(),
      Catch::Matchers::RangeEquals(std::vector<int>{0, 1, 2}));
  }
}

} // namespace kdl
