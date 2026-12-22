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

#include "kd/ranges/cyclic_adjacent_view.h"

#include <compare>
#include <forward_list>
#include <iterator>
#include <list>
#include <memory>
#include <ranges>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>

namespace kdl
{

TEST_CASE("cyclic_adjacent")
{
  using Catch::Matchers::RangeEquals;

  SECTION("properties")
  {
    const auto v = std::vector<int>{1, 2, 3, 4};
    auto a = v | views::cyclic_adjacent<3>;
    static_assert(std::ranges::view<decltype(a)>);
    static_assert(std::ranges::borrowed_range<decltype(a)>);
    static_assert(std::ranges::common_range<decltype(a)>);
    static_assert(std::ranges::sized_range<decltype(a)>);
    static_assert(std::ranges::random_access_range<decltype(a)>);

    const auto l = std::list<int>{1, 2, 3, 4};
    using list_view = decltype(l | views::cyclic_pairwise);
    static_assert(std::ranges::bidirectional_range<list_view>);
    static_assert(!std::ranges::random_access_range<list_view>);
    static_assert(std::ranges::common_range<list_view>);

    const auto f = std::forward_list<int>{1, 2, 3, 4};
    using forward_list_view = decltype(f | views::cyclic_pairwise);
    static_assert(std::ranges::forward_range<forward_list_view>);
    static_assert(!std::ranges::bidirectional_range<forward_list_view>);
    static_assert(!std::ranges::sized_range<forward_list_view>);

    // A random access range whose end is not an iterator cannot wrap around backwards.
    using non_common_view =
      decltype(std::views::iota(0) | std::views::take(4) | views::cyclic_pairwise);
    static_assert(std::ranges::forward_range<non_common_view>);
    static_assert(!std::ranges::bidirectional_range<non_common_view>);
    static_assert(!std::ranges::common_range<non_common_view>);
    static_assert(
      std::is_same_v<std::ranges::sentinel_t<non_common_view>, std::default_sentinel_t>);

    using owning_view = decltype(std::vector<int>{} | views::cyclic_pairwise);
    static_assert(!std::ranges::borrowed_range<owning_view>);
  }

  SECTION("iterator / sentinel")
  {
    SECTION("required types")
    {
      SECTION("const range")
      {
        const auto v = std::vector<int>{1, 2, 3, 4};
        auto a = v | views::cyclic_adjacent<3>;

        using iterator_type = decltype(a.begin());
        static_assert(
          std::
            is_same_v<iterator_type::iterator_concept, std::random_access_iterator_tag>);
        static_assert(
          std::is_same_v<iterator_type::iterator_category, std::input_iterator_tag>);
        static_assert(
          std::is_same_v<iterator_type::value_type, std::tuple<int, int, int>>);
        static_assert(std::is_same_v<
                      std::iter_reference_t<iterator_type>,
                      std::tuple<const int&, const int&, const int&>>);
      }

      SECTION("non const range")
      {
        auto v = std::vector<int>{1, 2, 3, 4};
        auto a = v | views::cyclic_adjacent<3>;

        using iterator_type = decltype(a.begin());
        static_assert(
          std::
            is_same_v<iterator_type::iterator_concept, std::random_access_iterator_tag>);
        static_assert(
          std::is_same_v<iterator_type::iterator_category, std::input_iterator_tag>);
        static_assert(
          std::is_same_v<iterator_type::value_type, std::tuple<int, int, int>>);
        static_assert(std::is_same_v<
                      std::iter_reference_t<iterator_type>,
                      std::tuple<int&, int&, int&>>);
      }
    }

    SECTION("increment")
    {
      const auto v = std::vector<int>{1, 2, 3};
      auto a = v | views::cyclic_pairwise;

      auto it = a.begin();
      CHECK(*it++ == std::tuple{1, 2});
      CHECK(*it == std::tuple{2, 3});
      CHECK(*++it == std::tuple{3, 1});
      CHECK(++it == a.end());
    }

    SECTION("decrement")
    {
      const auto v = std::vector<int>{1, 2, 3};
      auto a = v | views::cyclic_pairwise;

      auto it = a.end();
      CHECK(*--it == std::tuple{3, 1});
      CHECK(*it-- == std::tuple{3, 1});
      CHECK(*it == std::tuple{2, 3});
      CHECK(*--it == std::tuple{1, 2});
      CHECK(it == a.begin());
    }

    SECTION("random access")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      auto a = v | views::cyclic_adjacent<3>;

      CHECK(*(a.begin() + 1) == std::tuple{2, 3, 4});
      CHECK(*(2 + a.begin()) == std::tuple{3, 4, 1});
      CHECK(*(a.begin() + 3) == std::tuple{4, 1, 2});
      CHECK(a.begin() + 4 == a.end());

      CHECK(*(a.end() - 1) == std::tuple{4, 1, 2});
      CHECK(*(a.end() - 2) == std::tuple{3, 4, 1});
      CHECK(a.end() - 4 == a.begin());

      auto it = a.begin();
      CHECK(*(it += 3) == std::tuple{4, 1, 2});
      CHECK(*(it -= 2) == std::tuple{2, 3, 4});
      CHECK(*(it += -1) == std::tuple{1, 2, 3});

      CHECK(a.end() - a.begin() == 4);
      CHECK(a.begin() - a.end() == -4);
    }

    SECTION("subscript")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      auto a = v | views::cyclic_pairwise;

      auto it = a.begin();
      CHECK(it[0] == std::tuple{1, 2});
      CHECK(it[3] == std::tuple{4, 1});

      // Check that the iterator is not invalidated
      CHECK(*it == std::tuple{1, 2});

      CHECK(a[2] == std::tuple{3, 4});
    }

