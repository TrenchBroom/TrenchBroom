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

#include "ui/BrushFaceUvAdapter.h"

#include "gl/Camera.h"
#include "mdl/BrushFace.h"
#include "mdl/Selection.h"
#include "mdl/UvUtils.h"

#include "kd/contracts.h"

#include "vm/mat.h"
#include "vm/mat_ext.h"

namespace tb::ui
{

bool BrushFaceUvAdapter::update(const mdl::Selection& selection)
{
  const auto& faces = selection.brushFaces;
  auto faceHandle = faces.size() == 1 ? std::optional{faces.back()}
                                      : std::optional<mdl::BrushFaceHandle>{};

  if (faceHandle != m_faceHandle)
  {
    m_faceHandle = std::move(faceHandle);
    return true;
  }
  return false;
}

bool BrushFaceUvAdapter::valid() const
{
  return m_faceHandle.has_value();
}

const mdl::BrushFace* BrushFaceUvAdapter::face() const
{
  return valid() ? &m_faceHandle->face() : nullptr;
}

const gl::Material* BrushFaceUvAdapter::material() const
{
  contract_pre(valid());

  return face()->material();
}

vm::plane3d BrushFaceUvAdapter::plane() const
{
  contract_pre(valid());

  return face()->boundary();
}

vm::mat4x4d BrushFaceUvAdapter::worldToView() const
{
  contract_pre(valid());

  return face()->toUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
}

vm::mat4x4d BrushFaceUvAdapter::viewToWorld() const
{
  contract_pre(valid());

  return face()->fromUvCoordSystemMatrix(vm::vec2f{0, 0}, vm::vec2f{1, 1});
}

vm::mat4x4d BrushFaceUvAdapter::worldToTexels() const
{
  contract_pre(valid());

  return face()->toUvCoordSystemMatrix(
    face()->uvAttributes().offset, face()->uvAttributes().scale);
}

vm::mat4x4d BrushFaceUvAdapter::texelsToWorld() const
{
  contract_pre(valid());

  return face()->fromUvCoordSystemMatrix(
    face()->uvAttributes().offset, face()->uvAttributes().scale);
}

vm::vec3d BrushFaceUvAdapter::cameraUp() const
{
  contract_pre(valid());

  const auto [up, right] = mdl::computeCameraAxesForFaceNormal(face()->boundary().normal);
  return up;
}

vm::vec3d BrushFaceUvAdapter::center() const
{
  contract_pre(valid());

  return face()->boundsCenter();
}

std::vector<vm::vec3d> BrushFaceUvAdapter::vertices() const
{
  contract_pre(valid());

  return face()->vertexPositions();
}

vm::vec3d BrushFaceUvAdapter::defaultOrigin(const gl::Camera& camera) const
{
  contract_pre(valid());

  const auto texVertices = worldToView() * face()->vertexPositions();

  const auto toCam = vm::mat4x4d{camera.viewMatrix()};
  const auto camVertices = toCam * face()->vertexPositions();

  // The origin is at the "lower left" corner of the bounding box.
  auto originFace = texVertices[0];
  auto originCam = camVertices[0];
  for (size_t i = 1; i < texVertices.size(); ++i)
  {
    auto vertexCam = camVertices[i];
    for (size_t j = 0; j < 2; ++j)
    {
      if (vertexCam[j] < originCam[j])
      {
        originCam[j] = vertexCam[j];
        originFace[j] = texVertices[i][j];
      }
    }
  }

  return viewToWorld() * vm::vec3d{vm::vec2f{originFace}};
}

} // namespace tb::ui
