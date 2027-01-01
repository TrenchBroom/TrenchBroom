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

#include "mdl/PatchUtils.h"

#include "gl/Material.h"
#include "gl/Texture.h"
#include "mdl/BezierPatch.h"
#include "mdl/BrushFace.h"
#include "mdl/UvAttributes.h"
#include "mdl/UvCoordSystem.h"
#include "mdl/UvUtils.h"

#include "kd/contracts.h"
#include "kd/ranges/cartesian_product_view.h"
#include "kd/ranges/cyclic_adjacent_transform_view.h"
#include "kd/ranges/to.h"
#include "kd/result.h"

#include "vm/constants.h"
#include "vm/distance.h"
#include "vm/intersection.h"
#include "vm/line.h"
#include "vm/mat.h"
#include "vm/mat_ext.h"
#include "vm/plane.h"
#include "vm/quat.h"
#include "vm/scalar.h"
#include "vm/segment.h"
#include "vm/vec.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <numeric>
#include <optional>
#include <ranges>
#include <tuple>
#include <vector>

namespace tb::mdl
{
namespace
{

BezierPatch makePatch(
  const BrushFace& face,
  const size_t pointRowCount,
  const size_t pointColumnCount,
  const vm::vec3d& c0,
  const vm::vec3d& c1,
  const vm::vec3d& c2,
  const vm::vec3d& c3)
{
  auto controlPoints = std::vector<BezierPatch::Point>{};
  controlPoints.reserve(pointRowCount * pointColumnCount);

  for (size_t i = 0; i < pointRowCount; ++i)
  {
    const auto s = double(i) / double(pointRowCount - 1);
    for (size_t j = 0; j < pointColumnCount; ++j)
    {
      const auto t = double(j) / double(pointColumnCount - 1);

      // Bilinear interpolation of the four corners:
      // B(s,t) = (1-s)(1-t)*c0 + (1-s)*t*c1 + s*t*c2 + s*(1-t)*c3
      //
      // Corner layout:
      //   c0 = (row=0,    col=0   )
      //   c1 = (row=0,    col=last)
      //   c2 = (row=last, col=last)
      //   c3 = (row=last, col=0   )
      const auto pos =
        (1.0 - s) * (1.0 - t) * c0 + (1.0 - s) * t * c1 + s * t * c2 + s * (1.0 - t) * c3;

      const auto uv = vm::vec2d{face.uvCoords(pos)};
      controlPoints.push_back(
        BezierPatch::Point{pos.x(), pos.y(), pos.z(), uv.x(), uv.y()});
    }
  }

  return BezierPatch{
    pointRowCount, pointColumnCount, std::move(controlPoints), face.materialName()};
}

double measureAngle(
  const vm::vec3d& v0, const vm::vec3d& v1, const vm::vec3d& v2, const vm::vec3d& normal)
{
  return vm::measure_angle(v0 - v1, v2 - v1, normal);
}

// Computes the variance of the internal angles (in radians) of a quad
double computeQuadAngleSymmetryScore(
  const vm::vec3d& v0,
  const vm::vec3d& v1,
  const vm::vec3d& v2,
  const vm::vec3d& v3,
  const vm::vec3d& normal)
{
  const auto a0 = measureAngle(v3, v0, v1, normal);
  const auto a1 = measureAngle(v0, v1, v2, normal);
  const auto a2 = measureAngle(v1, v2, v3, normal);
  const auto a3 = measureAngle(v2, v3, v0, normal);
  return vm::variance(a0, a1, a2, a3);
}

// Computes the variance of the edge lengths of a quad
double computeQuadEdgeSymmetryScore(
  const vm::vec3d& v0, const vm::vec3d& v1, const vm::vec3d& v2, const vm::vec3d& v3)
{
  const auto e0 = vm::length(v1 - v0);
  const auto e1 = vm::length(v2 - v1);
  const auto e2 = vm::length(v3 - v2);
  const auto e3 = vm::length(v0 - v3);
  return vm::variance(e0, e1, e2, e3);
}

// Combines angle and edge symmetry scores for a quad
auto computeQuadSymmetryScore(
  const vm::vec3d& v0,
  const vm::vec3d& v1,
  const vm::vec3d& v2,
  const vm::vec3d& v3,
  const vm::vec3d& normal)
{
  const auto angleScore = computeQuadAngleSymmetryScore(v0, v1, v2, v3, normal);
  const auto edgeScore = computeQuadEdgeSymmetryScore(v0, v1, v2, v3);
  return std::tuple{angleScore, edgeScore};
}

auto selectStartVertex(std::vector<vm::vec3d> vertices, const vm::vec3d& normal)
{
  std::ranges::reverse(vertices);

  if (vertices.size() >= 4)
  {
    // For quads and higher, try all possible consecutive quads and pick the most
    // symmetric
    const auto scores =
      vertices
      | kdl::views::cyclic_adjacent_transform<4>(
        [&](const auto& v0, const auto& v1, const auto& v2, const auto& v3) {
          return computeQuadSymmetryScore(v0, v1, v2, v3, normal);
        })
      | kdl::ranges::to<std::vector>();

    const auto bestStartIndex =
      std::ranges::distance(scores.begin(), std::ranges::min_element(scores));

    // Rotate so that bestStart is first
    std::ranges::rotate(vertices, std::next(vertices.begin(), bestStartIndex));
  }

  return vertices;
}

/*
 * The functions below resample a Bezier patch onto a different number of control points
 * by performing an L2 (least squares) projection of its surface onto the new control
 * point grid, rather than naively sampling the surface and using those samples as control
 * points.
 *
 * Every new control point is computed so that the resulting patch is the best possible
 * least squares approximation of the original surface, given that the four corners of
 * each new sub-surface must lie exactly on the original surface (this is an inherent
 * property of how a Bezier patch's corners interpolate its boundary). Concretely, for
 * each new sub-surface, we determine its 9 control points in this order:
 * - the 4 corners, by directly evaluating the original surface (always exact)
 * - the 4 edge midpoints, each fit along a single direction with both adjacent corners
 *   fixed
 * - the center point, fit in both directions at once with the other 8 points fixed
 *
 * The needed integrals are computed via Gauss-Legendre quadrature, split into pieces at
 * the boundaries of the original patch's sub-surfaces. This keeps each piece's integrand
 * an exact low degree polynomial, so the projection reproduces the original surface
 * exactly whenever that is mathematically possible (in particular, whenever the new
 * sub-surface boundaries are a superset of the original ones, e.g. resampling at the same
 * resolution, or refining to a multiple of the original sub-surface count), and yields
 * the closest quadratic approximation otherwise.
 */

// 3-point Gauss-Legendre quadrature nodes and weights on [0, 1]
const auto gaussLegendreNodes = std::array<double, 3>{
  0.5 - 0.5 * std::sqrt(3.0 / 5.0), 0.5, 0.5 + 0.5 * std::sqrt(3.0 / 5.0)};
const auto gaussLegendreWeights =
  std::array<double, 3>{5.0 / 18.0, 8.0 / 18.0, 5.0 / 18.0};

/*
 * Returns the original patch's sub-surface boundaries (excluding 0 and 1) that lie
 * strictly between a and b, used to split an integral into pieces with exact polynomial
 * integrands.
 *
 * For example, with oldSubSurfaceCount = 3 (old boundaries at 1/3 and 2/3):
 * - (a, b) = (0, 1), the whole domain: returns {1/3, 2/3}, both boundaries.
 * - (a, b) = (0, 0.5), a new sub-surface covering only the first old one and part of the
 *   second: returns {1/3}; 2/3 lies outside [a, b] and is excluded.
 * - (a, b) = (0.5, 1): returns {2/3}; 1/3 lies outside [a, b] and is excluded.
 *
 * With oldSubSurfaceCount = 2 (old boundary at 0.5): (a, b) = (0.5, 1) returns {};
 * the only old boundary coincides with the new one's own corner at a, so it is excluded
 * rather than producing a redundant split there.
 */
std::vector<double> subSurfaceBoundariesWithin(
  const double a, const double b, const size_t oldSubSurfaceCount)
{
  static constexpr auto epsilon = 1e-9;

  auto result = std::vector<double>{};
  for (size_t k = 1; k < oldSubSurfaceCount; ++k)
  {
    const auto boundary = double(k) / double(oldSubSurfaceCount);
    if (boundary > a + epsilon && boundary < b - epsilon)
    {
      result.push_back(boundary);
    }
  }
  return result;
}

/*
 * Computes the new edge control point between cornerA (at parameter a) and cornerB (at
 * parameter b), fitting it to the original patch's surface along the given direction with
 * the corners held fixed. fixedOther is the patch's other (constant) parameter.
 */
BezierPatch::Point fitEdgeControlPoint(
  const BezierPatch& patch,
  const double a,
  const double b,
  const double fixedOther,
  const bool varyingIsColumn,
  const size_t oldSubSurfaceCount,
  const BezierPatch::Point& cornerA,
  const BezierPatch::Point& cornerB)
{
  const auto sample = [&](const double t) {
    return varyingIsColumn ? patch.evaluateAt(t, fixedOther)
                           : patch.evaluateAt(fixedOther, t);
  };

  auto bounds = subSurfaceBoundariesWithin(a, b, oldSubSurfaceCount);
  bounds.insert(bounds.begin(), a);
  bounds.push_back(b);

  // The closed form factors below (15, 0.75) assume integration with respect to the local
  // parameter s in [0, 1], not the global parameter t in [a, b], so each cell's
  // contribution is weighted by width / (b - a) rather than just width.
  const auto intervalWidth = b - a;

  auto integral = BezierPatch::Point{};
  for (size_t i = 0; i + 1 < bounds.size(); ++i)
  {
    const auto lo = bounds[i];
    const auto width = bounds[i + 1] - lo;
    for (size_t g = 0; g < 3; ++g)
    {
      const auto t = lo + gaussLegendreNodes[g] * width;
      const auto localS = (t - a) / (b - a);
      const auto weight =
        gaussLegendreWeights[g] * (width / intervalWidth) * localS * (1.0 - localS);
      integral = integral + weight * sample(t);
    }
  }

  // A quadratic Bezier curve B(s) = (1-s)^2 P0 + 2s(1-s) P1 + s^2 P2 is linear in P1, so
  // minimizing the L2 error integral_0^1 (B(s) - f(s))^2 ds over P1 alone means setting
  // its derivative with respect to P1 to zero, i.e. integral_0^1 (B(s) - f(s)) * s(1-s)
  // ds = 0 (the constant factor 2 from the chain rule drops out as it doesn't affect the
  // root). Substituting B(s) and using the standard Beta-function integrals
  // integral_0^1 s(1-s)^3 ds = integral_0^1 s^3(1-s) ds = 1/20 and
  // integral_0^1 s^2(1-s)^2 ds = 1/30 to evaluate the P0, P1 and P2 terms gives:
  //   (1/20)(P0 + P2) + (1/15) P1 = integral_0^1 f(s) * s(1-s) ds =: integral
  // which rearranges to the closed form used here:
  //   P1 = 15 * integral - 0.75 * (P0 + P2)
  return 15.0 * integral - 0.75 * (cornerA + cornerB);
}

/*
 * Computes the new center control point of a sub-surface spanning [uA, uB] x [vA, vB],
 * fitting it to the original patch's surface with the other 8 control points of the
 * sub-surface held fixed.
 */
BezierPatch::Point fitCenterControlPoint(
  const BezierPatch& patch,
  const double uA,
  const double uB,
  const size_t oldColumnSubSurfaceCount,
  const double vA,
  const double vB,
  const size_t oldRowSubSurfaceCount,
  const BezierPatch::Point& corner00,
  const BezierPatch::Point& corner02,
  const BezierPatch::Point& corner20,
  const BezierPatch::Point& corner22,
  const BezierPatch::Point& edge01,
  const BezierPatch::Point& edge21,
  const BezierPatch::Point& edge10,
  const BezierPatch::Point& edge12)
{
  auto uBounds = subSurfaceBoundariesWithin(uA, uB, oldColumnSubSurfaceCount);
  uBounds.insert(uBounds.begin(), uA);
  uBounds.push_back(uB);

  auto vBounds = subSurfaceBoundariesWithin(vA, vB, oldRowSubSurfaceCount);
  vBounds.insert(vBounds.begin(), vA);
  vBounds.push_back(vB);

  // As in fitEdgeControlPoint, the closed form factors assume integration with respect to
  // the local parameters s, t in [0, 1], so each cell's contribution is weighted by
  // width / intervalWidth rather than just width, in both directions.
  const auto uIntervalWidth = uB - uA;
  const auto vIntervalWidth = vB - vA;

  auto integral = BezierPatch::Point{};
  for (size_t vi = 0; vi + 1 < vBounds.size(); ++vi)
  {
    const auto vLo = vBounds[vi];
    const auto vWidth = vBounds[vi + 1] - vLo;
    for (size_t vg = 0; vg < 3; ++vg)
    {
      const auto v = vLo + gaussLegendreNodes[vg] * vWidth;
      const auto localT = (v - vA) / (vB - vA);
      const auto weightV =
        gaussLegendreWeights[vg] * (vWidth / vIntervalWidth) * localT * (1.0 - localT);

      for (size_t ui = 0; ui + 1 < uBounds.size(); ++ui)
      {
        const auto uLo = uBounds[ui];
        const auto uWidth = uBounds[ui + 1] - uLo;
        for (size_t ug = 0; ug < 3; ++ug)
        {
          const auto u = uLo + gaussLegendreNodes[ug] * uWidth;
          const auto localS = (u - uA) / (uB - uA);
          const auto weightU = gaussLegendreWeights[ug] * (uWidth / uIntervalWidth)
                               * localS * (1.0 - localS);

          integral = integral + (weightV * weightU) * patch.evaluateAt(u, v);
        }
      }
    }
  }

  // Analogous to fitEdgeControlPoint, but for the biquadratic surface B(s,t) = sum_i
  // sum_j Bi(s) Bj(t) Pij, where B0, B1, B2 are the quadratic Bernstein basis functions.
  // Setting the derivative with respect to the center point P11 to zero and expanding
  // B(s,t) reduces, term by term, to the same three 1D integrals used above (1/20 for the
  // B0 and B2 terms, 1/15 for the B1 term), applied independently to s and t:
  //
  //   (1/20 * 1/20) cornerSum + (1/20 * 1/15) edgeSum + (1/15 * 1/15) P11
  //  = integral_0^1 integral_0^1 f(s,t) * s(1-s) t(1-t) ds dt =: integral
  //
  // where cornerSum and edgeSum below sum the 4 corner and 4 edge control points
  // respectively (each corner contributes a 1/20 * 1/20 = 1/400 term, each edge a 1/20 *
  // 1/15 = 1/300 term). Rearranging for P11 gives: P11 = 225 * integral - 0.5625 *
  // cornerSum - 0.75 * edgeSum (225 = 1 / (1/15)^2, 0.5625 = (1/400) * 225, 0.75 =
  // (1/300) * 225)
  const auto cornerSum = corner00 + corner02 + corner20 + corner22;
  const auto edgeSum = edge01 + edge21 + edge10 + edge12;
  return 225.0 * integral - 0.5625 * cornerSum - 0.75 * edgeSum;
}

/*
 * The functions below unfold the control points of a patch into the plane of a brush face
 * so that the face's UV alignment can be evaluated there. Evaluating it at the original
 * positions would collapse the UV coordinates wherever the patch is perpendicular to the
 * face.
 */

/*
 * The control points of a patch, arranged in lines so that the first line is the border
 * that runs along a target, e.g. a brush face, starting at the end that is closer to the
 * target. Two adjacent lines form a strip of quads.
 *
 * The lines are the rows of the patch, or its columns if transposed. A patch can only be
 * unfolded if its lines run parallel to its bends.
 */
struct ControlNet
{
  const BezierPatch& patch;
  bool flipRows;
  bool flipColumns;
  bool transposed;

