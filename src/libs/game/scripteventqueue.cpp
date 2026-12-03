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

#include "reone/game/scripteventqueue.h"

#include "reone/game/savedruntime.h"

namespace reone {

namespace game {

SavedScriptEvent savedScriptEventOf(const Event &event) {
    SavedScriptEvent saved;
    if (event.kind() == EventKind::SpellCastAt) {
        saved.type = kSavedScriptEventSpellCastAt;
        saved.integers = event.integers();
    } else if (event.kind() == EventKind::Conversation) {
        saved.type = kSavedScriptEventConversation;
    } else if (event.kind() == EventKind::ActivateItem) {
        saved.type = kSavedScriptEventActivateItem;
    } else {
        saved.type = kSavedScriptEventUserDefined;
        saved.integers = {static_cast<int32_t>(event.number())};
    }
    saved.floats = event.floats();
    saved.strings = event.strings();
    for (auto id : event.objects()) {
        saved.objects.emplace_back(id);
    }
    return saved;
}

} // namespace game

} // namespace reone
