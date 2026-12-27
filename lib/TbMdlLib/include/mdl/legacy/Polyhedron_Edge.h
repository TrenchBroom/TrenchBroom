/*
 Copyright (C) 2010 Kristian Duske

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

#include "mdl/legacy/Polyhedron.h"

#include "kd/contracts.h"

#include "vm/distance.h"
#include "vm/plane.h"
#include "vm/scalar.h"
#include "vm/segment.h"
#include "vm/vec.h"

namespace tb::mdl::legacy
{

template <typename T, typename FP, typename VP>
kdl::intrusive_circular_link<Polyhedron_Edge<T, FP, VP>>& Polyhedron_GetEdgeLink<
  T,
  FP,
  VP>::operator()(Polyhedron_Edge<T, FP, VP>* edge) const
{
  return edge->m_link;
}

template <typename T, typename FP, typename VP>
const kdl::intrusive_circular_link<Polyhedron_Edge<T, FP, VP>>& Polyhedron_GetEdgeLink<
  T,
  FP,
  VP>::operator()(const Polyhedron_Edge<T, FP, VP>* edge) const
{
  return edge->m_link;
}

template <typename T, typename FP, typename VP>
Polyhedron_Edge<T, FP, VP>::Polyhedron_Edge(HalfEdge* first, HalfEdge* second)
  : m_first{first}
  , m_second{second}
  ,
#ifdef _MSC_VER
// MSVC throws a warning because we're passing this to the FaceLink constructor, but it's
// okay because we just store the pointer there.
#pragma warning(push)
#pragma warning(disable : 4355)
  m_link(this)
#pragma warning(pop)
#else
  m_link(this)
#endif
{
  contract_pre(m_first != nullptr);

  m_first->setEdge(this);
  if (m_second)
  {
    m_second->setEdge(this);
  }
}

template <typename T, typename FP, typename VP>
typename Polyhedron_Edge<T, FP, VP>::Vertex* Polyhedron_Edge<T, FP, VP>::firstVertex()
  const
{
  contract_pre(m_first != nullptr);

  return m_first->origin();
}

template <typename T, typename FP, typename VP>
typename Polyhedron_Edge<T, FP, VP>::Vertex* Polyhedron_Edge<T, FP, VP>::secondVertex()
  const
{
  contract_pre(m_first != nullptr);

  return m_second ? m_second->origin() : m_first->next()->origin();
}

template <typename T, typename FP, typename VP>
typename Polyhedron_Edge<T, FP, VP>::HalfEdge* Polyhedron_Edge<T, FP, VP>::firstEdge()
  const
{
  contract_pre(m_first != nullptr);

  return m_first;
}

template <typename T, typename FP, typename VP>
typename Polyhedron_Edge<T, FP, VP>::HalfEdge* Polyhedron_Edge<T, FP, VP>::secondEdge()
  const
{
  contract_pre(m_second != nullptr);

  return m_second;
}

template <typename T, typename FP, typename VP>
typename Polyhedron_Edge<T, FP, VP>::HalfEdge* Polyhedron_Edge<T, FP, VP>::twin(
  const HalfEdge* halfEdge) const
{
  contract_pre(halfEdge != nullptr);
  contract_pre(halfEdge == m_first || halfEdge == m_second);

  return halfEdge == m_first ? m_second : m_first;
}

template <typename T, typename FP, typename VP>
vm::vec<T, 3> Polyhedron_Edge<T, FP, VP>::vector() const
{
  return secondVertex()->position() - firstVertex()->position();
}

template <typename T, typename FP, typename VP>
vm::segment<T, 3> Polyhedron_Edge<T, FP, VP>::segment() const
{
  contract_pre(fullySpecified());

  return vm::segment<T, 3>{m_first->origin()->position(), m_second->origin()->position()};
}

template <typename T, typename FP, typename VP>
vm::vec<T, 3> Polyhedron_Edge<T, FP, VP>::center() const
{
  contract_pre(fullySpecified());

  return (m_first->origin()->position() + m_second->origin()->position()) / T(2);
}

template <typename T, typename FP, typename VP>
typename Polyhedron_Edge<T, FP, VP>::Face* Polyhedron_Edge<T, FP, VP>::firstFace() const
{
  contract_pre(m_first != nullptr);

  return m_first->face();
}

template <typename T, typename FP, typename VP>
typename Polyhedron_Edge<T, FP, VP>::Face* Polyhedron_Edge<T, FP, VP>::secondFace() const
{
  contract_pre(m_second != nullptr);

  return m_second->face();
}

template <typename T, typename FP, typename VP>
bool Polyhedron_Edge<T, FP, VP>::hasVertex(const Vertex* vertex) const
{
  return firstVertex() == vertex || secondVertex() == vertex;
}

template <typename T, typename FP, typename VP>
bool Polyhedron_Edge<T, FP, VP>::hasPosition(
  const vm::vec<T, 3>& position, const T epsilon) const
{
  return (
    vm::is_equal(firstVertex()->position(), position, epsilon)
    || vm::is_equal(secondVertex()->position(), position, epsilon));
}

template <typename T, typename FP, typename VP>
bool Polyhedron_Edge<T, FP, VP>::hasPositions(
  const vm::vec<T, 3>& position1, const vm::vec<T, 3>& position2, const T epsilon) const
{
  return (
    (vm::is_equal(firstVertex()->position(), position1, epsilon)
     && vm::is_equal(secondVertex()->position(), position2, epsilon))
    || (vm::is_equal(firstVertex()->position(), position2, epsilon) && vm::is_equal(secondVertex()->position(), position1, epsilon)));
}

template <typename T, typename FP, typename VP>
T Polyhedron_Edge<T, FP, VP>::distanceTo(
  const vm::vec<T, 3>& position1, const vm::vec<T, 3>& position2) const
{
  const auto pos1Distance = vm::min(
    vm::squared_distance(firstVertex()->position(), position1),
    vm::squared_distance(secondVertex()->position(), position1));
  const auto pos2Distance = vm::min(
    vm::squared_distance(firstVertex()->position(), position2),
    vm::squared_distance(secondVertex()->position(), position2));
  return vm::max(pos1Distance, pos2Distance);
}

template <typename T, typename FP, typename VP>
bool Polyhedron_Edge<T, FP, VP>::fullySpecified() const
{
  contract_pre(m_first != nullptr);

  return m_second != nullptr;
}

template <typename T, typename FP, typename VP>
Polyhedron_Edge<T, FP, VP>* Polyhedron_Edge<T, FP, VP>::next() const
{
  return m_link.next();
}

template <typename T, typename FP, typename VP>
Polyhedron_Edge<T, FP, VP>* Polyhedron_Edge<T, FP, VP>::previous() const
{
  return m_link.previous();
}

template <typename T, typename FP, typename VP>
typename Polyhedron<T, FP, VP>::Edge* Polyhedron<T, FP, VP>::split(
  Edge* edge, const vm::plane<T, 3>& plane, const T epsilon)
{
  contract_pre(epsilon >= T(0));

  // Assumes that the start and the end vertex of the given edge are on opposite sides of
  // the given plane (precondition).

  const vm::vec<T, 3>& startPos = edge->firstVertex()->position();
  const vm::vec<T, 3>& endPos = edge->secondVertex()->position();

  const auto startDist = plane.point_distance(startPos);
  const auto endDist = plane.point_distance(endPos);

  // Check what's implied by the precondition:
  contract_assert(vm::abs(startDist) > epsilon);
  contract_assert(vm::abs(endDist) > epsilon);
  contract_assert(vm::sign(startDist) != vm::sign(endDist));
  contract_assert(startDist != endDist); // implied by the above

  const auto dot = startDist / (startDist - endDist);

  // 1. startDist and endDist have opposite signs, therefore dot cannot be negative
  // 2. |startDist - endDist| > 0 (due to precondition), therefore dot > 0
  // 3. |x-y| > x if x and y have different signs, therefore x / (x-y) < 1
  contract_assert(dot > T(0) && dot < T(1));

  const auto position = startPos + dot * (endPos - startPos);
  return insertVertex(edge, position);
}

template <typename T, typename FP, typename VP>
typename Polyhedron<T, FP, VP>::Edge* Polyhedron<T, FP, VP>::insertVertex(
  Edge* edge, const vm::vec<T, 3>& position)
{
  /*
   before:

   |----------this edge---------|
   |                            |
   ------------old1st----------->
   <-----------old2nd------------

   after:

   |-this edge--|  |--new edge--|
   |            |  |            |
   ----old1st--->  ----new1st--->
   <---new2nd----  ----old2nd----
                 /\
             new vertex

   */

  // create new vertices and new half edges originating from it
  // the caller is responsible for storing the newly created vertex!
  auto* newVertex = &m_vertexPool.emplace(position);
  auto* newFirstEdge = &m_halfEdgePool.emplace(newVertex);
  auto* oldFirstEdge = edge->firstEdge();
  auto* newSecondEdge = &m_halfEdgePool.emplace(newVertex);
  auto* oldSecondEdge = edge->secondEdge();

  // insert the new half edges into the corresponding faces
  edge->firstFace()->insertIntoBoundaryAfter(oldFirstEdge, HalfEdgeList{newFirstEdge});
  edge->secondFace()->insertIntoBoundaryAfter(oldSecondEdge, HalfEdgeList{newSecondEdge});

  // make old1st the leaving edge of its origin vertex
  edge->setFirstAsLeaving();

  // unset old2nd from this edge
  edge->unsetSecondEdge();

  // and replace it with new2nd
  edge->setSecondEdge(newSecondEdge);

  return &m_edgePool.emplace(newFirstEdge, oldSecondEdge);
}

