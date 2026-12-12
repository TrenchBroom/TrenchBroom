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

#include <cstddef>

class QMenu;
class QScreen;

namespace tb::ui
{

/**
 * Returns the number of actions that a menu can contain so that it comfortably fits on
 * the given screen.
 */
size_t maxMenuSize(const QScreen& screen);

/**
 * If the given menu contains more than maxSize actions, moves them into submenus of about
 * equal size. Each submenu is named after its first and last action.
 */
void splitMenu(QMenu& menu, size_t maxSize);

} // namespace tb::ui
