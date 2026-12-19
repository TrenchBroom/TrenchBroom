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

#include "base/Macros.h"
#include "gl/FontManager.h"
#include "gl/MockGl.h"
#include "gl/OrthographicCamera.h"
#include "gl/ShaderManager.h"
#include "gl/VboManager.h"
#include "render/RenderContext.h"

#include "kd/filesystem_utils.h"

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace tb::render
{

/**
 * A MockGl that supports the calls FaceRenderer makes when it renders faces, and records
 * some of them.
 */
class FaceRenderGl : public gl::MockGl
{
private:
  std::unordered_map<GLint, std::string> m_uniformNames;

  // tracks the most recently set AlphaFuncThreshold, so that each draw call can record
  // which material's item was active
  std::optional<GLfloat> m_currentAlphaFuncThreshold;

public:
  std::vector<GLfloat> capturedAlphas;
  std::vector<GLboolean> depthMaskCalls;
  int drawCallCount = 0;
  std::vector<GLfloat> drawnThresholds;

  FaceRenderGl();

  deleteCopyAndMove(FaceRenderGl);
};

/**
 * A render context that FaceRenderer can render faces with, using a FaceRenderGl.
 *
 * Also creates the global PreferenceManager instance (FaceRenderer::render() reads
 * Preferences::Brightness etc.) and destroys it again, so no instance leaks into other
 * test cases.
 */
class FaceRenderFixture
{
private:
  struct PreferenceManagerInstance
  {
    PreferenceManagerInstance();
    ~PreferenceManagerInstance();
  };

  PreferenceManagerInstance m_preferenceManager;
  kdl::tmp_file m_shaderFile;

public:
  FaceRenderGl gl;
  gl::VboManager vboManager;
  gl::ShaderManager shaderManager;
  gl::OrthographicCamera camera;
  gl::FontManager fontManager;
  RenderContext renderContext;

  FaceRenderFixture();
  ~FaceRenderFixture();

  deleteCopyAndMove(FaceRenderFixture);
};

} // namespace tb::render
