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

#include "base/NotifierConnection.h"
#include "gl/OrthographicCamera.h"
#include "mdl/PickResult.h"
#include "ui/RenderView.h"
#include "ui/ToolBox.h"
#include "ui/ToolBoxConnector.h"
#include "ui/UvViewState.h"

#include <memory>

class QWidget;

namespace tb
{
namespace render
{
class ActiveShader;
class RenderBatch;
class RenderContext;
} // namespace render

namespace ui
{
class AppController;
class MapDocument;
class UvAdapter;
class UvRotateTool;
class UvOriginTool;
class UvScaleTool;
class UvShearTool;
class UvOffsetTool;
class UvCameraTool;

/**
 * A view which allows the user to manipulate the UV coordinates of a selected object
 * interactively with the mouse.
 *
 * The adapter determines which kind of object the view shows and how the user's changes
 * affect its UV coordinates.
 */
class UvView : public RenderView, public ToolBoxConnector
{
  Q_OBJECT
private:
  MapDocument& m_document;

  gl::OrthographicCamera m_camera;
  std::unique_ptr<UvAdapter> m_adapter;
  UvViewState m_state;

  ToolBox m_toolBox;

  NotifierConnection m_notifierConnection;

public:
  UvView(
    AppController& appController,
    MapDocument& document,
    std::unique_ptr<UvAdapter> adapter);
  ~UvView() override;

  /**
   * Indicates whether the selection contains an object that this view can show.
   */
  bool hasTarget() const;

  const UvViewState& state() const;

  void setSubDivisions(const vm::vec2i& subDivisions);

protected:
  void showEvent(QShowEvent* event) override;

private:
  void createTools();

  void connectObservers();

  void reload();

  void updateViewport(int x, int y, int width, int height) override;
  void renderContents(gl::Gl& gl) override;
  bool shouldRenderFocusIndicator() const override;
  const Color& getBackgroundColor() override;

  void setupGL(render::RenderContext& renderContext);

  void renderMaterial(
    render::RenderContext& renderContext, render::RenderBatch& renderBatch);

  void renderToolBox(
    render::RenderContext& renderContext, render::RenderBatch& renderBatch);

public: // implement InputEventProcessor interface
  void processEvent(const KeyEvent& event) override;
  void processEvent(const MouseEvent& event) override;
  void processEvent(const ScrollEvent& event) override;
  void processEvent(const GestureEvent& event) override;
  void processEvent(const CancelEvent& event) override;

private:
  PickRequest pickRequest(float x, float y) const override;
  mdl::PickResult pick(const vm::ray3d& pickRay) const override;
};

} // namespace ui
} // namespace tb
