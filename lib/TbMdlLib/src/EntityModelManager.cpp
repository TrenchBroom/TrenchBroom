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
#include "gl/CreateResource.h"
#include "gl/MaterialIndexRangeRenderer.h"
#include "mdl/EntityModel.h"
#include "mdl/GameConfig.h"
#include "mdl/GameInfo.h"
#include "mdl/LoadEntityModel.h"
#include "mdl/LoadMaterialCollections.h"
#include "mdl/MaterialUtils.h"
#include "mdl/Quake3Shader.h"

#include "kd/contracts.h"
#include "kd/ranges/to.h"
#include "kd/result.h"

namespace tb::mdl
{
namespace
{

auto makeModelLoader(
  const fs::FileSystem& fs,
  const MaterialConfig& materialConfig,
  const std::filesystem::path& modelPath,
  std::shared_ptr<const std::vector<Quake3Shader>> shaders_,
  std::optional<Palette> palette_,
  Logger& logger)
{
  // The loader may be called after this function has returned, so it must not capture any
  // locals by reference.
  return [&fs,
          &materialConfig,
          modelPath,
          shaders = std::move(shaders_),
          palette = std::move(palette_),
          &logger]() {
    const auto loadMaterial = [&](const auto& materialPath) {
      return mdl::loadMaterial(
               fs,
               materialConfig,
               materialPath,
               gl::createResourceSync<gl::Texture>,
               *shaders,
               palette,
               logger)
             | kdl::or_else(makeReadMaterialErrorHandler(fs, logger)) | kdl::value();
    };

    return loadEntityModelData(fs, palette, modelPath, loadMaterial, logger);
  };
}

} // namespace

EntityModelManager::EntityModelManager(
  const GameInfo& gameInfo,
  const fs::FileSystem& gameFileSystem,
  CreateEntityModelDataResource createResource,
  Logger& logger)
  : m_gameInfo{gameInfo}
  , m_gameFileSystem{gameFileSystem}
  , m_createResource{std::move(createResource)}
  , m_logger{logger}
  , m_shaders{std::make_shared<const std::vector<Quake3Shader>>()}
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
  m_rendererMismatches.clear();

  m_unpreparedRenderers.clear();

  // Remove logging because it might fail when the document is already destroyed.
}

void EntityModelManager::setShaders(
  std::shared_ptr<const std::vector<Quake3Shader>> shaders)
{
  contract_pre(shaders != nullptr);

  m_shaders = std::move(shaders);
}

void EntityModelManager::setPalette(std::optional<Palette> palette)
{
  m_palette = std::move(palette);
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

    return loadModel(path) | kdl::transform([&](auto model) {
             const auto [pos, success] = m_models.emplace(path, std::move(model));
             contract_assert(success);

             m_logger.debug() << "Loading entity model " << path;
             return &(pos->second);
           })
           | kdl::transform_error([&](auto e) {
               m_logger.error() << e.msg;
               return nullptr;
             })
           | kdl::value();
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

Result<EntityModel> EntityModelManager::loadModel(
  const std::filesystem::path& modelPath) const
{
  auto resource = m_createResource(makeModelLoader(
    m_gameFileSystem,
    m_gameInfo.gameConfig.materialConfig,
    modelPath,
    m_shaders,
    m_palette,
    m_logger));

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
