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

#include "ui/UvView.h"

#include "base/PreferenceManager.h"
#include "gl/ActiveShader.h"
#include "gl/Camera.h"
#include "gl/GlInterface.h"
#include "gl/Material.h"
#include "gl/MaterialRenderFunc.h"
#include "gl/PrimType.h"
#include "gl/Shaders.h"
#include "gl/Texture.h"
#include "gl/VboManager.h"
#include "gl/VertexArray.h"
#include "gl/VertexType.h"
#include "mdl/Grid.h"
#include "mdl/Map.h"
#include "prefs/Preferences.h"
#include "render/FaceRenderer.h"
#include "render/RenderBatch.h"
#include "render/RenderContext.h"
#include "render/Renderable.h"
#include "ui/MapDocument.h"
#include "ui/UvAdapter.h"
#include "ui/UvCameraTool.h"
#include "ui/UvOffsetTool.h"
#include "ui/UvOriginTool.h"
#include "ui/UvRotateTool.h"
#include "ui/UvScaleTool.h"
#include "ui/UvShearTool.h"
#include "ui/UvViewUtils.h"

#include "kd/contracts.h"

#include <memory>
#include <utility>
#include <vector>

namespace tb::ui
{

namespace
{

class RenderMaterial : public render::DirectRenderable
{
private:
  using Vertex = gl::VertexTypes::P3NT2::Vertex;

  const UvViewState& m_state;
  const UvAdapter& m_adapter;
  gl::VertexArray m_vertexArray;

public:
  RenderMaterial(const UvViewState& state, const UvAdapter& adapter)
    : m_state{state}
    , m_adapter{adapter}
    , m_vertexArray{gl::VertexArray::move(getVertices())}
  {
  }

private:
  std::vector<Vertex> getVertices() const
  {
    const auto* texture = gl::getTexture(m_adapter.material());
    contract_assert(texture != nullptr);

    const auto normal = vm::vec3f{m_adapter.plane().normal};
    const auto toTexels = m_adapter.worldToTexels();
    const auto uvCoords = [&](const auto& position) {
      return vm::vec2f{toTexels * vm::vec3d{position}} / texture->sizef();
    };

    const auto& camera = m_state.camera;
    const auto& v = camera.zoomedViewport();
    const auto w2 = float(v.width) / 2.0f;
    const auto h2 = float(v.height) / 2.0f;

    const auto& p = camera.position();
    const auto& r = camera.right();
    const auto& u = camera.up();

    const auto pos1 = -w2 * r + h2 * u + p;
    const auto pos2 = +w2 * r + h2 * u + p;
    const auto pos3 = +w2 * r - h2 * u + p;
    const auto pos4 = -w2 * r - h2 * u + p;

    return {
      Vertex{pos1, normal, uvCoords(pos1)},
      Vertex{pos2, normal, uvCoords(pos2)},
      Vertex{pos3, normal, uvCoords(pos3)},
      Vertex{pos4, normal, uvCoords(pos4)},
    };
  }

  void prepare(gl::Gl& gl, gl::VboManager& vboManager) override
  {
    m_vertexArray.prepare(gl, vboManager);
  }

