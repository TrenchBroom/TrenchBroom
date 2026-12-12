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

#include "ui/QMenuUtils.h"

#include <QAction>
#include <QMenu>
#include <QScreen>
#include <QString>

#include "kd/contracts.h"
#include "kd/ranges/chunk_view.h"

#include <algorithm>

namespace tb::ui
{

size_t maxMenuSize(const QScreen& screen)
{
  auto menu = QMenu{};
  auto* action = menu.addAction("X");

  const auto rowHeight = menu.actionGeometry(action).height();
  const auto frameHeight = menu.sizeHint().height() - rowHeight;
  const auto maxHeight = screen.availableGeometry().height() * 9 / 10;

  return size_t(std::max(1, (maxHeight - frameHeight) / rowHeight));
}

void splitMenu(QMenu& menu, const size_t maxSize)
{
  contract_pre(maxSize > 0);

  const auto actions = menu.actions();
  const auto actionCount = size_t(actions.size());
  if (actionCount <= maxSize)
  {
    return;
  }

  const auto chunkCount = (actionCount + maxSize - 1) / maxSize;
  const auto chunkSize = (actionCount + chunkCount - 1) / chunkCount;
  const auto separator = QString{" "} + QChar{0x2013} + QString{" "};

  for (const auto& chunk : actions | kdl::views::chunk(chunkSize))
  {
    auto* subMenu =
      menu.addMenu(chunk.front()->text() + separator + chunk.back()->text());
    for (auto* action : chunk)
    {
      menu.removeAction(action);
      subMenu->addAction(action);
    }
  }
}

} // namespace tb::ui
