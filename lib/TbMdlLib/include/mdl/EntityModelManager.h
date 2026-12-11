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

#include "gl/ResourceId.h"
#include "mdl/AssetCache.h"
#include "mdl/EntityModel.h"
#include "mdl/ModelSpecification.h"

#include "kd/path_hash.h"

#include <filesystem>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tb
{
class Logger;

namespace gl
{
class Gl;
class MaterialRenderer;
class VboManager;
} // namespace gl

namespace mdl
{
class AssetSources;
class EntityModelFrame;
class EntityNode;

enum class Orientation;

class EntityModelManager
{
private:
  mutable AssetCache<std::filesystem::path, EntityModelData, kdl::path_hash> m_cache;
  Logger& m_logger;

  std::shared_ptr<const AssetSources> m_assetSources;

  mutable std::unordered_map<std::filesystem::path, EntityModel, kdl::path_hash> m_models;
  mutable std::unordered_map<ModelSpecification, std::unique_ptr<gl::MaterialRenderer>>
    m_renderers;
  mutable std::unordered_set<ModelSpecification> m_rendererMismatches;

  mutable std::vector<gl::MaterialRenderer*> m_unpreparedRenderers;

public:
  EntityModelManager(CreateEntityModelDataResource createResource, Logger& logger);
  ~EntityModelManager();

  void clear();

  /**
   * Sets the sources to load models from and removes the models that would be different
   * if they were loaded from these sources. Waits for models that are being loaded. Must
   * be called before requesting any models.
   */
  void reload(std::shared_ptr<const AssetSources> assetSources);

  gl::MaterialRenderer* renderer(const ModelSpecification& spec) const;

  const EntityModelFrame* frame(const ModelSpecification& spec) const;
  const EntityModel* model(const std::filesystem::path& path) const;

  const std::vector<const EntityModel*> findEntityModelsByTextureResourceId(
    const std::vector<gl::ResourceId>& resourceIds) const;

private:
  EntityModel loadModel(const std::filesystem::path& path) const;

public:
  void prepare(gl::Gl& gl, gl::VboManager& vboManager);

private:
  void prepareRenderers(gl::Gl& gl, gl::VboManager& vboManager);
};

} // namespace mdl
} // namespace tb
