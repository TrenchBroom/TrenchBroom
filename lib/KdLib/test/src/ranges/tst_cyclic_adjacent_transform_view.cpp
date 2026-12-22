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

#include "kd/ranges/cyclic_adjacent_transform_view.h"
#include "kd/ranges/to.h"

#include <algorithm>
#include <compare>
#include <forward_list>
#include <iterator>
#include <list>
#include <memory>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>

namespace kdl
{

TEST_CASE("cyclic_adjacent_transform")
{
  using Catch::Matchers::RangeEquals;

  const auto concat_digits = [](const auto x, const auto y) { return x * 10 + y; };
  const auto multiply = [](
                          const auto x, const auto y, const auto z) { return x * y * z; };

  SECTION("properties")
  {
    const auto v = std::vector<int>{1, 2, 3, 4};
    auto a = v | views::cyclic_pairwise_transform(concat_digits);
    static_assert(std::ranges::view<decltype(a)>);
    static_assert(std::ranges::random_access_range<decltype(a)>);
    static_assert(std::ranges::common_range<decltype(a)>);
    static_assert(std::ranges::sized_range<decltype(a)>);

    // The iterators refer to the view, which holds the function.
    static_assert(!std::ranges::borrowed_range<decltype(a)>);

    using non_common_view =
      decltype(std::views::iota(0) | std::views::take(4) | views::cyclic_pairwise_transform(concat_digits));
    static_assert(std::ranges::forward_range<non_common_view>);
    static_assert(!std::ranges::bidirectional_range<non_common_view>);
    static_assert(
      std::is_same_v<std::ranges::sentinel_t<non_common_view>, std::default_sentinel_t>);
  }

  SECTION("iterator / sentinel")
  {
    SECTION("required types")
    {
      SECTION("random access range")
      {
        const auto v = std::vector<int>{1, 2, 3, 4};
        auto a = v | views::cyclic_adjacent_transform<3>(multiply);

        using iterator_type = decltype(a.begin());
        static_assert(
          std::
            is_same_v<iterator_type::iterator_concept, std::random_access_iterator_tag>);
        static_assert(
          std::is_same_v<iterator_type::iterator_category, std::input_iterator_tag>);
        static_assert(std::is_same_v<iterator_type::value_type, int>);
      }

      SECTION("forward range")
      {
        const auto l = std::forward_list<int>{1, 2, 3, 4};
        auto a = l | views::cyclic_adjacent_transform<3>(multiply);

        using iterator_type = decltype(a.begin());
        static_assert(
          std::is_same_v<iterator_type::iterator_concept, std::forward_iterator_tag>);
        static_assert(
          std::is_same_v<iterator_type::iterator_category, std::input_iterator_tag>);
      }

      SECTION("reference-returning transform")
      {
        auto v = std::vector<int>{1, 2, 3, 4};
        const auto take_second = [](auto&, auto& b) -> auto& { return b; };
        auto a = v | views::cyclic_pairwise_transform(take_second);

        using iterator_type = decltype(a.begin());
        static_assert(std::is_same_v<decltype(*a.begin()), int&>);
        static_assert(
          std::
            is_same_v<iterator_type::iterator_category, std::random_access_iterator_tag>);
      }
    }

    SECTION("arithmetic")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      auto a = v | views::cyclic_pairwise_transform(concat_digits);

      auto it = a.begin();
      CHECK(*it++ == 12);
      CHECK(*it == 23);
      CHECK(*++it == 34);
      CHECK(*++it == 41);
      CHECK(++it == a.end());

      CHECK(*--it == 41);
      CHECK(*it-- == 41);
      CHECK(*it == 34);

      CHECK(*(a.begin() + 3) == 41);
      CHECK(*(3 + a.begin()) == 41);
      CHECK(*(a.end() - 1) == 41);
      CHECK(a.begin() + 4 == a.end());

      it = a.begin();
      CHECK(*(it += 2) == 34);
      CHECK(*(it -= 1) == 23);

      CHECK(a.end() - a.begin() == 4);
    }

    SECTION("subscript")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      auto a = v | views::cyclic_pairwise_transform(concat_digits);

      auto it = a.begin();
      CHECK(it[0] == 12);
      CHECK(it[3] == 41);

      // Check that the iterator is not invalidated
      CHECK(*it == 12);
    }

    SECTION("comparison")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      auto a = v | views::cyclic_pairwise_transform(concat_digits);

      auto i = a.begin();
      auto e = a.end();

