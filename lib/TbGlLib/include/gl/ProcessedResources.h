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

#include "gl/ResourceId.h"

#include "kd/reflection_decl.h"

#include <vector>

namespace tb::gl
{

/**
 * The resources whose state changed while they were processed, grouped by the state they
 * are in afterwards.
 */
struct ProcessedResources
{
  // NOLINTBEGIN(readability-redundant-member-init)

  /** Resources that started loading. */
  std::vector<ResourceId> loading = {};

  /** Resources that finished loading. Their contents are available now. */
  std::vector<ResourceId> loaded = {};

  /** Resources that were uploaded. They can be used for rendering now. */
  std::vector<ResourceId> ready = {};

  /** Resources that could not be loaded. */
  std::vector<ResourceId> failed = {};

  /** Resources that were dropped. */
  std::vector<ResourceId> dropped = {};

  // NOLINTEND(readability-redundant-member-init)

  bool empty() const;

  kdl_reflect_decl(ProcessedResources, loading, loaded, ready, failed, dropped);
};

} // namespace tb::gl
