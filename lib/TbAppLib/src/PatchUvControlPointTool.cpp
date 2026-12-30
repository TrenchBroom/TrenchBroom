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

#include "ui/PatchUvControlPointTool.h"

#include "base/PreferenceManager.h"
#include "gl/OrthographicCamera.h"
#include "mdl/Hit.h"
#include "mdl/HitFilter.h"
#include "mdl/Map.h"
#include "mdl/PickResult.h"
#include "mdl/TransactionScope.h"
#include "prefs/Preferences.h"
#include "render/PointHandleRenderer.h"
#include "render/RenderBatch.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"
#include "ui/PatchUvAdapter.h"
#include "ui/UvViewState.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"

#include "vm/intersection.h"
#include "vm/vec.h"

#include <memory>
#include <utility>
#include <vector>

namespace tb::ui
{
namespace
{

const mdl::Hit& firstControlPointHit(const InputState& inputState)
{
  using namespace mdl::HitFilters;

  return inputState.pickResult().first(
    type(PatchUvControlPointTool::ControlPointHitType));
}

void renderHighlight(
  const PatchUvAdapter& adapter, const size_t index, render::RenderBatch& renderBatch)
{
  // the hit can be outdated if the patch was changed without moving the mouse
  const auto vertices = adapter.vertices();
  if (index < vertices.size())
  {
    auto handleRenderer = std::make_unique<render::PointHandleRenderer>();
    handleRenderer->addHighlight(
      pref(Preferences::SelectedHandleColor), vm::vec3f{vertices[index]});
    renderBatch.addOneShot(std::move(handleRenderer));
  }
}

class PatchUvControlPointDragTracker : public GestureTracker
{
private:
  mdl::Map& m_map;
  const UvViewState& m_state;
  const PatchUvAdapter& m_adapter;
  size_t m_index;
  vm::vec2f m_lastPoint;

public:
  PatchUvControlPointDragTracker(
    mdl::Map& map,
    const UvViewState& state,
    const PatchUvAdapter& adapter,
    const size_t index,
    const vm::vec2f& initialPoint)
    : m_map{map}
    , m_state{state}
    , m_adapter{adapter}
    , m_index{index}
    , m_lastPoint{initialPoint}
  {
    m_map.startTransaction("Move UV", mdl::TransactionScope::LongRunning);
  }

  bool update(const InputState& inputState) override
  {
    const auto curPoint = *hitPointInViewCoords(m_adapter, inputState.pickRay());
    const auto snap = !inputState.modifierKeysDown(ModifierKeys::CtrlCmd);

    m_lastPoint = m_lastPoint
                  + m_adapter.translateSelectedControlPoints(
                    m_map, m_state, curPoint - m_lastPoint, snap);
    return true;
  }

  void end(const InputState&) override { m_map.commitTransaction(); }

  void cancel() override { m_map.cancelTransaction(); }

  void render(const InputState&, render::RenderContext&, render::RenderBatch& renderBatch)
    const override
  {
    renderHighlight(m_adapter, m_index, renderBatch);
  }
};

} // namespace

const mdl::HitType::Type PatchUvControlPointTool::ControlPointHitType =
  mdl::HitType::freeType();

PatchUvControlPointTool::PatchUvControlPointTool(
  MapDocument& document, const UvViewState& state, PatchUvAdapter& adapter)
  : ToolController{}
  , Tool{true}
  , m_document{document}
  , m_state{state}
  , m_adapter{adapter}
{
}

Tool& PatchUvControlPointTool::tool()
{
  return *this;
}

const Tool& PatchUvControlPointTool::tool() const
{
  return *this;
}

void PatchUvControlPointTool::pick(
  const InputState& inputState, mdl::PickResult& pickResult)
{
  if (!m_adapter.valid())
  {
    return;
  }

  const auto& pickRay = inputState.pickRay();
  if (const auto distance = vm::intersect_ray_plane(pickRay, m_adapter.plane()))
  {
    const auto hitPoint = vm::point_at_distance(pickRay, *distance);
    const auto maxError =
      2.0 * double(pref(Preferences::HandleRadius)) / double(m_state.camera.zoom());

    const auto vertices = m_adapter.vertices();
    for (size_t i = 0; i < vertices.size(); ++i)
    {
      const auto error = vm::distance(hitPoint, vertices[i]);
      if (error <= maxError)
      {
        pickResult.addHit(mdl::Hit{ControlPointHitType, *distance, hitPoint, i, error});
      }
    }
  }
}

bool PatchUvControlPointTool::mouseClick(const InputState& inputState)
{
  contract_pre(m_adapter.valid());

  if (
    !inputState.mouseButtonsPressed(MouseButtons::Left)
    || !(
      inputState.modifierKeysPressed(ModifierKeys::None)
      || inputState.modifierKeysPressed(ModifierKeys::CtrlCmd)))
  {
    return false;
  }

  const auto modifySelection = inputState.modifierKeysPressed(ModifierKeys::CtrlCmd);
  const auto& hit = firstControlPointHit(inputState);
  if (!hit.isMatch())
  {
    return !modifySelection && cancel();
  }

  const auto index = hit.target<size_t>();
  if (modifySelection)
  {
    m_adapter.toggleControlPoints({index});
  }
  else
  {
    m_adapter.setSelectedControlPoints({index});
  }
  return true;
}

std::unique_ptr<GestureTracker> PatchUvControlPointTool::doAcceptMouseDrag(
  const InputState& inputState)
{
  contract_pre(m_adapter.valid());

  if (
    !(inputState.modifierKeysPressed(ModifierKeys::None)
      || inputState.modifierKeysPressed(ModifierKeys::CtrlCmd))
    || !inputState.mouseButtonsPressed(MouseButtons::Left))
  {
    return nullptr;
  }

  const auto& hit = firstControlPointHit(inputState);
  if (!hit.isMatch())
  {
    return nullptr;
  }

  const auto index = hit.target<size_t>();
  if (!m_adapter.selectedControlPoints().contains(index))
  {
    m_adapter.setSelectedControlPoints({index});
  }

  return std::make_unique<PatchUvControlPointDragTracker>(
    m_document.map(), m_state, m_adapter, index, vm::vec2f{hit.hitPoint()});
}

void PatchUvControlPointTool::render(
  const InputState& inputState, render::RenderContext&, render::RenderBatch& renderBatch)
{
  if (inputState.anyToolDragging() || !m_adapter.valid())
  {
    return;
  }

  if (const auto& hit = firstControlPointHit(inputState); hit.isMatch())
  {
    renderHighlight(m_adapter, hit.target<size_t>(), renderBatch);
  }
}

bool PatchUvControlPointTool::cancel()
{
  if (m_adapter.selectedControlPoints().empty())
  {
    return false;
  }

  m_adapter.setSelectedControlPoints({});
  return true;
}

} // namespace tb::ui
