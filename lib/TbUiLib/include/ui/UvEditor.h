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

#include <QWidget>

#include "base/NotifierConnection.h"

#include "vm/mat.h"

class QSpinBox;
class QAbstractButton;
class QStackedWidget;

namespace tb::mdl
{
struct UpdateBrushFaceAttributes;
} // namespace tb::mdl

namespace tb::ui
{
class AppController;
class MapDocument;
class PatchUvAdapter;
class UvView;

/**
 * Edits the UV coordinates of a selected brush face or patch.
 */
class UvEditor : public QWidget
{
  Q_OBJECT
private:
  MapDocument& m_document;

  QStackedWidget* m_uvViews = nullptr;
  UvView* m_faceUvView = nullptr;
  UvView* m_patchUvView = nullptr;
  const PatchUvAdapter* m_patchUvAdapter = nullptr;
  QSpinBox* m_xSubDivisionEditor = nullptr;
  QSpinBox* m_ySubDivisionEditor = nullptr;

  QAbstractButton* m_resetUvButton = nullptr;
  QAbstractButton* m_resetUvToWorldButton = nullptr;
  QAbstractButton* m_flipUAxisButton = nullptr;
  QAbstractButton* m_flipVAxisButton = nullptr;
  QAbstractButton* m_rotateUvCCWButton = nullptr;
  QAbstractButton* m_rotateUvCWButton = nullptr;

  NotifierConnection m_notifierConnection;

public:
  explicit UvEditor(
    AppController& appController, MapDocument& document, QWidget* parent = nullptr);

  bool cancelMouseDrag();

private:
  void reload();
  void updateView();
  void updateButtons();

private:
  void createGui(AppController& appController);

  void connectObservers();

  void resetUvClicked();
  void resetUvToWorldClicked();
  void flipUvHClicked();
  void flipUvVClicked();
  void rotateUvCCWClicked();
  void rotateUvCWClicked();

  /**
   * Applies the given update to all selected brush faces and transforms the control
   * points of the patch that the patch view shows.
   */
  void transformUvs(
    const mdl::UpdateBrushFaceAttributes& faceUpdate, const vm::mat4x4d& patchTransform);

  void subDivisionChanged();
};

} // namespace tb::ui
