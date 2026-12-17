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

#include "base/Macros.h"
#include "base/Preference.h"
#include "base/PreferenceManager.h"

#include <utility>

namespace tb
{

/**
 * Sets a preference and restores its previous value when destroyed.
 */
template <typename T>
class PreferenceOverride
{
private:
  Preference<T>& m_preference;
  T m_previousValue;

public:
  template <typename U>
  PreferenceOverride(Preference<T>& preference, U&& value)
    : m_preference{preference}
    , m_previousValue{pref(preference)}
  {
    setPref(m_preference, std::forward<U>(value));
  }

  ~PreferenceOverride() { setPref(m_preference, m_previousValue); }

  deleteCopyAndMove(PreferenceOverride);
};

template <typename T, typename U>
PreferenceOverride(Preference<T>&, U&&) -> PreferenceOverride<T>;

} // namespace tb