template <typename T, typename FP, typename VP>
void Polyhedron_Edge<T, FP, VP>::flip()
{
  using std::swap;
  swap(m_first, m_second);
}

template <typename T, typename FP, typename VP>
void Polyhedron_Edge<T, FP, VP>::makeFirstEdge(HalfEdge* edge)
{
  contract_pre(edge != nullptr);
  contract_pre(m_first == edge || m_second == edge);

  if (edge != m_first)
  {
    flip();
  }
}

template <typename T, typename FP, typename VP>
void Polyhedron_Edge<T, FP, VP>::makeSecondEdge(HalfEdge* edge)
{
  contract_pre(edge != nullptr);
  contract_pre(m_first == edge || m_second == edge);

  if (edge != m_second)
  {
    flip();
  }
}

template <typename T, typename FP, typename VP>
void Polyhedron_Edge<T, FP, VP>::setFirstAsLeaving()
{
  contract_pre(m_first != nullptr);

  m_first->setAsLeaving();
}

template <typename T, typename FP, typename VP>
void Polyhedron_Edge<T, FP, VP>::unsetSecondEdge()
{
  contract_pre(m_second != nullptr);

  m_second->unsetEdge();
  m_second = nullptr;
}

template <typename T, typename FP, typename VP>
void Polyhedron_Edge<T, FP, VP>::setSecondEdge(HalfEdge* second)
{
  contract_pre(second != nullptr);
  contract_pre(m_second == nullptr);
  contract_pre(second->edge() == nullptr);

  m_second = second;
  m_second->setEdge(this);
}

} // namespace tb::mdl::legacy
