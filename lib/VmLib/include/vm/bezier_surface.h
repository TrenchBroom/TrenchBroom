/*
 Copyright 2021 Kristian Duske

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

#include <array>

namespace vm
{
// P can be any type that supports P + P and T * P, and whose value initialization P{}
// yields zero.
template <typename P, typename T>
P evaluate_quadratic_bezier_surface(
  const std::array<std::array<P, 3>, 3>& controlPoints, const T u, const T v)
{
  const auto bernstein_0 = [](const auto x) { return T(1) - T(2) * x + (x * x); };
  const auto bernstein_1 = [](const auto x) { return T(2) * (x - (x * x)); };
  const auto bernstein_2 = [](const auto x) { return x * x; };

  const auto interpolate = [&](const auto x, const std::array<P, 3>& p) {
    auto result = P{};
    result = result + bernstein_0(x) * p[0];
    result = result + bernstein_1(x) * p[1];
    result = result + bernstein_2(x) * p[2];
    return result;
  };

  return interpolate(
    v,
    {
      interpolate(u, controlPoints[0]),
      interpolate(u, controlPoints[1]),
      interpolate(u, controlPoints[2]),
    });
}
} // namespace vm
