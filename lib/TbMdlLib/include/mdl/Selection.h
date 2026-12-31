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

#include "mdl/BrushFaceHandle.h"

#include "kd/reflection_decl.h"

#include <optional>
#include <vector>

namespace tb::mdl
{
class BrushNode;
class EntityNode;
class EntityNodeBase;
class GroupNode;
class LayerNode;
class Map;
class Node;
class PatchNode;
class WorldNode;

struct SelectionChange;

class Selection
{
private:
  // pointer to enable move semantics
  Map* m_map;
  mutable std::optional<std::vector<EntityNodeBase*>> m_cachedAllEntities;
  mutable std::optional<std::vector<BrushNode*>> m_cachedAllBrushes;
  mutable std::optional<std::vector<BrushFaceHandle>> m_cachedAllBrushFaces;
  mutable std::optional<std::vector<PatchNode*>> m_cachedAllPatches;

public:
  std::vector<Node*> nodes;
  std::vector<GroupNode*> groups;
  std::vector<EntityNode*> entities;
  std::vector<BrushNode*> brushes;
  std::vector<PatchNode*> patches;
  std::vector<BrushFaceHandle> brushFaces;

  kdl_reflect_decl(Selection, nodes, groups, entities, brushes, patches, brushFaces);

  explicit Selection(Map& map);

  void update(const SelectionChange& selectionChange);
  void clear();
  void invalidate();

  bool hasAny() const;
  bool hasNodes() const;
  bool hasGroups() const;
  bool hasOnlyGroups() const;
  bool hasEntities() const;
  bool hasOnlyEntities() const;
  bool hasBrushes() const;
  bool hasOnlyBrushes() const;
  bool hasPatches() const;
  bool hasOnlyPatches() const;
  bool hasOnlyGeometryNodes() const;
  bool hasBrushFaces() const;
  bool hasAnyBrushFaces() const;

  /**
   * For commands that modify entities, this returns all entities that should be acted on,
   * based on the current selection.
   *
   * - selected brushes/patches act on their parent entities
   * - selected groups implicitly act on any contained entities
   *
   * If multiple linked groups are selected, returns entities from all of them, so
   * attempting to perform commands on all of them will be blocked as a conflict.
   */
  const std::vector<EntityNodeBase*>& allEntities() const;

  /**
   * For commands that modify brushes, this returns all brushes that should be acted on,
   * based on the current selection.
   *
   * - selected groups implicitly act on any contained brushes
   *
   * If multiple linked groups are selected, returns brushes from all of them, so
   * attempting to perform commands on all of them will be blocked as a conflict.
   */
  const std::vector<BrushNode*>& allBrushes() const;

  const std::vector<BrushFaceHandle>& allBrushFaces() const;

  /**
   * For commands that modify patches, this returns all patches that should be acted on,
   * based on the current selection.
   *
   * - selected groups implicitly act on any contained patches
   *
   * If multiple linked groups are selected, returns only the patches from one of them, so
   * that commands can be performed on all of them without a conflict.
   */
  const std::vector<PatchNode*>& allPatches() const;
};

} // namespace tb::mdl
