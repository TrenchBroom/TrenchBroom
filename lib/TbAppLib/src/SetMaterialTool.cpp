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

#include "ui/SetMaterialTool.h"

#include "mdl/Brush.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/EditorContext.h"
#include "mdl/Hit.h"
#include "mdl/HitAdapter.h"
#include "mdl/HitFilter.h"
#include "mdl/LinkedGroupUtils.h"
#include "mdl/Map.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Map_Selection.h"
#include "mdl/ModelUtils.h"
#include "mdl/Transaction.h"
#include "mdl/TransactionScope.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "mdl/UvCoordSystem.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"

#include "kd/contracts.h"
#include "kd/ranges/to.h"

#include <ranges>
#include <vector>

namespace tb::ui
{

static const std::string TransferFaceAttributesTransactionName =
  "Transfer Face Attributes";

SetMaterialTool::SetMaterialTool(MapDocument& document)
  : ToolController{}
  , Tool{true}
  , m_document{document}
{
}

Tool& SetMaterialTool::tool()
{
  return *this;
}

const Tool& SetMaterialTool::tool() const
{
  return *this;
}

bool SetMaterialTool::mouseClick(const InputState& inputState)
{
  if (canCopyAttributesFromSelection(inputState))
  {
    copyAttributesFromSelection(inputState, false);
    return true;
  }

  return false;
}

bool SetMaterialTool::mouseDoubleClick(const InputState& inputState)
{
  if (canCopyAttributesFromSelection(inputState))
  {
    auto& map = m_document.map();

    // The typical use case is, mouseClick() previously copied the selected attributes to
    // the clicked face, and now the second click has arrived so we're about to copy the
    // selected attributes to the whole brush. To make undo/redo more intuitivie, undo the
    // application to the single face now, so that if the double click is later
    // undone/redone, it appears as one atomic action.

    // The last click may not have been handled by this tool, see:
    // https://github.com/TrenchBroom/TrenchBroom/issues/3332
    if (const auto* undoCommandName = map.undoCommandName();
        undoCommandName && *undoCommandName == TransferFaceAttributesTransactionName)
    {
      map.undoCommand();

      copyAttributesFromSelection(inputState, true);
      return true;
    }
  }

  return false;
}

namespace
{

bool copyMaterialOnlyModifiersDown(const InputState& inputState)
{
  return inputState.modifierKeys() == (ModifierKeys::Alt | ModifierKeys::CtrlCmd);
}

bool copyMaterialAttribsProjectionModifiersDown(const InputState& inputState)
{
  return inputState.modifierKeys() == (ModifierKeys::Alt);
}

bool copyMaterialAttribsRotationModifiersDown(const InputState& inputState)
{
  return inputState.modifierKeys() == (ModifierKeys::Alt | ModifierKeys::Shift);
}

/**
 * Checks the mouse state. The requirements are the same whether this is a click, a double
 * click, or a drag.
 */
bool applies(const InputState& inputState)
{
  const auto materialOnly = copyMaterialOnlyModifiersDown(inputState);
  const auto projection = copyMaterialAttribsProjectionModifiersDown(inputState);
  const auto rotation = copyMaterialAttribsRotationModifiersDown(inputState);

  return inputState.mouseButtonsPressed(MouseButtons::Left)
         && (materialOnly || projection || rotation);
}

size_t findClosestFace(const mdl::Brush& brush, const vm::vec3d& normal)
{
  size_t best = 0;
  for (size_t i = 1; i < brush.faceCount(); ++i)
  {
    const auto& bestFace = brush.face(best);
    const auto& face = brush.face(i);
    if (vm::dot(face.normal(), normal) > vm::dot(bestFace.normal(), normal))
    {
      best = i;
    }
  }
  return best;
}

/**
 * If the source and the target are in different linked groups with identical link IDs,
 * then applying a change to the target will lead to the group containing the source to be
 * deleted and replaced by the replicated group that contained the target. We want to
 * avoid this.
 *
 * Instead, we want to find a node in the same group that contains the source to which we
 * can apply the change, and achieve the same effect. For this, the new target must be
 * linked to the old target.
 *
 * Nested linked groups further complicate matters. We must make sure that we select the
 * innermost containing linked groups for both the old and new targets! If the innermost
 * group containing the source has no counterpart of the target, then we must also search
 * the groups that contain that group.
 *
 * Returns the given target node if there is no such node.
 */
template <typename N>
N& selectTargetNodeForLinkedGroups(mdl::Node& sourceNode, N& oldTargetNode)
{
  for (auto* sourceGroupNode = mdl::findContainingGroup(sourceNode); sourceGroupNode;
       sourceGroupNode = mdl::findContainingGroup(*sourceGroupNode))
  {
    // The target is already in the same linked group as the source
    if (sourceGroupNode->isAncestorOf(oldTargetNode))
    {
      return oldTargetNode;
    }

    if (const auto linkedTargetNodesInSourceGroup =
          mdl::collectLinkedNodes({sourceGroupNode}, oldTargetNode);
        !linkedTargetNodesInSourceGroup.empty())
    {
      return *linkedTargetNodesInSourceGroup.front();
    }
  }

  return oldTargetNode;
}

mdl::BrushFaceHandle selectTargetFaceHandleForLinkedGroups(
  mdl::Node& sourceNode, const mdl::BrushFaceHandle& oldTargetFaceHandle)
{
  auto& oldTargetBrushNode = oldTargetFaceHandle.node();
  auto& newTargetBrushNode =
    selectTargetNodeForLinkedGroups(sourceNode, oldTargetBrushNode);

  if (&newTargetBrushNode == &oldTargetBrushNode)
  {
    return oldTargetFaceHandle;
  }

  const auto* oldTargetContainingGroupNode = oldTargetBrushNode.containingGroup();
  contract_assert(oldTargetContainingGroupNode);

  const auto* newTargetContainingGroupNode = newTargetBrushNode.containingGroup();
  contract_assert(newTargetContainingGroupNode);

  contract_assert(
    oldTargetContainingGroupNode->linkId() == newTargetContainingGroupNode->linkId());

  const auto oldTargetTransformation =
    vm::invert(oldTargetContainingGroupNode->group().transformation());

  const auto newTargetTransformation =
    newTargetContainingGroupNode->group().transformation();
  const auto oldToNewTargetTransformation =
    newTargetTransformation * *oldTargetTransformation;

  // Find the face in the source group that corresponds to the target face by
  // untransforming the normal and searching the linked brush node
  const auto oldTargetNormal = oldTargetFaceHandle.face().normal();
  const auto newTargetNormal =
    vm::strip_translation(oldToNewTargetTransformation) * oldTargetNormal;

  const auto newTargetFaceIndex =
    findClosestFace(newTargetBrushNode.brush(), newTargetNormal);

  return mdl::BrushFaceHandle{newTargetBrushNode, newTargetFaceIndex};
}

void transferFaceAttributes(
  mdl::Map& map,
  const InputState& inputState,
  const mdl::BrushFaceHandle& sourceFaceHandle,
  const std::vector<mdl::BrushFaceHandle>& targetFaceHandles,
  const mdl::BrushFaceHandle& faceToSelectAfter)
{
  const auto style = copyMaterialAttribsRotationModifiersDown(inputState)
                       ? mdl::WrapStyle::Rotation
                       : mdl::WrapStyle::Projection;

  auto transaction = mdl::Transaction{map, TransferFaceAttributesTransactionName};
  deselectAll(map);
  selectBrushFaces(map, targetFaceHandles);

  if (copyMaterialOnlyModifiersDown(inputState))
  {
    setBrushFaceAttributes(map, {.materialName = sourceFaceHandle.face().materialName()});
  }
  else
  {
    setBrushFaceAttributes(map, mdl::copyAllExceptContentFlags(sourceFaceHandle.face()));

    if (auto snapshot = sourceFaceHandle.face().takeUvCoordSystemSnapshot())
    {
      copyUv(
        map,
        *snapshot,
        sourceFaceHandle.face().uvAttributes(),
        sourceFaceHandle.face().boundary(),
        style);
    }
  }

  deselectAll(map);
  selectBrushFaces(map, {faceToSelectAfter});
  transaction.commit();
}

class SetMaterialDragTracker : public GestureTracker
{
private:
  mdl::Map& m_map;
  mdl::BrushFaceHandle m_initialSelectedFaceHandle;
  std::optional<mdl::BrushFaceHandle> m_sourceFaceHandle;
  std::optional<mdl::BrushFaceHandle> m_targetFaceHandle;

public:
  SetMaterialDragTracker(mdl::Map& map, mdl::BrushFaceHandle initialSelectedFaceHandle)
    : m_map{map}
    , m_initialSelectedFaceHandle{std::move(initialSelectedFaceHandle)}
  {
  }

