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

#include <filesystem>
#include <optional>
#include <vector>

namespace tb::ui::SystemPaths
{
/**
 * Returns the path to the TrenchBroom executable.
 */
std::filesystem::path appFile();

/**
 * Returns the directory containing the TrenchBroom executable (this will be inside the
 * .app bundle on macOS).
 */
std::filesystem::path appDirectory();

/**
 * Returns the path to the AppImage file if the application is running as an AppImage.
 */
std::optional<std::filesystem::path> appImageFile();

/**
 * Returns the directory where configs should be written
 * e.g. `C:\\Users\\<user>\\AppData\\Roaming\\TrenchBroom`
 */
std::filesystem::path userDataDirectory();

/**
 * Returns the directory where user game packages are stored.
 */
std::filesystem::path userGamesDirectory();

/**
 * Returns the user's documents directory, e.g. `~/Documents`. It may not exist.
 */
std::filesystem::path documentsDirectory();

std::filesystem::path tempDirectory();

std::filesystem::path logFilePath();

std::filesystem::path preferenceFilePath();

std::filesystem::path findResourceFile(const std::filesystem::path& file);
/**
 * Returns the possible search paths for the requested directory name.
 * They may or may not exist.
 */
std::vector<std::filesystem::path> findResourceDirectories(
  const std::filesystem::path& directory);

void setPortable();
void setPortable(bool newState);
bool isPortable();

} // namespace tb::ui::SystemPaths