  size_t lineCount() const
  {
    return transposed ? patch.pointColumnCount() : patch.pointRowCount();
  }

  size_t lineLength() const
  {
    return transposed ? patch.pointRowCount() : patch.pointColumnCount();
  }

  size_t index(const size_t line, const size_t i) const
  {
    const auto row = transposed ? i : line;
    const auto column = transposed ? line : i;
    return (flipRows ? patch.pointRowCount() - 1 - row : row) * patch.pointColumnCount()
           + (flipColumns ? patch.pointColumnCount() - 1 - column : column);
  }

  vm::vec3d position(const size_t line, const size_t i) const
  {
    return patch.controlPoints()[index(line, i)].xyz();
  }

  vm::vec2d uvCoords(const size_t line, const size_t i) const
  {
    return vm::slice<2>(patch.controlPoints()[index(line, i)], 3);
  }

  // 1 if the front of the patch faces cross(line direction, point direction), -1
  // otherwise
  double orientation() const
  {
    return (flipRows != flipColumns) != transposed ? -1.0 : 1.0;
  }

  // Not normalized, and zero if the quad is degenerate
  vm::vec3d quadNormal(const size_t line, const size_t i) const
  {
    return orientation()
           * vm::cross(
             position(line + 1, i) - position(line, i + 1),
             position(line + 1, i + 1) - position(line, i));
  }
};

double distanceToPolygon(const std::vector<vm::vec3d>& vertices, const vm::vec3d& point)
{
  return std::ranges::min(
    vertices
    | kdl::views::cyclic_adjacent_transform<2>([&](const auto& v0, const auto& v1) {
        return v0 != v1 ? vm::distance(vm::segment3d{v0, v1}, point).distance
                        : vm::distance(v0, point);
      }));
}

double distanceToFace(const BrushFace& face, const vm::vec3d& point)
{
  const auto vertices = face.vertexPositions();
  const auto projectedPoint = face.boundary().project_point(point);
  return vm::polygon_contains_point(
           projectedPoint, face.normal(), vertices.begin(), vertices.end())
           ? vm::distance(projectedPoint, point)
           : distanceToPolygon(vertices, point);
}

std::vector<vm::vec3d> borderPositions(const BezierPatch& patch)
{
  const auto lastRow = patch.pointRowCount() - 1;
  const auto lastColumn = patch.pointColumnCount() - 1;

  auto result = std::vector<vm::vec3d>{};
  for (size_t column = 0; column < lastColumn; ++column)
  {
    result.push_back(patch.controlPoint(0, column).xyz());
  }
  for (size_t row = 0; row < lastRow; ++row)
  {
    result.push_back(patch.controlPoint(row, lastColumn).xyz());
  }
  for (size_t column = lastColumn; column > 0; --column)
  {
    result.push_back(patch.controlPoint(lastRow, column).xyz());
  }
  for (size_t row = lastRow; row > 0; --row)
  {
    result.push_back(patch.controlPoint(row, 0).xyz());
  }
  return result;
}

double lineLength(const ControlNet& net, const size_t line)
{
  auto result = 0.0;
  for (size_t i = 0; i < net.lineLength() - 1; ++i)
  {
    result += vm::distance(net.position(line, i), net.position(line, i + 1));
  }
  return result;
}

/*
 * The first line of the returned control net is the border of the patch that runs along
 * the target, i.e. the one whose points are closest to the target on average.
 *
 * distanceToTarget returns the distance between a given point and the target.
 */
ControlNet makeControlNet(const BezierPatch& patch, const auto& distanceToTarget)
{
  const auto averageDistance = [&](const ControlNet& net) {
    auto sum = 0.0;
    for (size_t i = 0; i < net.lineLength(); ++i)
    {
      sum += distanceToTarget(net.position(0, i));
    }
    return sum / double(net.lineLength());
  };

  // All points of a border can coincide, e.g. at the tip of a dome. Such a border can
  // touch the target, but it doesn't run along the target.
  const auto isPoint = [](const ControlNet& net) {
    return lineLength(net, 0) <= vm::Cd::almost_zero();
  };

  const auto borders = std::array<ControlNet, 4>{{
    {patch, false, false, false},
    {patch, true, false, false},
    {patch, false, false, true},
    {patch, false, true, true},
  }};
  const auto border = *std::ranges::min_element(borders, {}, [&](const auto& net) {
    return std::tuple{isPoint(net), averageDistance(net)};
  });

  auto reversedBorder = border;
  (border.transposed ? reversedBorder.flipRows : reversedBorder.flipColumns) = true;

  return distanceToTarget(reversedBorder.position(0, 0))
             < distanceToTarget(border.position(0, 0))
           ? reversedBorder
           : border;
}

/*
 * Returns the rotation about the intersection of the given planes that maps the first
 * plane onto the second. Returns the identity if the planes are parallel.
 */
vm::mat4x4d rotatePlaneOntoPlane(const vm::plane3d& from, const vm::plane3d& to)
{
  // Small angles must not be ignored because they add up if a patch has many strips. This
  // rules out constructing the quaternion from the two normals.
  constexpr auto MinSin = 1e-6;

  const auto sin = vm::length(vm::cross(from.normal, to.normal));
  const auto seam =
    sin > MinSin ? vm::intersect_plane_plane(from, to) : std::optional<vm::line3d>{};
  if (!seam)
  {
    return vm::mat4x4d::identity();
  }

  const auto angle = std::atan2(sin, vm::dot(from.normal, to.normal));
  return vm::translation_matrix(seam->point)
         * vm::rotation_matrix(vm::quatd{seam->direction, angle})
         * vm::translation_matrix(-seam->point);
}

/*
 * Returns the normals of the quads between the given line and the next. Skips quads that
 * don't have an area. The normals aren't normalized.
 */
std::vector<vm::vec3d> computeQuadNormals(const ControlNet& net, const size_t line)
{
  return std::views::iota(size_t{0}, net.lineLength() - 1)
         | std::views::transform([&](const auto i) { return net.quadNormal(line, i); })
         | std::views::filter(
           [](const auto& normal) { return !vm::is_zero(normal, vm::Cd::almost_zero()); })
         | kdl::ranges::to<std::vector>();
}

/*
 * Returns the normal of a strip with the given quad normals, or nullopt if the strip
 * isn't flat, i.e. if the cosine of the angle between the normal of any of its quads and
 * the normal of the strip is less than minCos.
 */
std::optional<vm::vec3d> computeStripNormal(
  const std::vector<vm::vec3d>& quadNormals, const double minCos)
{
  const auto sum =
    std::accumulate(quadNormals.begin(), quadNormals.end(), vm::vec3d{0, 0, 0});
  const auto isFlat = std::ranges::all_of(quadNormals, [&](const auto& quadNormal) {
    return vm::dot(quadNormal, sum) >= minCos * vm::length(quadNormal) * vm::length(sum);
  });
  return isFlat ? std::optional{vm::normalize(sum)} : std::nullopt;
}

/*
 * Returns the normals of the strips of the given control net, or nullopt if any strip
 * isn't flat. Degenerate strips receive the normal of an adjacent strip.
 */
std::optional<std::vector<vm::vec3d>> computeStripNormals(
  const ControlNet& net, const double minCos)
{
  auto normals = std::vector<vm::vec3d>{};
  auto degenerateCount = size_t{0};

  for (size_t line = 0; line < net.lineCount() - 1; ++line)
  {
    const auto quadNormals = computeQuadNormals(net, line);
    if (quadNormals.empty())
    {
      if (normals.empty())
      {
        ++degenerateCount;
      }
      else
      {
        normals.push_back(normals.back());
      }
      continue;
    }

    const auto stripNormal = computeStripNormal(quadNormals, minCos);
    if (!stripNormal)
    {
      return std::nullopt;
    }

    normals.push_back(*stripNormal);
  }

  if (normals.empty())
  {
    return std::nullopt;
  }

  normals.insert(normals.begin(), degenerateCount, vm::vec3d{normals.front()});
  return normals;
}

/*
 * Unfolds a control net that consists of flat strips by rotating every strip into the
 * plane of its predecessor, and the first strip into the given plane. This preserves all
 * distances and angles.
 */
std::vector<vm::vec3d> unfoldStrips(
  const ControlNet& net,
  const std::vector<vm::vec3d>& stripNormals,
  const vm::plane3d& facePlane)
{
  auto result = std::vector<vm::vec3d>(net.patch.controlPoints().size());

  auto previousPlane = facePlane;
  auto transformation = vm::mat4x4d::identity();
  for (size_t line = 0; line < net.lineCount(); ++line)
  {
    // The last line belongs to the same strip as its predecessor
    if (line < stripNormals.size())
    {
      const auto stripPlane = vm::plane3d{net.position(line, 0), stripNormals[line]};
      transformation = transformation * rotatePlaneOntoPlane(stripPlane, previousPlane);
      previousPlane = stripPlane;
    }

    for (size_t i = 0; i < net.lineLength(); ++i)
    {
      result[net.index(line, i)] = transformation * net.position(line, i);
    }
  }

  return result;
}

/*
 * Lays out a control net that bends in both directions as a rectangular grid in the given
 * plane. Such a net can't be unfolded without distortion. The distances along the lines
 * are taken from the first line so that the material continues seamlessly there, and the
 * lines are separated by their average distance.
 */
std::vector<vm::vec3d> layOutAsGrid(const ControlNet& net, const vm::plane3d& facePlane)
{
  const auto quads = kdl::views::cartesian_product(
    std::views::iota(size_t{0}, net.lineCount() - 1),
    std::views::iota(size_t{0}, net.lineLength() - 1));
  const auto isDegenerate = [&](const auto& quad) {
    const auto [line, i] = quad;
    return vm::is_zero(net.quadNormal(line, i), vm::Cd::almost_zero());
  };

  const auto iFirstQuad = std::ranges::find_if_not(quads, isDegenerate);
  if (iFirstQuad == quads.end())
  {
    return net.patch.controlPoints()
           | std::views::transform([](const auto& point) { return point.xyz(); })
           | kdl::ranges::to<std::vector>();
  }

  const auto pointDistance = [&](const size_t line, const size_t i) {
    return vm::distance(net.position(line, i), net.position(line, i + 1));
  };

  // Unfold the first quad to determine the origin and the directions of the grid
  const auto [firstLine, firstPoint] = *iFirstQuad;
  const auto quadPlane = vm::plane3d{
    net.position(firstLine, firstPoint),
    vm::normalize(net.quadNormal(firstLine, firstPoint))};
  const auto transformation = rotatePlaneOntoPlane(quadPlane, facePlane);
  const auto rotation = vm::strip_translation(transformation);

  const auto edgeLine = pointDistance(firstLine, firstPoint) > vm::Cd::almost_zero()
                          ? firstLine
                          : firstLine + 1;
  const auto pointDirection = vm::normalize(
    rotation
    * (net.position(edgeLine, firstPoint + 1) - net.position(edgeLine, firstPoint)));
  const auto lineDirection =
    net.orientation() * vm::cross(pointDirection, rotation * quadPlane.normal);

  auto pointOffsets = std::vector<double>{0.0};
  for (size_t i = 0; i < net.lineLength() - 1; ++i)
  {
    // Some of the points can coincide in the first line
    auto line = size_t{0};
    while (line < net.lineCount() - 1 && pointDistance(line, i) <= vm::Cd::almost_zero())
    {
      ++line;
    }
    pointOffsets.push_back(pointOffsets.back() + pointDistance(line, i));
  }

  auto lineOffsets = std::vector<double>{0.0};
  for (size_t line = 0; line < net.lineCount() - 1; ++line)
  {
    auto sum = 0.0;
    for (size_t i = 0; i < net.lineLength(); ++i)
    {
      sum += vm::distance(net.position(line, i), net.position(line + 1, i));
    }
    lineOffsets.push_back(lineOffsets.back() + sum / double(net.lineLength()));
  }

  const auto origin = transformation * net.position(0, 0);
  auto result = std::vector<vm::vec3d>(net.patch.controlPoints().size());
  for (size_t line = 0; line < net.lineCount(); ++line)
  {
    for (size_t i = 0; i < net.lineLength(); ++i)
    {
      result[net.index(line, i)] =
        origin + lineOffsets[line] * lineDirection + pointOffsets[i] * pointDirection;
    }
  }
  return result;
}

std::vector<vm::vec3d> unfoldControlPoints(
  const ControlNet& net, const vm::plane3d& targetPlane)
{
  const auto transposedNet =
    ControlNet{net.patch, net.flipRows, net.flipColumns, !net.transposed};

  // Allow for small deviations because control points are often snapped to the grid, but
  // prefer an exact result. Otherwise, a gentle bend along the lines would be ignored.
  for (const auto minCos : {0.9999, 0.99})
  {
    for (const auto& candidate : {net, transposedNet})
    {
      if (const auto stripNormals = computeStripNormals(candidate, minCos))
      {
        return unfoldStrips(candidate, *stripNormals, targetPlane);
      }
    }
  }

  return layOutAsGrid(net, targetPlane);
}

/*
 * Unfolds the given control net into the given plane and sets the UV coordinates of every
 * control point by calling getUvCoords with its unfolded position.
 */
BezierPatch unfoldAndSetUvCoords(
  const ControlNet& net, const vm::plane3d& targetPlane, const auto& getUvCoords)
{
  const auto positions = unfoldControlPoints(net, targetPlane);

  auto result = net.patch;
  for (size_t row = 0; row < result.pointRowCount(); ++row)
  {
    for (size_t col = 0; col < result.pointColumnCount(); ++col)
    {
      const auto position = positions[row * result.pointColumnCount() + col];
      const auto uv = vm::vec2d{getUvCoords(targetPlane.project_point(position))};

      auto& point = result.controlPoint(row, col);
      point[3] = uv.x();
      point[4] = uv.y();
    }
  }
  return result;
}

/*
 * The plane and the UV alignment of a patch at one of its borders. The lengths of the
 * axes are the change of the UV coordinates per unit.
 */
struct BorderUvAlignment
{
  vm::plane3d plane;
  vm::vec3d uAxis;
  vm::vec3d vAxis;
  vm::vec3d anchor;
  vm::vec2d anchorUvCoords;

