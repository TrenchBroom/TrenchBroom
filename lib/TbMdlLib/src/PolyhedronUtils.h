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

#include "mdl/Polyhedron.h"

#include "kd/ranges/cyclic_adjacent_view.h"
#include "kd/ranges/to.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <ranges>
#include <tuple>
#include <vector>

namespace tb::mdl
{

/**
 * Records which face each removed face was merged into.
 */
class Polyhedron::FaceMerges
{
  std::vector<std::optional<size_t>> m_mergedInto;

public:
  void record(const size_t removed, const size_t kept)
  {
    if (m_mergedInto.size() <= removed)
    {
      m_mergedInto.resize(removed + 1);
    }
    m_mergedInto[removed] = kept;
  }

  size_t resolve(size_t faceIndex) const
  {
    while (faceIndex < m_mergedInto.size() && m_mergedInto[faceIndex])
    {
      faceIndex = *m_mergedInto[faceIndex];
    }
    return faceIndex;
  }
};

/**
 * Returns the position of the first element of the given range that satisfies the given
 * predicate.
 */
template <std::ranges::random_access_range R, typename Predicate>
std::optional<size_t> findIndex(const R& range, const Predicate& predicate)
{
  const auto it = std::ranges::find_if(range, predicate);
  return it != std::ranges::end(range)
           ? std::optional{size_t(std::ranges::distance(std::ranges::begin(range), it))}
           : std::nullopt;
}

/**
 * Returns the position of the given vertex in the given face vertices.
 */
inline std::optional<size_t> findVertex(
  const std::vector<size_t>& faceVertices, const size_t vertexIndex)
{
  return findIndex(
    faceVertices, [&](const auto vertex) { return vertex == vertexIndex; });
}

/**
 * Returns the position of the origin of the half edge from origin to destination in the
 * given face vertices.
 */
inline std::optional<size_t> findHalfEdge(
  const std::vector<size_t>& faceVertices, const size_t origin, const size_t destination)
{
  return findIndex(faceVertices | kdl::views::cyclic_pairwise, [&](const auto& halfEdge) {
    return halfEdge == std::tuple{origin, destination};
  });
}

inline auto faceIndices(const Polyhedron& polyhedron)
{
  return std::views::iota(size_t(0), polyhedron.faceCount());
}

inline std::vector<vm::vec3d> faceVertexList(
  const Polyhedron& polyhedron, const size_t faceIndex)
{
  return polyhedron.faceVertices(faceIndex) | kdl::ranges::to<std::vector>();
}

} // namespace tb::mdl
