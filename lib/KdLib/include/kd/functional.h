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

#pragma once

#include <cstddef>
#include <optional>
#include <tuple>
#include <type_traits>

namespace kdl
{
namespace detail
{

template <typename T, size_t... I>
auto logical_and_impl(T&& tuple_of_functions_, const std::index_sequence<I...>&)
{
  return [tuple_of_functions = std::forward<T>(tuple_of_functions_)](auto&&... x) {
    return (... && std::get<I>(tuple_of_functions)(std::forward<decltype(x)>(x)...));
  };
}

template <typename T, size_t... I>
auto logical_or_impl(T&& tuple_of_functions_, const std::index_sequence<I...>&)
{
  return [tuple_of_functions = std::forward<T>(tuple_of_functions_)](auto&&... x) {
    return (... || std::get<I>(tuple_of_functions)(std::forward<decltype(x)>(x)...));
  };
}

struct is_not_null_fn
{
  template <typename T>
    requires requires(const T& x) { static_cast<bool>(x); }
             && (requires(const T& x) { x != nullptr; }
                 || requires(const T& x) { x != std::nullopt; })
  constexpr bool operator()(const T& x) const
  {
    return static_cast<bool>(x);
  }
};

struct deref_fn
{
  template <typename T>
    requires(std::is_lvalue_reference_v<T> || std::is_pointer_v<T>)
            && requires(T& x) { *x; }
  constexpr decltype(auto) operator()(T&& x) const
  {
    return *x;
  }
};

} // namespace detail

template <typename... F>
auto logical_and(F&&... fun)
{
  return detail::logical_and_impl(
    std::tuple{std::forward<F>(fun)...}, std::make_index_sequence<sizeof...(F)>{});
}

template <typename... F>
auto logical_or(F&&... fun)
{
  return detail::logical_or_impl(
    std::tuple{std::forward<F>(fun)...}, std::make_index_sequence<sizeof...(F)>{});
}

template <typename F>
auto logical_not(F&& fun_)
{
  return [fun = std::forward<F>(fun_)](auto&&... x) {
    return !fun(std::forward<decltype(x)>(x)...);
  };
}

/**
 * A function object that checks whether a pointer, a smart pointer or an optional is not
 * null or empty.
 *
 * Only the pointer or the optional itself is checked, so an optional that contains a null
 * pointer or false is not empty.
 */
inline constexpr auto is_not_null = detail::is_not_null_fn{};

/**
 * A function object that dereferences a pointer, a smart pointer or an optional.
 *
 * Except for raw pointers, the argument must be an lvalue because the returned reference
 * would be dangling if the argument was a temporary that owns the referenced object.
 */
inline constexpr auto deref = detail::deref_fn{};

} // namespace kdl