    SECTION("comparison")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      auto a = v | views::cyclic_pairwise;

      auto i = a.begin();
      auto e = a.end();

      CHECK(i == i);
      CHECK(e == e);
      CHECK(std::next(i, 4) == e);
      CHECK(i != e);
      CHECK_FALSE(i != i);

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
      auto a = std::views::iota(0) | std::views::take(3) | views::cyclic_pairwise;

      auto it = a.begin();
      CHECK(it != std::default_sentinel);
      CHECK(std::next(it, 3) == std::default_sentinel);
      CHECK_THAT(
        a,
        RangeEquals(std::vector<std::tuple<int, int>>{
          {0, 1},
          {1, 2},
          {2, 0},
        }));
    }

    SECTION("sized sentinel")
    {
      const auto l = std::list<int>{1, 2, 3, 4};
      auto a = std::views::counted(l.begin(), 3) | views::cyclic_pairwise;
      static_assert(!std::ranges::common_range<decltype(a)>);

      auto it = a.begin();
      CHECK(std::default_sentinel - it == 3);
      CHECK(it - std::default_sentinel == -3);
      CHECK(a.size() == 3);
      CHECK_THAT(
        a,
        RangeEquals(std::vector<std::tuple<int, int>>{
          {1, 2},
          {2, 3},
          {3, 1},
        }));
    }

    SECTION("conversion to const iterator")
    {
      auto a = std::vector<int>{1, 2, 3} | views::cyclic_pairwise;
      using iterator_type = decltype(a.begin());
      using const_iterator_type = decltype(std::as_const(a).begin());
      static_assert(!std::is_same_v<iterator_type, const_iterator_type>);

      const auto it = const_iterator_type{std::next(a.begin(), 2)};
      CHECK(*it == std::tuple{3, 1});
    }
  }

  SECTION("elements")
  {
    SECTION("pairwise")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      CHECK_THAT(
        v | views::cyclic_pairwise,
        RangeEquals(std::vector<std::tuple<int, int>>{
          {1, 2},
          {2, 3},
          {3, 4},
          {4, 1},
        }));
    }

    SECTION("triples")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      CHECK_THAT(
        v | views::cyclic_adjacent<3>,
        RangeEquals(std::vector<std::tuple<int, int, int>>{
          {1, 2, 3},
          {2, 3, 4},
          {3, 4, 1},
          {4, 1, 2},
        }));
    }

    SECTION("single elements")
    {
      const auto v = std::vector<int>{1, 2, 3};
      CHECK_THAT(
        v | views::cyclic_adjacent<1>,
        RangeEquals(std::vector<std::tuple<int>>{{1}, {2}, {3}}));
    }

    SECTION("base size less than N")
    {
      const auto v = std::vector<int>{1, 2};
      CHECK_THAT(
        v | views::cyclic_adjacent<3>,
        RangeEquals(std::vector<std::tuple<int, int, int>>{
          {1, 2, 1},
          {2, 1, 2},
        }));
    }

    SECTION("single element base")
    {
      const auto v = std::vector<int>{1};
      CHECK_THAT(
        v | views::cyclic_adjacent<3>,
        RangeEquals(std::vector<std::tuple<int, int, int>>{{1, 1, 1}}));
    }

    SECTION("empty base")
    {
      const auto v = std::vector<int>{};
      auto a = v | views::cyclic_pairwise;
      CHECK(a.begin() == a.end());
      CHECK(a.empty());
    }

    SECTION("reverse")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      CHECK_THAT(
        v | views::cyclic_adjacent<3> | std::views::reverse,
        RangeEquals(std::vector<std::tuple<int, int, int>>{
          {4, 1, 2},
          {3, 4, 1},
          {2, 3, 4},
          {1, 2, 3},
        }));
    }

    SECTION("bidirectional base")
    {
      const auto l = std::list<int>{1, 2, 3};
      CHECK_THAT(
        l | views::cyclic_pairwise,
        RangeEquals(std::vector<std::tuple<int, int>>{{1, 2}, {2, 3}, {3, 1}}));
      CHECK_THAT(
        l | views::cyclic_pairwise | std::views::reverse,
        RangeEquals(std::vector<std::tuple<int, int>>{{3, 1}, {2, 3}, {1, 2}}));
    }

    SECTION("forward base")
    {
      const auto f = std::forward_list<int>{1, 2, 3};
      CHECK_THAT(
        f | views::cyclic_pairwise,
        RangeEquals(std::vector<std::tuple<int, int>>{{1, 2}, {2, 3}, {3, 1}}));
    }

    SECTION("rvalue base")
    {
      const auto a = std::vector<int>{1, 2, 3} | views::cyclic_pairwise;
      CHECK_THAT(
        a, RangeEquals(std::vector<std::tuple<int, int>>{{1, 2}, {2, 3}, {3, 1}}));
    }

    SECTION("references to base elements")
    {
      auto v = std::vector<int>{1, 2, 3};
      auto a = v | views::cyclic_pairwise;

      std::get<0>(*a.begin()) = 4;

      auto last = a.end();
      --last;
      std::get<1>(*last) = 5;

      CHECK(v == std::vector<int>{5, 2, 3});
    }

    SECTION("move-only value types")
    {
      using move_only = std::unique_ptr<int>;

      auto v = std::vector<move_only>{};
      v.push_back(std::make_unique<int>(1));
      v.push_back(std::make_unique<int>(2));

      CHECK_THAT(
        v | views::cyclic_pairwise,
        RangeEquals(std::vector<std::tuple<move_only&, move_only&>>{
          {v[0], v[1]},
          {v[1], v[0]},
        }));
    }
  }

  SECTION("size")
  {
    SECTION("base size greater than N")
    {
      const auto v = std::vector<int>{1, 2, 3, 4};
      CHECK((v | views::cyclic_adjacent<3>).size() == 4);
    }

    SECTION("base size equal to N")
    {
      const auto v = std::vector<int>{1, 2, 3};
      CHECK((v | views::cyclic_adjacent<3>).size() == 3);
    }

    SECTION("base size less than N")
    {
      const auto v = std::vector<int>{1, 2};
      CHECK((v | views::cyclic_adjacent<3>).size() == 2);
    }

    SECTION("empty base")
    {
      const auto v = std::vector<int>{};
      CHECK((v | views::cyclic_adjacent<3>).size() == 0);
    }
  }
}

} // namespace kdl
