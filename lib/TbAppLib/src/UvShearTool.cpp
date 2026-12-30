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

#include "ui/UvShearTool.h"

#include "gl/OrthographicCamera.h"
#include "mdl/BrushFace.h"
#include "mdl/Hit.h"
#include "mdl/HitFilter.h"
#include "mdl/Map.h"
#include "mdl/Map_Brushes.h"
#include "mdl/PickResult.h"
#include "mdl/TransactionScope.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "ui/BrushFaceUvAdapter.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"
#include "kd/optional_utils.h"
#include "kd/ranges/to.h"

#include "vm/intersection.h"
#include "vm/vec.h"

#include <ranges>

namespace tb::ui
{
namespace
{

std::optional<vm::vec2f> getHit(
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter,
  const vm::vec3d& uAxis,
  const vm::vec3d& vAxis,
  const vm::ray3d& pickRay)
{
  const auto& boundary = adapter.face()->boundary();
  return vm::intersect_ray_plane(pickRay, boundary)
         | kdl::optional_transform([&](const auto distance) {
             const auto hitPoint = vm::point_at_distance(pickRay, distance);
             const auto hitVec = hitPoint - state.origin;
             return vm::vec2f{
               float(vm::dot(hitVec, uAxis)), float(vm::dot(hitVec, vAxis))};
           });
}

/**
 * Return the face's edge vectors in UV coordinates.
 */
std::vector<vm::vec2f> getEdgeVectorsUv(const BrushFaceUvAdapter& adapter)
{
  if (const auto* face = adapter.face())
  {
    const auto toUv =
      adapter.face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{0, 0});
    return face->edges() | std::views::transform([&](const auto* edge) {
             const auto& segment3d = edge->segment();
             return vm::vec2f{toUv * segment3d.end()}
                    - vm::vec2f{toUv * segment3d.start()};
           })
           | kdl::ranges::to<std::vector>();
  }
  return {};
}

std::vector<float> getSnappedShearFactors(
  const std::vector<vm::vec2f> edgeVectors, const vm::axis::type axis)
{
  return edgeVectors | std::views::filter([&](const auto& v) {
           return !vm::is_zero(v[axis], vm::Cf::almost_zero());
         })
         | std::views::transform([&](const auto& v) { return -v[1 - axis] / v[axis]; })
         | kdl::ranges::to<std::vector>();
}

float snapShearFactors(
  const float factor,
  const float orthogonalOffset,
  const vm::axis::type axis,
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter)
{
  const auto edgeVectors = getEdgeVectorsUv(adapter);
  const auto snappedFactors = getSnappedShearFactors(edgeVectors, axis);

  const auto absDiff = [&](const auto& x) { return vm::abs(x - factor); };

  const auto it = std::ranges::min_element(
    snappedFactors,
    [&](const auto& lhs, const auto& rhs) { return absDiff(lhs) < absDiff(rhs); });

  const auto threshold = 10.0f / vm::abs(orthogonalOffset) / state.camera.zoom();
  return it != snappedFactors.end() && absDiff(*it) < threshold ? *it : factor;
}

vm::vec2f snapShearFactors(
  const vm::vec2f& factors,
  const vm::vec2f& offset,
  const UvViewState& state,
  const BrushFaceUvAdapter& adapter)
{
  return vm::vec2f{
    snapShearFactors(factors.x(), offset.x(), vm::axis::x, state, adapter),
    snapShearFactors(factors.y(), offset.y(), vm::axis::y, state, adapter),
  };
}

vm::vec2f selectShearFactors(const vm::vec2f& factors, const vm::vec2b& selector)
{
  return vm::vec2f{
    selector.x() ? factors.x() : 0.0f,
    selector.y() ? factors.y() : 0.0f,
  };
}

class UvShearDragTracker : public GestureTracker
{
private:
  mdl::Map& m_map;
  const UvViewState& m_state;
  const BrushFaceUvAdapter& m_adapter;
  vm::vec2b m_selector;
  vm::vec3d m_uAxis;
  vm::vec3d m_vAxis;
  vm::vec2f m_initialHit;

public:
  UvShearDragTracker(
    mdl::Map& map,
    const UvViewState& state,
    const BrushFaceUvAdapter& adapter,
    const vm::vec2b& selector,
    const vm::vec3d& uAxis,
    const vm::vec3d& vAxis,
    const vm::vec2f& initialHit)
    : m_map{map}
    , m_state{state}
    , m_adapter{adapter}
    , m_selector{selector}
    , m_uAxis{uAxis}
    , m_vAxis{vAxis}
    , m_initialHit{initialHit}
  {
    m_map.startTransaction("Shear UV", mdl::TransactionScope::LongRunning);
  }

