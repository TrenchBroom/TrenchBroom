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

#include <QMenu>
#include <QPoint>
#include <QSet>
#include <QSize>

class QAction;
class QKeyEvent;
class QLineEdit;
class QShowEvent;
class QWidgetAction;

namespace tb::ui
{

/**
 * A menu with a search box at the top. While the search box contains text, the menu shows
 * the matching filter actions instead of its regular actions.
 */
class FilterMenu : public QMenu
{
  Q_OBJECT
private:
  QWidgetAction* m_searchAction = nullptr;
  QLineEdit* m_searchBox = nullptr;

  QSet<QAction*> m_filterActions;

  QPoint m_initialPosition;
  int m_filterWidth = 0;
  bool m_updatingFilter = false;

public:
  explicit FilterMenu(QWidget* parent = nullptr);

  /**
   * Adds an action that is only shown if it matches the text in the search box.
   */
  void addFilterAction(QAction* action);

  QSize sizeHint() const override;

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;
  void showEvent(QShowEvent* event) override;

private:
  void prepareToShow();
  void updateFilter();
  int measureFilterWidth();

  bool forwardKeyPress(QKeyEvent& event);
  bool typeInSearchBox(QKeyEvent& event);
  void selectFirstMatch();
};

} // namespace tb::ui
