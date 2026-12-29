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

#include <QStyledItemDelegate>

class QLineEdit;
class QSortFilterProxyModel;

namespace tb::ui
{
class EntityPropertyModel;
class EntityPropertyTable;

class EntityPropertyItemDelegate : public QStyledItemDelegate
{
  Q_OBJECT
private:
  EntityPropertyTable* m_table;
  EntityPropertyModel* m_model;
  const QSortFilterProxyModel* m_proxyModel;

public:
  EntityPropertyItemDelegate(
    EntityPropertyTable* table,
    EntityPropertyModel* model,
    const QSortFilterProxyModel* proxyModel,
    QWidget* parent = nullptr);

  QWidget* createEditor(
    QWidget* parent,
    const QStyleOptionViewItem& option,
    const QModelIndex& index) const override;
  void setEditorData(QWidget* editor, const QModelIndex& index) const override;

private:
  void setupCompletions(QLineEdit* lineEdit, const QModelIndex& index) const;
  void setupPromoteDefaultProperty(QLineEdit* lineEdit, const QModelIndex& index) const;
  QStringList getCompletions(const QModelIndex& index) const;
};

} // namespace tb::ui
