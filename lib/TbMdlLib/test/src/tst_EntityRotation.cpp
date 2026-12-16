/*
 Copyright (C) 2020 Kristian Duske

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
#include "mdl/Entity.h"
#include "mdl/EntityDefinition.h"
#include "mdl/EntityModel.h"
#include "mdl/EntityProperties.h"
#include "mdl/EntityRotation.h"
#include "mdl/PropertyDefinition.h"

#include "vm/approx.h"
#include "vm/mat.h"
#include "vm/mat_ext.h"
#include "vm/mat_io.h" // IWYU pragma: keep
#include "vm/scalar.h"
#include "vm/vec.h"
#include "vm/vec_io.h" // IWYU pragma: keep

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::mdl
{
namespace
{

struct EntityDefinitionInfo
{
  std::vector<PropertyDefinition> propertyDefinitions;
  vm::bbox3d bounds = vm::bbox3d{16.0};
};

std::optional<EntityDefinition> createEntityDefinition(
  const std::optional<EntityDefinitionInfo>& info)
{
  if (info)
  {
    return EntityDefinition{
      "some_name",
      Color{},
      "",
      info->propertyDefinitions,
      PointEntityDefinition{
        info->bounds,
        {},
        {},
      },
    };
  }

  return std::nullopt;
}

std::optional<EntityModel> createEntityModel(const std::optional<PitchType>& pitchType)
{
  if (pitchType)
  {
    return EntityModel{
      "",
      createEntityModelDataResource(EntityModelData{*pitchType, Orientation::Oriented})};
  }

  return std::nullopt;
}

} // namespace

TEST_CASE("EntityRotation")
{
  SECTION("entityRotationInfo")
  {
    using namespace mdl;

    auto anglePropertyDef =
      PropertyDefinition{"angle", PropertyValueTypes::String{}, "", ""};
    auto anglesPropertyDef =
      PropertyDefinition{"angles", PropertyValueTypes::String{}, "", ""};
    auto manglePropertyDef =
      PropertyDefinition{"mangle", PropertyValueTypes::String{}, "", ""};
    auto targetPropertyDef =
      PropertyDefinition{"target", PropertyValueTypes::LinkSource{}, "", ""};

    using T = std::tuple<
      std::vector<EntityProperty>,
      bool,
      std::optional<EntityDefinitionInfo>,
      std::optional<PitchType>,
      EntityRotationInfo>;

    // clang-format off
    const auto
    [entityProperties,              point, entityDefinitionInfo,            modelPitchType,         expectedRotationInfo] = GENERATE_REF(values<T>({
    {{},                            false, std::nullopt,                    std::nullopt,           {EntityRotationType::None, "", EntityRotationUsage::Allowed}},
    // a light with a mangle key
    {{{"classname", "light"},
      {"mangle",    "0 0 0"}},      true,  std::nullopt,                    std::nullopt,           {EntityRotationType::Mangle, "mangle", EntityRotationUsage::Allowed}},

    // a light without a target key and with an angles key, type is controlled by the model's pitch type (default is normal)
    {{{"classname", "light"},
      {"angles",    "0 0 0"}},      true,  std::nullopt,                    std::nullopt,           {EntityRotationType::Euler_PositivePitchDown, "angles", EntityRotationUsage::Allowed}},

    // a light without a target key and with an angle key
    {{{"classname", "light"},
      {"angle",    "0"}},           true,  std::nullopt,                    std::nullopt,           {EntityRotationType::Angle, "angle", EntityRotationUsage::Allowed}},

    // a light without a target key and with an angles key, type is controlled by the model's pitch type (normal)
    {{{"classname", "light"},
      {"angles",    "0 0 0"}},      true,  std::nullopt,                    PitchType::Normal,      {EntityRotationType::Euler_PositivePitchDown, "angles", EntityRotationUsage::Allowed}},

    // a light without a target key and with an angles key, type is controlled by the model's pitch type (inverted)
    {{{"classname", "light"},
      {"angles",    "0 0 0"}},      true,  std::nullopt,                    PitchType::MdlInverted, {EntityRotationType::Euler, "angles", EntityRotationUsage::Allowed}},

    // a light without a target key and without an angles key
    {{{"classname", "light"}},      true,  std::nullopt,                    std::nullopt,           {EntityRotationType::None, "", EntityRotationUsage::Allowed}},

    // a light with a target key
    {{{"classname", "light"},
      {"angles",    "0 0 0"},
      {"target", "xyz"}},           true,  {{{targetPropertyDef}}},         std::nullopt,           {EntityRotationType::None, "", EntityRotationUsage::Allowed}},

    // non-light brush entity without additional keys
    {{{"classname", "other"}},      false, std::nullopt,                    std::nullopt,           {EntityRotationType::None, "", EntityRotationUsage::Allowed}},

    // non-light brush entity with angles key
    {{{"classname", "other"},
      {"angles", "0 0 0"}},         false, std::nullopt,                    std::nullopt,           {EntityRotationType::Euler_PositivePitchDown, "angles", EntityRotationUsage::Allowed}},

    // non-light brush entity with mangle key
    {{{"classname", "other"},
      {"mangle", "0 0 0"}},         false, std::nullopt,                    PitchType::MdlInverted, {EntityRotationType::Euler, "mangle", EntityRotationUsage::Allowed}},

    // non-light brush entity with mangle key (model controls the euler type)
    {{{"classname", "other"},
      {"mangle", "0 0 0"}},         false, std::nullopt,                    std::nullopt,           {EntityRotationType::Euler_PositivePitchDown, "mangle", EntityRotationUsage::Allowed}},

    // non-light brush entity with angle key
    {{{"classname", "other"},
      {"angle", "0"}},              false, std::nullopt,                    std::nullopt,           {EntityRotationType::AngleUpDown, "angle", EntityRotationUsage::Allowed}},

    // non-light point entity without additional keys
    {{{"classname", "other"}},      true,  std::nullopt,                    std::nullopt,           {EntityRotationType::AngleUpDown, "angle", EntityRotationUsage::Allowed}},

    // non-light point entity with angles key
    {{{"classname", "other"},
      {"angles", "0 0 0"}},         true,  std::nullopt,                    std::nullopt,           {EntityRotationType::Euler_PositivePitchDown, "angles", EntityRotationUsage::Allowed}},

    // non-light point entity with angles key (model controls the euler type)
    {{{"classname", "other"},
      {"angles", "0 0 0"}},         true,  std::nullopt,                    PitchType::MdlInverted, {EntityRotationType::Euler, "angles", EntityRotationUsage::Allowed}},

    // non-light point entity with mangle key
    {{{"classname", "other"},
      {"mangle", "0 0 0"}},         true,  std::nullopt,                    std::nullopt,           {EntityRotationType::Euler_PositivePitchDown, "mangle", EntityRotationUsage::Allowed}},

    // non-light point entity with mangle key and off-center definition bounds
    {{{"classname", "other"},
      {"mangle", "0 0 0"}},         true,  {{{},
                                             {{0, 0, -16}, {16, 16, 16}}}}, std::nullopt,           {EntityRotationType::Euler_PositivePitchDown, "mangle", EntityRotationUsage::BlockRotation}},

    // a property definition counts as a property even if the property isn't present
    {{{"classname", "other"}},      true,  {{{manglePropertyDef}}},         std::nullopt,           {EntityRotationType::Euler_PositivePitchDown, "mangle", EntityRotationUsage::Allowed}},

    // prefer actual existing properties over definitions when determining the rotation type
    {{{"classname", "other"},
      {"angle", "45"}},             true,  {{{manglePropertyDef}}},         std::nullopt,           {EntityRotationType::AngleUpDown, "angle", EntityRotationUsage::Allowed}},

    // for light entities, a mangle property definition doesn't count because adding mangle would turn the light into a spotlight
    {{{"classname", "light"}},      true,  {{{manglePropertyDef}}},         std::nullopt,           {EntityRotationType::None, "", EntityRotationUsage::Allowed}},

    // and neither does an angle property definition because angle can be the spotlight cone angle
    {{{"classname", "light"}},      true,  {{{anglePropertyDef}}},          std::nullopt,           {EntityRotationType::None, "", EntityRotationUsage::Allowed}},

    // but an angles property definition does, type is controlled by the model's pitch type (default is normal)
    {{{"classname", "light"}},      true,  {{{anglesPropertyDef}}},         std::nullopt,           {EntityRotationType::Euler_PositivePitchDown, "angles", EntityRotationUsage::Allowed}},

    // a light with an angles property definition, type is controlled by the model's pitch type (inverted)
    {{{"classname", "light"}},      true,  {{{anglesPropertyDef}}},         PitchType::MdlInverted, {EntityRotationType::Euler, "angles", EntityRotationUsage::Allowed}},

    // light entities also prefer actual existing properties over definitions
    {{{"classname", "light"},
      {"angle", "45"}},             true,  {{{anglesPropertyDef}}},         std::nullopt,           {EntityRotationType::Angle, "angle", EntityRotationUsage::Allowed}},

    // a light with a target key and an angles property definition
    {{{"classname", "light"},
      {"target", "xyz"}},           true,  {{{anglesPropertyDef,
                                              targetPropertyDef}}},         std::nullopt,           {EntityRotationType::None, "", EntityRotationUsage::Allowed}},
    }));
    // clang-format on

    CAPTURE(entityProperties, point, entityDefinitionInfo, modelPitchType);

    const auto entityDefinition = createEntityDefinition(entityDefinitionInfo);
    const auto entityModel = createEntityModel(modelPitchType);

    auto entity = Entity{entityProperties};
    if (entityDefinition)
    {
      entity.setDefinition(&*entityDefinition);
    }
    if (entityModel)
    {
      entity.setModel(&*entityModel);
    }
    entity.setPointEntity(point);

    CHECK(entityRotationInfo(entity) == expectedRotationInfo);
  }

  SECTION("entityRotation")
  {
    using T = std::tuple<std::vector<EntityProperty>, EntityRotationInfo, vm::mat4x4d>;
    using ERT = EntityRotationType;
    const auto usage =
      GENERATE(EntityRotationUsage::Allowed, EntityRotationUsage::BlockRotation);

    // clang-format off
    const auto
    [properties,              info,                          expectedTransformation] = GENERATE_COPY(values<T>({
    {{},                      {ERT::Angle,                   "angle", usage}, vm::mat4x4d::identity()},
    {{{"angle", "90"}},       {ERT::Angle,                   "angle", usage}, vm::mat4x4d::rot_90_z_ccw()},
    {{},                      {ERT::AngleUpDown,             "angle", usage}, vm::mat4x4d::identity()},
    {{{"angle", "90"}},       {ERT::AngleUpDown,             "angle", usage}, vm::mat4x4d::rot_90_z_ccw()},
    {{{"angle", "-1"}},       {ERT::AngleUpDown,             "angle", usage}, vm::mat4x4d::rot_90_y_cw()},
    {{{"angle", "-2"}},       {ERT::AngleUpDown,             "angle", usage}, vm::mat4x4d::rot_90_y_ccw()},
    {{},                      {ERT::Euler,                   "angle", usage}, vm::mat4x4d::identity()},
    {{{"angle", "30 60 90"}}, {ERT::Euler,                   "angle", usage}, vm::rotation_matrix(vm::to_radians(90.0), vm::to_radians(-30.0), vm::to_radians(60.0))},
    {{},                      {ERT::Euler_PositivePitchDown, "angle", usage}, vm::mat4x4d::identity()},
    {{{"angle", "30 60 90"}}, {ERT::Euler_PositivePitchDown, "angle", usage}, vm::rotation_matrix(vm::to_radians(90.0), vm::to_radians(30.0), vm::to_radians(60.0))},
    {{},                      {ERT::Mangle,                  "angle", usage}, vm::mat4x4d::identity()},
    {{{"angle", "30 60 90"}}, {ERT::Mangle,                  "angle", usage}, vm::rotation_matrix(vm::to_radians(90.0), vm::to_radians(-60.0), vm::to_radians(30.0))},
    {{},                      {ERT::None,                    "angle", usage}, vm::mat4x4d::identity()},
    {{{"angle", "30 60 90"}}, {ERT::None,                    "angle", usage}, vm::mat4x4d::identity()},
    }));
    // clang-format on

    CAPTURE(properties, info);

    CHECK(entityRotation(properties, info) == vm::approx{expectedTransformation});
  }

  SECTION("entityYawPitchRoll")
  {
    using T = std::tuple<double, double, double, vm::mat4x4d, vm::vec3d>;

    // clang-format off
    const auto
    [roll, pitch, yaw, transformation, expectedYawPitchRoll] = GENERATE(values<T>({
    {12.0, 13.0, 14.0, vm::mat4x4d::identity(),                 {14, 13, 12}},
    {12.0, 13.0, 14.0, vm::scaling_matrix(vm::vec3d{ 2, 2, 2}), {14, 13, 12}},
    {0.0,  45.0,  0.0, vm::scaling_matrix(vm::vec3d{ 2, 1, 1}), {0, vm::to_degrees(std::atan(0.5)), 0}},
    {10.0, 45.0,  0.0, vm::scaling_matrix(vm::vec3d{-1, 1, 1}), {180, 45, -10}},
    }));
    // clang-format on

    CAPTURE(roll, pitch, yaw, transformation);

    const auto rotation = vm::rotation_matrix(
      vm::to_radians(roll), vm::to_radians(pitch), vm::to_radians(yaw));

    CHECK(
      entityYawPitchRoll(transformation, rotation) == vm::approx{expectedYawPitchRoll});
  }

  SECTION("applyEntityRotation")
  {
    using T = std::tuple<
      std::vector<EntityProperty>,
      EntityRotationInfo,
      vm::mat4x4d,
      std::optional<EntityProperty>>;
    using ERT = EntityRotationType;
    using ERU = EntityRotationUsage;

    // clang-format off
    const auto
    [properties,        info,                                      transform, expectedProperty] = GENERATE_COPY(values<T>({
    {{{"angle", "45"}},         {ERT::Angle,                   "angle", ERU::Allowed},       vm::mat4x4d::rot_90_z_ccw(),                           {{"angle", "135"}}},
    {{{"angle", "45"}},         {ERT::Angle,                   "angle", ERU::BlockRotation}, vm::mat4x4d::rot_90_z_ccw(),                           {}},

    {{{"angle", "45"}},         {ERT::AngleUpDown,             "angle", ERU::Allowed},       vm::mat4x4d::rot_90_z_ccw(),                           {{"angle", "135"}}},
    {{{"angle",  "0"}},         {ERT::AngleUpDown,             "angle", ERU::Allowed},       vm::rotation_matrix(0.0, vm::to_radians(-90.0), 0.0), {{"angle", "-1"}}},
    {{{"angle",  "0"}},         {ERT::AngleUpDown,             "angle", ERU::Allowed},       vm::rotation_matrix(0.0, vm::to_radians(90.0), 0.0),  {{"angle", "-2"}}},
  
    {{{"angle",  "30 60 90"}},  {ERT::Euler,                   "angle", ERU::Allowed},       vm::rotation_matrix(vm::to_radians(-90.0), vm::to_radians(-60.0), vm::to_radians(-30.0)), {{"angle", "0 0 0"}}},
    {{{"angle",  "30 60 90"}},  {ERT::Euler,                   "angle", ERU::BlockRotation}, vm::rotation_matrix(vm::to_radians(-90.0), vm::to_radians(-60.0), vm::to_radians(-30.0)), {}},

    {{{"angle",  "-30 60 90"}}, {ERT::Euler_PositivePitchDown, "angle", ERU::Allowed},       vm::rotation_matrix(vm::to_radians(-90.0), vm::to_radians(-60.0), vm::to_radians(-30.0)), {{"angle", "0 0 0"}}},
    {{{"angle",  "-30 60 90"}}, {ERT::Euler_PositivePitchDown, "angle", ERU::BlockRotation}, vm::rotation_matrix(vm::to_radians(-90.0), vm::to_radians(-60.0), vm::to_radians(-30.0)), {}},

    {{{"angle",  "60 30 90"}}, {ERT::Mangle,                  "angle", ERU::Allowed},       vm::rotation_matrix(vm::to_radians(-90.0), vm::to_radians(-60.0), vm::to_radians(-30.0)), {{"angle", "0 0 0"}}},
    {{{"angle",  "60 30 90"}}, {ERT::Mangle,                  "angle", ERU::BlockRotation}, vm::rotation_matrix(vm::to_radians(-90.0), vm::to_radians(-60.0), vm::to_radians(-30.0)), {}},

    // a missing property is treated as no rotation and gets added
    {{},                        {ERT::Angle,                   "angle", ERU::Allowed},       vm::mat4x4d::rot_90_z_ccw(),                           {{"angle", "90"}}},
    {{},                        {ERT::Euler,                   "angles", ERU::Allowed},      vm::mat4x4d::rot_90_z_ccw(),                           {{"angles", "0 90 0"}}},
    {{},                        {ERT::Euler_PositivePitchDown, "angles", ERU::Allowed},      vm::mat4x4d::rot_90_z_ccw(),                           {{"angles", "0 90 0"}}},
    }));
    // clang-format on

    CAPTURE(properties, info, transform);

    CHECK(applyEntityRotation(properties, info, transform) == expectedProperty);
  }
}

} // namespace tb::mdl