  void render(render::RenderContext& renderContext) override
  {
    auto& gl = renderContext.gl();

    const auto* material = m_adapter.material();
    contract_assert(material != nullptr);

    const auto* texture = material->texture();
    contract_assert(texture != nullptr);

    auto shader =
      gl::ActiveShader{gl, renderContext.shaderManager(), gl::Shaders::UvViewShader};
    shader.set("ApplyMaterial", true);
    shader.set("Color", texture->averageColor());
    shader.set("Brightness", pref(Preferences::Brightness));
    shader.set("RenderGrid", true);
    shader.set("GridSizes", texture->sizef());
    shader.set("GridAlpha", pref(Preferences::GridAlpha));
    shader.set("DpiScale", renderContext.dpiScale());
    shader.set("GridScales", texelSizeInViewCoords(m_adapter));
    shader.set("GridMatrix", vm::mat4x4f{m_adapter.worldToTexels()});
    shader.set("GridDivider", vm::vec2f{m_state.subDivisions});
    shader.set("CameraZoom", m_state.camera.zoom());
    shader.set("Material", 0);

    gl::setAlphaFuncUniforms(shader, material);

    if (m_vertexArray.setup(gl, shader.program()))
    {
      material->activate(
        gl, renderContext.minFilterMode(), renderContext.magFilterMode());

      m_vertexArray.render(gl, gl::PrimType::Quads);
      m_vertexArray.cleanup(gl, shader.program());

      material->deactivate(gl);
    }
  }
};

} // namespace

UvView::UvView(
  AppController& appController, MapDocument& document, std::unique_ptr<UvAdapter> adapter)
  : RenderView{appController}
  , m_document{document}
  , m_adapter{std::move(adapter)}
  , m_state{.camera = m_camera}
{
  setToolBox(m_toolBox);
  createTools();
  m_toolBox.disable();
  connectObservers();
}

UvView::~UvView() = default;

bool UvView::hasTarget() const
{
  return m_adapter->valid();
}

const UvViewState& UvView::state() const
{
  return m_state;
}

void UvView::setSubDivisions(const vm::vec2i& subDivisions)
{
  m_state.subDivisions = subDivisions;
  update();
}

void UvView::showEvent(QShowEvent* event)
{
  RenderView::showEvent(event);
  updateViewport(0, 0, width(), height());
}

void UvView::createTools()
{
  for (auto& tool : m_adapter->createTools(m_document, m_state))
  {
    addToolController(std::move(tool));
  }

  addToolController(std::make_unique<UvRotateTool>(m_document, m_state, *m_adapter));
  addToolController(std::make_unique<UvOriginTool>(m_state, *m_adapter));
  addToolController(std::make_unique<UvScaleTool>(m_document, m_state, *m_adapter));
  addToolController(std::make_unique<UvShearTool>(m_document, m_state, *m_adapter));
  addToolController(std::make_unique<UvOffsetTool>(m_document, m_state, *m_adapter));
  addToolController(std::make_unique<UvCameraTool>(m_camera));
}

void UvView::connectObservers()
{
  m_notifierConnection += m_document.documentWasLoadedNotifier.connect([&] { reload(); });
  m_notifierConnection += m_document.documentDidChangeNotifier.connect([&] { reload(); });
  m_notifierConnection +=
    m_document.selectionDidChangeNotifier.connect([&](const auto&) { reload(); });
  // the size of the texture is only known once it is loaded
  m_notifierConnection +=
    m_document.resourcesWereProcessedNotifier.connect([&](const auto&) { reload(); });
  m_notifierConnection += m_document.gridDidChangeNotifier.connect([&] { update(); });

  auto& prefs = PreferenceManager::instance();
  m_notifierConnection +=
    prefs.preferenceDidChangeNotifier.connect([&](const auto&) { update(); });

  m_notifierConnection +=
    m_camera.cameraDidChangeNotifier.connect([&](const auto&) { update(); });
}

void UvView::reload()
{
  if (
    updateUvViewTarget(m_state, *m_adapter, m_document.map().selection()) && !isVisible())
  {
    // a hidden view isn't resized until it is shown, so the viewport may be outdated
    m_state.zoomValid = false;
  }

  if (m_adapter->valid())
  {
    m_toolBox.enable();
  }
  else
  {
    m_toolBox.disable();
  }

  update();
}

void UvView::updateViewport(int x, int y, int width, int height)
{
  m_camera.setViewport({x, y, width, height});
  resetZoomIfInvalid(m_state, *m_adapter);
}

void UvView::renderContents(gl::Gl& gl)
{
  if (m_adapter->valid())
  {
    auto renderContext = render::RenderContext{
      gl, render::RenderMode::Render2D, m_camera, fontManager(), shaderManager()};
    renderContext.setFilterMode(
      pref(Preferences::TextureMinFilter), pref(Preferences::TextureMagFilter));

    auto renderBatch = render::RenderBatch{vboManager()};
    renderContext.setDpiScale(float(window()->devicePixelRatioF()));

    setupGL(renderContext);
    renderMaterial(renderContext, renderBatch);
    m_adapter->renderTarget(m_state, renderBatch);
    renderToolBox(renderContext, renderBatch);
    m_adapter->renderOverlay(m_state, renderBatch);

    renderBatch.render(renderContext);
  }
}

bool UvView::shouldRenderFocusIndicator() const
{
  return false;
}

const Color& UvView::getBackgroundColor()
{
  return pref(Preferences::BrowserBackgroundColor);
}

void UvView::setupGL(render::RenderContext& renderContext)
{
  auto& gl = renderContext.gl();

  const auto& viewport = renderContext.camera().viewport();
  const auto r = devicePixelRatioF();
  const auto x = int(viewport.x * r);
  const auto y = int(viewport.y * r);
  const auto width = int(viewport.width * r);
  const auto height = int(viewport.height * r);

  gl.viewport(x, y, width, height);

  if (pref(Preferences::EnableMSAA))
  {
    gl.enable(GL_MULTISAMPLE);
  }
  else
  {
    gl.disable(GL_MULTISAMPLE);
  }

  gl.enable(GL_BLEND);
  gl.blendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  gl.shadeModel(GL_SMOOTH);
  gl.disable(GL_DEPTH_TEST);
  gl.disable(GL_CULL_FACE);
}

void UvView::renderMaterial(render::RenderContext&, render::RenderBatch& renderBatch)
{
  if (gl::getTexture(m_adapter->material()))
  {
    renderBatch.addOneShot(std::make_unique<RenderMaterial>(m_state, *m_adapter));
  }
}

void UvView::renderToolBox(
  render::RenderContext& renderContext, render::RenderBatch& renderBatch)
{
  renderTools(renderContext, renderBatch);
}

void UvView::processEvent(const KeyEvent& event)
{
  ToolBoxConnector::processEvent(event);
}

void UvView::processEvent(const MouseEvent& event)
{
  ToolBoxConnector::processEvent(event);
}

void UvView::processEvent(const ScrollEvent& event)
{
  ToolBoxConnector::processEvent(event);
}

void UvView::processEvent(const GestureEvent& event)
{
  ToolBoxConnector::processEvent(event);
}

void UvView::processEvent(const CancelEvent& event)
{
  ToolBoxConnector::processEvent(event);
}

PickRequest UvView::pickRequest(const float x, const float y) const
{
  return PickRequest{vm::ray3d{m_camera.pickRay(x, y)}, m_camera};
}

mdl::PickResult UvView::pick(const vm::ray3d&) const
{
  return mdl::PickResult::byDistance();
}

} // namespace tb::ui
