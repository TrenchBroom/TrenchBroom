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

#include "detail/movable_box.h"
#include "detail/non_propagating_cache.h"
#include "detail/range_utils.h"

#include <concepts>
#include <cstddef>
#include <functional>
#include <iterator>
#include <memory>
#include <ranges>
#include <type_traits>
#include <utility>

namespace kdl
{
namespace ranges
{

/**
 * An infinite, single pass view of the values returned by successive calls to a nullary
 * function.
 *
 * The function is called when an element is first accessed, and its result is kept until
 * the iterator is incremented, so that accessing an element repeatedly calls the function
 * only once. Incrementing the iterator past an element that was never accessed also calls
 * the function and discards the result. Consequently, the function is called exactly once
 * per element, and it isn't called for elements that aren't reached.
 *
 * If the function returns a reference, then the elements are these references. Otherwise,
 * the elements are lvalue references to the value stored in this view.
 *
 * Accessing an element modifies the view even though the iterator's dereference operator
 * is const, so concurrent access to the same view or its iterators is a data race.
 */
template <std::move_constructible F>
  requires(
    std::is_object_v<F> && std::invocable<F&>
    && detail::can_reference<std::invoke_result_t<F&>>)
class generate_view : public std::ranges::view_interface<generate_view<F>>
{
private:
  using result_type = std::invoke_result_t<F&>;

  static constexpr auto returns_reference = std::is_reference_v<result_type>;

  using cached_type = std::conditional_t<
    returns_reference,
    std::add_pointer_t<result_type>,
    std::remove_cv_t<result_type>>;

  using reference_type =
    std::conditional_t<returns_reference, result_type, std::remove_cv_t<result_type>&>;

public:
  class iterator
  {
  public:
    using iterator_concept = std::input_iterator_tag;
    using value_type = std::remove_cvref_t<result_type>;
    using difference_type = std::ptrdiff_t;

    constexpr explicit iterator(generate_view& parent)
      : parent_{std::addressof(parent)}
    {
    }

    iterator(const iterator&) = delete;
    iterator(iterator&&) = default;

    iterator& operator=(const iterator&) = delete;
    iterator& operator=(iterator&&) = default;

    constexpr reference_type operator*() const { return parent_->current(); }

    constexpr iterator& operator++()
    {
      parent_->advance();
      return *this;
    }

    constexpr void operator++(int) { ++*this; }

  private:
    generate_view* parent_;
  };

  generate_view()
    requires std::default_initializable<F>
  = default;

  constexpr explicit generate_view(F func)
    : func_{std::move(func)}
  {
  }

  constexpr iterator begin() { return iterator{*this}; }

  constexpr std::unreachable_sentinel_t end() const noexcept
  {
    return std::unreachable_sentinel;
  }

private:
  constexpr reference_type current()
  {
    if constexpr (returns_reference)
    {
      if (!cache_)
      {
        auto&& result = std::invoke(*func_);
        cache_.emplace(std::addressof(result));
      }
      return static_cast<reference_type>(**cache_);
    }
    else
    {
      if (!cache_)
      {
        cache_.emplace(std::invoke(*func_));
      }
      return *cache_;
    }
  }

  constexpr void advance()
  {
    if (cache_)
    {
      cache_.reset();
    }
    else
    {
      static_cast<void>(std::invoke(*func_));
    }
  }

  movable_box<F> func_;
  non_propagating_cache<cached_type> cache_;
};

namespace views
{

template <typename F>
constexpr auto generate(F&& f)
{
  return ranges::generate_view<std::decay_t<F>>{std::forward<F>(f)};
}

} // namespace views
} // namespace ranges

namespace views
{

template <typename F>
constexpr auto generate(F&& f)
{
  return ranges::views::generate(std::forward<F>(f));
}

} // namespace views
} // namespace kdl
