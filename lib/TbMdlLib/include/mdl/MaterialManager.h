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

#include "gl/MaterialCollection.h"
#include "gl/ResourceId.h"
#include "gl/TextureResource.h"
#include "mdl/Palette.h"

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace tb
{
class Logger;

namespace fs
{
class FileSystem;
} // namespace fs

namespace gl
{
class Material;
} // namespace gl

namespace mdl
{
class Quake3Shader;
struct MaterialConfig;

class MaterialManager
{
private:
  gl::CreateTextureResource m_createResource;
  Logger& m_logger;

  std::vector<gl::MaterialCollection> m_collections;

  std::unordered_map<std::string, gl::Material*> m_materialsByName;
  std::vector<const gl::Material*> m_materials;

public:
  MaterialManager(gl::CreateTextureResource createResource, Logger& logger);
  ~MaterialManager();

  /**
   * Replaces all materials by those loaded from the given file system. This invalidates
   * all pointers to materials that were loaded before.
   */
  void reload(
    const fs::FileSystem& fs,
    const MaterialConfig& materialConfig,
    const std::vector<Quake3Shader>& shaders,
    const std::optional<Palette>& palette);

  void setMaterialCollections(std::vector<gl::MaterialCollection> collections);

  void clear();

  const gl::Material* material(const std::string& name) const;
  gl::Material* material(const std::string& name);

  const std::vector<const gl::Material*> findMaterialsByTextureResourceId(
    const std::vector<gl::ResourceId>& textureResourceIds) const;

  const std::vector<const gl::Material*>& materials() const;
  const std::vector<gl::MaterialCollection>& collections() const;

private:
  void addMaterialCollection(gl::MaterialCollection collection);
  void updateMaterials();
};

} // namespace mdl
} // namespace tb
