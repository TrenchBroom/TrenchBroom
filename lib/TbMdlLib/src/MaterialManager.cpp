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

#include "mdl/MaterialManager.h"

#include "base/Logger.h"
#include "gl/Material.h"
#include "gl/MaterialCollection.h"
#include "mdl/AssetSources.h"
#include "mdl/LoadMaterialCollections.h"

#include "kd/const_overload.h"
#include "kd/contracts.h"
#include "kd/ranges/to.h"
#include "kd/result.h"
#include "kd/string_format.h"

#include <ranges>
#include <string>
#include <unordered_set>
#include <vector>

namespace tb::mdl
{

MaterialManager::MaterialManager(
  gl::CreateResource<gl::Texture> createResource, Logger& logger)
  : m_cache{std::move(createResource)}
  , m_logger{logger}
{
}

MaterialManager::~MaterialManager() = default;

void MaterialManager::reload(std::shared_ptr<const GameAssetSources> assetSources)
{
  contract_pre(assetSources != nullptr);

  m_cache.removeOutdated(*assetSources);

  const auto createResource = [&](const auto& key, auto textureLoader) {
    return m_cache.resource(key, assetSources, std::move(textureLoader));
  };

  // The previous materials keep their textures in use until the new materials use them.
  loadMaterialCollections(*assetSources, createResource, m_logger)
    | kdl::transform([&](auto materialCollections) {
        clear();
        setMaterialCollections(std::move(materialCollections));
      })
    | kdl::transform_error([&](auto e) {
        clear();
        m_logger.error() << "Could not reload material collections: " + e.msg;
      });
}

void MaterialManager::setMaterialCollections(
  std::vector<gl::MaterialCollection> collections)
{
  for (auto& collection : collections)
  {
    addMaterialCollection(std::move(collection));
  }
  updateMaterials();
}

void MaterialManager::clear()
{
  m_collections.clear();
  m_materialsByName.clear();
  m_materials.clear();

  // Remove logging because it might fail when the document is already destroyed.
}

const gl::Material* MaterialManager::material(const std::string& name) const
{
  auto it = m_materialsByName.find(kdl::str_to_lower(name));
  return it != m_materialsByName.end() ? it->second : nullptr;
}

gl::Material* MaterialManager::material(const std::string& name)
{
  return KDL_CONST_OVERLOAD(material(name));
}

const std::vector<const gl::Material*> MaterialManager::findMaterialsByTextureResourceId(
  const std::vector<gl::ResourceId>& textureResourceIds) const
{
  const auto resourceIdSet = std::unordered_set<gl::ResourceId>{
    textureResourceIds.begin(), textureResourceIds.end()};

  return m_materials | std::views::filter([&](const auto* material) {
           return resourceIdSet.count(material->textureResource().id()) > 0;
         })
         | kdl::ranges::to<std::vector>();
}

const std::vector<const gl::Material*>& MaterialManager::materials() const
{
  return m_materials;
}

const std::vector<gl::MaterialCollection>& MaterialManager::collections() const
{
  return m_collections;
}

void MaterialManager::addMaterialCollection(gl::MaterialCollection collection)
{
  const auto index = m_collections.size();
  m_collections.push_back(std::move(collection));

  m_logger.debug() << "Added material collection " << m_collections[index].path();
}

void MaterialManager::updateMaterials()
{
  m_materialsByName.clear();
  m_materials.clear();

  for (auto& collection : m_collections)
  {
    for (auto& material : collection.materials())
    {
      const auto key = kdl::str_to_lower(material.name());

      auto mIt = m_materialsByName.find(key);
      if (mIt != m_materialsByName.end())
      {
        mIt->second = &material;
      }
      else
      {
        m_materialsByName.insert(std::make_pair(key, &material));
      }
    }
  }

  m_materials =
    m_materialsByName | std::views::values
    | std::views::transform([](auto* t) { return const_cast<const gl::Material*>(t); })
    | kdl::ranges::to<std::vector>();
}
} // namespace tb::mdl
