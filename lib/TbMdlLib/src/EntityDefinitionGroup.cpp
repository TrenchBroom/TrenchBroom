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

#include "mdl/EntityDefinitionGroup.h"

#include "mdl/EntityDefinition.h"

#include "kd/reflection_impl.h"
#include "kd/string_compare.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace tb::mdl
{
namespace
{

constexpr auto MinGroupSize = size_t(3);
constexpr auto MinWordPrefixLength = size_t(3);
constexpr auto MinPrefixLength = size_t(5);

bool isDigit(const char c)
{
  return std::isdigit(static_cast<unsigned char>(c));
}

bool isLower(const char c)
{
  return std::islower(static_cast<unsigned char>(c));
}

bool isUpper(const char c)
{
  return std::isupper(static_cast<unsigned char>(c));
}

bool isWithinNumber(const std::string_view name, const size_t index)
{
  return index > 0 && index < name.size() && isDigit(name[index - 1])
         && isDigit(name[index]);
}

bool isWordEnd(const std::string_view name, const size_t index)
{
  return index == name.size() || name[index] == '_'
         || (isDigit(name[index]) && !isDigit(name[index - 1]))
         || (isUpper(name[index]) && isLower(name[index - 1]));
}

size_t getCommonPrefixLength(const std::vector<const EntityDefinition*>& definitions)
{
  auto result = std::string_view::npos;
  for (const auto* definition : definitions)
  {
    result = std::min(
      result,
      kdl::ci::str_mismatch(
        getShortName(*definitions.front()), getShortName(*definition)));
  }
  return result;
}

/**
 * Finds the largest group that starts with the first of the given definitions and whose
 * prefix is longer than the given length.
 */
std::optional<EntityDefinitionGroup> findPrefixGroup(
  const std::span<const EntityDefinition* const> definitions,
  const size_t ignoredPrefixLength)
{
  const auto name = getShortName(*definitions.front());

  auto prefix = std::string_view{};
  auto prefixIsWord = false;
  auto groupSize = MinGroupSize;

  for (auto length = ignoredPrefixLength + 1; length <= name.size(); ++length)
  {
    if (name[length - 1] == '_' || isWithinNumber(name, length))
    {
      continue;
    }

    const auto candidate = name.substr(0, length);
    const auto members = definitions.first(size_t(std::ranges::distance(
      definitions.begin(),
      std::ranges::find_if_not(definitions, [&](const auto* definition) {
        const auto otherName = getShortName(*definition);
        return kdl::ci::str_is_prefix(otherName, candidate)
               && !isWithinNumber(otherName, length);
      }))));

    if (members.size() < groupSize)
    {
      break;
    }

    const auto candidateIsWord =
      length >= MinWordPrefixLength
      && std::ranges::any_of(members, [&](const auto* definition) {
           return isWordEnd(getShortName(*definition), length);
         });

    if (candidateIsWord || (!prefixIsWord && length >= MinPrefixLength))
    {
      prefix = candidate;
      prefixIsWord = candidateIsWord;
      groupSize = members.size();
    }
  }

  if (prefix.empty())
  {
    return std::nullopt;
  }

  const auto members = definitions.first(groupSize);
  return EntityDefinitionGroup{std::string{prefix}, {members.begin(), members.end()}};
}

} // namespace

kdl_reflect_impl(EntityDefinitionGroup);

std::vector<EntityDefinitionOrGroup> groupByPrefix(
  const std::vector<const EntityDefinition*>& definitions)
{
  const auto commonPrefixLength = getCommonPrefixLength(definitions);

  auto result = std::vector<EntityDefinitionOrGroup>{};
  for (auto remaining = std::span{definitions}; !remaining.empty();)
  {
    if (auto group = findPrefixGroup(remaining, commonPrefixLength))
    {
      remaining = remaining.subspan(group->definitions.size());
      result.emplace_back(std::move(*group));
    }
    else
    {
      result.emplace_back(remaining.front());
      remaining = remaining.subspan(1);
    }
  }
  return result;
}

} // namespace tb::mdl
