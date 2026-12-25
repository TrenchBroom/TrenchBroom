/*
 Copyright (C) 2023 Kristian Duske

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

#include "StringMakers.h"
#include "mdl/BezierPatch.h"
#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushNode.h"
#include "mdl/CatchConfig.h"
#include "mdl/Entity.h"
#include "mdl/EntityNode.h"
#include "mdl/Group.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/PatchNode.h"
#include "mdl/TestUtils.h"
#include "mdl/WorldNode.h"

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("convertToString")
{
  auto worldNode = WorldNode({}, Entity{}, MapFormat::Quake3);

  // explicitly set link IDs
  setLinkId(worldNode, "world_link_id");

  CHECK(convertToString(worldNode) == R"(WorldNode{
  m_entityPropertyConfig: EntityPropertyConfig{defaultModelScaleExpression: nullopt, setDefaultProperties: 0, updateAnglePropertyAfterTransform: 1},
  m_mapFormat: Quake3,
  m_entity: Entity{m_properties: [EntityProperty{m_key: classname, m_value: worldspawn}], m_protectedProperties: []},
  m_children: [
    LayerNode{
      m_layer: Layer{m_defaultLayer: 1, m_name: Default Layer, m_sortIndex: nullopt, m_color: nullopt, m_omitFromExport: 0},
      m_children: [],
    }
  ],
})");

  auto brushBuilder = BrushBuilder{worldNode.mapFormat(), vm::bbox3d{8192.0}};

  auto groupNodePtr = std::make_unique<GroupNode>(Group{"group"});
  auto* groupNode = groupNodePtr.get();
  auto entityNodePtr = std::make_unique<EntityNode>(Entity{});
  auto* entityNode = entityNodePtr.get();
  auto brushNodePtr =
    std::make_unique<BrushNode>(brushBuilder.createCube(64.0, "material") | kdl::value());
  auto* brushNode = brushNodePtr.get();

  // clang-format off
  auto patchNodePtr = std::make_unique<PatchNode>(BezierPatch{3, 3, {
      {{0, 0, 0}}, {{1, 0, 1}}, {{2, 0, 0}},
      {{0, 1, 1}}, {{1, 1, 2}}, {{2, 1, 1}},
      {{0, 2, 0}}, {{1, 2, 1}}, {{2, 2, 0}} }, "material"});
  auto* patchNode = patchNodePtr.get();
  // clang-format on

  // explicitly set link IDs
  setLinkId(*groupNode, "group_link_id");
  setLinkId(*entityNode, "entity_link_id");
  setLinkId(*brushNode, "brush_link_id");
  setLinkId(*patchNode, "patch_link_id");

  groupNode->addChild(std::move(entityNodePtr));
  groupNode->addChild(std::move(brushNodePtr));
  groupNode->addChild(std::move(patchNodePtr));
  worldNode.defaultLayer()->addChild(std::move(groupNodePtr));

  CHECK(convertToString(worldNode) == R"(WorldNode{
  m_entityPropertyConfig: EntityPropertyConfig{defaultModelScaleExpression: nullopt, setDefaultProperties: 0, updateAnglePropertyAfterTransform: 1},
  m_mapFormat: Quake3,
  m_entity: Entity{m_properties: [EntityProperty{m_key: classname, m_value: worldspawn}], m_protectedProperties: []},
  m_children: [
    LayerNode{
      m_layer: Layer{m_defaultLayer: 1, m_name: Default Layer, m_sortIndex: nullopt, m_color: nullopt, m_omitFromExport: 0},
      m_children: [
        GroupNode{
          m_group: Group{m_name: group, m_transformation: 1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1},
          m_linkId: group_link_id,
          m_children: [
            EntityNode{
              m_entity: Entity{m_properties: [], m_protectedProperties: []},
              m_linkId: entity_link_id,
              m_children: [],
            },
            BrushNode{
              m_brush: Brush{m_faces: [BrushFace{m_points: [-32 -32 -32, -32 -31 -32, -32 -32 -31], m_boundary: { normal: (-1 0 0), distance: 32 }, m_materialName: material, m_surfaceAttributes: SurfaceAttributes{contents: nullopt, flags: nullopt, value: nullopt, color: nullopt}, m_materialReference: AssetReference<T>{m_asset: null}, m_uvCoordSystem: UvCoordSystem{m_system: ParaxialUvCoordSystem{m_index: 3, m_uAxis: 0 1 0, m_vAxis: 0 0 -1, m_uvAttributes: UvAttributes{offset: 0 0, scale: 1 1, rotation: 0}}}}, BrushFace{m_points: [-32 -32 -32, -32 -32 -31, -31 -32 -32], m_boundary: { normal: (0 -1 0), distance: 32 }, m_materialName: material, m_surfaceAttributes: SurfaceAttributes{contents: nullopt, flags: nullopt, value: nullopt, color: nullopt}, m_materialReference: AssetReference<T>{m_asset: null}, m_uvCoordSystem: UvCoordSystem{m_system: ParaxialUvCoordSystem{m_index: 5, m_uAxis: 1 0 0, m_vAxis: 0 0 -1, m_uvAttributes: UvAttributes{offset: 0 0, scale: 1 1, rotation: 0}}}}, BrushFace{m_points: [-32 -32 -32, -31 -32 -32, -32 -31 -32], m_boundary: { normal: (0 0 -1), distance: 32 }, m_materialName: material, m_surfaceAttributes: SurfaceAttributes{contents: nullopt, flags: nullopt, value: nullopt, color: nullopt}, m_materialReference: AssetReference<T>{m_asset: null}, m_uvCoordSystem: UvCoordSystem{m_system: ParaxialUvCoordSystem{m_index: 1, m_uAxis: 1 0 0, m_vAxis: 0 -1 0, m_uvAttributes: UvAttributes{offset: 0 0, scale: 1 1, rotation: 0}}}}, BrushFace{m_points: [32 32 32, 32 33 32, 33 32 32], m_boundary: { normal: (0 0 1), distance: 32 }, m_materialName: material, m_surfaceAttributes: SurfaceAttributes{contents: nullopt, flags: nullopt, value: nullopt, color: nullopt}, m_materialReference: AssetReference<T>{m_asset: null}, m_uvCoordSystem: UvCoordSystem{m_system: ParaxialUvCoordSystem{m_index: 0, m_uAxis: 1 0 0, m_vAxis: 0 -1 0, m_uvAttributes: UvAttributes{offset: 0 0, scale: 1 1, rotation: 0}}}}, BrushFace{m_points: [32 32 32, 33 32 32, 32 32 33], m_boundary: { normal: (0 1 0), distance: 32 }, m_materialName: material, m_surfaceAttributes: SurfaceAttributes{contents: nullopt, flags: nullopt, value: nullopt, color: nullopt}, m_materialReference: AssetReference<T>{m_asset: null}, m_uvCoordSystem: UvCoordSystem{m_system: ParaxialUvCoordSystem{m_index: 4, m_uAxis: 1 0 0, m_vAxis: 0 0 -1, m_uvAttributes: UvAttributes{offset: 0 0, scale: 1 1, rotation: 0}}}}, BrushFace{m_points: [32 32 32, 32 32 33, 32 33 32], m_boundary: { normal: (1 0 0), distance: 32 }, m_materialName: material, m_surfaceAttributes: SurfaceAttributes{contents: nullopt, flags: nullopt, value: nullopt, color: nullopt}, m_materialReference: AssetReference<T>{m_asset: null}, m_uvCoordSystem: UvCoordSystem{m_system: ParaxialUvCoordSystem{m_index: 2, m_uAxis: 0 1 0, m_vAxis: 0 0 -1, m_uvAttributes: UvAttributes{offset: 0 0, scale: 1 1, rotation: 0}}}}]},
              m_linkId: brush_link_id,
              m_children: [],
            },
            PatchNode{
              m_patch: BezierPatch{m_pointRowCount: 3, m_pointColumnCount: 3, m_bounds: { min: (0 0 0), max: (2 2 2) }, m_controlPoints: [BezierPatch::Point{position: 0 0 0, uvCoords: 0 0}, BezierPatch::Point{position: 1 0 1, uvCoords: 0 0}, BezierPatch::Point{position: 2 0 0, uvCoords: 0 0}, BezierPatch::Point{position: 0 1 1, uvCoords: 0 0}, BezierPatch::Point{position: 1 1 2, uvCoords: 0 0}, BezierPatch::Point{position: 2 1 1, uvCoords: 0 0}, BezierPatch::Point{position: 0 2 0, uvCoords: 0 0}, BezierPatch::Point{position: 1 2 1, uvCoords: 0 0}, BezierPatch::Point{position: 2 2 0, uvCoords: 0 0}], m_materialName: material},
              m_linkId: patch_link_id,
              m_children: [],
            }
          ],
        }
      ],
    }
  ],
})");
}

} // namespace tb::mdl
