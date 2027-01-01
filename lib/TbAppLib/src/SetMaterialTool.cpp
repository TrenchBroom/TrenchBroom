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
#include "mdl/Map_Patches.h"
#include "mdl/Map_Selection.h"
#include "mdl/ModelUtils.h"
#include "mdl/PatchNode.h"
#include "mdl/Selection.h"
#include "mdl/Transaction.h"
#include "mdl/TransactionScope.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "mdl/UvCoordSystem.h"
#include "ui/GestureTracker.h"
#include "ui/InputState.h"
#include "ui/MapDocument.h"

#include "kd/contracts.h"
#include "kd/overload.h"
#include "kd/ranges/to.h"

#include <optional>
#include <ranges>
#include <string>
#include <variant>
#include <vector>

namespace tb::ui
{

static const std::string TransferMaterialTransactionName = "Transfer Material";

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
        undoCommandName && *undoCommandName == TransferMaterialTransactionName)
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

/**
 * The things that a material can be transferred to and from.
 */
using Surface = std::variant<mdl::BrushFaceHandle, mdl::PatchNode*>;

std::optional<Surface> selectedSurface(const mdl::Selection& selection)
{
  if (selection.brushFaces.size() == 1)
  {
    return selection.brushFaces.front();
  }
  if (selection.hasOnlyPatches() && selection.patches.size() == 1)
  {
    return selection.patches.front();
  }
  return std::nullopt;
}

std::optional<Surface> hitSurface(const InputState& inputState)
{
  using namespace mdl::HitFilters;

  const auto& hit = inputState.pickResult().first(
    type(mdl::BrushNode::BrushHitType | mdl::PatchNode::PatchHitType));
  if (const auto faceHandle = mdl::hitToFaceHandle(hit))
  {
    return *faceHandle;
  }
  if (hit.type() == mdl::PatchNode::PatchHitType)
  {
    return hit.target<mdl::PatchNode*>();
  }
  return std::nullopt;
}

mdl::Node& surfaceNode(const Surface& surface)
{
  return std::visit(
    kdl::overload(
      [](const mdl::BrushFaceHandle& faceHandle) -> mdl::Node& {
        return faceHandle.node();
      },
      [](mdl::PatchNode* patchNode) -> mdl::Node& { return *patchNode; }),
    surface);
}

const std::string& surfaceMaterialName(const Surface& surface)
{
  return std::visit(
    kdl::overload(
      [](const mdl::BrushFaceHandle& faceHandle) -> const std::string& {
        return faceHandle.face().materialName();
      },
      [](const mdl::PatchNode* patchNode) -> const std::string& {
        return patchNode->patch().materialName();
      }),
    surface);
}

/**
 * Unlike EditorContext::selectable, this accepts patches in closed groups, just like it
 * accepts brush faces in closed groups.
 */
bool canSelect(const mdl::EditorContext& editorContext, const Surface& surface)
{
  return std::visit(
    kdl::overload(
      [&](const mdl::BrushFaceHandle& faceHandle) {
        return editorContext.selectable(faceHandle.node(), faceHandle.face());
      },
      [&](const mdl::PatchNode* patchNode) {
        return editorContext.visible(*patchNode) && editorContext.editable(*patchNode);
      }),
    surface);
}

/**
 * Selects the given surfaces, which must be either all brush faces or all patches.
 * Hidden and locked surfaces are not selected.
 */