  vm::vec2d uvCoords(const vm::vec3d& point) const
  {
    const auto delta = point - anchor;
    return anchorUvCoords + vm::vec2d{vm::dot(delta, uAxis), vm::dot(delta, vAxis)};
  }
};

/*
 * Returns the UV alignment of a patch at the first line of the given control net, or
 * nullopt if the patch has no area or if its UV coordinates don't span an area there.
 *
 * distanceToTarget returns the distance between a given point and the target. If the
 * border is curved, then the alignment is taken from its edge that is closest to the
 * target.
 */
std::optional<BorderUvAlignment> computeBorderUvAlignment(
  const ControlNet& net, const auto& distanceToTarget)
{
  constexpr auto MinStraightness = 0.9999;
  constexpr auto MinUvSin = 1e-3;

  const auto lines = std::views::iota(size_t{0}, net.lineCount() - 1);
  const auto iLine = std::ranges::find_if(
    lines, [&](const auto line) { return !computeQuadNormals(net, line).empty(); });
  if (iLine == lines.end())
  {
    return std::nullopt;
  }

  const auto line = *iLine;
  const auto position = [&](const size_t i) { return net.position(line, i); };
  const auto step = [&](const size_t i) {
    return net.position(line + 1, i) - net.position(line, i);
  };
  const auto uvStep = [&](const size_t i) {
    return net.uvCoords(line + 1, i) - net.uvCoords(line, i);
  };

  auto first = size_t{0};
  auto last = net.lineLength() - 1;

  const auto isStraight = vm::distance(position(first), position(last))
                          >= MinStraightness * lineLength(net, line);
  if (!isStraight)
  {
    first = std::ranges::min(
      std::views::iota(size_t{0}, net.lineLength() - 1), {}, [&](const auto i) {
        const auto hasArea = !vm::is_zero(net.quadNormal(line, i), vm::Cd::almost_zero());
        return std::tuple{
          !hasArea, distanceToTarget((position(i) + position(i + 1)) / 2.0)};
      });
    last = first + 1;
  }

  const auto edge = position(last) - position(first);
  const auto uvEdge = net.uvCoords(line, last) - net.uvCoords(line, first);

  auto averageStep = vm::vec3d{0, 0, 0};
  auto averageUvStep = vm::vec2d{0, 0};
  for (size_t i = first; i <= last; ++i)
  {
    averageStep = averageStep + step(i) / double(last - first + 1);
    averageUvStep = averageUvStep + uvStep(i) / double(last - first + 1);
  }

  if (!computeStripNormal(computeQuadNormals(net, line), 0.9999))
  {
    // The patch also bends along the border, so the distance to the next line can vary,
    // e.g. between the inner and the outer side of an elbow
    auto lengthSum = 0.0;
    auto uvLengthSum = 0.0;
    for (size_t i = 0; i < net.lineLength(); ++i)
    {
      lengthSum += vm::length(step(i));
      uvLengthSum += vm::length(uvStep(i));
    }
    averageStep = averageStep * lengthSum / vm::length(averageStep);
    averageUvStep = averageUvStep * uvLengthSum / vm::length(averageUvStep);
  }

  const auto cross = vm::cross(edge, averageStep);
  if (vm::is_zero(cross, vm::Cd::almost_zero()))
  {
    return std::nullopt;
  }

  // These yield 1 for the edge and 0 for the step, and vice versa
  const auto edgeAxis = vm::cross(averageStep, cross) / vm::squared_length(cross);
  const auto stepAxis = vm::cross(cross, edge) / vm::squared_length(cross);

  const auto uAxis = uvEdge.x() * edgeAxis + averageUvStep.x() * stepAxis;
  const auto vAxis = uvEdge.y() * edgeAxis + averageUvStep.y() * stepAxis;

  // Written such that this also catches NaN
  const auto uvSin =
    vm::length(vm::cross(uAxis, vAxis)) / (vm::length(uAxis) * vm::length(vAxis));
  if (!(uvSin >= MinUvSin))
  {
    return std::nullopt;
  }

  return BorderUvAlignment{
    vm::plane3d{position(first), -net.orientation() * vm::normalize(cross)},
    uAxis,
    vAxis,
    position(first),
    net.uvCoords(line, first)};
}

/*
 * Returns the UV attributes of the given face if it had the given UV alignment, with the
 * normalized axes of the alignment as its UV axes.
 */
UvAttributes makeUvAttributes(
  const BorderUvAlignment& alignment,
  const gl::Texture* texture,
  UvCoordSystem defaultUvCoordSystem)
{
  const auto textureSize =
    texture ? vm::max(texture->sizef(), vm::vec2f{1, 1}) : vm::vec2f{1, 1};

  const auto uAxis = vm::normalize(alignment.uAxis);
  const auto vAxis = vm::normalize(alignment.vAxis);
  const auto uvNormal = vm::normalize(vm::cross(uAxis, vAxis));

  const auto scale =
    vm::vec2f{
      vm::vec2d{1.0 / vm::length(alignment.uAxis), 1.0 / vm::length(alignment.vAxis)}}
    / textureSize;
  const auto offset = vm::vec2f{alignment.anchorUvCoords} * textureSize
                      - computeUvCoords(alignment.anchor, uAxis, vAxis, scale);

  // The rotation is relative to the default axes. Their U axis is flipped if the UV axes
  // are mirrored, as is the case for half of the axis aligned UV coordinate systems.
  defaultUvCoordSystem.reset(alignment.plane.normal);
  const auto isMirrored = vm::dot(uvNormal, alignment.plane.normal) > 0.0;
  const auto defaultUAxis = (isMirrored ? -1.0 : 1.0) * defaultUvCoordSystem.uAxis();
  const auto rotation = vm::to_degrees(vm::measure_angle(uAxis, defaultUAxis, uvNormal));

  return UvAttributes{
    modOffset(offset, textureSize),
    scale,
    float(vm::normalize_degrees(vm::correct(rotation)))};
}

} // namespace

std::vector<BezierPatch> createPatch(
  const BrushFace& face, const size_t pointRowCount, const size_t pointColumnCount)
{
  contract_assert(pointRowCount > 2 && pointRowCount % 2 == 1);
  contract_assert(pointColumnCount > 2 && pointColumnCount % 2 == 1);

  const auto n = face.vertexCount();
  contract_assert(n >= 3);

  const auto vertices = selectStartVertex(face.vertexPositions(), face.normal());

  // Clip the polygon into quads by starting with (V[0],V[1],V[2],V[3]) and then
  // repeatedly extending outward by one vertex on each side of the current quad's
  // diagonal (the one side of the quad that is not a boundary edge of the face):
  //
  //   (V[0],V[1],V[2],V[3]), (V[N-1],V[0],V[3],V[4]), (V[N-2],V[N-1],V[4],V[5]), ...
  //
  // Each new quad shares the previous quad's diagonal (never a boundary edge) with it,
  // so the patches tile the polygon exactly, without overlap or gaps. If a single vertex
  // is left over, it becomes the apex of a degenerate (triangular) patch closing the same
  // diagonal as the last quad.
  //
  // Total patch count: floor((N-1)/2)

  const auto patchCount = (n - 1) / 2;
  auto patches = std::vector<BezierPatch>{};
  patches.reserve(patchCount);

  if (n == 3)
  {
    patches.push_back(makePatch(
      face,
      pointRowCount,
      pointColumnCount,
      vertices[1],
      vertices[2],
      vertices[0],
      vertices[0]));
    return patches;
  }

  patches.push_back(makePatch(
    face,
    pointRowCount,
    pointColumnCount,
    vertices[0],
    vertices[1],
    vertices[2],
    vertices[3]));

  auto lo = size_t{0};
  auto hi = size_t{3};
  auto remaining = n - 4;

  while (remaining >= 2)
  {
    const auto newLo = (lo + n - 1) % n;
    const auto newHi = (hi + 1) % n;
    patches.push_back(makePatch(
      face,
      pointRowCount,
      pointColumnCount,
      vertices[newLo],
      vertices[lo],
      vertices[hi],
      vertices[newHi]));
    lo = newLo;
    hi = newHi;
    remaining -= 2;
  }

  if (remaining == 1)
  {
    const auto last = (hi + 1) % n;
    patches.push_back(makePatch(
      face,
      pointRowCount,
      pointColumnCount,
      vertices[hi],
      vertices[last],
      vertices[lo],
      vertices[lo]));
  }

  return patches;
}

/*
 * The new pointRowCount x pointColumnCount control points form a grid of (pointRowCount -
 * 1) / 2 x (pointColumnCount - 1) / 2 new 3x3 sub-surfaces, tiled the same way
 * BezierPatch itself stores them: adjacent sub-surfaces share their common border row or
 * column of control points, so each grid point belongs to up to four sub-surfaces but
 * must only be computed once.
 *
 * A grid point's role, and therefore how it's computed, is determined by the parity of
 * its (row, col) indices in the new grid:
 * - both even: a sub-surface corner, fixed by directly evaluating the original surface
 *   (always exact, see the file comment above)
 * - exactly one odd: an edge midpoint, fit along the odd axis with the two corners on
 *   either side of it held fixed (fitEdgeControlPoint)
 * - both odd: a sub-surface center, fit in both directions at once with the surrounding 4
 *   corners and 4 edge midpoints held fixed (fitCenterControlPoint)
 *
 * Edge and center fits depend on already-computed corners (and, for centers, edges too),
 * so the grid is filled in four passes, one per role, in that dependency order: corners,
 * then horizontal edges (row even, col odd), then vertical edges (row odd, col even),
 * then centers. globalU/globalV convert a grid index to the patch's normalized [0, 1]
 * parameter space; oldRowSubSurfaceCount/oldColumnSubSurfaceCount are the original
 * patch's sub-surface counts, passed through to the fit functions so they know where to
 * split their integrals for exactness (see subSurfaceBoundariesWithin).
 */
BezierPatch resamplePatch(
  const BezierPatch& patch, const size_t pointRowCount, const size_t pointColumnCount)
{
  contract_assert(pointRowCount > 2 && pointRowCount % 2 == 1);
  contract_assert(pointColumnCount > 2 && pointColumnCount % 2 == 1);

  const auto oldRowSubSurfaceCount = patch.surfaceRowCount();
  const auto oldColumnSubSurfaceCount = patch.surfaceColumnCount();

  auto controlPoints = std::vector<BezierPatch::Point>(pointRowCount * pointColumnCount);
  const auto at = [&](const size_t row, const size_t col) -> BezierPatch::Point& {
    return controlPoints[row * pointColumnCount + col];
  };
  const auto globalU = [&](const size_t col) {
    return double(col) / double(pointColumnCount - 1);
  };
  const auto globalV = [&](const size_t row) {
    return double(row) / double(pointRowCount - 1);
  };

  // Pass 1: corners (row, col both even).
  for (size_t row = 0; row < pointRowCount; row += 2)
  {
    for (size_t col = 0; col < pointColumnCount; col += 2)
    {
      at(row, col) = patch.evaluateAt(globalU(col), globalV(row));
    }
  }

  // Pass 2: horizontal edge midpoints (row even, col odd), varying u at fixed v.
  for (size_t row = 0; row < pointRowCount; row += 2)
  {
    for (size_t col = 1; col < pointColumnCount; col += 2)
    {
      at(row, col) = fitEdgeControlPoint(
        patch,
        globalU(col - 1),
        globalU(col + 1),
        globalV(row),
        true,
        oldColumnSubSurfaceCount,
        at(row, col - 1),
        at(row, col + 1));
    }
  }

  // Pass 3: vertical edge midpoints (row odd, col even), varying v at fixed u.
  for (size_t row = 1; row < pointRowCount; row += 2)
  {
    for (size_t col = 0; col < pointColumnCount; col += 2)
    {
      at(row, col) = fitEdgeControlPoint(
        patch,
        globalV(row - 1),
        globalV(row + 1),
        globalU(col),
        false,
        oldRowSubSurfaceCount,
        at(row - 1, col),
        at(row + 1, col));
    }
  }

  // Pass 4: centers (row, col both odd).
  for (size_t row = 1; row < pointRowCount; row += 2)
  {
    for (size_t col = 1; col < pointColumnCount; col += 2)
    {
      at(row, col) = fitCenterControlPoint(
        patch,
        globalU(col - 1),
        globalU(col + 1),
        oldColumnSubSurfaceCount,
        globalV(row - 1),
        globalV(row + 1),
        oldRowSubSurfaceCount,
        at(row - 1, col - 1),
        at(row - 1, col + 1),
        at(row + 1, col - 1),
        at(row + 1, col + 1),
        at(row - 1, col),
        at(row + 1, col),
        at(row, col - 1),
        at(row, col + 1));
    }
  }

  return BezierPatch{
    pointRowCount, pointColumnCount, std::move(controlPoints), patch.materialName()};
}

BezierPatch wrapUv(const BrushFace& face, const BezierPatch& patch)
{
  const auto net =
    makeControlNet(patch, [&](const auto& point) { return distanceToFace(face, point); });
  return unfoldAndSetUvCoords(
    net, face.boundary(), [&](const auto& point) { return face.uvCoords(point); });
}

Result<BezierPatch> wrapUv(const BezierPatch& sourcePatch, const BezierPatch& patch)
{
  const auto net =
    makeControlNet(patch, [border = borderPositions(sourcePatch)](const auto& point) {
      return distanceToPolygon(border, point);
    });
  const auto sourceNet =
    makeControlNet(sourcePatch, [border = borderPositions(patch)](const auto& point) {
      return distanceToPolygon(border, point);
    });

  // Unfolding starts at the first point, so the alignment must match there
  const auto alignment = computeBorderUvAlignment(sourceNet, [&](const auto& point) {
    return vm::distance(net.position(0, 0), point);
  });
  if (!alignment)
  {
    return Error{"Patch has no valid UV alignment"};
  }

  return unfoldAndSetUvCoords(
    net, alignment->plane, [&](const auto& point) { return alignment->uvCoords(point); });
}

Result<void> copyUvToFace(
  const BezierPatch& sourcePatch, BrushFace& face, const WrapStyle wrapStyle)
{
  const auto distanceToTarget = [&](const auto& point) {
    return distanceToFace(face, point);
  };
  const auto alignment = computeBorderUvAlignment(
    makeControlNet(sourcePatch, distanceToTarget), distanceToTarget);
  if (!alignment)
  {
    return Error{"Patch has no valid UV alignment"};
  }

  const auto uvAttributes = makeUvAttributes(
    *alignment, gl::getTexture(sourcePatch.material()), face.uvCoordSystem());

  // Planes that are almost parallel intersect too far away to match the alignment there
  const auto sourcePlane =
    vm::is_parallel(alignment->plane.normal, face.normal())
      ? vm::plane3d{
          alignment->anchor,
          vm::dot(alignment->plane.normal, face.normal()) > 0.0 ? face.normal()
                                                                : -face.normal()}
      : alignment->plane;

  const auto isParaxial = face.uvCoordSystem().is<ParaxialUvCoordSystem>();
  return face.convertToParallel()
         | kdl::and_then([&]() { return face.setUvAttributes(uvAttributes); })
         | kdl::transform([&]() {
             face.copyUvCoordSystemFromFace(
               UvCoordSystemSnapshot{
                 vm::normalize(alignment->uAxis), vm::normalize(alignment->vAxis)},
               uvAttributes,
               sourcePlane,
               wrapStyle);
           })
         | kdl::and_then(
           [&]() { return isParaxial ? face.convertToParaxial() : Result<void>{}; });
}

} // namespace tb::mdl
