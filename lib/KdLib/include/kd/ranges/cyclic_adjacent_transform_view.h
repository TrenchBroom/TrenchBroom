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

#include "adjacent_transform_view.h"
#include "cyclic_adjacent_view.h"
#include "detail/movable_box.h"
#include "detail/range_utils.h"

#include <concepts>
#include <cstddef>
#include <functional>
#include <iterator>
#include <memory>
#include <ranges>
#include <tuple>
#include <type_traits>

namespace kdl
{
namespace ranges
{
namespace detail
{

template <typename F, typename Base, std::size_t N>
consteval auto get_cyclic_adjacent_transform_iter_cat()
{
  if constexpr (
    !std::is_reference_v<
      adjacent_transform_invoke_result_t<F, std::ranges::range_reference_t<Base>, N>>)
  {
    return std::input_iterator_tag{};
  }
  else
  {
    return get_cyclic_adjacent_iter_cat<Base>();
  }
}

} // namespace detail

/**
 * Applies a function to the tuples of N adjacent elements of the underlying range,
 * wrapping around at its end like cyclic_adjacent_view, e.g. with std::plus, the results
 * for [1, 2, 3] are 3, 5 and 4.
 *
 * The function is applied to the elements directly, so unlike cyclic_adjacent_view, this
 * view does not yield tuples of references.
 */
template <std::ranges::forward_range V, std::move_constructible F, std::size_t N>
  requires std::ranges::view<V> && (N > 0) && std::is_object_v<F>
           && detail::
             adjacent_transform_invocable_v<F&, std::ranges::range_reference_t<V>, N>
           && detail::can_reference<detail::adjacent_transform_invoke_result_t<
             F&,
             std::ranges::range_reference_t<V>,
             N>>
class cyclic_adjacent_transform_view
  : public std::ranges::view_interface<cyclic_adjacent_transform_view<V, F, N>>
{
  using InnerView = cyclic_adjacent_view<V, N>;
  template <bool Const>
  using inner_iterator = std::ranges::iterator_t<detail::maybe_const<Const, InnerView>>;

public:
  template <bool Const>
  class iterator
  {
    using Parent = detail::maybe_const<Const, cyclic_adjacent_transform_view>;
    using Base = detail::maybe_const<Const, V>;

    static constexpr auto is_bidirectional = detail::cyclic_adjacent_bidirectional<Base>;
    static constexpr auto is_random_access = detail::cyclic_adjacent_random_access<Base>;

  public:
    using iterator_category = decltype(detail::get_cyclic_adjacent_transform_iter_cat<
                                       detail::maybe_const<Const, F>&,
                                       Base,
                                       N>());
    using iterator_concept = typename inner_iterator<Const>::iterator_concept;
    using value_type = std::remove_cvref_t<detail::adjacent_transform_invoke_result_t<
      detail::maybe_const<Const, F>&,
      std::ranges::range_reference_t<Base>,
      N>>;
    using difference_type = std::ranges::range_difference_t<Base>;

    iterator() = default;

    constexpr explicit iterator(iterator<!Const> i)
      requires Const
                 && std::constructible_from<inner_iterator<true>, inner_iterator<false>>
      : parent_{i.parent_}
      , inner_{std::move(i.inner_)}
    {
    }

    constexpr decltype(auto) operator*() const
      noexcept(detail::adjacent_transform_nothrow_invocable<F, decltype(inner_.base())>())
    {
      return std::apply(
        [&](const auto&... iters) -> decltype(auto) {
          return std::invoke(*parent_->fun_, *iters...);
        },
        inner_.base());
    }

    constexpr decltype(auto) operator[](const difference_type n) const
      requires is_random_access
    {
      return *(*this + n);
    }

    constexpr iterator& operator++()
    {
      ++inner_;
      return *this;
    }

    constexpr iterator operator++(int)
    {
      const auto tmp = *this;
      ++*this;
      return tmp;
    }

    constexpr iterator& operator--()
      requires is_bidirectional
    {
      --inner_;
      return *this;
    }

    constexpr iterator operator--(int)
      requires is_bidirectional
    {
      const auto tmp = *this;
      --*this;
      return tmp;
    }

    constexpr iterator& operator+=(const difference_type n)
      requires is_random_access
    {
      inner_ += n;
      return *this;
    }

    constexpr iterator& operator-=(const difference_type n)
      requires is_random_access
    {
      inner_ -= n;
      return *this;
    }

    friend constexpr bool operator==(const iterator& x, const iterator& y)
    {
      return x.inner_ == y.inner_;
    }

    friend constexpr bool operator==(const iterator& x, std::default_sentinel_t)
    {
      return x.inner_ == std::default_sentinel;
    }

    friend constexpr bool operator<(const iterator& x, const iterator& y)
      requires is_random_access
    {
      return x.inner_ < y.inner_;
    }

    friend constexpr bool operator>(const iterator& x, const iterator& y)
      requires is_random_access
    {
      return x.inner_ > y.inner_;
    }

    friend constexpr bool operator<=(const iterator& x, const iterator& y)
      requires is_random_access
    {
      return x.inner_ <= y.inner_;
    }

    friend constexpr bool operator>=(const iterator& x, const iterator& y)
      requires is_random_access
    {
      return x.inner_ >= y.inner_;
    }

    friend constexpr auto operator<=>(const iterator& x, const iterator& y)
      requires is_random_access && std::three_way_comparable<inner_iterator<Const>>
    {
      return x.inner_ <=> y.inner_;
    }

    friend constexpr iterator operator+(const iterator& i, const difference_type n)
      requires is_random_access
    {
      return iterator{*i.parent_, i.inner_ + n};
    }

    friend constexpr iterator operator+(const difference_type n, const iterator& i)
      requires is_random_access
    {
      return i + n;
    }

    friend constexpr iterator operator-(const iterator& i, const difference_type n)
      requires is_random_access
    {
      return iterator{*i.parent_, i.inner_ - n};
    }

    friend constexpr difference_type operator-(const iterator& x, const iterator& y)
      requires std::sized_sentinel_for<inner_iterator<Const>, inner_iterator<Const>>
    {
      return x.inner_ - y.inner_;
    }

    friend constexpr difference_type operator-(std::default_sentinel_t, const iterator& y)
      requires std::sized_sentinel_for<std::default_sentinel_t, inner_iterator<Const>>
    {
      return std::default_sentinel - y.inner_;
    }

    friend constexpr difference_type operator-(const iterator& x, std::default_sentinel_t)
      requires std::sized_sentinel_for<std::default_sentinel_t, inner_iterator<Const>>
    {
      return x.inner_ - std::default_sentinel;
    }

  private:
    friend class cyclic_adjacent_transform_view;
    friend class iterator<!Const>;

    constexpr iterator(Parent& parent, inner_iterator<Const> inner)
      : parent_{std::addressof(parent)}
      , inner_{std::move(inner)}
    {
    }

    Parent* parent_{nullptr};
    inner_iterator<Const> inner_{};
  };

  cyclic_adjacent_transform_view() = default;

  constexpr explicit cyclic_adjacent_transform_view(V base, F fun)
    : fun_{std::move(fun)}
    , inner_{std::move(base)}
  {
  }

  constexpr auto begin() { return iterator<false>{*this, inner_.begin()}; }

  constexpr auto begin() const
    requires std::ranges::range<const InnerView>
             && detail::adjacent_transform_invocable_v<
               const F&,
               std::ranges::range_reference_t<const V>,
               N>
  {
    return iterator<true>{*this, inner_.begin()};
  }

  constexpr auto end()
  {
    if constexpr (std::ranges::common_range<InnerView>)
    {
      return iterator<false>{*this, inner_.end()};
    }
    else
    {
      return std::default_sentinel;
    }
  }

  constexpr auto end() const
    requires std::ranges::range<const InnerView>
             && detail::adjacent_transform_invocable_v<
               const F&,
               std::ranges::range_reference_t<const V>,
               N>
  {
    if constexpr (std::ranges::common_range<const InnerView>)
    {
      return iterator<true>{*this, inner_.end()};
    }
    else
    {
      return std::default_sentinel;
    }
  }

  constexpr auto size()
    requires std::ranges::sized_range<InnerView>
  {
    return inner_.size();
  }

  constexpr auto size() const
    requires std::ranges::sized_range<const InnerView>
  {
    return inner_.size();
  }

private:
  movable_box<F> fun_;
  InnerView inner_;
};

namespace views
{
namespace detail
{

template <std::size_t N, typename F>
  requires std::is_object_v<F>
struct cyclic_adjacent_transform_view_fn
{
  explicit cyclic_adjacent_transform_view_fn(F fun)
    : fun_{std::move(fun)}
  {
  }

