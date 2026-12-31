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

#include "mdl/Map_Materials.h"

#include "mdl/BezierPatch.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/EditorContext.h"
#include "mdl/LinkedGroupUtils.h"
#include "mdl/Map.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Map_Patches.h"
#include "mdl/Map_Selection.h"
#include "mdl/NodeQueries.h"
#include "mdl/PatchNode.h"
#include "mdl/PushSelection.h"
#include "mdl/Selection.h"
#include "mdl/Transaction.h"
#include "mdl/UpdateBrushFaceAttributes.h" // IWYU pragma: keep
#include "mdl/WorldNode.h"

#include "kd/ranges/to.h"
#include "kd/vector_utils.h"

#include <ranges>

namespace tb::mdl
{
namespace
{

bool hasBrushFacesOrPatches(const Selection& selection)
{
  return !selection.allBrushFaces().empty() || !selection.allPatches().empty();
}

/**
 * Only one group of a link set can be changed at a time, and selecting the given faces
 * chooses one if the groups contain any of them. Returns the patches that can be changed
 * together with these faces.
 */
std::vector<Node*> constrainPatchesToLinkedGroups(
  Map& map,
  const std::vector<BrushFaceHandle>& faces,
  const std::vector<PatchNode*>& patchNodes)
{
  auto nodes = kdl::vec_static_cast<Node*>(toNodes(faces));
  kdl::vec_append(nodes, kdl::vec_static_cast<Node*>(patchNodes));

  return nodeSelectionWithLinkedGroupConstraints(map.worldNode(), nodes).nodesToSelect
         | std::views::filter([](const auto* node) {
             return dynamic_cast<const PatchNode*>(node) != nullptr;
           })
         | kdl::ranges::to<std::vector>();
}

bool setMaterial(
  Map& map,
  const std::vector<BrushFaceHandle>& faces,
  const std::vector<PatchNode*>& patchNodes,
  const std::string& materialName)
{
  const auto patchNodesToSelect = constrainPatchesToLinkedGroups(map, faces, patchNodes);
  const auto pushSelection = PushSelection{map};

  deselectAll(map);
  selectBrushFaces(map, faces);
  if (!setBrushFaceAttributes(map, {.materialName = materialName}))
  {
    return false;
  }

  deselectAll(map);
  selectNodes(map, patchNodesToSelect);
  return setPatchMaterial(map, materialName);
}

} // namespace

std::vector<BrushFaceHandle> collectFacesWithMaterial(
  Map& map, const gl::Material& material)
{
  const auto faces = hasBrushFacesOrPatches(map.selection())
                       ? map.selection().allBrushFaces()
                       : collectBrushFaces({&map.worldNode()});

  const auto& editorContext = map.editorContext();
  return faces | std::views::filter([&](const auto& handle) {
           return handle.face().material() == &material
                  && editorContext.selectable(handle.node(), handle.face());
         })
         | kdl::ranges::to<std::vector>();
}

std::vector<PatchNode*> collectPatchesWithMaterial(Map& map, const gl::Material& material)
{
  const auto patchNodes =
    hasBrushFacesOrPatches(map.selection())
      ? map.selection().allPatches()
      : kdl::vec_static_cast<PatchNode*>(collectNodesAndDescendants(
          std::vector<Node*>{&map.worldNode()}, [](const PatchNode&) { return true; }));

  const auto& editorContext = map.editorContext();
  return patchNodes | std::views::filter([&](const auto* patchNode) {
           return patchNode->patch().material() == &material
                  && editorContext.visible(*patchNode)
                  && editorContext.editable(*patchNode);
         })
         | kdl::ranges::to<std::vector>();
}

bool replaceMaterials(
  Map& map,
  const std::vector<BrushFaceHandle>& faces,
  const std::vector<PatchNode*>& patchNodes,
  const std::string& materialName)
{
  auto transaction = Transaction{map, "Replace Materials"};
  if (!setMaterial(map, faces, patchNodes, materialName))
  {
    transaction.cancel();
    return false;
  }

  return transaction.commit();
}

} // namespace tb::mdl
