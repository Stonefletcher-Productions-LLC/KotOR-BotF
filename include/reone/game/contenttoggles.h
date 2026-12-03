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

#include <cstdint>
#include <vector>

namespace reone {

namespace game {

class UserSettings;

/**
 * Our non-co-op content on top of upstream's single-player behaviour
 * (eval/spec/content_toggles.md). Every toggle off is upstream's behaviour;
 * on is our override. Read once per module load (Game::refreshContentToggles);
 * in a co-op session a guest uses the host's values (ModuleInfo).
 *
 * The graphics preset is not here: it is the existing Graphics options.
 */
struct ContentToggles {
    /** K2 feats, forms, prestige rules and the Grey save in K1; K2 scripts in K1 answered by TSL's rules. */
    bool k2ContentInK1 {true};
    /** A K1 session may present K2's UI (the K2 HUD and menus from the K2 install). */
    bool k2UiArtInK1 {true};
    /** K1 HUD: the stealth, auto-combat and weapon-set controls, and the 1-7 and weapon-switch keys. */
    bool k1HudParity {true};
    /** K2-only feat and power icons recoloured to K1's blue under a K1 HUD. */
    bool k2FeatIconsBlue {true};
    /** John Shepard cameos. */
    bool cameos {true};

    /** Every toggle off: upstream's behaviour. */
    static ContentToggles upstream();
    /** The player's settings; an unset key is on. */
    static ContentToggles fromSettings(const UserSettings &settings);

    /** One bit per toggle, in contentToggleInfos() order (the co-op wire form). */
    uint8_t toBits() const;
    static ContentToggles fromBits(uint8_t bits);

    bool operator==(const ContentToggles &other) const { return toBits() == other.toBits(); }
    bool operator!=(const ContentToggles &other) const { return !(*this == other); }
};

/** One toggle: its spec key (and Options control tag), settings key, label and field. */
struct ContentToggleInfo {
    const char *key;
    const char *settingKey;
    const char *label;
    bool ContentToggles::*field;
};

/** Every toggle, in a fixed order (Options rows, wire bits). */
const std::vector<ContentToggleInfo> &contentToggleInfos();

/** The info of the toggle with this spec key, or nullptr. */
const ContentToggleInfo *findContentToggle(const char *key);

/**
 * Whether K2's rules govern K2 content: in TSL always; in K1 with the K2
 * merge mounted and k2_content_in_k1 on. Off in K1 is upstream's K1 rules.
 */
constexpr bool k2RulesApply(bool tsl, bool k2Merged, const ContentToggles &toggles) {
    return tsl || (k2Merged && toggles.k2ContentInK1);
}

/** K2 content in a K1 session: K1, the merge mounted, the toggle on. */
constexpr bool k2ContentInK1Applies(bool tsl, bool k2Merged, const ContentToggles &toggles) {
    return !tsl && k2Merged && toggles.k2ContentInK1;
}

} // namespace game

} // namespace reone
