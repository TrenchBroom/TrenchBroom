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

#include "mdl/CatchConfig.h"
#include "mdl/EntityDefinition.h"
#include "mdl/EntityDefinitionGroup.h"

#include "kd/overload.h"
#include "kd/ranges/to.h"

#include <ranges>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{
namespace
{

using NamedGroup = std::pair<std::string, std::vector<std::string>>;
using NameOrGroup = std::variant<std::string, NamedGroup>;

std::vector<NameOrGroup> groupNamesByPrefix(const std::vector<std::string>& names)
{
  const auto definitions = names | std::views::transform([](const auto& name) {
                             return EntityDefinition{name, {}, "", {}};
                           })
                           | kdl::ranges::to<std::vector>();

  const auto items = groupByPrefix(
    definitions
    | std::views::transform([](const auto& definition) { return &definition; })
    | kdl::ranges::to<std::vector>());

  return items | std::views::transform([](const auto& item) {
           return std::visit(
             kdl::overload(
               [](const EntityDefinition* definition) -> NameOrGroup {
                 return definition->name;
               },
               [](const EntityDefinitionGroup& group) -> NameOrGroup {
                 return NamedGroup{
                   group.name,
                   group.definitions | std::views::transform([](const auto* definition) {
                     return definition->name;
                   }) | kdl::ranges::to<std::vector>()};
               }),
             item);
         })
         | kdl::ranges::to<std::vector>();
}

} // namespace

TEST_CASE("EntityDefinitionGroup")
{
  SECTION("groupByPrefix")
  {
    using T = std::vector<NameOrGroup>;

    SECTION("no definitions")
    {
      CHECK(groupNamesByPrefix({}) == T{});
    }

    SECTION("three definitions with the same prefix are grouped in place")
    {
      CHECK(
        groupNamesByPrefix(
          {"monster_dog",
           "monster_ogre",
           "monster_ogre_boss",
           "monster_ogre_marksman",
           "monster_zombie"})
        == T{
          "monster_dog",
          NamedGroup{
            "ogre", {"monster_ogre", "monster_ogre_boss", "monster_ogre_marksman"}},
          "monster_zombie"});
    }

    SECTION("two definitions with the same prefix are not grouped")
    {
      CHECK(
        groupNamesByPrefix({"monster_dog", "monster_ogre", "monster_ogre_marksman"})
        == T{"monster_dog", "monster_ogre", "monster_ogre_marksman"});
    }

    SECTION("prefix is followed by a number")
    {
      CHECK(
        groupNamesByPrefix(
          {"monster_knight01", "monster_knight02", "monster_knight03", "monster_zombie"})
        == T{
          NamedGroup{
            "knight", {"monster_knight01", "monster_knight02", "monster_knight03"}},
          "monster_zombie"});
    }

    SECTION("prefix is not followed by a separator")
    {
      CHECK(
        groupNamesByPrefix(
          {"func_plat", "func_tank", "func_tankcontrols", "func_tanklaser"})
        == T{
          "func_plat",
          NamedGroup{"tank", {"func_tank", "func_tankcontrols", "func_tanklaser"}}});
    }

    SECTION("prefix is followed by a capital letter")
    {
      CHECK(
        groupNamesByPrefix({"ammo_9mmAR", "ammo_9mmbox", "ammo_9mmclip", "ammo_crossbow"})
        == T{
          NamedGroup{"9mm", {"ammo_9mmAR", "ammo_9mmbox", "ammo_9mmclip"}},
          "ammo_crossbow"});
    }

    SECTION("prefix that is not a word must have five characters")
    {
      CHECK(
        groupNamesByPrefix(
          {"func_trackautochange", "func_trackchange", "func_tracktrain", "func_wall"})
        == T{
          NamedGroup{
            "track", {"func_trackautochange", "func_trackchange", "func_tracktrain"}},
          "func_wall"});

      CHECK(
        groupNamesByPrefix(
          {"monster_barnacle", "monster_barney", "monster_barney_dead", "monster_gman"})
        == T{
          "monster_barnacle", "monster_barney", "monster_barney_dead", "monster_gman"});
    }

    SECTION("prefix that is a word must have three characters")
    {
      CHECK(
        groupNamesByPrefix({"light_e1", "light_e2", "light_e3", "light_torch"})
        == T{"light_e1", "light_e2", "light_e3", "light_torch"});

      CHECK(
        groupNamesByPrefix(
          {"relic_e1m1", "relic_e1m2", "relic_e1m3", "relic_e2m1", "relic_final"})
        == T{
          NamedGroup{"e1m", {"relic_e1m1", "relic_e1m2", "relic_e1m3"}},
          "relic_e2m1",
          "relic_final"});
    }

    SECTION("group is named after the longest prefix that is a word")
    {
      CHECK(
        groupNamesByPrefix(
          {"monster_hell_knight",
           "monster_hell_knight_02",
           "monster_hell_knight_03",
           "monster_zombie"})
        == T{
          NamedGroup{
            "hell_knight",
            {"monster_hell_knight", "monster_hell_knight_02", "monster_hell_knight_03"}},
          "monster_zombie"});

      CHECK(
        groupNamesByPrefix(
          {"item_cash_bag_large", "item_cash_bag_small", "item_cash_bar", "item_health"})
        == T{
          NamedGroup{
            "cash", {"item_cash_bag_large", "item_cash_bag_small", "item_cash_bar"}},
          "item_health"});
    }

    SECTION("prefix does not end with an underscore")
    {
      CHECK(
        groupNamesByPrefix(
          {"monster_dog",
           "monster_ogre_boss",
           "monster_ogre_chief",
           "monster_ogre_marksman"})
        == T{
          "monster_dog",
          NamedGroup{
            "ogre",
            {"monster_ogre_boss", "monster_ogre_chief", "monster_ogre_marksman"}}});

      CHECK(
        groupNamesByPrefix(
          {"monster_dog", "monster_ogre_01", "monster_ogre_02", "monster_ogre_03"})
        == T{
          "monster_dog",
          NamedGroup{"ogre", {"monster_ogre_01", "monster_ogre_02", "monster_ogre_03"}}});
    }

    SECTION("prefix does not end within a number")
    {
      CHECK(
        groupNamesByPrefix(
          {"monster_dog", "monster_ogre1", "monster_ogre10", "monster_ogre11"})
        == T{
          "monster_dog",
          NamedGroup{"ogre", {"monster_ogre1", "monster_ogre10", "monster_ogre11"}}});
    }

    SECTION("prefixes are compared case insensitively")
    {
      CHECK(
        groupNamesByPrefix(
          {"monster_dog", "monster_Ogre", "monster_ogre_boss", "monster_OGRE_marksman"})
        == T{
          "monster_dog",
          NamedGroup{
            "Ogre", {"monster_Ogre", "monster_ogre_boss", "monster_OGRE_marksman"}}});
    }

    SECTION("prefix shared by all definitions is ignored")
    {
      CHECK(
        groupNamesByPrefix({"wp_weapon1", "wp_weapon2", "wp_weapon3"})
        == T{"wp_weapon1", "wp_weapon2", "wp_weapon3"});

      CHECK(
        groupNamesByPrefix(
          {"wp_weapon_axe", "wp_weapon_gun1", "wp_weapon_gun2", "wp_weapon_gun3"})
        == T{
          "wp_weapon_axe",
          NamedGroup{
            "weapon_gun", {"wp_weapon_gun1", "wp_weapon_gun2", "wp_weapon_gun3"}}});
    }
  }
}

} // namespace tb::mdl
