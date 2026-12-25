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

#include "mdl/Map_Patches.h"

#include "base/Logger.h"
#include "mdl/ApplyAndSwap.h"
#include "mdl/BezierPatch.h"
#include "mdl/ControlPointCommand.h"
#include "mdl/Map.h"
#include "mdl/Map_Groups.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/ModelUtils.h"
#include "mdl/PatchNode.h"
#include "mdl/PatchUtils.h"
#include "mdl/Selection.h"
#include "mdl/Transaction.h"

#include "kd/flat_set.h"
#include "kd/overload.h"
#include "kd/ranges/to.h"
#include "kd/result.h"
#include "kd/sorted_unique.h"
#include "kd/string_format.h"
#include "kd/vector_utils.h"

#include <ranges>
#include <utility>

namespace tb::mdl
{
namespace
{

kdl::flat_set<size_t> findControlPointIndices(
  const BezierPatch& patch, const kdl::flat_set<vm::vec3d>& positions)
{
  const auto& controlPoints = patch.controlPoints();
  return kdl::flat_set<size_t>{
    kdl::sorted_unique,
    std::views::iota(size_t{0}, controlPoints.size())
      | std::views::filter([&](const auto index) {
          return positions.contains(controlPoints[index].position);
        })
      | kdl::ranges::to<std::vector>()};
}

bool updatePatchUv(Map& map, const auto& updatePatch)
{
  const auto patchNodes = map.selection().allPatches();
  return applyAndSwap(
    map,
    "Copy UV Alignment",
    patchNodes,
    collectContainingGroups(kdl::vec_static_cast<Node*>(patchNodes)),
    kdl::overload(
      [](Layer&) { return true; },
      [](Group&) { return true; },
      [](Entity&) { return true; },
      [](Brush&) { return true; },
      [&](BezierPatch& patch) { return updatePatch(patch); }));
}

} // namespace

void convertSelectionToPatches(
  Map& map, const size_t pointRowCount, const size_t pointColumnCount)
{
  const auto& selection = map.selection();
  contract_assert(selection.hasAnyBrushFaces());

  auto patchNodes =
    selection.allBrushFaces() | std::views::transform([&](const auto& faceHandle) {
      return createPatch(faceHandle.face(), pointRowCount, pointColumnCount);
    })
    | std::views::join | std::views::transform([](auto patch) {
        return std::make_unique<PatchNode>(std::move(patch));
      })
    | kdl::ranges::to<std::vector<std::unique_ptr<Node>>>();

  auto nodesToRemove = kdl::vec_static_cast<Node*>(toNodes(selection.allBrushFaces()));
  kdl::vec_sort_and_remove_duplicates(nodesToRemove);

  auto transaction = Transaction{map, "Convert Selection to Patches"};

  auto addedNodes = addNodes(map, parentForNodes(map), std::move(patchNodes));
  deselectAll(map);
  removeNodes(map, nodesToRemove);
  selectNodes(map, addedNodes);

  transaction.commit();
}

bool resamplePatches(Map& map, const size_t pointRowCount, const size_t pointColumnCount)
{
  const auto allSelectedHandlePositions =
    map.nodeHandles().selectedHandles<ControlPointHandle>()
    | std::views::transform([](const auto& handle) { return handle.position; })
    | kdl::ranges::to<std::vector>();

  auto newNodes = applyToNodeContents(
    map.selection().patches,
    kdl::overload(
      [](Layer&) { return true; },
      [](Group&) { return true; },
      [](Entity&) { return true; },
      [](Brush&) { return true; },
      [&](BezierPatch& patch) {
        patch = resamplePatch(patch, pointRowCount, pointColumnCount);
        return true;
      }));

  if (!newNodes)
  {
    return false;
  }

  auto transaction = Transaction{map, "Resample Patch"};

  const auto changedLinkedGroups = collectContainingGroups(
    *newNodes | std::views::keys | kdl::ranges::to<std::vector>());

  auto command = std::make_unique<ControlPointCommand>(
    "Resample Patch",
    std::move(*newNodes),
    allSelectedHandlePositions,
    std::vector<ControlPointHandle::Position>{});

  if (!map.executeAndStore(std::move(command)))
  {
    transaction.cancel();
    return false;
  }

  setHasPendingChanges(changedLinkedGroups, true);

  return transaction.commit();
}

bool transformControlPointPositions(
  Map& map,
  const std::vector<vm::vec3d>& controlPointPositions,
  const vm::mat4x4d& transform)
{
  const auto controlPointPositionSet =
    kdl::flat_set<vm::vec3d>{controlPointPositions.begin(), controlPointPositions.end()};

  auto newNodes = applyToNodeContents(
    map.selection().patches,
    kdl::overload(
      [](Layer&) { return true; },
      [](Group&) { return true; },
      [](Entity&) { return true; },
      [](Brush&) { return true; },
      [&](BezierPatch& patch) {
        patch.transformPositions(
          findControlPointIndices(patch, controlPointPositionSet), transform);
        return true;
      }));

  if (!newNodes)
  {
    return false;
  }

  auto newControlPointPositions = transform * controlPointPositions;
  kdl::vec_sort_and_remove_duplicates(newControlPointPositions);

  auto commandName = kdl::str_plural(
    controlPointPositions.size(), "Move Control Point", "Move Control Points");
  auto transaction = Transaction{map, commandName};

  const auto changedLinkedGroups = collectContainingGroups(
    *newNodes | std::views::keys | kdl::ranges::to<std::vector>());

  auto command = std::make_unique<ControlPointCommand>(
    std::move(commandName),
    std::move(*newNodes),
    controlPointPositions,
    newControlPointPositions);

  if (!map.executeAndStore(std::move(command)))
  {
    transaction.cancel();
    return false;
  }

  setHasPendingChanges(changedLinkedGroups, true);

  return transaction.commit();
}

bool transformControlPointUvs(
  Map& map,
  const kdl::flat_set<size_t>& controlPointIndices,
  const vm::mat4x4d& transform)
{
  contract_pre(map.selection().patches.size() == 1u);

  const auto selectedHandlePositions = ControlPointHandle::getPositions(
    map.nodeHandles().selectedHandles<ControlPointHandle>());

  auto newNodes = applyToNodeContents(
    map.selection().patches,
    kdl::overload(
      [](Layer&) { return true; },
      [](Group&) { return true; },
      [](Entity&) { return true; },
      [](Brush&) { return true; },
      [&](BezierPatch& patch) {
        patch.transformUvs(controlPointIndices, transform);
        return true;
      }));

  if (!newNodes)
  {
    return false;
  }

  auto transaction = Transaction{map, "Transform UVs"};

  const auto changedLinkedGroups = collectContainingGroups(
    *newNodes | std::views::keys | kdl::ranges::to<std::vector>());

  // The control point positions don't change, so the selected handles stay selected.
  auto command = std::make_unique<ControlPointCommand>(
    "Transform UVs",
    std::move(*newNodes),
    selectedHandlePositions,
    selectedHandlePositions);

  if (!map.executeAndStore(std::move(command)))
  {
    transaction.cancel();
    return false;
  }

  setHasPendingChanges(changedLinkedGroups, true);

  return transaction.commit();
}

bool setPatchMaterial(Map& map, const std::string& materialName)
{
  const auto patchNodes = map.selection().allPatches();
  return applyAndSwap(
    map,
    "Set Material",
    patchNodes,
    collectContainingGroups(kdl::vec_static_cast<Node*>(patchNodes)),
    kdl::overload(
      [](Layer&) { return true; },
      [](Group&) { return true; },
      [](Entity&) { return true; },
      [](Brush&) { return true; },
      [&](BezierPatch& patch) {
        patch.setMaterialName(materialName);
        return true;
      }));
}

bool copyUvToPatches(Map& map, const BrushFace& sourceFace)
{
  return updatePatchUv(map, [&](BezierPatch& patch) {
    patch = wrapUv(sourceFace, patch);
    return true;
  });
}

bool copyUvToPatches(Map& map, const BezierPatch& sourcePatch)
{
  return updatePatchUv(map, [&](BezierPatch& patch) {
    return wrapUv(sourcePatch, patch)
           | kdl::transform([&](auto wrappedPatch) { patch = std::move(wrappedPatch); })
           | kdl::if_error([&](const auto& e) {
               map.logger().error() << "Could not copy UV alignment: " << e.msg;
             })
           | kdl::is_success();
  });
}

} // namespace tb::mdl