      CHECK(i == i);
      CHECK(std::next(i, 4) == e);
      CHECK(i != e);

      CHECK(i < e);
      CHECK_FALSE(i < i);
      CHECK(i <= i);
      CHECK(e > i);
      CHECK_FALSE(i > i);
      CHECK(i >= i);
      CHECK((i <=> e) == std::strong_ordering::less);
    }

    SECTION("sentinel")
    {
      auto a = std::views::iota(0) | std::views::take(3)
               | views::cyclic_pairwise_transform(concat_digits);

      CHECK(a.begin() != std::default_sentinel);
      CHECK(std::next(a.begin(), 3) == std::default_sentinel);
      CHECK_THAT(a, RangeEquals(std::vector<int>{1, 12, 20}));
    }

    SECTION("sized sentinel")
    {
      const auto l = std::list<int>{1, 2, 3, 4};
      auto a = std::views::counted(l.begin(), 3)
               | views::cyclic_pairwise_transform(concat_digits);

      auto it = a.begin();
      CHECK(std::default_sentinel - it == 3);
      CHECK(it - std::default_sentinel == -3);
      CHECK_THAT(a, RangeEquals(std::vector<int>{12, 23, 31}));
    }

    SECTION("conversion to const iterator")
    {
      auto a =
        std::vector<int>{1, 2, 3} | views::cyclic_pairwise_transform(concat_digits);
      using const_iterator_type = decltype(std::as_const(a).begin());

      const auto it = const_iterator_type{std::next(a.begin(), 2)};
      CHECK(*it == 31);
    }
  }

  SECTION("elements")
  {
    SECTION("pairwise")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      CHECK_THAT(
        v | views::cyclic_pairwise_transform(concat_digits),
        RangeEquals(std::vector<int>{12, 23, 34, 41}));
    }

    SECTION("triples")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      CHECK_THAT(
        v | views::cyclic_adjacent_transform<3>(multiply),
        RangeEquals(std::vector<int>{6, 24, 12, 8}));
    }

    SECTION("base size less than N")
    {
      const auto v = std::vector<int>{2, 3};
      CHECK_THAT(
        v | views::cyclic_adjacent_transform<3>(multiply),
        RangeEquals(std::vector<int>{12, 18}));
    }

    SECTION("empty base")
    {
      const auto v = std::vector<int>{};
      CHECK((v | views::cyclic_pairwise_transform(concat_digits)).empty());
    }

    SECTION("reverse")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      CHECK_THAT(
        v | views::cyclic_pairwise_transform(concat_digits) | std::views::reverse,
        RangeEquals(std::vector<int>{41, 34, 23, 12}));
    }

    SECTION("bidirectional base")
    {
      const auto l = std::list<int>{1, 2, 3};
      CHECK_THAT(
        l | views::cyclic_pairwise_transform(concat_digits) | std::views::reverse,
        RangeEquals(std::vector<int>{31, 23, 12}));
    }

    SECTION("non-const base elements")
    {
      // Unlike cyclic_adjacent_view, this view is an input range even if the elements of
      // the base range are not const.
      auto v = std::vector<int>{1, 2, 3};
      auto a = v | views::cyclic_pairwise_transform(concat_digits);
      static_assert(std::ranges::random_access_range<decltype(a)>);

      CHECK((a | ranges::to<std::vector>()) == std::vector<int>{12, 23, 31});
      CHECK(std::ranges::all_of(a, [](const auto x) { return x > 10; }));
    }

    SECTION("references to base elements")
    {
      auto v = std::vector<int>{1, 2, 3};
      const auto take_second = [](auto&, auto& b) -> auto& { return b; };
      auto a = v | views::cyclic_pairwise_transform(take_second);

      a.back() = 4;
      CHECK(v == std::vector<int>{4, 2, 3});
    }

    SECTION("move-only value types")
    {
      using move_only = std::unique_ptr<int>;

      auto v = std::vector<move_only>{};
      v.push_back(std::make_unique<int>(1));
      v.push_back(std::make_unique<int>(2));
      v.push_back(std::make_unique<int>(3));

      const auto sum = [](const auto& x, const auto& y) { return *x + *y; };
      CHECK_THAT(
        v | views::cyclic_pairwise_transform(sum),
        RangeEquals(std::vector<int>{3, 5, 4}));
    }
  }

  SECTION("size")
  {
    const auto v = std::vector<int>{1, 2};
    CHECK((v | views::cyclic_adjacent_transform<3>(multiply)).size() == 2);
  }
}

} // namespace kdl
