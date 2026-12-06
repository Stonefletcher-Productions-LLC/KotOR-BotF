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

#include "reone/game/contenttoggles.h"

#include "reone/game/options.h"
#include "reone/game/usersettings.h"

#include <cstring>

namespace reone {

namespace game {

const std::vector<ContentToggleInfo> &contentToggleInfos() {
    // The order is the wire order: append only.
    static const std::vector<ContentToggleInfo> infos {
        {"k2_content_in_k1", "content.k2_content_in_k1", "K2 feats and forms in K1", &ContentToggles::k2ContentInK1},
        {"k2_ui_art_in_k1", "content.k2_ui_art_in_k1", "K2 interface in K1", &ContentToggles::k2UiArtInK1},
        {"k1_hud_parity", "content.k1_hud_parity", "K1 HUD extra controls", &ContentToggles::k1HudParity},
        {"k2_feat_icons_blue", "content.k2_feat_icons_blue", "Blue K2 feat icons", &ContentToggles::k2FeatIconsBlue},
        // Bit 4 was the retired Shepard cameos toggle: a host from before its
        // removal may still set it, and fromBits ignores it. A new toggle here
        // would take bit 4 and read that stale bit, so bump the protocol with it.
    };
    return infos;
}

const ContentToggleInfo *findContentToggle(const char *key) {
    for (const auto &info : contentToggleInfos()) {
        if (std::strcmp(info.key, key) == 0) {
            return &info;
        }
    }
    return nullptr;
}

ContentToggles ContentToggles::upstream() {
    return fromBits(0);
}

ContentToggles ContentToggles::fromSettings(const UserSettings &settings) {
    ContentToggles toggles;
    for (const auto &info : contentToggleInfos()) {
        toggles.*info.field = settings.getBool(info.settingKey, true);
    }
    return toggles;
}

uint8_t ContentToggles::toBits() const {
    uint8_t bits = 0;
    const auto &infos = contentToggleInfos();
    for (size_t i = 0; i < infos.size(); ++i) {
        if (this->*infos[i].field) {
            bits |= static_cast<uint8_t>(1u << i);
        }
    }
    return bits;
}

ContentToggles ContentToggles::fromBits(uint8_t bits) {
    ContentToggles toggles;
    const auto &infos = contentToggleInfos();
    for (size_t i = 0; i < infos.size(); ++i) {
        toggles.*infos[i].field = (bits & (1u << i)) != 0;
    }
    return toggles;
}

} // namespace game

} // namespace reone
