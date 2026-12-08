/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/coopsession.h"

#include <algorithm>
#include <array>
#include <utility>

#include <boost/algorithm/string/case_conv.hpp>

#include "reone/game/coopcommand.h"
#include "reone/game/game.h"
#include "reone/game/gui/confirmpopup.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/system/logutil.h"

namespace reone {
namespace game {

namespace {

bool isCompanionHub(const std::string &module) {
    const auto name = boost::to_lower_copy(module);
    return name == "tar_m02af" || name.rfind("ebo_", 0) == 0 || name == "003ebo";
}

std::array<const Party::Member *, 2> selectablePartners(Game &game) {
    const auto &party = game.party();
    std::array<const Party::Member *, 2> partners {};
    if (party.isSoloMode()) {
        return partners;
    }
    size_t count = 0;
    for (const auto &member : party.members()) {
        if (member.npc < 0 || member.npc == party.controlledNpc() || !member.creature ||
            !member.creature->isRuntimeLive() || member.creature->isDead() || member.creature->isTemporarilyDead() ||
            member.creature->isInCombat() || member.creature->isInConversation() ||
            !member.creature->isCommandable() || coopScriptHoldsCreature(game, *member.creature)) {
            continue;
        }
        // The handover clears ordinary actions. Let locked actions finish
        // with their original character and inventory owner first.
        const auto &actions = member.creature->actions();
        if (std::any_of(actions.begin(), actions.end(), [](const auto &action) { return action->locked(); })) {
            return {};
        }
        if (count == partners.size()) {
            return {};
        }
        partners[count++] = &member;
    }
    if (partners[1] && partners[1]->npc < partners[0]->npc) {
        std::swap(partners[0], partners[1]);
    }
    return partners;
}

} // namespace

void CoopSession::hostUpdatePartnerChoice() {
    auto module = _game.module();
    if (!module || !module->area() || module != _hostModule.lock()) {
        return;
    }
    if (_partnerChoiceGeneration != _generation) {
        _partnerChoicePending = isCompanionHub(_partnerChoiceModule) || isCompanionHub(module->name());
        _partnerChoiceModule = module->name();
        _partnerChoiceGeneration = _generation;
    }
    hostTrackPartnerRoster();
    hostReturnLeaderFromGuestPartner();

    HostClient *guest = nullptr;
    for (auto &[connection, client] : _clients) {
        if (client.welcomed && client.approved && client.guestId && client.moduleGeneration == _generation) {
            guest = &client;
            break;
        }
    }

    auto &party = _game.party();
    auto partners = selectablePartners(_game);
    auto leader = party.getLeader();
    auto guestMain = guest ? _game.getObjectById<Creature>(guest->guestId) : nullptr;
    const bool canOffer = _partnerChoicePending && guestMain && guestMain->isRuntimeLive() &&
                          !guestMain->isInCombat() && !guest->viewing && !guest->storeOpen &&
                          !guest->benchOpen && !guest->terminalControl && partners[1] && leader &&
                          !leader->isDead() && !leader->isInCombat() && !_game.isModuleTransitionScheduled() &&
                          _game.currentScreen() == Game::Screen::InGame && !_ready.active() && !hostSharedScene();

    if (_partnerChoice.id) {
        if (_partnerOfferGeneration == _generation && canOffer && guest->clientId == _partnerOfferClient &&
            _partnerChoice.options[0].npc == partners[0]->npc && _partnerChoice.options[1].npc == partners[1]->npc) {
            return;
        }
        for (auto &[connection, client] : _clients) {
            if (client.clientId == _partnerOfferClient) {
                send(connection, net::encode(net::PartnerChoice {}));
                break;
            }
        }
        _partnerChoice = {};
        _partnerOfferClient = 0;
    }
    if (!canOffer) {
        return;
    }

    _partnerChoice.id = _nextPartnerChoiceId++;
    if (!_nextPartnerChoiceId) {
        _nextPartnerChoiceId = 1;
    }
    for (size_t i = 0; i < partners.size(); ++i) {
        auto name = partners[i]->creature->name();
        if (name.empty()) {
            name = partners[i]->creature->tag();
        }
        if (name.empty()) {
            name = "Companion " + std::to_string(i + 1);
        }
        _partnerChoice.options[i] = {partners[i]->npc, name.substr(0, 32)};
    }
    _partnerOfferClient = guest->clientId;
    _partnerOfferGeneration = _generation;
    send(guest->connection, net::encode(_partnerChoice));
}

void CoopSession::hostTrackPartnerRoster() {
    // Outside the hubs the story forces parties (Mission and Zaalbar in the
    // Undercity, T3 at the Sith base, Canderous at Davik's). The guest then
    // gets the higher of the two as a stand-in partner
    // (Party::isPairedGuestMember); offer the pick again so they can choose
    // between the two they have. A lone companion is no choice to offer. The offer waits for a quiet moment
    // like the hub's: out of combat, scenes and the host's screens.
    const auto &party = _game.party();
    std::array<int, 2> roster {-1, -1};
    size_t count = 0;
    for (const auto &member : party.members()) {
        if (member.npc < 0 || member.npc == party.controlledNpc() || !member.creature) {
            continue;
        }
        if (count == roster.size()) {
            return; // not a pair: nothing to offer
        }
        roster[count++] = member.npc;
    }
    if (count != roster.size()) {
        return; // a transient roster (members joining one by one) is not recorded
    }
    if (roster[1] < roster[0]) {
        std::swap(roster[0], roster[1]);
    }
    if (roster == _partnerChoiceRoster) {
        return;
    }
    const bool seenBefore = _partnerChoiceRoster[0] >= 0;
    _partnerChoiceRoster = roster;
    if (seenBefore && _pairedGuestNpc >= 0 && roster[0] != _pairedGuestNpc && roster[1] != _pairedGuestNpc) {
        _partnerChoicePending = true;
    }
}

void CoopSession::hostReturnLeaderFromGuestPartner() {
    // The guest's partner can change under the host's leader: a second
    // companion joining makes one of the two the guest's (the second in roster
    // order: Bastila joining Carth hands Carth to the guest,
    // Party::isPairedGuestMember), and the host may have been playing them.
    // The host can't switch to the guest's partner
    // (Party::canPlayerLead), so it goes back to its own character at the
    // first quiet moment, as for a partner pick (hostHandlePartnerPick). Until
    // then the guest plays its own character (hostControlledId).
    auto &party = _game.party();
    auto leader = party.getLeader();
    if (!leader || !isPairedGuestCompanion(leader->id()) || !pairedGuestMain()) {
        return; // nothing to give back without a guest to play the partner
    }
    // The host's own character: the PC, or the NPC a control switch made it.
    auto main = party.controlledNpc() == kNpcPlayer ? party.player() : party.getMemberByNPC(party.controlledNpc());
    if (!main || main == leader || !party.isMember(*main) || party.isSoloMode() || !main->isCommandable() ||
        main->isDead() || main->isTemporarilyDead() || main->isInCombat() || main->isInConversation() ||
        leader->isInConversation() || coopScriptHoldsCreature(_game, *main) ||
        _game.currentScreen() != Game::Screen::InGame || _game.isModuleTransitionScheduled() || hostSharedScene()) {
        return;
    }
    if (party.setPartyLeader(party.controlledNpc()) && party.getLeader() != leader) {
        info("Co-op: the host's leader went back to its own character; " + leader->tag() + " is the guest's partner");
    }
}

void CoopSession::hostHandlePartnerPick(HostClient &client, const net::PartnerPick &pick) {
    // Receive polling can run before the first tick publishes a replacement
    // module. An answer still in flight belongs to the old visit.
    auto module = _game.module();
    if (!module || module != _hostModule.lock()) {
        return;
    }
    hostUpdatePartnerChoice();
    if (_partnerOfferClient != client.clientId || _partnerChoice.id != pick.choiceId) {
        return; // A queued answer can arrive after a transition or a combat round began.
    }
    const auto &options = _partnerChoice.options;
    if (options[0].npc != pick.npc && options[1].npc != pick.npc) {
        hostViolation(client, "a companion outside the current offer");
        return;
    }

    auto &party = _game.party();
    auto companion = party.getMemberByNPC(pick.npc);
    if (companion == party.getLeader()) {
        auto main = party.player();
        if (!main || main == companion || !main->isCommandable() || main->isDead() || main->isTemporarilyDead() ||
            main->isInCombat() || main->isInConversation() || coopScriptHoldsCreature(_game, *main) ||
            !party.setPartyLeader(party.controlledNpc())) {
            hostNotice(client, net::NoticeKind::Refusal, "The host's current character is busy. Choose the other companion.");
            send(client.connection, net::encode(_partnerChoice));
            return;
        }
    }

    if (client.slot.npc != pick.npc) {
        if (auto previous = party.getMemberByNPC(client.slot.npc)) {
            hostTakeControl(*previous);
            if (client.playingCompanion && client.steerApplied) {
                previous->setMovementType(Creature::MovementType::None);
            }
        }
        hostTakeControl(*companion);
        client.playingCompanion = false;
        client.steer.moving = false;
        client.steerTimeline.stop();
        client.steerApplied = false;
    }
    _pairedGuestNpc = pick.npc;
    client.partnerNoticeNpc = pick.npc; // told below, with how to switch
    _partnerChoicePending = false;
    _partnerChoice = {};
    _partnerOfferClient = 0;
    hostUpdateSlots();
    send(client.connection, net::encode(net::PartnerChoice {}));
    hostNotice(client, net::NoticeKind::Info, companion->name() + " is your companion. Press Tab to switch.");
}

void CoopSession::clientReceivePartnerChoice(net::PartnerChoice choice) {
    clientClosePartnerChoice();
    _partnerChoice = std::move(choice);
}

void CoopSession::clientPromptPartnerChoice() {
    if (!_partnerChoice.id || !_moduleLoaded || _loadedGeneration != _module.generation ||
        !_game.pendingScreenMayOpen() || _game.topShownPopup() ||
        _clientReady.state == net::ReadyState::Active || !showsPrompts()) {
        return;
    }
    if (!_game._confirmPopup) {
        _game._confirmPopup = _game.tryLoadGUI<ConfirmPopup>();
    }
    if (!_game._confirmPopup || _game._confirmPopup->isVisible()) {
        return;
    }

    std::vector<ConfirmPopup::Choice> choices;
    auto id = _partnerChoice.id;
    for (const auto &option : _partnerChoice.options) {
        choices.push_back({option.name, [this, id, npc = option.npc]() {
                               if (_partnerChoice.id == id) {
                                   _partnerChoice = {};
                                   _partnerPopupSerial = 0;
                                   send(_hostConnection, net::encode(net::PartnerPick {id, npc}));
                               }
                           }});
    }
    _game.putMessagePopupOnTop();
    _game._confirmPopup->showChoices("Choose your co-op companion", std::move(choices));
    _partnerPopupSerial = _game._confirmPopup->serial();
}

void CoopSession::clientClosePartnerChoice() {
    if (_partnerPopupSerial && _game._confirmPopup && _game._confirmPopup->isVisible() &&
        _game._confirmPopup->serial() == _partnerPopupSerial) {
        _game._confirmPopup->hide();
    }
    _partnerPopupSerial = 0;
}

} // namespace game
} // namespace reone
