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

#pragma once

#include "detail/range_utils.h"
#include "detail/tuple_common_reference.h" // IWYU pragma: keep

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <type_traits>

namespace kdl
{
namespace ranges
{
namespace detail
{

// Stepping backwards wraps around from the beginning to the last element, which
// requires the end of the base range to be an iterator.
template <typename V>
concept cyclic_adjacent_bidirectional =
  std::ranges::bidirectional_range<V> && std::ranges::common_range<V>;

template <typename V>
concept cyclic_adjacent_random_access =
  std::ranges::random_access_range<V> && std::ranges::common_range<V>;

template <typename V>
consteval auto get_cyclic_adjacent_iter_cat()
{
  if constexpr (cyclic_adjacent_random_access<V>)
  {
    return std::random_access_iterator_tag{};
  }
  else if constexpr (cyclic_adjacent_bidirectional<V>)
  {
    return std::bidirectional_iterator_tag{};
  }
  else
  {
    return std::forward_iterator_tag{};
  }
}

} // namespace detail

/**
 * A view of the tuples of N adjacent elements of the underlying range that wraps around
 * at its end, e.g. the tuples of adjacent elements of [1, 2, 3] are (1, 2), (2, 3) and
 * (3, 1).
 *
 * The view has as many tuples as the underlying range has elements. If the underlying
 * range has fewer than N elements, a tuple wraps around more than once, e.g. the only
 * tuple of three adjacent elements of [1] is (1, 1, 1).
 */
template <std::ranges::forward_range V, std::size_t N>
  requires std::ranges::view<V> && (N > 0)
class cyclic_adjacent_view
  : public std::ranges::view_interface<cyclic_adjacent_view<V, N>>
{
public:
  struct as_end
  {
  };

  template <bool Const>
  class iterator
  {
    using Base = detail::maybe_const<Const, V>;
    using base_iterator = std::ranges::iterator_t<Base>;
    using base_sentinel = std::ranges::sentinel_t<Base>;
    using iter_array = std::array<base_iterator, N>;

    static constexpr auto is_bidirectional = detail::cyclic_adjacent_bidirectional<Base>;
    static constexpr auto is_random_access = detail::cyclic_adjacent_random_access<Base>;

  public:
    using iterator_concept = decltype(detail::get_cyclic_adjacent_iter_cat<Base>());
    using iterator_category = std::input_iterator_tag;
    using value_type = detail::tuple_repeat_t<std::ranges::range_value_t<Base>, N>;
    using difference_type = std::ranges::range_difference_t<Base>;

    iterator() = default;

    constexpr explicit iterator(iterator<!Const> i)
      requires Const && std::convertible_to<std::ranges::iterator_t<V>, base_iterator>
                 && std::convertible_to<std::ranges::sentinel_t<V>, base_sentinel>
      : first_{std::move(i.first_)}
      , last_{std::move(i.last_)}
    {
      for (std::size_t j = 0; j < N; ++j)
      {
        current_[j] = std::move(i.current_[j]);
      }
    }

    constexpr const iter_array& base() const& noexcept { return current_; }

    constexpr iter_array base() && { return std::move(current_); }

    constexpr auto operator*() const
    {
      return detail::tuple_transform(
        [](auto& i) -> decltype(auto) { return *i; }, current_);
    }

    constexpr auto operator[](const difference_type n) const
      requires is_random_access
    {
      return *(*this + n);
    }

    constexpr iterator& operator++()
    {
      ++current_[0];
      for (std::size_t i = 1; i < N; ++i)
      {
        current_[i] = next_cyclic(std::move(current_[i]));
      }
      return *this;
    }

    constexpr auto operator++(int)
    {
      auto tmp = *this;
      ++*this;
      return tmp;
    }

    constexpr iterator& operator--()
      requires is_bidirectional
    {
      --current_[0];
      for (std::size_t i = 1; i < N; ++i)
      {
        current_[i] = prev_cyclic(std::move(current_[i]));
      }
      return *this;
    }

    constexpr auto operator--(int)
      requires is_bidirectional
    {
      auto tmp = *this;
      --*this;
      return tmp;
    }

    constexpr iterator& operator+=(const difference_type n)
      requires is_random_access
    {
      current_[0] += n;
      update_successors();
      return *this;
    }

    constexpr iterator& operator-=(const difference_type n)
      requires is_random_access
    {
      current_[0] -= n;
      update_successors();
      return *this;
    }

    friend constexpr bool operator==(const iterator& lhs, const iterator& rhs)
    {
      return lhs.current_[0] == rhs.current_[0];
    }

    friend constexpr bool operator==(const iterator& lhs, std::default_sentinel_t)
    {
      return lhs.current_[0] == lhs.last_;
    }

    friend constexpr bool operator<(const iterator& lhs, const iterator& rhs)
      requires is_random_access
    {
      return lhs.current_[0] < rhs.current_[0];
    }

    friend constexpr bool operator>(const iterator& lhs, const iterator& rhs)
      requires is_random_access
    {
      return lhs.current_[0] > rhs.current_[0];
    }

    friend constexpr bool operator<=(const iterator& lhs, const iterator& rhs)
      requires is_random_access
    {
      return lhs.current_[0] <= rhs.current_[0];
    }

    friend constexpr bool operator>=(const iterator& lhs, const iterator& rhs)
      requires is_random_access
    {
      return lhs.current_[0] >= rhs.current_[0];
    }

    friend constexpr auto operator<=>(const iterator& lhs, const iterator& rhs)
      requires is_random_access && std::three_way_comparable<base_iterator>
    {
      return lhs.current_[0] <=> rhs.current_[0];
    }

    friend constexpr iterator operator+(const iterator& i, const difference_type n)
      requires is_random_access
    {
      auto result = i;
      result += n;
      return result;
    }

    friend constexpr iterator operator+(const difference_type n, const iterator& i)
      requires is_random_access
    {
      return i + n;
    }

    friend constexpr iterator operator-(const iterator& i, const difference_type n)
      requires is_random_access
    {
      auto result = i;
      result -= n;
      return result;
    }

    friend constexpr difference_type operator-(const iterator& lhs, const iterator& rhs)
      requires std::sized_sentinel_for<base_iterator, base_iterator>
    {
      return lhs.current_[0] - rhs.current_[0];
    }

    friend constexpr difference_type operator-(
      std::default_sentinel_t, const iterator& rhs)
      requires std::sized_sentinel_for<base_sentinel, base_iterator>
    {
      return rhs.last_ - rhs.current_[0];
    }

    friend constexpr difference_type operator-(
      const iterator& lhs, std::default_sentinel_t)
      requires std::sized_sentinel_for<base_sentinel, base_iterator>
    {
      return lhs.current_[0] - lhs.last_;
    }

    friend constexpr auto iter_move(const iterator& i) noexcept(
      noexcept(std::ranges::iter_move(std::declval<const base_iterator&>()))
      && std::is_nothrow_move_constructible_v<
        std::ranges::range_rvalue_reference_t<Base>>)
    {
      return detail::tuple_transform(std::ranges::iter_move, i.current_);
    }

  private:
    friend class cyclic_adjacent_view;
    friend class iterator<!Const>;

    constexpr iterator(base_iterator first, base_sentinel last)
      : first_{std::move(first)}
      , last_{std::move(last)}
    {
      if (first_ == last_)
      {
        std::ranges::fill(current_, first_);
      }
      else
      {
        current_[0] = first_;
        for (std::size_t i = 1; i < N; ++i)
        {
          current_[i] = next_cyclic(current_[i - 1]);
        }
      }
    }

    // The successors of the end are those of the beginning, so that stepping back from
    // the end yields the last tuple.
    constexpr iterator(as_end, base_iterator first, base_sentinel last)
      requires std::ranges::common_range<Base>
      : iterator{std::move(first), std::move(last)}
    {
      current_[0] = last_;
    }

    constexpr base_iterator next_cyclic(base_iterator i) const
    {
      ++i;
      return i == last_ ? first_ : i;
    }

    constexpr base_iterator prev_cyclic(base_iterator i) const
      requires is_bidirectional
    {
      if (i == first_)
      {
        i = last_;
      }
      return --i;
    }

    constexpr void update_successors()
      requires is_random_access
    {
      const auto size = last_ - first_;
      if (size > 0)
      {
        const auto position = current_[0] - first_;
        for (std::size_t i = 1; i < N; ++i)
        {
          current_[i] = first_ + (position + static_cast<difference_type>(i)) % size;
        }
      }
    }

    base_iterator first_{};
    base_sentinel last_{};
    iter_array current_{};
  };

  cyclic_adjacent_view()
    requires std::default_initializable<V>
  = default;

  constexpr explicit cyclic_adjacent_view(V base)
    : base_{std::move(base)}
  {
  }

  constexpr V base() const&
    requires std::copy_constructible<V>
  {
    return base_;
  }

  constexpr V base() && { return std::move(base_); }

  constexpr auto begin()
    requires(!detail::simple_view<V>)
  {
    return iterator<false>{std::ranges::begin(base_), std::ranges::end(base_)};
  }

  constexpr auto begin() const
    requires std::ranges::forward_range<const V>
  {
    return iterator<true>{std::ranges::begin(base_), std::ranges::end(base_)};
  }

  constexpr auto end()
    requires(!detail::simple_view<V>)
  {
    if constexpr (std::ranges::common_range<V>)
    {
      return iterator<false>{
        as_end{}, std::ranges::begin(base_), std::ranges::end(base_)};
    }
    else
    {
      return std::default_sentinel;
    }
  }

  constexpr auto end() const
    requires std::ranges::forward_range<const V>
  {
    if constexpr (std::ranges::common_range<const V>)
    {
      return iterator<true>{as_end{}, std::ranges::begin(base_), std::ranges::end(base_)};
    }
    else
    {
      return std::default_sentinel;
    }
  }

  constexpr auto size()
    requires std::ranges::sized_range<V>
  {
    return std::ranges::size(base_);
  }

  constexpr auto size() const
    requires std::ranges::sized_range<const V>
  {
    return std::ranges::size(base_);
  }

private:
  V base_{};
};

namespace views
{
namespace detail
{

template <std::size_t N>
struct cyclic_adjacent_view_fn
{
  template <std::ranges::viewable_range R>
  constexpr auto operator()(R&& r) const
  {
    return cyclic_adjacent_view<std::views::all_t<R>, N>{
      std::views::all(std::forward<R>(r))};
  }

  template <std::ranges::viewable_range R>
  constexpr friend auto operator|(R&& r, const cyclic_adjacent_view_fn& fn)
  {
    return fn(std::forward<R>(r));
  }
};

} // namespace detail

template <std::size_t N>
constexpr detail::cyclic_adjacent_view_fn<N> cyclic_adjacent;

} // namespace views
} // namespace ranges

namespace views
{

template <std::size_t N>
constexpr ranges::views::detail::cyclic_adjacent_view_fn<N> cyclic_adjacent;

constexpr ranges::views::detail::cyclic_adjacent_view_fn<2> cyclic_pairwise;

} // namespace views
} // namespace kdl

template <typename V, std::size_t N>
constexpr bool
  std::ranges::enable_borrowed_range<kdl::ranges::cyclic_adjacent_view<V, N>> =
    std::ranges::enable_borrowed_range<V>;
