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

#pragma once

#include "base/Result.h"
#include "gl/TextureResource.h"

#include "kd/reflection_decl.h"

#include <filesystem>
#include <functional>
#include <iosfwd>
#include <memory>

namespace tb::mdl
{
class AssetSources;

/**
 * Determines how the texture of a material is loaded.
 */
enum class TextureKind
{
  /** The texture is a material on its own. It's decoded depending on its file type. */
  MaterialTexture,
  /** The texture is used by a shader. It's always decoded as an image. */
  ShaderImage,
};

std::ostream& operator<<(std::ostream& lhs, TextureKind rhs);

/**
 * Identifies the texture of a material. Loading textures with equal keys from the same
 * sources yields equal textures.
 */
struct TextureKey
{
  std::filesystem::path path;
  TextureKind kind;

  kdl_reflect_decl(TextureKey, path, kind);
};

/**
 * Loads a texture from the given sources.
 */
using TextureLoader = std::function<Result<gl::Texture>(const AssetSources&)>;

/**
 * Creates a resource for the texture with the given key that uses the given loader.
 */
using CreateTextureResource =
  std::function<std::shared_ptr<gl::TextureResource>(const TextureKey&, TextureLoader)>;

/**
 * Returns a function that creates texture resources and immediately loads them from the
 * given sources.
 */
CreateTextureResource createTextureResourceSync(const AssetSources& assetSources);

} // namespace tb::mdl

template <>
struct std::hash<tb::mdl::TextureKey>
{
  std::size_t operator()(const tb::mdl::TextureKey& key) const noexcept;
};
