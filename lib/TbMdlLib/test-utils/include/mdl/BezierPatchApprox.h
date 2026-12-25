/*
 Copyright (C) 2026 Kristian Duske

 This file is part of TrenchBroom.

 TrenchBroom is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 TrenchBroom is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with TrenchBroom. If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "mdl/BezierPatch.h"

#include "kd/contracts.h"

#include "vm/approx.h"
#include "vm/vec.h"
#include "vm/vec_io.h" // IWYU pragma: keep

#include <compare>
#include <ostream>

namespace vm
{

template <>
class approx<tb::mdl::BezierPatch::Point>
{
private:
  using P = tb::mdl::BezierPatch::Point;
  const P m_value;
  const double m_epsilon;

public:
  constexpr explicit approx(const P value, const double epsilon)
    : m_value{value}
    , m_epsilon{epsilon}
  {
    contract_pre(epsilon >= double(0));
  }
  constexpr explicit approx(const P value)
    : approx{value, constants<double>::almost_zero()}
  {
  }

  constexpr std::strong_ordering operator<=>(const P& rhs) const
  {
    if (const auto cmp = approx<vec3d>{m_value.position, m_epsilon} <=> rhs.position;
        cmp != 0)
    {
      return cmp;
    }

    return approx<vec2d>{m_value.uvCoords, m_epsilon} <=> rhs.uvCoords;
  }

  constexpr bool operator==(const P& rhs) const { return *this <=> rhs == 0; }

  friend std::ostream& operator<<(std::ostream& str, const approx<P>& a)
  {
    str << a.m_value;
    return str;
  }
};

approx(tb::mdl::BezierPatch::Point) -> approx<tb::mdl::BezierPatch::Point>;

approx(tb::mdl::BezierPatch::Point, double) -> approx<tb::mdl::BezierPatch::Point>;

} // namespace vm
