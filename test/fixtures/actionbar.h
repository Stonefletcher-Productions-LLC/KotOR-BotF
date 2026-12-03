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

#include "reone/game/gui/actionbar.h"

namespace reone::game {
class ActionBarTestAccess {
public:
    static void addAttackAction(ActionBar &bar, const std::shared_ptr<gui::Button> &button, const std::shared_ptr<gui::Button> &icon = nullptr) {
        ActionBar::Slot slot;
        slot.slot.actions.emplace_back(ActionType::AttackObject);
        slot.button = button;
        slot.action = icon;
        bar._slots.push_back(std::move(slot));
    }
    static void addContextAction(ActionBar &bar, ContextAction action) {
        ActionBar::Slot slot;
        slot.slot.actions.push_back(std::move(action));
        bar._slots.push_back(std::move(slot));
    }
};

} // namespace reone::game
