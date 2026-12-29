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

#include "kd/reflection_decl.h"

#include <string>
#include <variant>
#include <vector>

namespace tb::mdl
{
struct EntityDefinition;

/**
 * Entity definitions of the same category whose short names share a prefix.
 */
struct EntityDefinitionGroup
{
  std::string name;
  std::vector<const EntityDefinition*> definitions;

  kdl_reflect_decl(EntityDefinitionGroup, name, definitions);
};

using EntityDefinitionOrGroup =
  std::variant<const EntityDefinition*, EntityDefinitionGroup>;

/**
 * Groups definitions whose short names share a prefix, ignoring case. For example,
 * "monster_wraith", "monster_wraith2" and "monster_wraithlord" are grouped as "wraith".
 *
 * To avoid meaningless groups, at least three definitions must share the prefix, and the
 * prefix must either be a whole word in one of their names, or have at least five
 * characters. A word ends before an underscore, a number or a capital letter. A prefix
 * shared by all definitions is ignored.
 *
 * Each group is named after the longest such prefix.
 *
 * Expects that the given definitions are sorted by name, and retains their order.
 */
std::vector<EntityDefinitionOrGroup> groupByPrefix(
  const std::vector<const EntityDefinition*>& definitions);

} // namespace tb::mdl
