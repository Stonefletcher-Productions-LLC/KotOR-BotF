#pragma once

#include "reone/game/gui/actionbar.h"

namespace reone::game {
class ActionBarTestAccess {
public:
    static void addAttackAction(ActionBar &bar, const std::shared_ptr<gui::Button> &button) {
        ActionBar::Slot slot;
        slot.slot.actions.emplace_back(ActionType::AttackObject);
        slot.button = button;
        bar._slots.push_back(std::move(slot));
    }
    static void addContextAction(ActionBar &bar, ContextAction action) {
        ActionBar::Slot slot;
        slot.slot.actions.push_back(std::move(action));
        bar._slots.push_back(std::move(slot));
    }
};

} // namespace reone::game
