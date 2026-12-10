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

#include "base/Result.h"
#include "mdl/CircleShape.h"
#include "mdl/Polyhedron3.h"
#include "mdl/RockFormation.h"
#include "mdl/SurfaceAttributes.h"
#include "mdl/UvAttributes.h"

#include "vm/bbox.h"
#include "vm/util.h"

#include <cstdint>
#include <string>
#include <vector>

namespace tb::mdl
{
class Brush;
class ModelFactory;
enum class MapFormat;

class BrushBuilder
{
private:
  MapFormat m_mapFormat;
  const vm::bbox3d m_worldBounds;
  const UvAttributes m_defaultUvAttributes;
  const SurfaceAttributes m_defaultSurfaceAttributes;

public:
  BrushBuilder(MapFormat mapFormat, const vm::bbox3d& worldBounds);
  BrushBuilder(
    MapFormat mapFormat,
    const vm::bbox3d& worldBounds,
    UvAttributes defaultUvAttributes,
    SurfaceAttributes defaultSurfaceAttributes);

  Result<Brush> createCube(double size, const std::string& materialName) const;
  Result<Brush> createCube(
    double size,
    const std::string& leftMaterial,
    const std::string& rightMaterial,
    const std::string& frontMaterial,
    const std::string& backMaterial,
    const std::string& topMaterial,
    const std::string& bottomMaterial) const;

  Result<Brush> createCuboid(
    const vm::vec3d& size, const std::string& materialName) const;
  Result<Brush> createCuboid(
    const vm::vec3d& size,
    const std::string& leftMaterial,
    const std::string& rightMaterial,
    const std::string& frontMaterial,
    const std::string& backMaterial,
    const std::string& topMaterial,
    const std::string& bottomMaterial) const;

  Result<Brush> createCuboid(
    const vm::bbox3d& bounds, const std::string& materialName) const;
  Result<Brush> createCuboid(
    const vm::bbox3d& bounds,
    const std::string& leftMaterial,
    const std::string& rightMaterial,
    const std::string& frontMaterial,
    const std::string& backMaterial,
    const std::string& topMaterial,
    const std::string& bottomMaterial) const;

  Result<Brush> createCylinder(
    const vm::bbox3d& bounds,
    const CircleShape& circleShape,
    vm::axis::type axis,
    const std::string& textureName) const;

  Result<std::vector<Brush>> createHollowCylinder(
    const vm::bbox3d& bounds,
    double thickness,
    const CircleShape& circleShape,
    vm::axis::type axis,
    const std::string& textureName) const;

  Result<Brush> createScalableCylinder(
    const vm::bbox3d& bounds,
    size_t precision,
    vm::axis::type axis,
    const std::string& textureName) const;

  /**
   * Creates a semicircular arch as a band of voussoir (wedge) brushes. The arch is the
   * upper half of a hollow cylinder: its flat springing line sits on the bottom of the
   * bounds and it rises to fill them. `axis` is the tunnel (extrusion) direction; the
   * arch rises along the more vertical of the two remaining axes. `thickness` is the wall
   * thickness of the band. The circle shape selects the same modes as the cylinder
   * shapes.
   */
  Result<std::vector<Brush>> createArch(
    const vm::bbox3d& bounds,
    double thickness,
    const CircleShape& circleShape,
    vm::axis::type axis,
    const std::string& textureName) const;

  /**
   * Creates the spandrels of the arch that `createArch` creates for the same parameters,
   * that is, the brushes that fill the gap between the outside of the arch and its
   * bounds.
   */
  Result<std::vector<Brush>> createSpandrelForArch(
    const vm::bbox3d& bounds,
    double thickness,
    const CircleShape& circleShape,
    vm::axis::type axis,
    const std::string& textureName) const;

  Result<Brush> createCone(
    const vm::bbox3d& bounds,
    const CircleShape& circleShape,
    vm::axis::type axis,
    const std::string& textureName) const;

  Result<Brush> createUvSphere(
    const vm::bbox3d& bounds,
    const CircleShape& circleShape,
    size_t numRings,
    vm::axis::type axis,
    const std::string& textureName) const;

  Result<Brush> createIcoSphere(
    const vm::bbox3d& bounds, size_t iterations, const std::string& textureName) const;

  /**
   * Creates a rock formation of the given type as one or more convex brushes that
   * collectively fill the bounds. `detail` (0-1) makes the formation simpler or more
   * complex in a type-specific way, for example by the number of boulder faces, strata
   * layers or crystal shards. Larger bounds make the formation more complex at the same
   * detail. All vertices are snapped to the integer grid, except for those of the slanted
   * tops of columns and basalt, so fractional bounds are only filled up to the nearest
   * integer coordinates within them. Pieces that snapping flattens are left out, so thin
   * or small bounds may yield fewer brushes, or none at all.
   */
  Result<std::vector<Brush>> createRockFormation(
    const vm::bbox3d& bounds,
    RockType type,
    double detail,
    uint32_t seed,
    const std::string& textureName) const;

  Result<Brush> createBrush(
    const std::vector<vm::vec3d>& points, const std::string& materialName) const;
  /**
   * Creates a brush from the given polyhedron. A face that lies on a plane of a face of
   * one of the given source brushes takes that face's plane points; see
   * findPointsOnPlane. The other faces take their points from their vertices.
   */
  Result<Brush> createBrush(
    const Polyhedron3& polyhedron,
    const std::string& materialName,
    const std::vector<const Brush*>& sourceBrushes = {}) const;
};

} // namespace tb::mdl
