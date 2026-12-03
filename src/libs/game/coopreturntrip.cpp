/* Copyright (c) 2026 The reone project contributors */

// The map's return trip in co-op (KotOR; eval/spec/return_trip.md).
//
// The host runs the game's own scripts: k_sup_guiopen sets the return button
// (SetReturnStrref), which the world state carries to the guests (kWorldReturn),
// and k_sup_gohawk makes the trip. Whoever presses the button, the party goes
// together: a guest asks the host (Command ReturnTrip), and a press with guests
// connected starts a ready check, as using an exit does. When it passes the host
// runs the trip, and its module change takes every player along.

#include "reone/game/coopsession.h"

#include <algorithm>

#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/returntrip.h"
#include "reone/resource/di/services.h"
#include "reone/resource/strings.h"
#include "reone/system/logutil.h"

namespace reone {

namespace game {

using namespace net;

static constexpr uint64_t kReturnCheckTicks = 10;

// The globals k_sup_guiopen reads besides the module's own waypoints.
static constexpr char kCurrentPlanetGlobal[] = "K_CURRENT_PLANET";
static constexpr char kLastModuleGlobal[] = "K_LAST_MODULE";

std::vector<uint32_t> CoopSession::playerCreatureIds() const {
    std::vector<uint32_t> ids;
    if (!isHost()) {
        return ids;
    }
    for (const auto &[connection, client] : _clients) {
        if (!client.welcomed) {
            continue;
        }
        if (client.slot.status == SlotStatus::Assigned && client.slot.creatureId) {
            ids.push_back(client.slot.creatureId);
        }
        if (client.standIn) {
            ids.push_back(client.standIn);
        }
        if (client.guestId) {
            ids.push_back(client.guestId);
        }
    }
    return ids;
}

bool CoopSession::requestReturnTrip() {
    if (isClient()) {
        submitRequest(CommandType::ReturnTrip, 0, 0);
        return true;
    }
    if (!isHost() || _config.hostOnlyTransitions) {
        return false;
    }
    bool anyClient = std::any_of(_clients.begin(), _clients.end(), [this](const auto &entry) {
        return entry.second.welcomed && hostApproved(entry.second);
    });
    if (!anyClient) {
        return false;
    }
    hostStartReturnTrip(0);
    return true;
}

void CoopSession::hostStartReturnTrip(uint32_t initiator) {
    if (_ready.active()) {
        // Pressing again answers the trip's running check.
        _ready.answer(initiator, true);
        return;
    }
    PendingExit exit;
    exit.returnTrip = true;
    exit.module = _game.services().resource.strings.getText(_game.party().returnStrRef()).substr(0, kMaxStringBytes);
    if (exit.module.empty()) {
        exit.module = "return trip";
    }
    hostStartReadyCheck(initiator, exit);
}

void CoopSession::hostRefreshReturn() {
    uint64_t tick = _game.tickCount();
    if (tick < _returnCheckTick + kReturnCheckTicks && !_returnKey.empty()) {
        return;
    }
    _returnCheckTick = tick;
    auto module = _game.module();
    if (_game.isTSL() || !module || !module->area()) {
        return;
    }
    bool anyClient = std::any_of(_clients.begin(), _clients.end(), [](const auto &entry) {
        return entry.second.welcomed;
    });
    if (!anyClient) {
        _returnKey.clear();
        return;
    }
    // k_sup_guiopen decides by the module's waypoints and these two globals:
    // run it again only when one of them changed.
    std::string key = module->name() + "|" + std::to_string(_game.getGlobalNumber(kCurrentPlanetGlobal)) + "|" +
                      _game.getGlobalString(kLastModuleGlobal);
    if (key == _returnKey) {
        return;
    }
    _returnKey = std::move(key);
    _game.refreshReturnOption();
    const auto &party = _game.party();
    info("Co-op: return button " + std::string(party.isReturnOffered() ? "offered" : "not offered") + " (" +
          std::to_string(party.returnStrRef()) + ") for " + _returnKey);
}

} // namespace game

} // namespace reone
