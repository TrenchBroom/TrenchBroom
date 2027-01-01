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

#include "ui/FilterMenu.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QShowEvent>
#include <QStringList>
#include <QWidgetAction>

#include "ui/SearchBox.h"

#include <algorithm>

namespace tb::ui
{
namespace
{

void installEventFilterOnSubMenus(const QMenu& menu, QObject* eventFilter)
{
  for (const auto* action : menu.actions())
  {
    if (auto* subMenu = action->menu())
    {
      subMenu->installEventFilter(eventFilter);
      installEventFilterOnSubMenus(*subMenu, eventFilter);
    }
  }
}

bool isTextInput(const QKeyEvent& event)
{
  const auto text = event.text();
  return !(event.modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
         && !text.isEmpty() && text.front().isPrint() && !text.front().isSpace();
}

} // namespace

FilterMenu::FilterMenu(QWidget* parent)
  : QMenu{parent}
  , m_searchAction{new QWidgetAction{this}}
  , m_searchBox{createSearchBox()}
{
  m_searchBox->setObjectName("FilterMenu_SearchBox");
  m_searchBox->installEventFilter(this);
  // The size hint changes when the clear button appears, but the menu width must not
  m_searchBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  m_searchBox->setMinimumWidth(120);
  connect(m_searchBox, &QLineEdit::textChanged, this, &FilterMenu::updateFilter);

  auto* container = new QWidget{};
  auto* layout = new QHBoxLayout{};
  layout->setContentsMargins(6, 3, 6, 3);
  layout->addWidget(m_searchBox);
  container->setLayout(layout);

  m_searchAction->setDefaultWidget(container);
  addAction(m_searchAction);

  // Keep the focus in the search box when the menu requests it for keyboard navigation
  setFocusProxy(m_searchBox);

  connect(this, &QMenu::aboutToShow, this, &FilterMenu::prepareToShow);
}

void FilterMenu::addFilterAction(QAction* action)
{
  m_filterActions.insert(action);
  action->setVisible(false);
  addAction(action);
}

QSize FilterMenu::sizeHint() const
{
  // An open menu resizes itself whenever an action is changed. Skip this while updating
  // the filter because it's slow for large menus.
  return m_updatingFilter ? size() : QMenu::sizeHint();
}

bool FilterMenu::eventFilter(QObject* watched, QEvent* event)
{
  if (event->type() == QEvent::KeyPress)
  {
    auto& keyEvent = static_cast<QKeyEvent&>(*event);
    if (watched == m_searchBox ? forwardKeyPress(keyEvent) : typeInSearchBox(keyEvent))
    {
      return true;
    }
  }

  return QMenu::eventFilter(watched, event);
}

void FilterMenu::showEvent(QShowEvent* event)
{
  m_initialPosition = pos();
  QMenu::showEvent(event);
}

void FilterMenu::prepareToShow()
{
  if (isVisible())
  {
    return;
  }

  // An open sub menu receives all key presses
  installEventFilterOnSubMenus(*this, this);

  m_searchBox->clear();
  m_filterWidth = measureFilterWidth();
  setFocus();
}

void FilterMenu::updateFilter()
{
  const auto patterns = m_searchBox->text().split(' ', Qt::SkipEmptyParts);
  const auto hasFilter = !patterns.empty();

  const auto matchesFilter = [&](const auto* action) {
    return std::ranges::all_of(patterns, [&](const auto& pattern) {
      return action->text().contains(pattern, Qt::CaseInsensitive);
    });
  };

  m_updatingFilter = true;
  for (auto* action : actions())
  {
    if (action != m_searchAction)
    {
      const auto isFilterAction = m_filterActions.contains(action);
      action->setVisible(isFilterAction == hasFilter && matchesFilter(action));
    }
  }

  // Keep the width stable while the user types
  m_searchAction->defaultWidget()->setMinimumWidth(hasFilter ? m_filterWidth : 0);
  m_updatingFilter = false;

  if (isVisible())
  {
    // An open menu doesn't move when it grows beyond the screen, and it doesn't update
    // its scroll arrows. Both happen when it is shown again.
    popup(m_initialPosition);
    selectFirstMatch();
  }
}

int FilterMenu::measureFilterWidth()
{
  for (auto* action : m_filterActions)
  {
    action->setVisible(true);
  }
  const auto width = actionGeometry(m_searchAction).width();
  for (auto* action : m_filterActions)
  {
    action->setVisible(false);
  }
  return width;
}

bool FilterMenu::forwardKeyPress(QKeyEvent& event)
{
  if ((event.modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier)
  {
    return false;
  }

  switch (event.key())
  {
  case Qt::Key_Up:
  case Qt::Key_Down:
    if (!activeAction())
    {
      setActiveAction(m_searchAction);
    }
    break;
  case Qt::Key_Left:
    if (m_searchBox->cursorPosition() > 0 || m_searchBox->hasSelectedText())
    {
      return false;
    }
    break;
  case Qt::Key_Right:
    if (
      m_searchBox->cursorPosition() < m_searchBox->text().size()
      || m_searchBox->hasSelectedText())
    {
      return false;
    }
    break;
  case Qt::Key_Return:
  case Qt::Key_Enter:
    if (!activeAction() || activeAction() == m_searchAction)
    {
      selectFirstMatch();
    }
    if (!activeAction() || activeAction() == m_searchAction)
    {
      // Without a selected entry, the menu would close
      return true;
    }
    break;
  default:
    return false;
  }

  keyPressEvent(&event);
  return true;
}

bool FilterMenu::typeInSearchBox(QKeyEvent& event)
{
  if (!isTextInput(event))
  {
    return false;
  }

  // This closes the open sub menu
  setActiveAction(m_searchAction);

  // After a sub menu was open, QMenu changes the active action once more after a delay. A
  // show event is the only way to prevent this.
  auto showEvent = QShowEvent{};
  QCoreApplication::sendEvent(this, &showEvent);

  QCoreApplication::sendEvent(m_searchBox, &event);
  return true;
}

void FilterMenu::selectFirstMatch()
{
  const auto allActions = actions();
  const auto iFirstMatch = std::ranges::find_if(allActions, [&](auto* action) {
    return action->isVisible() && m_filterActions.contains(action);
  });
  setActiveAction(iFirstMatch != allActions.end() ? *iFirstMatch : nullptr);
}

} // namespace tb::ui
