/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <string>
#include <vector>

namespace reone {

namespace game {

/**
 * Bonds of the Force is two-player only (issue #245): a host plays Host Co-op
 * (Paired Mode, "paired"). Host Three-Player (Story Mode, "story") is no
 * longer offered. Story Mode's code stays for now (later stages remove it), so
 * the internal session still accepts "story"; only what a player can choose
 * changes here.
 */
struct CoopHostModeChoice {
    std::string label; ///< the button text, as the Co-op screen and the launchers name it
    std::string mode;  ///< the --coop-mode value it hosts
};

/** The hosting layouts a player is offered, top to bottom: Host Co-op only. */
inline const std::vector<CoopHostModeChoice> &coopHostModeChoices() {
    static const std::vector<CoopHostModeChoice> choices {{"Host Co-op", "paired"}};
    return choices;
}

/**
 * The mode a player-started host plays for \p requested. An older reone.cfg,
 * launcher or shortcut that asks for Host Three-Player ("story") hosts Host
 * Co-op instead, so its saves load as Host Co-op. Any other value comes back
 * unchanged, so an unknown mode is still refused where it is checked.
 */
inline std::string coopPlayerHostMode(const std::string &requested) {
    return requested == "story" ? std::string("paired") : requested;
}

} // namespace game

} // namespace reone
