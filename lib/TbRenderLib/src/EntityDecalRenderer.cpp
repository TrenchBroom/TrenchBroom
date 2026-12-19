/*
 Copyright (C) 2023 Daniel Walder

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

#include "render/EntityDecalRenderer.h"

#include "gl/Material.h"
#include "gl/Texture.h"
#include "mdl/AssetManager.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushNode.h"
#include "mdl/DecalDefinition.h"
#include "mdl/EditorContext.h"
#include "mdl/EntityNode.h"
#include "mdl/GroupNode.h"
#include "mdl/LayerNode.h"
#include "mdl/Map.h"
#include "mdl/MaterialManager.h"
#include "mdl/ModelUtils.h"
#include "mdl/UvCoordSystem.h"
#include "mdl/WorldNode.h"
#include "render/BrushRendererArrays.h"

#include "kd/contracts.h"
#include "kd/overload.h"
#include "kd/ranges/contains.h"
#include "kd/ranges/to.h"

#include "vm/intersection.h"

#include <algorithm>
#include <cstring>
#include <ranges>
#include <unordered_set>

namespace tb::render
{
namespace
{

std::optional<mdl::DecalSpecification> getDecalSpecification(
  const mdl::EntityNode& entityNode)
{
  return entityNode.entity().decalSpecification() | kdl::transform([](auto decalSpec) {
           return !decalSpec.materialName.empty()
                    ? std::make_optional(std::move(decalSpec))
                    : std::nullopt;
         })
         | kdl::value_or(std::nullopt);
}

using Vertex = gl::VertexTypes::P3NT2::Vertex;
std::vector<Vertex> createDecalBrushFace(
  const mdl::EntityNode& entityNode,
  const mdl::BrushNode& brushNode,
  const mdl::BrushFace& face,
  const gl::Material& material)
{
  const auto* texture = material.texture();
  if (!texture)
  {
    return {};
  }

  const auto textureSize = texture->sizef();

  // copy the face properties, used to calculate the decal size and UV coords
  auto uvAttrs = face.uvAttributes();
  const auto& uvCoordSystem = face.uvCoordSystem();

  // create the geometry for the decal
  const auto plane = face.boundary();
  const auto origin = entityNode.physicalBounds().center();
  const auto center = plane.project_point(origin);

  // re-project the vertices in case the UV axes are not on the face plane
  const auto& uvScale = uvAttrs.scale;
  const auto xShift =
    uvCoordSystem.uAxis() * double(uvScale.x() * textureSize.x() / 2.0f);
  const auto yShift =
    uvCoordSystem.vAxis() * double(uvScale.y() * textureSize.y() / 2.0f);

  // we want to shift every vertex by just a little bit to avoid z-fighting
  const auto offset = plane.normal * 0.1;

  // start with a rectangle
  auto verts = std::vector{
    plane.project_point(center + xShift - yShift) + offset, // Bottom Right
    plane.project_point(center + xShift + yShift) + offset, // Top Right
    plane.project_point(center - xShift + yShift) + offset, // Top Left
    plane.project_point(center - xShift - yShift) + offset  // Bottom Left
  };

  // because the UV axes don't have to align to the face, we might have a reversed
  // face here. if so, reverse the points to get a valid face for the plane
  const auto vertPlane = vm::from_points(verts[0], verts[1], verts[2]);
  if (!vertPlane)
  {
    return {};
  }

  if (!vm::is_equal(plane.normal, vertPlane->normal, vm::Cd::almost_zero()))
  {
    std::ranges::reverse(verts);
  }

  // calculate the UV offset based on the first vertex location
  const auto vtx = verts[0];
  const auto xOffs = -vm::dot(vtx, uvCoordSystem.uAxis()) / uvScale.x();
  const auto yOffs = -vm::dot(vtx, uvCoordSystem.vAxis()) / uvScale.y();

  uvAttrs.offset = vm::vec2f{float(xOffs), float(yOffs)};

  // clip the decal geometry against every other plane in the brush
  for (const auto& f : brushNode.brush().faces())
  {
    if (&f == &face)
    {
      // skip the face that the decal is to be applied to, it's coplanar
      continue;
    }

    verts = vm::polygon_clip_by_plane(f.boundary(), std::begin(verts), std::end(verts));
    if (verts.empty())
    {
      // the polygon is completely outside the brush bounds, no decal will be placed
      return {};
    }
  }

  // convert the geometry into a list of vertices
  const auto norm = vm::vec3f{plane.normal};
  return verts | std::views::transform([&](const auto& v) {
           const auto uv = uvCoordSystem.uvCoords(v, uvAttrs, textureSize);
           return Vertex{vm::vec3f{v}, norm, uv};
         })
         | kdl::ranges::to<std::vector>();
}

} // namespace

EntityDecalRenderer::EntityDecalRenderer(mdl::Map& map)
  : m_map{map}
{
  clear();
}

void EntityDecalRenderer::invalidate()
{
  m_valid = false;
}

void EntityDecalRenderer::invalidateMaterials(
  const std::vector<const gl::Material*>& materials)
{
  const auto materialSet =
    std::unordered_set<const gl::Material*>{materials.begin(), materials.end()};
  for (auto& [ent, data] : m_entities)
  {
    if (materialSet.contains(data.material))
    {
      invalidateDecalData(data);
    }
  }
}

void EntityDecalRenderer::clear()
{
  m_entities.clear();
  m_vertexArray = std::make_shared<BrushVertexArray>();
  m_faces = std::make_shared<MaterialToBrushIndicesMap>();
  m_faceRenderer = FaceRenderer{m_vertexArray, m_faces, m_faceColor};
}

void EntityDecalRenderer::updateNode(mdl::Node& node)
{
  node.accept(kdl::overload(
    [](mdl::WorldNode&) {},
    [](mdl::LayerNode&) {},
    [](mdl::GroupNode&) {},
    [&](const mdl::EntityNode& entityNode) { updateEntity(entityNode); },
    [&](const mdl::BrushNode& brushNode) { updateBrush(brushNode); },
    [](mdl::PatchNode&) {}));
}

void EntityDecalRenderer::removeNode(mdl::Node& node)
{
  node.accept(kdl::overload(
    [](mdl::WorldNode&) {},
    [](mdl::LayerNode&) {},
    [](mdl::GroupNode&) {},
    [&](const mdl::EntityNode& entityNode) { removeEntity(entityNode); },
    [&](const mdl::BrushNode& brushNode) { removeBrush(brushNode); },
    [](mdl::PatchNode&) {}));
}

void EntityDecalRenderer::updateEntity(const mdl::EntityNode& entityNode)
{
  // if the entity isn't visible, don't create decal geometry for it
  const auto& editorContext = m_map.editorContext();

  // check if the entity has a decal specification
  const auto spec =
    editorContext.visible(entityNode) ? getDecalSpecification(entityNode) : std::nullopt;

  // see if we are tracking this entity
  const auto entity = m_entities.find(&entityNode);
  const auto isTracking = entity != std::end(m_entities);
  if (isTracking && spec)
  {
    // entity is being tracked and has a decal specification, invalidate it
    invalidateDecalData(entity->second);
  }
  else if (isTracking)
  {
    // entity is being tracked but no longer has a decal specification
    removeEntity(entityNode);
  }
  else if (spec.has_value())
  {
    // entity is not being tracked and has a decal specification, start tracking it
    m_entities.insert({&entityNode, EntityDecalData{}});
  }
}

void EntityDecalRenderer::removeEntity(const mdl::EntityNode& entityNode)
{
  if (const auto it = m_entities.find(&entityNode); it != std::end(m_entities))
  {
    // make sure the entity data is cleaned up
    invalidateDecalData(it->second);
    m_entities.erase(it);
  }
}

void EntityDecalRenderer::updateBrush(const mdl::BrushNode& brushNode)
{
  // invalidate any entities that intersect this brush or are tracking this brush
  for (auto& [ent, data] : m_entities)
  {
    // skip entities that are going to be recomputed anyway
    if (!data.validated)
    {
      continue;
    }

    // if the brush is not visible, then it doesn't (currently) intersect
    const auto& editorContext = m_map.editorContext();
    const auto intersects =
      editorContext.visible(brushNode) && brushNode.intersects(*ent);
    const auto tracked = kdl::ranges::contains(data.brushes, &brushNode);

    // if this brush is tracked by this entity or intersects, we'll need to
    // recalculate the geometry
    if (intersects || tracked)
    {
      invalidateDecalData(data);
    }
  }
}

void EntityDecalRenderer::removeBrush(const mdl::BrushNode& brushNode)
{
  // invalidate any entities that are tracking this brush
  for (auto& [ent, data] : m_entities)
  {
    // skip entities that are going to be recomputed anyway
    if (!data.validated)
    {
      continue;
    }

    // if this brush is tracked by this entity, remove it and recalculate
    const auto tracked = kdl::ranges::contains(data.brushes, &brushNode);
    if (tracked)
    {
      invalidateDecalData(data);
    }
  }
}

void EntityDecalRenderer::invalidateDecalData(EntityDecalData& data) const
{
  // do nothing if the brush data is already marked as invalidated
  if (!data.validated)
  {
    return;
  }

  data.validated = false;

  // if the material doesn't exist, do nothing
  // also do nothing if the VBO storage fields are null, but it shouldn't happen
  if (!data.material || !data.vertexHolderKey || !data.faceIndicesKey)
  {
    return;
  }

  // update the VBO
  m_vertexArray->deleteVerticesWithKey(data.vertexHolderKey);

  const auto faceIndexHolder = m_faces->at(data.material);
  faceIndexHolder->zeroElementsWithKey(data.faceIndicesKey);

  if (!faceIndexHolder->hasValidIndices())
  {
    // there are no indices left to render for this material
    m_faces->erase(data.material);
  }

  data.vertexHolderKey = nullptr;
  data.faceIndicesKey = nullptr;
}

void EntityDecalRenderer::validate()
{
  if (!m_valid)
  {
    clear();

    m_map.worldNode().accept(kdl::overload(
      [](auto&& thisLambda, mdl::WorldNode& worldNode) {
        worldNode.visitChildren(thisLambda);
      },
      [](auto&& thisLambda, mdl::LayerNode& layerNode) {
        layerNode.visitChildren(thisLambda);
      },
      [](auto&& thisLambda, mdl::GroupNode& groupNode) {
        groupNode.visitChildren(thisLambda);
      },
      [&](const mdl::EntityNode& entityNode) { updateEntity(entityNode); },
      [](mdl::BrushNode&) {},
      [](mdl::PatchNode&) {}));

    m_valid = true;
  }

  // update any invalidated entities if required
  for (auto& [ent, data] : m_entities)
  {
    validateDecalData(*ent, data);
  }
}

void EntityDecalRenderer::validateDecalData(
  const mdl::EntityNode& entityNode, EntityDecalData& data) const
{
  if (data.validated)
  {
    // already validated, no need to check again
    return;
  }

  const auto spec = getDecalSpecification(entityNode);
  contract_assert(spec != std::nullopt);

  const auto& editorContext = m_map.editorContext();
  const auto& worldNode = m_map.worldNode();

  // collect all the brush nodes that touch the entity's bbox
  const auto entityBounds = entityNode.physicalBounds();
  const auto intersectors = worldNode.nodeTree().find_intersectors(entityBounds);

  // track them in the entity
  data.brushes.clear();
  for (const auto* node : intersectors)
  {
    const auto* brushNode = dynamic_cast<const mdl::BrushNode*>(node);
    if (brushNode && editorContext.visible(*brushNode))
    {
      data.brushes.push_back(brushNode);
    }
  }

  data.material = m_map.assetManager().materialManager().material(spec->materialName);
  if (!data.material)
  {
    // no decal material was found, don't generate any geometry
    data.validated = true;
    return;
  }

  // `bbox` and methods in the veclib library perform inclusive intersection tests -
  // that is, if two polygons share an edge, plane, or vertex, then they are considered
  // to be intersecting. We need the opposite behaviour when placing decals: when the
  // entity's bounding box 'touches' but doesn't actually intersect through a face, we
  // do not want to place a decal on it. To achieve this logic, we shrink the bounds
  // just a tiny bit so adjacent faces that don't actually breach the entity's bounding
  // box are excluded.
  const auto shrunkBounds = entityBounds.expand(-vm::Cd::almost_zero());

  // create geometry for the decal
  auto vertices = std::vector<Vertex>{};
  auto indices = std::vector<size_t>{};

  for (const auto* brushNode : data.brushes)
  {
    for (const auto& face : brushNode->brush().faces())
    {
      // see if this decal can be projected onto this face
      const auto facePolygon = face.geometry()->vertexPositions();
      if (vm::intersect_bbox_polygon(
            shrunkBounds, facePolygon.begin(), facePolygon.end()))
      {
        contract_assert(data.material);
        const auto decalPolygon =
          createDecalBrushFace(entityNode, *brushNode, face, *data.material);
        if (!decalPolygon.empty())
        {
          // add the geometry to be uploaded into the VBO
          const auto vertexOffset = vertices.size();

          vertices.insert(vertices.end(), decalPolygon.begin(), decalPolygon.end());
          for (size_t i = 0; i < decalPolygon.size() - 2; ++i)
          {
            indices.push_back(vertexOffset);
            indices.push_back(vertexOffset + i + 1);
            indices.push_back(vertexOffset + i + 2);
          }
        }
      }
    }
  }

  if (!vertices.empty() && !indices.empty())
  {
    // upload the geometry into the VBO
    contract_assert(m_vertexArray != nullptr);

    auto [vertBlock, vertDest] =
      m_vertexArray->getPointerToInsertVerticesAt(vertices.size());
    std::memcpy(vertDest, vertices.data(), vertices.size() * sizeof(*vertDest));
    data.vertexHolderKey = vertBlock;

    const auto brushVerticesStartIndex = GLuint(vertBlock->pos);

    auto& faceVboMap = *m_faces;
    auto& holderPtr = faceVboMap[data.material];
    if (!holderPtr)
    {
      // inserts into map!
      holderPtr = std::make_shared<BrushIndexArray>();
    }
    auto [indexBlock, indexDest] =
      holderPtr->getPointerToInsertElementsAt(indices.size());
    auto* currentDest = indexDest;
    for (const auto& i : indices)
    {
      *(currentDest++) = GLuint(brushVerticesStartIndex + i);
    }
    data.faceIndicesKey = indexBlock;
  }

  data.validated = true;
}

void EntityDecalRenderer::render(RenderContext&, RenderBatch& renderBatch)
{
  validate();
  m_faceRenderer.render(renderBatch);
}

} // namespace tb::render
