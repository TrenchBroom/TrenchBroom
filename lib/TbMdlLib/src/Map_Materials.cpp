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

#include "mdl/Map_Materials.h"

#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/EditorContext.h"
#include "mdl/Map.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Map_Selection.h"
#include "mdl/NodeQueries.h"
#include "mdl/PushSelection.h"
#include "mdl/Selection.h"
#include "mdl/Transaction.h"
#include "mdl/UpdateBrushFaceAttributes.h" // IWYU pragma: keep
#include "mdl/WorldNode.h"

#include "kd/ranges/to.h"

#include <ranges>

namespace tb::mdl
{
namespace
{

bool setMaterial(
  Map& map, const std::vector<BrushFaceHandle>& faces, const std::string& materialName)
{
  const auto pushSelection = PushSelection{map};

  deselectAll(map);
  selectBrushFaces(map, faces);
  return setBrushFaceAttributes(map, {.materialName = materialName});
}

} // namespace

std::vector<BrushFaceHandle> collectFacesWithMaterial(
  Map& map, const gl::Material& material)
{
  auto faces = map.selection().allBrushFaces();
  if (faces.empty())
  {
    faces = collectBrushFaces({&map.worldNode()});
  }

  const auto& editorContext = map.editorContext();
  return faces | std::views::filter([&](const auto& handle) {
           return handle.face().material() == &material
                  && editorContext.selectable(handle.node(), handle.face());
         })
         | kdl::ranges::to<std::vector>();
}

bool replaceMaterials(
  Map& map, const std::vector<BrushFaceHandle>& faces, const std::string& materialName)
{
  auto transaction = Transaction{map, "Replace Materials"};
  if (!setMaterial(map, faces, materialName))
  {
    transaction.cancel();
    return false;
  }
  return transaction.commit();
}

} // namespace tb::mdl
