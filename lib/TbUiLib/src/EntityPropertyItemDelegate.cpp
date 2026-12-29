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

#include "ui/EntityPropertyItemDelegate.h"

#include <QCompleter>
#include <QDebug>
#include <QEvent>
#include <QLineEdit>
#include <QPersistentModelIndex>
#include <QSortFilterProxyModel>
#include <QTimer>

#include "ui/EntityPropertyModel.h"
#include "ui/EntityPropertyTable.h"

namespace tb::ui
{

EntityPropertyItemDelegate::EntityPropertyItemDelegate(
  EntityPropertyTable* table,
  EntityPropertyModel* model,
  const QSortFilterProxyModel* proxyModel,
  QWidget* parent)
  : QStyledItemDelegate{parent}
  , m_table{table}
  , m_model{model}
  , m_proxyModel{proxyModel}
{
}

QWidget* EntityPropertyItemDelegate::createEditor(
  QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
  auto* editor = QStyledItemDelegate::createEditor(parent, option, index);
  if (auto* lineEdit = dynamic_cast<QLineEdit*>(editor))
  {
    setupCompletions(lineEdit, index);
    setupPromoteDefaultProperty(lineEdit, index);
  }
  return editor;
}

void EntityPropertyItemDelegate::setEditorData(
  QWidget* editor, const QModelIndex& index) const
{
  QStyledItemDelegate::setEditorData(editor, index);

  // show the completions immediately when the editor is opened if the editor's text is
  // empty
  if (auto* lineEdit = dynamic_cast<QLineEdit*>(editor))
  {
    // Delay to work around https://github.com/TrenchBroom/TrenchBroom/issues/3082
    // Briefly, when typing the first letter of the text you want to enter to open the
    // cell editor, when setEditorData() runs, the letter has not been inserted into the
    // QLineEdit yet. Opening the completion popup and then typing the letter causes the
    // editor to close, which is issue #3082 and quite annoying. Only happens on Linux.
    QTimer::singleShot(0, lineEdit, [lineEdit]() {
      const auto text = lineEdit->text();
      if (text.isEmpty())
      {
        if (auto* completer = lineEdit->completer())
        {
          completer->setCompletionPrefix("");
          completer->complete();
        }
      }
    });
  }
}

void EntityPropertyItemDelegate::setupCompletions(
  QLineEdit* lineEdit, const QModelIndex& index) const
{
  auto* completer = new QCompleter{getCompletions(index), lineEdit};
  completer->setCaseSensitivity(Qt::CaseInsensitive);
  completer->setModelSorting(QCompleter::CaseInsensitivelySortedModel);
  lineEdit->setCompleter(completer);

  connect(
    completer,
    QOverload<const QString&>::of(&QCompleter::activated),
    this,
    [&, lineEdit](const QString& value) {
      lineEdit->setText(value);
      m_table->finishEditing(lineEdit);
    });

  connect(lineEdit, &QLineEdit::returnPressed, this, [&, lineEdit, completer]() {
    if (completer->popup()->isVisible() && !completer->popup()->currentIndex().isValid())
    {
      m_table->finishEditing(lineEdit);
    }
  });
}

void EntityPropertyItemDelegate::setupPromoteDefaultProperty(
  QLineEdit* lineEdit, const QModelIndex& index) const
{
  // Only return accepts an unchanged default value. The editor also commits its value
  // when it loses the focus, but that must not add a property.
  connect(
    lineEdit,
    &QLineEdit::returnPressed,
    this,
    [this, lineEdit, persistentIndex = QPersistentModelIndex{index}]() {
      if (lineEdit->text() == persistentIndex.data(Qt::EditRole).toString())
      {
        m_model->promoteDefaultProperty(m_proxyModel->mapToSource(persistentIndex));
      }
    });
}

QStringList EntityPropertyItemDelegate::getCompletions(const QModelIndex& index) const
{
  auto completions = m_model->getCompletions(m_proxyModel->mapToSource(index));
  completions.sort(Qt::CaseInsensitive);
  return completions;
}

} // namespace tb::ui
