/* Copyright (c) 2026 The reone project contributors */

// Co-op stand-ins (CO-OP_DESIGN.md item 12, eval/spec/coop_standins.md). The
// host decides when a player gets one, builds it, and removes it; a client
// only builds the look of the stand-in the host announced.

#include "reone/system/portablemath.h"
#include "reone/game/coopstandin.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <boost/algorithm/string.hpp>
#include <boost/format.hpp>
#include <boost/json.hpp>

#include "reone/game/action.h"
#include "reone/game/autolevel.h"
#include "reone/game/easteregg.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/game/coopreplication.h"
#include "reone/game/coopsession.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/location.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/trigger.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/party.h"
#include "reone/game/pathfinder.h"
#include "reone/game/saveprovenance.h"
#include "reone/resource/gff.h"
#include "reone/resource/provider/gffs.h"
#include "reone/system/logutil.h"

using namespace reone::net;

namespace reone {

namespace game {

// Rules and helpers

const std::vector<CoopStandInSection> &coopStandInSections() {
    // From the survey of the K1 data (eval/spec/coop_standins.md). A section
    // not listed plays: stand-ins spawn and fight beside the solo character.
    static const std::vector<CoopStandInSection> sections {
        // A hub, not a story solo: the duels are optional and the ring is
        // sealed off. The Paired Mode guest's character stays in the cantina
        // (playtest 2026-12-06: held out of the whole module, the guest had
        // no character there at all, even after reconnecting).
        {"tar_m02ae", CoopStandInRule::Watch, "Taris Upper City cantina: the refereed one-on-one duel ring", /*ring=*/true},
        // Owner 2026-11-25: the guest spectates Malak's one-on-one duel. The
        // hangar's scripts take Carth and Bastila out of the party for it
        // (k_plev_combtlk0 RemovePartyMember), so lev_m40ac leaves the PC with
        // no companion only for the duel and its finale; before it the guest
        // holds a companion and the rule does not apply.
        {"lev_m40ac", CoopStandInRule::Watch, "Leviathan hangar: Malak's one-on-one duel"},
        // Owner rule: the guest spectates story solos. Naga Sadow's tomb is
        // Korriban's final test, which the PC takes alone: Uthar's talk at the
        // academy takes the companions out of the party before it (E93,
        // k_pkor_partyleav), so korr_m39aa leaves the PC with no companion
        // for the whole module. Before the test the guest holds a companion
        // and the rule does not apply.
        {"korr_m39aa", CoopStandInRule::Watch, "Naga Sadow's tomb: Korriban's final test, the PC alone"},
        {"sta_m45ac", CoopStandInRule::Watch, "Star Forge: the final duel"},
        // Owner rule: the guest spectates story solos. Bastila's talk on the
        // Star Forge (E70, k_psta_door) removes and destroys every companion,
        // the guest's included, so the PC is alone from her duel to the end:
        // sta_m45ad, Malak's duel, leaves the PC with no companion for the
        // whole module, as sta_m45ac does.
        {"sta_m45ad", CoopStandInRule::Watch, "Star Forge: Malak's duel"},
        {"unk_m44ab", CoopStandInRule::Watch, "Rakatan Temple: the forced duel with Bastila"},
        {"unk_m44ac", CoopStandInRule::Watch, "Rakatan Temple: the forced duel with Bastila"},
        {"stunt_*", CoopStandInRule::Watch, "cutscene modules: no gameplay"},
    };
    return sections;
}

namespace {

const CoopStandInSection *findStandInSection(const std::string &module) {
    auto name = boost::to_lower_copy(module);
    for (const auto &section : coopStandInSections()) {
        std::string pattern(section.module);
        bool prefix = !pattern.empty() && pattern.back() == '*';
        if (prefix ? name.compare(0, pattern.size() - 1, pattern, 0, pattern.size() - 1) == 0 && name.size() >= pattern.size() - 1
                   : name == pattern) {
            return &section;
        }
    }
    return nullptr;
}

} // namespace

CoopStandInRule coopStandInRule(const std::string &module) {
    const auto *section = findStandInSection(module);
    return section ? section->rule : CoopStandInRule::Play;
}

bool coopStandInDuelRing(const std::string &module) {
    const auto *section = findStandInSection(module);
    return section && section->ring;
}

const char *coopStandInRuleName(CoopStandInRule rule) {
    return rule == CoopStandInRule::Watch ? "watch" : "play";
}

CoopStandInRule coopSwitchedControlRule() {
    // Owner 2026-11-25: in a story solo the guest spectates (eval/spec/
    // module_gates.md, Leviathan fault 1): the switched-to character acts alone.
    return CoopStandInRule::Watch;
}

std::string coopStandInResRef(int appearance, int gender, uint32_t sourceHostId, const std::string &templ) {
    auto result = std::string(kStandInPrefix) + std::to_string(appearance) + ":" + std::to_string(gender) + ":" +
                  std::to_string(sourceHostId);
    if (isCoopTemplateName(templ)) {
        result += ":" + templ;
    }
    return result;
}

bool isCoopTemplateName(const std::string &templ) {
    return !templ.empty() && templ.size() <= 16 && std::all_of(templ.begin(), templ.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
}

std::string coopStandInLabel(const std::string &creatureName, const std::string &playerName) {
    if (creatureName.empty() || creatureName == playerName) {
        return playerName;
    }
    if (playerName.empty()) {
        return creatureName;
    }
    return creatureName + " (" + playerName + ")";
}

bool parseCoopStandInResRef(const std::string &resref, int &appearance, int &gender, uint32_t &sourceHostId, std::string *templ) {
    size_t prefix = std::strlen(kStandInPrefix);
    if (resref.size() <= prefix || resref.compare(0, prefix, kStandInPrefix) != 0 || resref.size() > 64) {
        return false;
    }
    std::vector<std::string> parts;
    auto body = resref.substr(prefix);
    boost::split(parts, body, boost::is_any_of(":"));
    if (parts.size() != 3 && parts.size() != 4) {
        return false;
    }
    if (parts.size() == 4 && !isCoopTemplateName(parts[3])) {
        return false;
    }
    uint64_t values[3] {};
    for (size_t i = 0; i < 3; ++i) {
        const auto &part = parts[i];
        if (part.empty() || part.size() > 10 ||
            !std::all_of(part.begin(), part.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
            return false;
        }
        values[i] = std::stoull(part);
    }
    if (values[0] > 100000 || values[1] > 4 || values[2] == 0 || values[2] > 0xffffffffull) {
        return false;
    }
    appearance = static_cast<int>(values[0]);
    gender = static_cast<int>(values[1]);
    sourceHostId = static_cast<uint32_t>(values[2]);
    if (templ) {
        *templ = parts.size() == 4 ? parts[3] : std::string();
    }
    return true;
}

bool isRetiredCoopCameoResRef(const std::string &resref) {
    int appearance = 0;
    int gender = 0;
    uint32_t source = 0;
    std::string templ;
    return parseCoopStandInResRef(resref, appearance, gender, source, &templ) && templ == kRetiredCoopCameoTemplate;
}

std::vector<glm::vec2> coopStandInOffsets(float facing, int index) {
    // Forward and right of the solo character. Players alternate sides; a
    // later pair stands a step further back.
    glm::vec2 forward(portable::cosf(facing), portable::sinf(facing));
    glm::vec2 right(forward.y, -forward.x);
    float side = (index % 2 == 0) ? 1.0f : -1.0f;
    float back = 1.5f + 1.0f * static_cast<float>(index / 2);
    std::vector<glm::vec2> result {
        -forward * back + right * (1.2f * side),
        right * (1.5f * side),
        -forward * (back + 0.5f),
        -forward * back - right * (1.2f * side),
        -right * (1.5f * side),
        -forward * (back + 1.5f) + right * (1.5f * side),
    };
    return result;
}

float coopDistanceToOutline(const std::vector<glm::vec2> &outline, const glm::vec2 &point) {
    const size_t count = outline.size();
    if (count == 0) {
        return 1e9f;
    }
    bool inside = false;
    float nearest2 = 1e18f;
    for (size_t i = 0, j = count - 1; i < count; j = i++) {
        const glm::vec2 &a = outline[i];
        const glm::vec2 &b = outline[j];
        if ((a.y > point.y) != (b.y > point.y) && point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
        const glm::vec2 edge = b - a;
        const float length2 = glm::dot(edge, edge);
        const float t = length2 > 0.0f ? std::clamp(glm::dot(point - a, edge) / length2, 0.0f, 1.0f) : 0.0f;
        const glm::vec2 delta = point - (a + edge * t);
        nearest2 = std::min(nearest2, glm::dot(delta, delta));
    }
    return inside ? 0.0f : std::sqrt(nearest2);
}

float coopExitClearance(float placedSpace, float leaderSpace) {
    // Inradius to circumradius of a regular hexagon.
    return (placedSpace + leaderSpace + kAvoidanceSpace) * 2.0f / std::sqrt(3.0f);
}

int coopPickPlacementSpot(const std::vector<CoopSpotFacts> &spots, float clearance) {
    for (size_t i = 0; i < spots.size(); ++i) {
        if (spots[i].landed && !spots[i].insideExit && spots[i].exitDistance >= clearance) {
            return static_cast<int>(i);
        }
    }
    for (size_t i = 0; i < spots.size(); ++i) {
        if (spots[i].landed && !spots[i].insideExit) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

namespace {

// A built stand-in is a puppet: it runs no script and starts no conversation
// (no companion dialogue, no plot globals, no influence), and it belongs to
// nobody's party.
void scrubStandIn(Creature &creature) {
    creature.setConversation(std::string());
    creature.setOnHeartbeat(std::string());
    creature.setOnSpawn(std::string());
    creature.setOnDeath(std::string());
    creature.setOnNotice(std::string());
    creature.setOnEndRound(std::string());
    creature.setOnSpellAt(std::string());
    creature.setOnAttacked(std::string());
    creature.setOnDamaged(std::string());
    creature.setOnDisturbed(std::string());
    creature.setOnEndDialogue(std::string());
    creature.setOnRested(std::string());
    creature.setOnBlocked(std::string());
    creature.setOnDialogue(std::string());
    creature.setPlotFlag(false);
    creature.setImmortal(false);
    creature.setFaction(Faction::Player);
    creature.setPuppet(true);
    creature.setCoopPartyCharacter(true);
}

// Everything the creature carries or wears goes away (destroyed, never moved).
void clearItems(Game &game, Creature &creature) {
    std::vector<std::shared_ptr<Item>> worn;
    for (const auto &[slot, item] : creature.equipment()) {
        if (item) {
            worn.push_back(item);
        }
    }
    for (auto &item : worn) {
        if (creature.takeEquippedItem(item)) {
            game.destroyRuntimeObjectGraph(item);
        }
    }
    std::vector<std::shared_ptr<Item>> carried(creature.items().begin(), creature.items().end());
    for (auto &item : carried) {
        creature.removeItemStack(item);
        game.destroyRuntimeObjectGraph(item);
    }
}

} // namespace

// Host

bool CoopSession::isStandIn(uint32_t creatureId) const {
    return isHost() && creatureId != 0 && _standInSource.count(creatureId) != 0;
}

std::string CoopSession::serializePartyPreferences() const {
    const bool hasPairedPreference = _pairedGuestNpc >= 0;
    if (!hasPairedPreference && _pooledGuestFiles.empty()) return {};
    // "players" stays, empty, so an older build still reads the file: Story
    // Mode's per-player companions went with issue #245.
    boost::json::object preferences {{"version", 1}, {"players", boost::json::object()}};
    if (hasPairedPreference) preferences["pairedNpc"] = _pairedGuestNpc;
    // Two-player only (issue #245): no "seats" entry. Host Co-op has one guest
    // seat, so the seat count a Three-Player checkpoint recorded is not written.
    // Paired Mode (#209): the guest files whose bag this campaign pooled, as
    // hex strings (a JSON number cannot hold every 64-bit value).
    if (!_pooledGuestFiles.empty()) {
        boost::json::array pooled;
        for (uint64_t fingerprint : _pooledGuestFiles) {
            char hex[17];
            std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(fingerprint));
            pooled.emplace_back(hex);
        }
        preferences["pooledGuests"] = std::move(pooled);
    }
    return boost::json::serialize(preferences);
}

bool CoopSession::restorePartyPreferences(const std::string &text) {
    // Loading an earlier or retail save must never inherit future preferences.
    _pairedGuestNpc = -1;
    // Which guest bags were pooled belongs to the checkpoint too: an earlier
    // save's party pool does not hold them (#209).
    _pooledGuestFiles.clear();
    if (isHost() && !freeMode()) {
        _reservations.clear();
        for (auto &[connection, client] : _clients) {
            client.slot = SlotAssign();
            client.slot.status = SlotStatus::Released;
            client.slotAnswered = false;
            client.pending.clear();
            client.steer = Steer();
            client.steerSeen = false;
            client.steerTimeline.reset();
            client.steerApplied = false;
            client.handedOver.clear();
            client.viewing = 0;
        }
    }
    if (text.empty()) return true;
    boost::system::error_code error;
    auto value = boost::json::parse(text, error);
    if (error || !value.is_object()) return false;
    auto version = value.as_object().if_contains("version");
    auto players = value.as_object().if_contains("players");
    auto pairedNpc = value.as_object().if_contains("pairedNpc");
    // A Three-Player checkpoint's "seats" (issue #28) is still checked, so a
    // malformed file is refused as before, but Host Co-op seats one guest.
    auto seats = value.as_object().if_contains("seats");
    if (!version || !version->is_int64() || version->as_int64() != 1 ||
        !players || !players->is_object() || players->as_object().size() > 64) return false;
    if (pairedNpc && (!pairedNpc->is_int64() || pairedNpc->as_int64() < 0 ||
                      pairedNpc->as_int64() >= static_cast<int64_t>(Party::kMaxNpcCount))) return false;
    if (seats && (!seats->is_int64() || seats->as_int64() < 1 || seats->as_int64() > 8)) return false;
    auto pooledGuests = value.as_object().if_contains("pooledGuests");
    std::set<uint64_t> pooled;
    if (pooledGuests) {
        if (!pooledGuests->is_array() || pooledGuests->as_array().size() > kMaxPooledGuestFiles) return false;
        for (const auto &entry : pooledGuests->as_array()) {
            if (!entry.is_string() || entry.as_string().size() != 16) return false;
            uint64_t fingerprint = 0;
            for (char ch : entry.as_string()) {
                int digit = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
                if (digit < 0) return false;
                fingerprint = (fingerprint << 4) | static_cast<uint64_t>(digit);
            }
            if (fingerprint != 0) pooled.insert(fingerprint);
        }
    }
    // A Three-Player checkpoint's per-player companions are still checked, so a
    // malformed file is refused as before, but Host Co-op does not use them.
    for (const auto &[name, slot] : players->as_object()) {
        if (name.empty() || name.size() > 128 || !slot.is_int64() || slot.as_int64() < 0 || slot.as_int64() >= 12) return false;
    }
    _pooledGuestFiles = std::move(pooled);
    if (pairedNpc) _pairedGuestNpc = static_cast<int>(pairedNpc->as_int64());
    return true;
}

bool CoopSession::hostEligibleCompanion(int npc, const std::shared_ptr<Creature> &creature) const {
    const auto &party = _game.party();
    auto module = _game.module();
    if (npc < 0 || !creature || !creature->isRuntimeLive() || !module || !module->area() ||
        creature == party.player() || creature == party.actualPlayer() || !party.isMemberAvailable(npc) ||
        module->area()->isObjectPendingDestruction(*creature)) {
        return false;
    }
    if (party.getMemberByNPC(npc) != creature) {
        return false;
    }
    const auto &objects = module->area()->objects();
    return std::find(objects.begin(), objects.end(), creature) != objects.end();
}

uint32_t CoopSession::hostControlledId(const HostClient &client) const {
    if (client.slot.status == SlotStatus::Assigned) {
        if (!pairedMode()) {
            return client.slot.creatureId;
        }
        if (client.playingCompanion && client.guestId) {
            const auto &party = _game.party();
            auto leader = party.getLeader();
            for (const auto &member : party.members()) {
                if (member.creature && member.creature->id() == client.slot.creatureId &&
                    member.creature != leader && party.isPairedGuestMember(member) &&
                    !member.creature->isDead() && !member.creature->isTemporarilyDead() &&
                    hostEligibleCompanion(member.npc, member.creature)) {
                    return client.slot.creatureId;
                }
            }
        }
    }
    return client.guestId;
}

bool CoopSession::isPairedGuestCompanion(uint32_t creatureId) const {
    if (!pairedMode() || !isHost() || !creatureId) {
        return false;
    }
    const auto &party = _game.party();
    return std::any_of(party.members().begin(), party.members().end(), [&](const Party::Member &member) {
        return member.creature && member.creature->id() == creatureId && party.isPairedGuestMember(member);
    });
}

std::shared_ptr<Creature> CoopSession::pairedGuestMain() const {
    if (!isHost() || !pairedMode()) {
        return nullptr;
    }
    for (const auto &[connection, client] : _clients) {
        if (client.welcomed && client.guestId) {
            auto main = _game.getObjectById<Creature>(client.guestId);
            if (main && main->isRuntimeLive()) {
                return main;
            }
        }
    }
    return nullptr;
}

std::shared_ptr<Creature> CoopSession::pairedGuestInventoryOwner(uint32_t creatureId) const {
    // Paired Mode shares one party inventory, as single-player KotOR and Story
    // Mode do: the guest's own character and the companion it plays draw on
    // the items the host's player character holds.
    if (!isHost() || !pairedMode() || !creatureId) {
        return nullptr;
    }
    const bool guest = isPairedGuestCompanion(creatureId) ||
                       std::any_of(_clients.begin(), _clients.end(), [creatureId](const auto &entry) {
                           return entry.second.welcomed && entry.second.guestId == creatureId;
                       });
    return guest ? _game.party().actualPlayer() : nullptr;
}

std::shared_ptr<Creature> CoopSession::pairedFollowLeader(uint32_t creatureId) const {
    if (!pairedMode() || !isHost()) {
        return nullptr;
    }
    for (const auto &[connection, client] : _clients) {
        if (!client.welcomed || !client.guestId || client.slot.status != SlotStatus::Assigned) {
            continue;
        }
        const uint32_t active = hostControlledId(client);
        auto leader = _game.party().getLeader();
        if ((creatureId == client.slot.creatureId || creatureId == client.guestId) &&
            creatureId != active && (!leader || leader->id() != creatureId)) {
            return _game.getObjectById<Creature>(active);
        }
    }
    return nullptr;
}

SlotAssign CoopSession::hostEffectiveSlot(const HostClient &client) const {
    if (pairedMode() && client.slot.status == SlotStatus::Assigned) {
        if (client.guestId && hostControlledId(client) == client.slot.creatureId) {
            return client.slot;
        }
        if (!client.guestId) {
            return SlotAssign();
        }
    }
    if (client.guestId) {
        SlotAssign slot;
        slot.status = SlotStatus::Guest;
        // Paired Mode: the partner's roster number rides along (-1 for none),
        // so the guest's screen keeps the companion it is not playing in its
        // party and its health shows on the HUD.
        slot.npc = pairedMode() && client.slot.status == SlotStatus::Assigned ? client.slot.npc : -1;
        slot.creatureId = client.guestId;
        if (auto object = _game.getObjectById(client.guestId)) {
            slot.tag = object->tag().substr(0, kMaxStringBytes);
        }
        return slot;
    }
    return client.slot;
}

void CoopSession::hostSendSlot(HostClient &client, bool force) {
    auto slot = hostEffectiveSlot(client);
    const auto &sent = client.slotSent;
    if (!force && client.slotSentValid && sent.status == slot.status && sent.creatureId == slot.creatureId &&
        sent.npc == slot.npc && sent.tag == slot.tag) {
        return;
    }
    client.slotSent = slot;
    client.slotSentValid = true;
    send(client.connection, encode(slot));
}

bool coopLeaderHeldForScene(const Creature &leader) {
    // Stun, fear and knockdown also set commandable false. In a fight they
    // disable only their victim. Explicit conversations, movies and fades
    // have their own checks regardless of the leader's condition.
    if (leader.isCommandable()) {
        return false;
    }
    const auto state = static_cast<CreatureState>(leader.effectState());
    // ForcePushed leaves commandability alone (CreatureStateInternalEffect).
    const bool stateBlocksOrders = stateHasConsumer(state) && state != CreatureState::ForcePushed;
    if (leader.isInCombat()) {
        return !stateBlocksOrders && !leader.isKnockedDown();
    }
    if (!stateBlocksOrders || leader.activeStateRootId() == kUnassignedEffectId) {
        return true;
    }
    // An opening grenade can stun before combat begins, and a stun can
    // outlast combat. A spell on the active state identifies that case.
    for (const auto &effect : leader.effects()) {
        if (effect.id == leader.activeStateRootId() && effect.spellId != UINT32_MAX) {
            return false;
        }
    }
    return true;
}

std::string CoopSession::hostStandInPause() const {
    auto module = _game.module();
    if (!module || !module->area()) {
        return "no_area";
    }
    if (!_game._nextModule.empty()) {
        return "transition";
    }
    if (_game._movie) {
        return "movie";
    }
    if (_hostDefeated) {
        return "defeat";
    }
    // The host's own screens (inventory, equipment, character, map, journal,
    // containers, stores, benches, saving) are personal: nobody else is held.
    bool personal = coopPersonalConversation(_game);
    switch (_game._screen) {
    case Game::Screen::InGame:
    case Game::Screen::InGameMenu:
    case Game::Screen::Container:
    case Game::Screen::Store:
    case Game::Screen::Upgrade:
    case Game::Screen::UpgradeSelection: // upstream's workbench and lab (#449)
    case Game::Screen::LabStation:
    case Game::Screen::SaveLoad:
    // Party selection changes the party only when it closes (Done); while it
    // is open the guest keeps its stand-in. A companion the host then adds is
    // handed to the guest by hostUpdateSlots, which retires the stand-in.
    case Game::Screen::PartySelection:
        break;
    case Game::Screen::Conversation:
        if (personal) {
            break; // a workbench's own talk before its screen
        }
        return "conversation";
    // Named apart from "screen": Paired Mode holds the guest's character
    // through these (pairedGuestStaysFor) rather than rebuilding it.
    case Game::Screen::PazaakWager:
    case Game::Screen::PazaakSetup:
    case Game::Screen::PazaakBoard:
        return "pazaak";
    case Game::Screen::Death:
        return "death";
    default:
        if (!_game.isPairedPersonalMenu()) {
            return "screen";
        }
        break;
    }
    auto leader = hostGuestAnchor();
    if (!leader || leader->isDead()) {
        return "no_leader";
    }
    if (leader->isInConversation() && !personal) {
        return "conversation";
    }
    if (coopLeaderHeldForScene(*leader)) {
        // A script holds the solo character for a scene.
        return "cutscene";
    }
    if (coopStandInRule(module->name()) == CoopStandInRule::Watch &&
        !(pairedMode() && coopStandInDuelRing(module->name()))) {
        // A duel ring's hub keeps the Paired Mode guest's own character: it
        // stays outside the ring (onScriptedJump, hostPullAlongSealedGuests).
        return "watch";
    }
    if (_game.party().controlledNpc() != kNpcPlayer && coopSwitchedControlRule() == CoopStandInRule::Watch) {
        // A script handed the host's control to another character (a story
        // solo such as T3-M4's escape): the guest watches it.
        return "switched_control";
    }
    if (_game.party().isSoloMode()) {
        // SetSoloMode: the story means the solo character to be alone here
        // (the final duels set it).
        return "solo_mode";
    }
    return std::string();
}

std::vector<CoopSession::HostExit> CoopSession::hostAreaExits(Area &area) const {
    std::vector<HostExit> exits;
    for (const auto &object : area.getObjectsByType(ObjectType::Trigger)) {
        const auto &trigger = static_cast<const Trigger &>(*object);
        if (trigger.linkedToModule().empty() && !coopScriptLeavesModule(_game, trigger.getOnEnter())) {
            continue;
        }
        HostExit exit {&trigger, {}};
        for (const auto &vertex : trigger.geometry()) {
            exit.outline.emplace_back(glm::vec2(trigger.position() + vertex));
        }
        exits.push_back(std::move(exit));
    }
    return exits;
}

CoopSpotFacts CoopSession::hostSpotExitFacts(const std::vector<HostExit> &exits, const glm::vec3 &position,
                                             const Trigger *&nearest) {
    CoopSpotFacts spot;
    nearest = nullptr;
    for (const auto &exit : exits) {
        spot.insideExit = spot.insideExit || exit.trigger->isIn(position);
        float distance = exit.outline.empty() ? 1e9f : coopDistanceToOutline(exit.outline, glm::vec2(position));
        if (distance < spot.exitDistance) {
            spot.exitDistance = distance;
            nearest = exit.trigger;
        }
    }
    return spot;
}

void CoopSession::logPassedOverSpots(const std::string &who, const std::vector<glm::vec3> &positions,
                                     const std::vector<CoopSpotFacts> &spots,
                                     const std::vector<const Trigger *> &nearestExits, int pick, float clearance) {
    for (int i = 0; i < static_cast<int>(spots.size()) && (pick < 0 || i < pick); ++i) {
        if (spots[i].landed && nearestExits[i] && spots[i].exitDistance < clearance) {
            info(LogChannel::Global, "Co-op: %s passes over (%.2f, %.2f): %.2f m from exit %s (clearance %.2f m)",
                 who, positions[i].x, positions[i].y, spots[i].exitDistance, nearestExits[i]->tag(), clearance);
        }
    }
}

/** How far the free spot nearest a placement offset may be from it and still count as that offset. */
static constexpr float kBesideLeaderSlack = 0.75f;

/** When no spot beside the leader fits, the free spot nearest the leader is looked for this far round it. */
static constexpr float kAroundLeaderReach = 8.0f;
/** A straight walk stopped this near its end still joins it: the one walked to may itself stand against furniture. */
static constexpr float kJoinSlack = 1.0f;

std::optional<glm::vec3> CoopSession::hostFreeSpotNear(Area &area, const Creature &creature, const glm::vec3 &around,
                                                       const glm::vec3 &joins, float reach) const {
    // A straight walk to the joined point: nothing but a creature in the way.
    const auto straight = [&](const glm::vec3 &spot) {
        const auto line = area.testDirectLine(creature, spot, joins);
        return line.result == Area::DirectLine::Clear || line.result == Area::DirectLine::CreatureBlocked ||
               (line.result == Area::DirectLine::Blocked &&
                glm::distance(glm::vec2(line.stopPoint), glm::vec2(joins)) <= kJoinSlack);
    };
    if (auto spot = area.findFreeCreatureSpot(creature, around, reach, straight)) {
        return spot;
    }
    // Round a corner from it: a way the pathfinder joins. A test area has no
    // walkmesh to ask: every spot joins.
    const Pathfinder &pathfinder = area.pathfinder();
    const auto planned = [&](const glm::vec3 &spot) {
        return pathfinder.uni.regions.empty() || pathExists(pathfinder, spot, joins);
    };
    return area.findFreeCreatureSpot(creature, around, reach, planned);
}

bool CoopSession::hostMoveToFreeSpot(Creature &creature, const glm::vec3 &joins, float reach) {
    auto module = _game.module();
    if (!module || !module->area()) {
        return false;
    }
    const auto spot = hostFreeSpotNear(*module->area(), creature, creature.position(), joins, reach);
    if (!spot) {
        return false;
    }
    creature.setPosition(*spot);
    return true;
}

bool CoopSession::hostPlaceBesideLeader(Creature &creature, const Creature &leader, int index, const std::string &who) {
    auto module = _game.module();
    if (!module || !module->area()) {
        creature.setPosition(leader.position());
        return false;
    }
    auto &area = *module->area();
    const auto exits = hostAreaExits(area);
    const float clearance = coopExitClearance(creature.creaturePersonalSpace(), leader.creaturePersonalSpace());
    std::vector<glm::vec3> positions;
    std::vector<CoopSpotFacts> spots;
    std::vector<const Trigger *> nearestExits;
    for (const auto &offset : coopStandInOffsets(leader.getFacing(), index)) {
        creature.setPosition(leader.position() + glm::vec3(offset, 0.0f));
        bool landed = area.landObject(creature);
        if (landed) {
            // Clear of every other creature's personal space (#C) and of
            // furniture and doors: a guest put down overlapping the host's
            // leader could not take a step until the leader walked off, and
            // one put down inside the cot beside the leader in the Taris
            // apartment could not take a step at all. The free spot nearest
            // this one counts while it stays near and joins the leader; else
            // the next offset is tried.
            landed = hostMoveToFreeSpot(creature, leader.position(), kBesideLeaderSlack);
        }
        const Trigger *nearest = nullptr;
        CoopSpotFacts spot = hostSpotExitFacts(exits, creature.position(), nearest);
        spot.landed = landed;
        positions.push_back(creature.position());
        spots.push_back(spot);
        nearestExits.push_back(nearest);
    }
    const int pick = coopPickPlacementSpot(spots, clearance);
    logPassedOverSpots(who, positions, spots, nearestExits, pick, clearance);
    if (pick < 0) {
        // Furniture, walls or people at every spot of the formation: the
        // free spot nearest the leader, on rings out from it.
        if (auto spot = hostFreeSpotNear(area, creature, leader.position(), leader.position(), kAroundLeaderReach)) {
            creature.setPosition(*spot);
            area.landObject(creature);
            info(LogChannel::Global, "Co-op: %s stands at (%.2f, %.2f), the free spot nearest the leader: no spot beside the leader fits",
                 who, spot->x, spot->y);
            return true;
        }
        // Fall back to the first offset snapped onto the walkmesh so the guest
        // does not spawn off-walkmesh or directly on top of the leader.
        for (const auto &offset : coopStandInOffsets(leader.getFacing(), index)) {
            const glm::vec3 snapped = area.snapToWalkmesh(leader.position() + glm::vec3(offset, 0.0f));
            if (area.isPositionWalkable(snapped)) {
                creature.setPosition(snapped);
                area.landObject(creature);
                return true;
            }
        }
        creature.setPosition(area.snapToWalkmesh(leader.position()));
        area.landObject(creature);
        return false;
    }
    creature.setPosition(positions[pick]);
    area.landObject(creature);
    if (pick > 0) {
        info(LogChannel::Global, "Co-op: %s stands at (%.2f, %.2f), spot %d beside the leader", who, positions[pick].x,
             positions[pick].y, pick);
    }
    return true;
}

void CoopSession::hostReleaseStandInIds(uint32_t id) {
    _standInSource.erase(id);
    _standInTemplate.erase(id);
}

void CoopSession::beginModuleSnapshot() {
    if (!isHost() || _inModuleSnapshot) {
        return;
    }
    _inModuleSnapshot = true;
    auto pause = _standInPause;
    _standInPause = "snapshot";
    for (auto &[connection, client] : _clients) {
        if (client.guestId) {
            // Guests keep their state in the host's record, never in the save.
            // The save skips the character (Creature::isSaveExcluded) and
            // leaves it where it is: same id, gear, effects, vitality, orders
            // and slot. Rebuilding it gave it a new id on every checkpoint,
            // and the guest saw its slot go to waiting and back. Its record,
            // and the guest's copy of it, are brought up to date as a
            // departure does.
            if (auto guest = _game.getObjectById<Creature>(client.guestId)) {
                guest->setSaveExcluded(true);
            }
            hostSyncGuest(client, true);
        }
    }
    _standInPause = pause;
    // Scaled enemies are saved with their base hit points (design item 6:
    // co-op must not leak into the host's save). The exact live values come
    // back afterwards.
    _snapshotHp.clear();
    for (const auto &[id, scaled] : _scaled) {
        auto creature = _game.getObjectById<Creature>(id);
        if (!creature || !creature->isRuntimeLive() || scaled.factor == 1.0f) {
            continue;
        }
        int base = creature->hitPoints();
        int current = creature->currentHitPoints();
        _snapshotHp[id] = {base, current};
        int maximum = creature->maxHitPoints();
        creature->setMaxHitPoints(scaled.base);
        // The same share of the pool as now, never below 1 for a live one.
        int restored = maximum > 0 ? static_cast<int>(std::lround(static_cast<double>(current) * creature->maxHitPoints() / maximum))
                                   : current;
        creature->setCurrentHitPoints(current > 0 ? std::max(1, restored) : current);
    }
}

void CoopSession::endModuleSnapshot() {
    if (!_inModuleSnapshot) {
        return;
    }
    for (const auto &[id, hp] : _snapshotHp) {
        if (auto creature = _game.getObjectById<Creature>(id)) {
            creature->setMaxHitPoints(hp.base);
            creature->setCurrentHitPoints(hp.current);
        }
    }
    _snapshotHp.clear();
    _inModuleSnapshot = false;
}

// Client

std::shared_ptr<Object> CoopSession::clientSpawnStandIn(Replica &replica) {
    const auto &s = replica.state;
    int appearance = 0;
    int gender = 0;
    uint32_t source = 0;
    std::string templ;
    auto module = _game.module();
    if (!module || !module->area() || !parseCoopStandInResRef(s.resref, appearance, gender, source, &templ)) {
        return nullptr;
    }
    if (int row = stagePropRowForTemplate(templ); row >= 0) {
        return clientSpawnStageProp(replica, row); // an easter-egg prop (easteregg.h)
    }
    std::shared_ptr<Creature> standIn;
    try {
        if (templ == kRetiredCoopCameoTemplate) {
            return nullptr; // an older host's John Shepard cameo: removed, never shown (clientBind skips it)
        }
        // An older host's John Shepard (kRetiredCoopShepardTemplate) has no
        // template file: he is built as a plain stand-in of the player below.
        if (!templ.empty() && templ != kRetiredCoopShepardTemplate &&
            _game.services().resource.gffs.get(templ, resource::ResType::Utc)) {
            // A companion copy: name, portrait, sound set from this install's template.
            standIn = _game.newCreature();
            standIn->setPC(false); // MERGE-NOTE(tests): upstream creatures start as PCs, whose maximum is a level history we do not build
            standIn->loadFromBlueprint(templ);
            clearItems(_game, *standIn);
        }
        if (standIn) {
            scrubStandIn(*standIn);
        } else {
            standIn = _game.newCreature();
            standIn->setPC(false); // MERGE-NOTE(tests): upstream creatures start as PCs, whose maximum is a level history we do not build
            standIn->setGoodEvil(kNeutralGoodEvil); // until the host's arrives
            auto local = std::dynamic_pointer_cast<Creature>(localObjectForHost(source));
            // The player who plays it; the host's copy of the look follows in apply().
            standIn->setName(!s.look.playerName.empty() ? s.look.playerName : (local ? local->name() : std::string("Stand-in")));
            // No template, so no portrait: a guest's character (coop_guest_<n>,
            // which the host sends as a stand-in) showed an empty leader frame
            // on its own player's HUD (playtest 2026-12-07). The portrait fix of
            // 2026-12-06 reached only the template-less shell in clientBind,
            // which a guest's character never takes.
            if (int portrait = clientPortraitRow(s.tag, appearance); portrait >= 0) {
                standIn->setPortraitId(portrait);
            }
        }
        standIn->setTag(s.tag);
        standIn->setGender(static_cast<Gender>(gender));
        standIn->setAppearance(appearance);
        if (s.look.headRow >= 0) {
            standIn->setHeadOverride(s.look.headRow);
        }
        standIn->loadAppearance();
        standIn->setFaction(Faction::Player);
        standIn->setPuppet(true);
        standIn->setCoopPartyCharacter(true);
        if (boost::starts_with(s.tag, "coop_guest_")) {
            // A guest's own character, which the host sends as a stand-in, is
            // of the race every new character is: the host sets it at each
            // spawn, and so does the shell built without a template
            // (clientBind). Left at Unknown here, this client refused it
            // every human-only item: the HUD's medpac slot stayed empty, and
            // the gear it wore was taken off it when it was read back from a
            // record (v0.2.17 playtest 2026-12-07).
            standIn->setRacialType(kNewCharacterRace);
        }
    } catch (const std::exception &e) {
        warn(std::string("Co-op: cannot build the stand-in: ") + e.what());
        return nullptr;
    }
    standIn->setPosition(glm::vec3(s.position.x, s.position.y, s.position.z));
    standIn->setFacing(s.facing);
    module->area()->add(standIn);
    replica.spawned = true;
    return standIn;
}

} // namespace game

} // namespace reone