  template <std::ranges::viewable_range R>
  constexpr auto operator()(R&& r) const&
  {
    return cyclic_adjacent_transform_view<std::views::all_t<R>, F, N>{
      std::views::all(std::forward<R>(r)), fun_};
  }

  template <std::ranges::viewable_range R>
  constexpr auto operator()(R&& r) &&
  {
    return cyclic_adjacent_transform_view<std::views::all_t<R>, F, N>{
      std::views::all(std::forward<R>(r)), std::move(fun_)};
  }

  template <std::ranges::viewable_range R>
  constexpr friend auto operator|(R&& r, const cyclic_adjacent_transform_view_fn& fn)
  {
    return fn(std::forward<R>(r));
  }

  template <std::ranges::viewable_range R>
  constexpr friend auto operator|(R&& r, cyclic_adjacent_transform_view_fn&& fn)
  {
    return std::move(fn)(std::forward<R>(r));
  }

private:
  F fun_;
};

} // namespace detail

template <std::size_t N, typename F>
constexpr auto cyclic_adjacent_transform(F&& f)
{
  return detail::cyclic_adjacent_transform_view_fn<N, std::remove_cvref_t<F>>(
    std::forward<F>(f));
}

} // namespace views
} // namespace ranges

namespace views
{

template <std::size_t N, typename F>
constexpr auto cyclic_adjacent_transform(F&& f)
{
  return ranges::views::cyclic_adjacent_transform<N>(std::forward<F>(f));
}

template <typename F>
constexpr auto cyclic_pairwise_transform(F&& f)
{
  return cyclic_adjacent_transform<2>(std::forward<F>(f));
}

} // namespace views
} // namespace kdl
