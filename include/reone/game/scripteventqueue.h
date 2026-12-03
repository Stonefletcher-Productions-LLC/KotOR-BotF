/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include "event.h"

namespace reone {

namespace game {

struct SavedScriptEvent;

// Script event types as a saved game stores them.
constexpr uint16_t kSavedScriptEventSpellCastAt = 2;
// Ours: the engine's own numbers for events saves have no known type for.
constexpr uint16_t kSavedScriptEventConversation = 0x7001;
constexpr uint16_t kSavedScriptEventActivateItem = 0x7002;
constexpr uint16_t kSavedScriptEventUserDefined = 11;

/** The saved form of a script event: its type, then its parameters. */
SavedScriptEvent savedScriptEventOf(const Event &event);

} // namespace game

} // namespace reone