  bool update(const InputState& inputState) override
  {
    using namespace mdl::HitFilters;

    const auto& hit = inputState.pickResult().first(type(mdl::BrushNode::BrushHitType));
    const auto hitFaceHandle = mdl::hitToFaceHandle(hit);
    if (!hitFaceHandle)
    {
      // Dragging over void
      return true;
    }

    // Changing a face updates the linked groups immediately, and this replaces the faces
    // in all groups but the changed one. Only remember faces that won't be replaced.
    const auto faceHandle = selectTargetFaceHandleForLinkedGroups(
      m_initialSelectedFaceHandle.node(), *hitFaceHandle);

    if (!m_map.editorContext().selectable(faceHandle.node(), faceHandle.face()))
    {
      // Dragging over a locked face, which must not become the next source
      return true;
    }

    if (faceHandle == m_targetFaceHandle)
    {
      // Dragging on the same face as last frame
      return true;
    }

    if (!m_sourceFaceHandle && !m_targetFaceHandle)
    {
      // Start drag
      m_sourceFaceHandle = m_initialSelectedFaceHandle;
      m_targetFaceHandle = faceHandle;
    }
    else
    {
      // Continuing drag onto new face
      m_sourceFaceHandle = m_targetFaceHandle;
      m_targetFaceHandle = faceHandle;
    }

    transferFaceAttributes(
      m_map,
      inputState,
      *m_sourceFaceHandle,
      {*m_targetFaceHandle},
      m_initialSelectedFaceHandle);

    return true;
  }

