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
#include "gl/CreateResource.h"
#include "gl/Resource.h"
#include "mdl/AssetDependencies.h"
#include "mdl/AssetSources.h"
#include "mdl/RecordingAssetSources.h"

#include "kd/overload.h"

#include <functional>
#include <memory>
#include <unordered_map>
#include <variant>
#include <vector>

namespace tb::mdl
{

/**
 * Remembers which resource was created for which key, and what it was loaded from.
 *
 * Requesting a resource for a key never checks whether the existing resource is outdated,
 * so all assets with the same key share the same resource. Outdated resources are only
 * removed by removeOutdated, which is called when the assets are reloaded.
 *
 * The cache doesn't keep the resources alive. Whoever requests a resource owns it, and a
 * resource that isn't owned by anyone anymore can be dropped by the resource manager.
 */
template <typename Key, typename T, typename Hash = std::hash<Key>>
class AssetCache
{
public:
  using Loader = std::function<Result<T>(const AssetSources&)>;

private:
  struct Entry
  {
    std::weak_ptr<gl::Resource<T>> resource;

    // Written by the resource's loader, so this must only be read once the loader has
    // finished.
    std::shared_ptr<const AssetDependencies> dependencies;
  };

  gl::CreateResource<T> m_createResource;
  std::unordered_map<Key, Entry, Hash> m_entries;

public:
  /**
   * @param createResource creates a new resource with a given loader
   */
  explicit AssetCache(gl::CreateResource<T> createResource)
    : m_createResource{std::move(createResource)}
  {
  }

  /**
   * Returns the resource for the given key, or creates one that loads the asset from the
   * given sources using the given loader.
   */
  std::shared_ptr<gl::Resource<T>> resource(
    const Key& key, std::shared_ptr<const AssetSources> assetSources_, Loader loader_)
  {
    if (const auto it = m_entries.find(key); it != m_entries.end())
    {
      if (auto resource = it->second.resource.lock())
      {
        return resource;
      }
    }

    auto dependencies = std::make_shared<AssetDependencies>();
    auto resource = m_createResource([assetSources = std::move(assetSources_),
                                      dependencies,
                                      loader = std::move(loader_)]() {
      return loader(RecordingAssetSources{*assetSources, *dependencies});
    });

    m_entries.insert_or_assign(key, Entry{resource, std::move(dependencies)});
    return resource;
  }

  /**
   * Removes the resources that would be different if they were loaded again from the
   * given sources. Also removes resources that cannot be used anymore because they aren't
   * used by anyone, haven't been loaded yet, could not be loaded, or have been dropped.
   *
   * Waits for resources that are still being loaded.
   *
   * @return the keys of the removed resources
   */
  std::vector<Key> removeOutdated(const AssetSources& assetSources)
  {
    auto removedKeys = std::vector<Key>{};
    std::erase_if(m_entries, [&](const auto& keyAndEntry) {
      const auto& [key, entry] = keyAndEntry;
      if (!isUpToDate(entry, assetSources))
      {
        removedKeys.push_back(key);
        return true;
      }
      return false;
    });
    return removedKeys;
  }

  /**
   * Forgets all resources, so that the next request for a key creates a new resource.
   */
  void clear() { m_entries.clear(); }

private:
  static bool isUpToDate(const Entry& entry, const AssetSources& assetSources)
  {
    const auto resource = entry.resource.lock();
    if (!resource)
    {
      return false;
    }

    resource->waitForLoading();

    const auto isDependenciesUpToDate = [&]() {
      return entry.dependencies->isUpToDate(assetSources);
    };

    return std::visit(
      kdl::overload(
        // the loader refers to sources that are outdated
        [](const gl::ResourceUnloaded<T>&) { return false; },
        [&](const gl::ResourceLoading<T>&) { return isDependenciesUpToDate(); },
        [&](const gl::ResourceLoaded<T>&) { return isDependenciesUpToDate(); },
        [&](const gl::ResourceReady<T>&) { return isDependenciesUpToDate(); },
        [](const gl::ResourceDropping<T>&) { return false; },
        [](const gl::ResourceDropped&) { return false; },
        [](const gl::ResourceFailed&) { return false; }),
      resource->state());
  }
};

} // namespace tb::mdl