void selectSurfaces(mdl::Map& map, const std::vector<Surface>& surfaces)
{
  auto faceHandles = std::vector<mdl::BrushFaceHandle>{};
  auto patchNodes = std::vector<mdl::Node*>{};

  // Deselecting can unlock linked groups, so do this before checking for locked surfaces.
  deselectAll(map);

  for (const auto& surface : surfaces)
  {
    if (canSelect(map.editorContext(), surface))
    {
      std::visit(
        kdl::overload(
          [&](const mdl::BrushFaceHandle& faceHandle) {
            faceHandles.push_back(faceHandle);
          },
          [&](mdl::PatchNode* patchNode) { patchNodes.push_back(patchNode); }),
        surface);
    }
  }

  contract_assert(faceHandles.empty() || patchNodes.empty());

  if (!faceHandles.empty())
  {
    selectBrushFaces(map, faceHandles);
  }
  if (!patchNodes.empty())
  {
    selectNodes(map, patchNodes);
  }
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

Surface selectTargetForLinkedGroups(const Surface& source, const Surface& oldTarget)
{
  auto& sourceNode = surfaceNode(source);
  return std::visit(
    kdl::overload(
      [&](const mdl::BrushFaceHandle& faceHandle) -> Surface {
        return selectTargetFaceHandleForLinkedGroups(sourceNode, faceHandle);
      },
      [&](mdl::PatchNode* patchNode) -> Surface {
        return &selectTargetNodeForLinkedGroups(sourceNode, *patchNode);
      }),
    oldTarget);
}

void transferMaterial(
  mdl::Map& map,
  const InputState& inputState,
  const Surface& source,
  const std::vector<Surface>& targets,
  const Surface& surfaceToSelectAfter)
{
  const auto style = copyMaterialAttribsRotationModifiersDown(inputState)
                       ? mdl::WrapStyle::Rotation
                       : mdl::WrapStyle::Projection;

  auto transaction = mdl::Transaction{map, TransferMaterialTransactionName};
  selectSurfaces(map, targets);

  setPatchMaterial(map, surfaceMaterialName(source));

  if (copyMaterialOnlyModifiersDown(inputState))
  {
    setBrushFaceAttributes(map, {.materialName = surfaceMaterialName(source)});
  }
  else if (const auto* sourceFaceHandle = std::get_if<mdl::BrushFaceHandle>(&source))
  {
    copyUvToPatches(map, sourceFaceHandle->face());
    setBrushFaceAttributes(map, mdl::copyAllExceptContentFlags(sourceFaceHandle->face()));

    if (auto snapshot = sourceFaceHandle->face().takeUvCoordSystemSnapshot())
    {
      copyUv(
        map,
        *snapshot,
        sourceFaceHandle->face().uvAttributes(),
        sourceFaceHandle->face().boundary(),
        style);
    }
  }
  else
  {
    const auto& sourcePatch = std::get<mdl::PatchNode*>(source)->patch();
    setBrushFaceAttributes(map, {.materialName = sourcePatch.materialName()});
    copyUvToPatches(map, sourcePatch);
    copyUv(map, sourcePatch, style);
  }

  selectSurfaces(map, {surfaceToSelectAfter});
  transaction.commit();
}

class SetMaterialDragTracker : public GestureTracker
{
private:
  mdl::Map& m_map;
  Surface m_initialSelectedSurface;
  std::optional<Surface> m_target;

public:
  SetMaterialDragTracker(mdl::Map& map, Surface initialSelectedSurface)
    : m_map{map}
    , m_initialSelectedSurface{std::move(initialSelectedSurface)}
  {
  }

  bool update(const InputState& inputState) override
  {
    const auto surface = hitSurface(inputState);
    if (!surface)
    {
      // Dragging over void
      return true;
    }

    // Changing a surface updates the linked groups immediately, and this replaces the
    // surfaces in all groups but the changed one. Only remember surfaces that won't be
    // replaced.
    const auto target = selectTargetForLinkedGroups(m_initialSelectedSurface, *surface);

    if (!canSelect(m_map.editorContext(), target))
    {
      // Dragging over a locked surface, which must not become the next source
      return true;
    }

    // Start drag at the selected surface or continue it from the previous target
    const auto source = m_target.value_or(m_initialSelectedSurface);
    if (target == source)
    {
      // Still dragging on the source
      return true;
    }

    m_target = target;

    transferMaterial(m_map, inputState, source, {target}, m_initialSelectedSurface);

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

  // Need to have a selected face or patch to start painting alignment
  auto& map = m_document.map();
  auto source = selectedSurface(map.selection());
  if (!source)
  {
    return nullptr;
  }

  map.startTransaction("Drag Material", mdl::TransactionScope::LongRunning);
  return std::make_unique<SetMaterialDragTracker>(map, std::move(*source));
}

bool SetMaterialTool::cancel()
{
  return false;
}

void SetMaterialTool::copyAttributesFromSelection(
  const InputState& inputState, const bool applyToBrush)
{
  contract_pre(canCopyAttributesFromSelection(inputState));

  auto& map = m_document.map();
  const auto source = selectedSurface(map.selection());
  const auto hit = hitSurface(inputState);
  contract_assert(source && hit);

  auto targets = std::vector<Surface>{*hit};
  if (const auto* faceHandle = std::get_if<mdl::BrushFaceHandle>(&*hit);
      faceHandle && applyToBrush)
  {
    targets = mdl::toHandles(faceHandle->node())
              | std::views::transform([](const auto& handle) { return Surface{handle}; })
              | kdl::ranges::to<std::vector>();
  }

  for (auto& target : targets)
  {
    target = selectTargetForLinkedGroups(*source, target);
  }

  // Can't apply to the same surface
  std::erase(targets, *source);

  transferMaterial(map, inputState, *source, targets, *source);
}

bool SetMaterialTool::canCopyAttributesFromSelection(const InputState& inputState) const
{
  return applies(inputState) && selectedSurface(m_document.map().selection())
         && hitSurface(inputState);
}

} // namespace tb::ui