  void end(const InputState&) override { m_map.commitTransaction(); }

  void cancel() override { m_map.cancelTransaction(); }
};
} // namespace

std::unique_ptr<GestureTracker> SetMaterialTool::doAcceptMouseDrag(
  const InputState& inputState)
{
  if (!applies(inputState))
  {
    return nullptr;
  }

  // Need to have a selected face to start painting alignment
  auto& map = m_document.map();
  const auto& selectedFaces = map.selection().brushFaces;
  if (selectedFaces.size() != 1)
  {
    return nullptr;
  }

  map.startTransaction("Drag Apply Face Attributes", mdl::TransactionScope::LongRunning);
  return std::make_unique<SetMaterialDragTracker>(map, selectedFaces.front());
}

bool SetMaterialTool::cancel()
{
  return false;
}

void SetMaterialTool::copyAttributesFromSelection(
  const InputState& inputState, const bool applyToBrush)
{
  using namespace mdl::HitFilters;

  contract_pre(canCopyAttributesFromSelection(inputState));

  auto& map = m_document.map();
  const auto selectedFaces = map.selection().brushFaces;
  contract_assert(!selectedFaces.empty());

  const auto& hit = inputState.pickResult().first(type(mdl::BrushNode::BrushHitType));
  if (const auto targetFaceHandle = mdl::hitToFaceHandle(hit))
  {
    const auto sourceFaceHandle = selectedFaces.front();
    const auto hitList = applyToBrush
                           ? mdl::toHandles(targetFaceHandle->node())
                           : std::vector<mdl::BrushFaceHandle>{*targetFaceHandle};

    // Can't apply to the same face
    const auto targetList =
      hitList | std::views::transform([&](const auto& handle) {
        return selectTargetFaceHandleForLinkedGroups(sourceFaceHandle.node(), handle);
      })
      | std::views::filter([&](const auto& handle) { return handle != sourceFaceHandle; })
      | kdl::ranges::to<std::vector>();

    transferFaceAttributes(
      map, inputState, sourceFaceHandle, targetList, sourceFaceHandle);
  }
}

bool SetMaterialTool::canCopyAttributesFromSelection(const InputState& inputState) const
{
  using namespace mdl::HitFilters;

  if (!applies(inputState))
  {
    return false;
  }

  const auto selectedFaces = m_document.map().selection().brushFaces;
  if (selectedFaces.size() != 1)
  {
    return false;
  }

  const auto& hit = inputState.pickResult().first(type(mdl::BrushNode::BrushHitType));
  return hit.isMatch();
}

} // namespace tb::ui
