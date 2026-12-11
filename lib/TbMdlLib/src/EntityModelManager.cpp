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

#include "mdl/EntityModelManager.h"

#include "base/Logger.h"
#include "gl/MaterialIndexRangeRenderer.h"
#include "mdl/AssetSources.h"
#include "mdl/CreateTextureResource.h"
#include "mdl/EntityModel.h"
#include "mdl/LoadEntityModel.h"
#include "mdl/LoadMaterialCollections.h"
#include "mdl/MaterialUtils.h"

#include "kd/contracts.h"
#include "kd/ranges/to.h"
#include "kd/result.h"
#include "kd/unpack.h"

#include <algorithm>

namespace tb::mdl
{
namespace
{

auto makeModelLoader(const std::filesystem::path& modelPath, Logger& logger)
{
  // The loader may be called after this function has returned, so it must not capture any
  // locals by reference.
  return [modelPath, &logger](const auto& assetSources) {
    const auto createResource = createTextureResourceSync(assetSources);

    const auto loadMaterial = [&](const auto& materialPath) {
      return mdl::loadMaterial(assetSources, materialPath, createResource, logger)
             | kdl::or_else(
               makeReadMaterialErrorHandler(assetSources.fileSystem(), logger))
             | kdl::value();
    };

    return loadEntityModelData(
      assetSources.fileSystem(), assetSources.palette(), modelPath, loadMaterial, logger);
  };
}

} // namespace

EntityModelManager::EntityModelManager(
  CreateEntityModelDataResource createResource, Logger& logger)
  : m_cache{std::move(createResource)}
  , m_logger{logger}
{
}

EntityModelManager::~EntityModelManager()
{
  clear();
}

void EntityModelManager::clear()
{
  m_renderers.clear();
  m_models.clear();
  m_cache.clear();
  m_rendererMismatches.clear();

  m_unpreparedRenderers.clear();

  // Remove logging because it might fail when the document is already destroyed.
}

void EntityModelManager::reload(std::shared_ptr<const AssetSources> assetSources)
{
  contract_pre(assetSources != nullptr);

  m_assetSources = std::move(assetSources);

  auto outdatedPaths = std::unordered_set<std::filesystem::path, kdl::path_hash>{};
  for (auto& path : m_cache.removeOutdated(*m_assetSources))
  {
    m_logger.debug() << "Removing outdated entity model " << path;
    outdatedPaths.insert(std::move(path));
  }

  // The renderers refer to the models, so they must be removed first.
  for (const auto& [spec, renderer] : m_renderers)
  {
    if (outdatedPaths.contains(spec.path))
    {
      std::erase(m_unpreparedRenderers, renderer.get());
    }
  }

  std::erase_if(m_renderers, kdl::unpack([&](const auto& spec, const auto&) {
                  return outdatedPaths.contains(spec.path);
                }));
  std::erase_if(m_rendererMismatches, [&](const auto& spec) {
    return outdatedPaths.contains(spec.path);
  });
  std::erase_if(m_models, kdl::unpack([&](const auto& path, const auto&) {
                  return outdatedPaths.contains(path);
                }));
}

gl::MaterialRenderer* EntityModelManager::renderer(const ModelSpecification& spec) const
{
  if (auto* entityModel = model(spec.path))
  {
    auto it = m_renderers.find(spec);
    if (it != std::end(m_renderers))
    {
      return it->second.get();
    }

    if (!m_rendererMismatches.contains(spec))
    {
      if (const auto* entityModelData = entityModel->data())
      {
        if (
          auto renderer = entityModelData->buildRenderer(spec.skinIndex, spec.frameIndex))
        {
          const auto [pos, success] = m_renderers.emplace(spec, std::move(renderer));
          contract_assert(success);

          auto* result = pos->second.get();
          m_unpreparedRenderers.push_back(result);
          m_logger.debug() << "Constructed entity model renderer for " << spec;
          return result;
        }

        m_rendererMismatches.insert(spec);
        m_logger.error() << "Failed to construct entity model renderer for " << spec
                         << ", check the skin and frame indices";
      }
    }
  }

  return nullptr;
}

const EntityModelFrame* EntityModelManager::frame(const ModelSpecification& spec) const
{
  if (auto* entityModel = model(spec.path))
  {
    if (const auto* entityModelData = entityModel->data())
    {
      return entityModelData->frame(spec.frameIndex);
    }
  }

  return nullptr;
}

const EntityModel* EntityModelManager::model(const std::filesystem::path& path) const
{
  if (!path.empty())
  {
    auto it = m_models.find(path);
    if (it != std::end(m_models))
    {
      return &it->second;
    }

    const auto [pos, success] = m_models.emplace(path, loadModel(path));
    contract_assert(success);

    m_logger.debug() << "Loading entity model " << path;
    return &(pos->second);
  }

  return nullptr;
}

const std::vector<const EntityModel*> EntityModelManager::
  findEntityModelsByTextureResourceId(
    const std::vector<gl::ResourceId>& resourceIds) const
{
  using namespace std::ranges;

  const auto filterByResourceId =
    [resourceIdSet = std::unordered_set<gl::ResourceId>{
       resourceIds.begin(), resourceIds.end()}](const auto& model) {
      return resourceIdSet.contains(model.dataResource().id());
    };

  const auto toPointer = [](const auto& model) { return &model; };

  return m_models | views::values | views::filter(filterByResourceId)
         | views::transform(toPointer) | kdl::ranges::to<std::vector>();
}

EntityModel EntityModelManager::loadModel(const std::filesystem::path& modelPath) const
{
  contract_pre(m_assetSources != nullptr);

  auto resource =
    m_cache.resource(modelPath, m_assetSources, makeModelLoader(modelPath, m_logger));
  return EntityModel{modelPath.filename().string(), std::move(resource)};
}

void EntityModelManager::prepare(gl::Gl& gl, gl::VboManager& vboManager)
{
  prepareRenderers(gl, vboManager);
}

void EntityModelManager::prepareRenderers(gl::Gl& gl, gl::VboManager& vboManager)
{
  for (auto* renderer : m_unpreparedRenderers)
  {
    renderer->prepare(gl, vboManager);
  }
  m_unpreparedRenderers.clear();
}
} // namespace tb::mdl
