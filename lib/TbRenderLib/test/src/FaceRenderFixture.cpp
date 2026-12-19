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

#include "FaceRenderFixture.h"

#include "TestPreferenceStore.h"
#include "base/PreferenceManager.h"
#include "gl/Shaders.h"
#include "gl/TestUtils.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace tb::render
{

FaceRenderGl::FaceRenderGl()
{
  gl::installVboSupport(*this);
  gl::installShaderCompileSupport(*this);

  // Every uniform name gets a stable, distinct location the first time it's looked up,
  // so uniform value callbacks below can identify which uniform they belong to.
  onGetUniformLocation = [&, nextLocation = GLint{1}](auto, const auto* name) mutable {
    if (const auto it = std::ranges::find(
          m_uniformNames, name, &std::pair<const GLint, std::string>::second);
        it != m_uniformNames.end())
    {
      return it->first;
    }

    const auto location = nextLocation++;
    m_uniformNames[location] = name;
    return location;
  };

  onUniform1f = [&](const auto location, const auto value) {
    const auto& name = m_uniformNames.at(location);
    if (name == "Alpha")
    {
      capturedAlphas.push_back(value);
    }
    else if (name == "AlphaFuncThreshold")
    {
      m_currentAlphaFuncThreshold = value;
    }
  };
  onUniform1i = [](auto, auto) {};
  onUniform3f = [](auto, auto, auto, auto) {};
  onUniform4f = [](auto, auto, auto, auto, auto) {};

  onUseProgram = [](GLuint) {};
  onGetIntegerv = [](const GLenum pname, auto* params) {
    if (pname == GL_CURRENT_PROGRAM)
    {
      *params = GLint{1};
    }
  };

  onEnable = [](auto) {};
  onDisable = [](auto) {};
  onActiveTexture = [](auto) {};

  onMatrixMode = [](auto) {};
  onLoadMatrixd = [](const auto*) {};
  onLoadMatrixf = [](const auto*) {};

  onVertexPointer = [](auto, auto, auto, const auto*) {};
  onNormalPointer = [](auto, auto, const auto*) {};
  onTexCoordPointer = [](auto, auto, auto, const auto*) {};
  onEnableClientState = [](auto) {};
  onDisableClientState = [](auto) {};
  onClientActiveTexture = [](auto) {};

  onDepthMask = [&](const auto flag) { depthMaskCalls.push_back(flag); };

  onDrawElements = [&](auto, auto, auto, const void*) {
    ++drawCallCount;
    if (m_currentAlphaFuncThreshold)
    {
      drawnThresholds.push_back(*m_currentAlphaFuncThreshold);
    }
  };
}

FaceRenderFixture::PreferenceManagerInstance::PreferenceManagerInstance()
{
  PreferenceManager::createInstance(std::make_unique<TestPreferenceStore>(), true);
}

FaceRenderFixture::PreferenceManagerInstance::~PreferenceManagerInstance()
{
  PreferenceManager::destroyInstance();
}

FaceRenderFixture::FaceRenderFixture()
  : shaderManager{[&](const std::filesystem::path&) { return m_shaderFile.path(); }}
  , fontManager{[](const auto& path) { return path; }}
  , renderContext{gl, RenderMode::Render3D, camera, fontManager, shaderManager}
{
  {
    auto ofs = std::ofstream{m_shaderFile.path()};
    ofs << "void main() {}\n";
  }

  if (shaderManager.loadProgram(gl, gl::Shaders::FaceShader).is_error())
  {
    throw std::runtime_error{"Failed to load the face shader"};
  }
}

FaceRenderFixture::~FaceRenderFixture()
{
  vboManager.destroyPendingVbos(gl);
}

} // namespace tb::render
