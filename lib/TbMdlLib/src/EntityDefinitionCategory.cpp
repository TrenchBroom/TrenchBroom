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

#include "mdl/EntityDefinitionCategory.h"

#include "kd/reflection_impl.h"
#include "kd/string_compare.h"
#include "kd/string_compare_natural.h"
#include "kd/string_format.h"

namespace tb::mdl
{

kdl_reflect_impl(EntityDefinitionCategory);

std::string displayName(const EntityDefinitionCategory& category)
{
  return !category.name.empty() ? kdl::str_capitalize(category.name) : "Misc";
}

bool compareEntityDefinitionCategories(
  const EntityDefinitionCategory& lhs, const EntityDefinitionCategory& rhs)
{
  if (const auto compareResult =
        kdl::ci::str_compare_natural(displayName(lhs), displayName(rhs));
      compareResult != 0)
  {
    return compareResult < 0;
  }

  return kdl::cs::str_compare(lhs.name, rhs.name) < 0;
}

} // namespace tb::mdl
