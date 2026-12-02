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

#include "mdl/CreateTextureResource.h"

#include "base/Macros.h"
#include "gl/CreateResource.h"

#include "kd/hash_utils.h"
#include "kd/path_hash.h"
#include "kd/reflection_impl.h"

#include <ostream>

namespace tb::mdl
{

std::ostream& operator<<(std::ostream& lhs, const TextureKind rhs)
{
  switch (rhs)
  {
  case TextureKind::MaterialTexture:
    lhs << "MaterialTexture";
    break;
  case TextureKind::ShaderImage:
    lhs << "ShaderImage";
    break;
    switchDefault();
  }
  return lhs;
}

kdl_reflect_impl(TextureKey);

CreateTextureResource createTextureResourceSync(const AssetSources& assetSources)
{
  return [&assetSources](const auto&, auto textureLoader) {
    return gl::createResourceSync<gl::Texture>(
      [&]() { return textureLoader(assetSources); });
  };
}

} // namespace tb::mdl

std::size_t std::hash<tb::mdl::TextureKey>::operator()(
  const tb::mdl::TextureKey& key) const noexcept
{
  return kdl::combine_hash(kdl::path_hash{}(key.path), kdl::hash(key.kind));
}