  bool update(const InputState& inputState) override
  {
    m_map.rollbackTransaction();

    const auto currentHit =
      getHit(m_state, m_adapter, m_uAxis, m_vAxis, inputState.pickRay());
    if (!currentHit)
    {
      return false;
    }

    const auto delta = *currentHit - m_initialHit;

    const auto factors = vm::vec2f{
      -delta.y() / m_initialHit.x(),
      -delta.x() / m_initialHit.y(),
    };

    const auto snappedFactors = selectShearFactors(
      !inputState.modifierKeysDown(ModifierKeys::CtrlCmd)
        ? snapShearFactors(factors, *currentHit, m_state, m_adapter)
        : factors,
      m_selector);

    if (!vm::is_zero(snappedFactors, vm::Cf::almost_zero()))
    {
      const auto origin = m_state.origin;
      const auto oldOriginUv = vm::vec2f{
        m_adapter.face()->toUvCoordSystemMatrix(
          vm::vec2f{0, 0}, m_adapter.face()->uvAttributes().scale)
        * origin};

      shearUv(m_map, snappedFactors);

      const auto newOriginUv = vm::vec2f{
        m_adapter.face()->toUvCoordSystemMatrix(
          vm::vec2f{0, 0}, m_adapter.face()->uvAttributes().scale)
        * origin};
      const auto newOffset =
        m_adapter.face()->uvAttributes().offset + oldOriginUv - newOriginUv;

      setBrushFaceAttributes(
        m_map,
        {
          .xOffset = mdl::SetValue{newOffset.x()},
          .yOffset = mdl::SetValue{newOffset.y()},
        });
    }

    return true;
  }

  void end(const InputState&) override { m_map.commitTransaction(); }

  void cancel() override { m_map.cancelTransaction(); }
};

} // namespace

const mdl::HitType::Type UvShearTool::XHandleHitType = mdl::HitType::freeType();
const mdl::HitType::Type UvShearTool::YHandleHitType = mdl::HitType::freeType();

UvShearTool::UvShearTool(
  MapDocument& document, const UvViewState& state, const BrushFaceUvAdapter& adapter)
  : ToolController{}
  , Tool{true}
  , m_document{document}
  , m_state{state}
  , m_adapter{adapter}
{
}

Tool& UvShearTool::tool()
{
  return *this;
}

const Tool& UvShearTool::tool() const
{
  return *this;
}

void UvShearTool::pick(const InputState& inputState, mdl::PickResult& pickResult)
{
  static const mdl::HitType::Type HitTypes[] = {XHandleHitType, YHandleHitType};
  if (m_adapter.valid())
  {
    pickUvGrid(m_state, m_adapter, inputState.pickRay(), HitTypes, pickResult);
  }
}

std::unique_ptr<GestureTracker> UvShearTool::doAcceptMouseDrag(
  const InputState& inputState)
{
  using namespace mdl::HitFilters;

  contract_pre(m_adapter.valid());

  if (
    !(inputState.modifierKeysPressed(ModifierKeys::Alt)
      || inputState.modifierKeysPressed(ModifierKeys::Alt | ModifierKeys::CtrlCmd))
    || !inputState.mouseButtonsPressed(MouseButtons::Left))
  {
    return nullptr;
  }

  if (!m_adapter.face()->uvAttributes().valid())
  {
    return nullptr;
  }

  const auto& xHit = inputState.pickResult().first(type(XHandleHitType));
  const auto& yHit = inputState.pickResult().first(type(YHandleHitType));

  if (!xHit.isMatch() && !yHit.isMatch())
  {
    return nullptr;
  }

  const auto selector = vm::vec2b{xHit.isMatch(), yHit.isMatch()};

  const auto xAxis = m_adapter.face()->uAxis();
  const auto yAxis = m_adapter.face()->vAxis();
  const auto initialHit = getHit(m_state, m_adapter, xAxis, yAxis, inputState.pickRay());
  if (!initialHit)
  {
    return nullptr;
  }

  // #1350: Don't allow shearing if the shear would result in very large changes. This
  // happens if the shear handle to be dragged is very close to one of the UV axes.
  if (vm::is_zero(initialHit->x(), 6.0f) || vm::is_zero(initialHit->y(), 6.0f))
  {
    return nullptr;
  }

  return std::make_unique<UvShearDragTracker>(
    m_document.map(), m_state, m_adapter, selector, xAxis, yAxis, *initialHit);
}

bool UvShearTool::cancel()
{
  return false;
}

} // namespace tb::ui
