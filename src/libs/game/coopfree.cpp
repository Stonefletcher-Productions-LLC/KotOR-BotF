/* Copyright (c) 2026 The reone project contributors */

// Co-op Free Mode (CO-OP_DESIGN.md, "Session modes: Free Mode";
// eval/spec/coop_net.md, "Free Mode"). Each guest plays their own character,
// made with character generation and saved on the guest's machine. On the
// host it is a puppet outside the party table, as the stand-ins are; the
// host keeps its full AI party and owns the story. Guests get every XP award
// the host gets and trade with their own credits.

#include "reone/game/coopsession.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>

#include <boost/algorithm/string.hpp>

#include "reone/game/character.h"
#include "reone/game/coopreplication.h"
#include "reone/game/coopstandin.h"
#include "reone/game/d20/attributes.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/spells.h"
#include "reone/game/experience.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/gui/confirmpopup.h"
#include "reone/game/gui/conversation.h"
#include "reone/game/object/placeable.h"
#include "reone/game/location.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/store.h"
#include "reone/game/party.h"
#include "reone/game/portraits.h"
#include "reone/game/storesession.h"
#include "reone/net/bytes.h"
#include "reone/resource/dialog.h"
#include "reone/resource/gff.h"
#include "reone/resource/provider/dialogs.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/provider/scripts.h"
#include "reone/script/program.h"
#include "reone/script/routines.h"
#include "reone/system/logutil.h"

using namespace reone::net;

namespace reone {

namespace game {

namespace {

constexpr int kSkillCount = 8;
constexpr int kAbilityCount = 6;
/** Ticks between refreshing a guest's saved state from its creature. */
constexpr uint64_t kGuestSyncTicks = 30;
/**
 * How long the character of a player who left stays in the world for them: a
 * quick reconnect takes a few seconds, a dropped link's rejoin a little more.
 * After it the character leaves the world, and a later rejoin builds it again
 * from its record where it stood.
 */
constexpr float kGuestParkSeconds = 60.0f;

CreatureAttributes guestAttributes(Game &game, const GuestCharacter &guest) {
    auto &classes = game.services().game.classes;
    CreatureAttributes attributes;
    for (const auto &entry : guest.classes) {
        if (auto clazz = classes.get(static_cast<ClassType>(entry.clazz))) {
            attributes.addClassLevels(clazz.get(), entry.level);
        }
    }
    for (int ability = 0; ability < kAbilityCount; ++ability) {
        attributes.setAbilityScore(static_cast<Ability>(ability), guest.abilities[ability]);
    }
    for (int skill = 0; skill < kSkillCount; ++skill) {
        attributes.setSkillRank(static_cast<SkillType>(skill), guest.skills[skill]);
    }
    for (auto feat : guest.feats) {
        attributes.addFeat(static_cast<FeatType>(feat));
    }
    for (auto spell : guest.spells) {
        attributes.addSpell(static_cast<SpellType>(spell));
    }
    return attributes;
}

void writeAttributes(const CreatureAttributes &attributes, GuestCharacter &guest) {
    guest.classes.clear();
    for (const auto &[clazz, level] : attributes.classLevels()) {
        if (clazz && level > 0 && guest.classes.size() < 3) {
            guest.classes.push_back({static_cast<int16_t>(clazz->type()), static_cast<int16_t>(level)});
        }
    }
    for (int ability = 0; ability < kAbilityCount; ++ability) {
        guest.abilities[ability] = static_cast<uint8_t>(std::clamp(attributes.getAbilityScore(static_cast<Ability>(ability)), 0, 255));
    }
    for (int skill = 0; skill < kSkillCount; ++skill) {
        guest.skills[skill] = static_cast<uint8_t>(std::clamp(attributes.getSkillRank(static_cast<SkillType>(skill)), 0, 255));
    }
    guest.feats.clear();
    for (auto feat : attributes.feats()) {
        if (static_cast<int>(feat) >= 0 && guest.feats.size() < kMaxSheetEntries) {
            guest.feats.push_back(static_cast<uint16_t>(feat));
        }
    }
    guest.spells.clear();
    for (auto spell : attributes.spells()) {
        if (static_cast<int>(spell) >= 0 && guest.spells.size() < kMaxSheetEntries) {
            guest.spells.push_back(static_cast<uint16_t>(spell));
        }
    }
}

std::string itemResRef(const Item &item) {
    auto resref = boost::to_lower_copy(item.blueprintResRef());
    return resref.size() <= 16 ? resref : std::string();
}

std::string guestItemResRef(Game &game, const Item &item, bool paired) {
    if (!paired) {
        return itemResRef(item);
    }
    auto resref = coopItemResRef(item);
    if (!resref.empty() && item.blueprintResRef().empty()) {
        // Retail saved equipment can retain its template tag without a
        // TemplateResRef. Only advertise a tag our peers can load as an item
        // of the same base type.
        try {
            auto blueprint = game.services().resource.gffs.get(resref, resource::ResType::Uti);
            if (!blueprint || blueprint->getInt("BaseItem", -1) != item.baseItemType()) {
                return {};
            }
        } catch (const std::exception &) {
            return {};
        }
    }
    return resref;
}

/**
 * The store a merchant's conversation opens: the tag its action script looks
 * up just before OpenStore (OpenStore(GetObjectByTag("..."), ...)). Read
 * from the compiled code, never run.
 */
std::string storeTagFromDialog(Game &game, const std::string &dialogResRef) {
    if (dialogResRef.empty()) {
        return std::string();
    }
    auto &routines = game.routines();
    int getObjectByTag = routines.getIndexByName("GetObjectByTag");
    int openStore = routines.getIndexByName("OpenStore");
    try {
        auto dialog = game.services().resource.dialogs.get(boost::to_lower_copy(dialogResRef));
        if (!dialog) {
            return std::string();
        }
        for (const auto *nodes : {&dialog->entries, &dialog->replies}) {
            for (const auto &node : *nodes) {
                for (const auto *name : {&node.script, &node.script2}) {
                    if (name->empty()) {
                        continue;
                    }
                    auto program = game.services().resource.scripts.get(boost::to_lower_copy(*name));
                    if (!program) {
                        continue;
                    }
                    std::string lastString;
                    std::string lastTag;
                    for (const auto &instruction : program->instructions()) {
                        if (instruction.type == script::InstructionType::CONSTS) {
                            lastString = instruction.strValue;
                        } else if (instruction.type == script::InstructionType::ACTION) {
                            if (instruction.routine == getObjectByTag) {
                                lastTag = lastString;
                            } else if (instruction.routine == openStore && !lastTag.empty()) {
                                return boost::to_lower_copy(lastTag);
                            }
                        }
                    }
                }
            }
        }
    } catch (const std::exception &) {
    }
    return std::string();
}

/**
 * Paired Mode (#172): the host's scenes the guest's character stays in, the
 * same creature, held still. Both players play the one campaign, and see the
 * one scene with both characters in it. A movie in the middle of a module (the
 * dream after Bastila's rescue), the host's Pazaak game and the host's death
 * screen hold it too: rebuilding it gave it a new id, and the guest briefly
 * had no character and lost its hotbar and selection. Others still take it
 * away: a module transition, any other screen of the host's that is not a
 * scene, and the story's solo moments (a solo character, switched control, a
 * watched module).
 */
bool pairedGuestStaysFor(const std::string &pause) {
    return pause == "conversation" || pause == "cutscene" || pause == "movie" || pause == "pazaak" ||
           pause == "death" || pause == "defeat";
}

} // namespace

std::string coopGuestSummary(const GuestCharacter &guest) {
    static constexpr const char *kClassNames[] = {"Soldier", "Scout", "Scoundrel", "Jedi Guardian", "Jedi Consular",
                                                  "Jedi Sentinel", "Combat Droid", "Expert Droid", "Minion",
                                                  "Tech Specialist", "Bounty Hunter", "Jedi Weapon Master", "Jedi Master",
                                                  "Jedi Watchman", "Sith Marauder", "Sith Lord", "Sith Assassin"};
    std::string classes;
    int level = 0;
    for (const auto &entry : guest.classes) {
        level += std::max<int>(0, entry.level);
        const bool known = entry.clazz >= 0 && static_cast<size_t>(entry.clazz) < std::size(kClassNames);
        classes += (classes.empty() ? "" : "/") + std::string(known ? kClassNames[entry.clazz] : "class " + std::to_string(entry.clazz));
    }
    std::string name = guest.name.empty() ? std::string("your character") : guest.name;
    if (classes.empty()) {
        return name + " (level " + std::to_string(std::max(1, level)) + ")";
    }
    return name + " (" + classes + ", level " + std::to_string(std::max(1, level)) + ")";
}

int coopPortraitRow(const std::vector<Portrait> &rows, int portrait, int appearance) {
    if (portrait >= 0 && portrait < static_cast<int>(rows.size()) && !rows[portrait].resRef.empty()) {
        return portrait;
    }
    // A blank appearance cell reads 0, so appearance 0 says nothing.
    if (appearance <= 0) {
        return -1;
    }
    for (bool playerRows : {true, false}) {
        for (size_t row = 0; row < rows.size(); ++row) {
            const auto &candidate = rows[row];
            if (candidate.resRef.empty() || (playerRows && candidate.forPC == 0)) {
                continue;
            }
            if (candidate.appearanceNumber == appearance || candidate.appearanceS == appearance ||
                candidate.appearanceL == appearance) {
                return static_cast<int>(row);
            }
        }
    }
    return -1;
}

GuestCharacter coopGuestFromCharacter(Game &game, const Character &character) {
    GuestCharacter guest;
    guest.name = character.name.substr(0, 32);
    if (guest.name.empty()) {
        guest.name = "Guest";
    }
    guest.appearance = character.appearance;
    guest.gender = static_cast<uint8_t>(character.gender);
    // The portrait the player chose: the HUD shows it on both screens.
    guest.portrait = character.portraitId.value_or(-1);
    writeAttributes(character.attributes, guest);
    // As a new player character: hit and force points from the class dice.
    guest.baseHp = static_cast<int16_t>(std::clamp(character.attributes.getAggregateHitDie(), 1, 32767));
    guest.currentHp = 0; // full
    guest.baseFp = static_cast<int16_t>(std::clamp(character.attributes.getAggregateForceDie(), 0, 32767));
    guest.goodEvil = 50;
    guest.items.push_back({"g_a_clothes01", 1, static_cast<uint8_t>(InventorySlots::body)});
    if (game.coop() && game.coop()->pairedMode()) {
        // A paired guest skips the campaign's opening equipment container.
        // Supply only a basic, usable weapon and two medpacs at creation;
        // joining, respawning and loading never replenish this kit. Respect
        // modded proficiency grants instead of adding feats or levelled gear.
        const auto &attributes = character.attributes;
        const char *weapon = attributes.hasFeat(FeatType::WeaponProficiencyBlaster) ? "g_w_blstrpstl001"
                             : attributes.hasFeat(FeatType::WeaponProficiencyMeleeWeapons) ? "g_w_lngswrd01"
                                                                                       : nullptr;
        if (weapon) {
            guest.items.push_back({weapon, 1, static_cast<uint8_t>(InventorySlots::rightWeapon)});
        }
        guest.items.push_back({"g_i_medeqpmnt01", 2, kGuestInventory});
    }
    return guest;
}

GuestCharacter coopSanitizeNewPairedGuest(const GuestCharacter &guest, int32_t protagonistXP) {
    int level = 0;
    for (const auto &entry : guest.classes) {
        level += entry.level;
    }
    if (level != 1) {
        // An imported character keeps its own gear and progress (docs/COOP.md);
        // stacks are still bounded by each item's base type when it spawns.
        return guest;
    }
    // A new character arrives with only the creation kit coopGuestFromCharacter
    // builds. The host does not take the client's word for anything else.
    struct Allowed {
        const char *resref;
        uint8_t slot;
        uint16_t stack;
    };
    static constexpr Allowed kKit[] = {
        {"g_a_clothes01", static_cast<uint8_t>(InventorySlots::body), 1},
        {"g_w_blstrpstl001", static_cast<uint8_t>(InventorySlots::rightWeapon), 1},
        {"g_w_lngswrd01", static_cast<uint8_t>(InventorySlots::rightWeapon), 1},
        {"g_i_medeqpmnt01", kGuestInventory, 2},
    };
    GuestCharacter result = guest;
    result.items.clear();
    for (const auto &item : guest.items) {
        auto allowed = std::find_if(std::begin(kKit), std::end(kKit), [&](const Allowed &kit) {
            return item.resref == kit.resref && item.slot == kit.slot;
        });
        const bool duplicate = std::any_of(result.items.begin(), result.items.end(), [&](const GuestItem &kept) {
            return kept.slot == item.slot && (kept.slot != kGuestInventory || kept.resref == item.resref);
        });
        if (allowed == std::end(kKit) || duplicate) {
            continue;
        }
        GuestItem kept = item;
        kept.stack = std::clamp<uint16_t>(item.stack, 1, allowed->stack);
        kept.upgrades = 0;
        result.items.push_back(std::move(kept));
    }
    // Catch-up on spawn raises a new character to the protagonist's XP; more
    // than that is not something a level 1 character can have earned here.
    result.xp = std::clamp(guest.xp, 0, std::max(0, protagonistXP));
    // coopGuestFromCharacter gives a new character no credits or crafting
    // material; any the client sends would buy store gear past the kit.
    result.credits = 0;
    result.components = 0;
    result.chemicals = 0;
    return result;
}

// Host

int32_t CoopSession::hostProtagonistXP() const {
    auto pc = _game.party().actualPlayer();
    return pc ? pc->xp() : 0;
}

std::string CoopSession::hostCheckGuest(const GuestCharacter &guest) const {
    // Design, "Guest characters": level within the cap, valid items, stats
    // consistent with its class and level.
    auto &services = _game.services().game;
    int level = 0;
    for (const auto &entry : guest.classes) {
        if (!services.classes.get(static_cast<ClassType>(entry.clazz))) {
            return "unknown class " + std::to_string(entry.clazz);
        }
        level += entry.level;
    }
    if (level < 1 || level > kCoopGuestLevelCap) {
        return "level " + std::to_string(level) + " is outside 1-" + std::to_string(kCoopGuestLevelCap);
    }
    for (int ability = 0; ability < kAbilityCount; ++ability) {
        // 3-18 at creation, one point every fourth level, and item-free.
        if (guest.abilities[ability] < 3 || guest.abilities[ability] > 18 + level / 4 + 2) {
            return "ability score out of range";
        }
    }
    for (int skill = 0; skill < kSkillCount; ++skill) {
        if (guest.skills[skill] > level + 3) {
            return "skill rank above level + 3";
        }
    }
    for (auto feat : guest.feats) {
        if (!services.feats.get(static_cast<FeatType>(feat))) {
            return "unknown feat " + std::to_string(feat);
        }
    }
    for (auto spell : guest.spells) {
        if (!services.spells.get(static_cast<SpellType>(spell))) {
            return "unknown power " + std::to_string(spell);
        }
    }
    if (guest.baseHp > 30 * level + 30 || guest.credits > kCoopGuestCreditsCap) {
        return "hit points or credits out of range";
    }
    // Base Force points take the same bound as base hit points: a Jedi
    // guest's pool grows by its class's Force die per level, far below this.
    if (guest.baseFp < 0 || guest.baseFp > 30 * level + 30) {
        return "Force points out of range";
    }
    return std::string();
}

void CoopSession::hostHandleGuest(HostClient &client, const GuestCharacter &guest) {
    if (client.guestReceived) {
        // The host's record is the character from here on. A different one
        // sent now is not taken; say so, as the guest believes it plays it (#175).
        auto record = _guests.find(client.name);
        if (record != _guests.end() &&
            (record->second.name != guest.name || !std::equal(std::begin(guest.abilities), std::end(guest.abilities),
                                                             std::begin(record->second.abilities)))) {
            warn("Co-op: " + client.name + " sent another character (" + coopGuestSummary(guest) + ", CON " +
                 std::to_string(guest.abilities[static_cast<int>(Ability::Constitution)]) + ") after " +
                 record->second.name + " (CON " + std::to_string(record->second.abilities[static_cast<int>(Ability::Constitution)]) +
                 "); keeping " + record->second.name);
            ++_guestReplacementsIgnored;
        }
        return;
    }
    auto known = _guests.find(client.name);
    auto owner = _guestOwners.find(client.name);
    if (known != _guests.end() && owner != _guestOwners.end() && client.rejoinToken && owner->second == client.rejoinToken) {
        // A rejoin with the token the record belongs to: the host's copy is the current one.
        client.guestReceived = true;
        client.requestOrder = _nextRequestOrder++;
        info("Co-op: " + client.name + " rejoins as " + known->second.name);
        hostReturnParkedGuest(client);
        return;
    }
    if (known != _guests.end()) {
        // Someone else's record under this name (their token is gone): the
        // name is only a label, and this player brings their own character.
        hostRetireGuest(client.name, true);
    }
    auto why = hostCheckGuest(guest);
    if (!why.empty()) {
        warn("Co-op: refused " + client.name + "'s character: " + why);
        hostReject(client, RejectReason::Malformed, "character: " + why);
        return;
    }
    if (pairedMode()) {
        // One guest seat: a character still waiting for another token's
        // player (the same person without their saved token, perhaps) does
        // not stand beside the one this player brings.
        for (auto &[name, parked] : _parkedGuests) {
            if (parked.creatureId) {
                hostRemoveParkedGuest(name, parked);
            }
        }
    }
    _guests[client.name] = pairedMode() ? coopSanitizeNewPairedGuest(guest, hostProtagonistXP()) : guest;
    _guestOwners[client.name] = client.rejoinToken;
    // The file as the guest's machine holds it: if this campaign pooled its
    // bag before, the guest never got the rewritten file (#209).
    client.bagFingerprint = pairedMode() ? hostPairedGuestFileFingerprint(guest) : 0;
    client.guestReceived = true;
    client.requestOrder = _nextRequestOrder++;
    hostTrimAbsentGuests();
    info("Co-op: " + client.name + " brings " + guest.name + " (" + std::to_string(guest.items.size()) + " items, " +
         std::to_string(guest.credits) + " credits)");
}

std::shared_ptr<Creature> CoopSession::hostGuestAnchor() const {
    const auto &party = _game.party();
    auto leader = party.getLeader();
    if (!pairedMode() || (leader && !leader->isDead() && !leader->isTemporarilyDead())) {
        return leader;
    }
    for (const auto &member : party.members()) {
        if (member.creature && !member.creature->isDead() && !member.creature->isTemporarilyDead()) {
            return member.creature;
        }
    }
    return pairedGuestMain();
}

void CoopSession::hostUpdateGuests() {
    if (_inModuleSnapshot) {
        return;
    }
    _standInPause = hostStandInPause();
    hostUpdateParkedGuests();
    auto leader = hostGuestAnchor();
    uint64_t tick = _game.tickCount();
    int index = 0;
    for (auto &[connection, client] : _clients) {
        if (!client.welcomed || !client.guestReceived) {
            continue;
        }
        // Design, "Handshake" step 4: the host accepts or declines a new
        // player before their character enters the world, as in Story Mode.
        if (client.approval == HostClient::Approval::None && !client.trusted) {
            auto record = _guests.find(client.name);
            std::string character = record != _guests.end() ? record->second.name : client.name;
            if (_approver) {
                bool accept = _approver(CoopJoinRequest {client.clientId, client.name, std::string()});
                client.approval = accept ? HostClient::Approval::Accepted : HostClient::Approval::Declined;
            } else if (_config.askToJoin) {
                client.approval = HostClient::Approval::Pending;
                client.approvalTag.clear();
                client.approvalName = character + ", their own character";
                info("Co-op: " + client.name + " wants to join as " + client.approvalName + "; waiting for the host");
                hostQueueJoin(client);
                hostSendJoinStatus(client, JoinAnswer::Asked);
            }
        }
        if (client.approval == HostClient::Approval::Declined) {
            if (client.slot.status != SlotStatus::Declined) {
                client.slot = SlotAssign();
                client.slot.status = SlotStatus::Declined;
                send(client.connection, encode(client.slot));
                hostReject(client, RejectReason::Declined, "the host declined the request");
            }
            continue;
        }
        if (client.approval == HostClient::Approval::Pending) {
            continue;
        }
        if (!client.approved) {
            hostMarkApproved(client); // accepted, or nobody to ask
        }
        std::shared_ptr<Creature> existing = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr;
        if (client.guestId && (!existing || !existing->isRuntimeLive())) {
            _standInSource.erase(client.guestId);
            client.guestId = 0;
            existing.reset();
        }
        // Guests leave for scenes, as the stand-ins do, and come back beside
        // the host's leader (design, "Cutscenes and conversations").
        // A guest operating a handed-over terminal stays: it is the speaker.
        // Paired Mode: the guest's character stays for the host's conversations
        // and cutscenes, held still (#172). Rebuilding it gave it a new id each
        // scene, and the guest saw it vanish and its slot go to waiting.
        bool held = pairedMode() && existing && leader && pairedGuestStaysFor(_standInPause);
        bool out = (_standInPause.empty() || (client.terminalControl && existing) || held) && leader;
        if (held && !client.heldForScene) {
            hostHoldGuestForScene(client, *existing);
        } else if (!held && client.heldForScene && existing) {
            // Given back whether or not the character comes out now: a hold
            // left on would keep it uncommandable for good.
            hostReleaseGuestFromScene(client, *existing);
            if (out) {
                info("Co-op: " + client.name + "'s character takes orders again after the scene (id " + std::to_string(existing->id()) + ")");
                // Not left where the scene left it when it does not fit there:
                // inside furniture, or on someone the scene moved onto its spot.
                hostSettleGuestAfterScene(client, *existing, *leader, index);
            }
        }
        client.heldForScene = held;
        if (existing) {
            // Item 8: a cinematic scene shows the campaign's party only. The
            // guest's character stays (same id, slot, inventory and spot) but
            // is neither drawn nor picked on any screen until the scene ends.
            // Once hidden it stays hidden for the rest of the scene, whatever
            // its later shots look through.
            const bool hide = held && (client.hiddenForScene || hostSceneIsCinematic());
            if (hide != client.hiddenForScene) {
                hostHideGuestForScene(client, *existing, hide);
            }
        }
        if (!out && existing) {
            hostDespawnGuest(client);
        } else if (out && !existing) {
            hostSpawnGuest(client, *leader, index);
        } else if (existing && tick >= client.guestSyncTick + kGuestSyncTicks) {
            hostSyncGuest(client, true);
        }
        if (pairedMode() && client.guestId && client.slot.status == SlotStatus::Assigned && _standInPause.empty()) {
            const uint32_t active = hostControlledId(client);
            const uint32_t followerId = active == client.guestId ? client.slot.creatureId : client.guestId;
            if (auto follower = _game.getObjectById<Creature>(followerId);
                follower && follower != leader && !follower->isDead() && !follower->isTemporarilyDead() &&
                follower->isCommandable() &&
                follower->actions().empty()) {
                follower->setFollowingLeader(true);
            }
        }
        ++index;
        if (client.slotAnswered) {
            hostSendSlot(client, false);
        }
    }
}

std::shared_ptr<Creature> CoopSession::hostSpawnGuest(HostClient &client, const Creature &leader, int index) {
    auto module = _game.module();
    auto record = _guests.find(client.name);
    if (!module || !module->area() || record == _guests.end()) {
        return nullptr;
    }
    if (!client.levelFloorChecked) {
        // Design, "Guest characters": a character arrives at the host's level.
        // A lower one gets the XP for it and takes the levels through its own
        // level-up screens (the host checks each); a higher one keeps its own.
        client.levelFloorChecked = true;
        auto pc = _game.party().actualPlayer();
        // Paired players progress through the same campaign. Match earned XP,
        // including unspent levels and progress within a level, without taking
        // away progress from an imported character ahead of this campaign.
        if (pairedMode() && pc) {
            record->second.xp = std::max(record->second.xp, pc->xp());
        }
        int hostLevel = pc ? pc->attributes().getAggregateLevel() : 0;
        int guestLevel = 0;
        for (const auto &entry : record->second.classes) {
            guestLevel += entry.level;
        }
        if (hostLevel > guestLevel && hostLevel > 1) {
            int floor = experienceForNextLevel(_game.services().resource.twoDas, std::min(hostLevel, kCoopGuestLevelCap) - 1);
            if (record->second.xp < floor) {
                record->second.xp = floor;
                info("Co-op: " + client.name + "'s " + record->second.name + " starts at the host's level " + std::to_string(hostLevel) +
                     " (" + std::to_string(floor) + " XP)");
            }
        }
    }
    const auto &guest = record->second;
    auto &area = *module->area();
    std::shared_ptr<Creature> creature;
    try {
        creature = _game.newCreature();
        creature->setPC(false); // MERGE-NOTE(tests): upstream creatures start as PCs, whose maximum is a level history we do not build
        creature->setTag("coop_guest_" + std::to_string(client.clientId));
        creature->setName(guest.name);
        creature->setGender(static_cast<Gender>(guest.gender));
        creature->setAppearance(guest.appearance);
        // Its portrait (resolved as the appearance loads): the one chosen at
        // creation, or for a character saved without one, its appearance's,
        // as creation offers. Built without a template, it had none, and the
        // HUD showed an empty frame (playtest 2026-12-06).
        if (int portrait = coopPortraitRow(_game.services().game.portraits.portraits(), guest.portrait, guest.appearance);
            portrait >= 0) {
            creature->setPortraitId(portrait);
        }
        try {
            creature->loadAppearance();
        } catch (const std::exception &e) {
            warn(std::string("Co-op: a guest's appearance did not load: ") + e.what());
        }
        // Like normal character generation, a custom player uses the player
        // movement row. Appearance loading alone leaves both base speeds zero.
        creature->setMovementRate(0);
        creature->setFaction(Faction::Player);
        // A player's character is of the race character generation gives
        // every new one (kNewCharacterRace). Left at Unknown, the host's
        // equipment rules refused it all the human-only items, armour and
        // melee weapons among them: the guest's starting gear went on at
        // spawn (Creature::equip does not ask), but nothing could be put on
        // again, and a weapon swap took the sword off for good (playtest
        // 2026-12-06). Set at each spawn, so a rejoin repairs a character
        // saved that way.
        creature->setRacialType(kNewCharacterRace);
        creature->attributes() = guestAttributes(_game, guest);
        creature->setGoodEvil(guest.goodEvil);
        // Paired Mode: the guest makes no dialogue choices, so its character
        // has the protagonist's good/evil. A saved character at another value
        // (one stored at 0, the full dark side) takes the host's on joining.
        if (auto pc = _game.party().actualPlayer(); pairedMode() && pc && pc->goodEvil() != guest.goodEvil) {
            info("Co-op: " + client.name + "'s " + guest.name + " takes the protagonist's good/evil " +
                 std::to_string(pc->goodEvil()) + " (saved " + std::to_string(guest.goodEvil) + ")");
            creature->setGoodEvil(pc->goodEvil());
            record->second.goodEvil = static_cast<uint8_t>(std::clamp(pc->goodEvil(), kMinGoodEvil, kMaxGoodEvil));
        }
        creature->setMaxHitPoints(guest.baseHp);
        int maximum = creature->maxHitPoints();
        creature->setCurrentHitPoints(guest.currentHp > 0 ? std::min<int>(guest.currentHp, maximum) : maximum);
        creature->addBaseForcePoints(guest.baseFp);
        creature->setCurrentForcePoints(creature->maxForcePoints());
        creature->setXP(guest.xp);
        for (const auto &entry : guest.items) {
            auto item = _game.newItemFromBlueprint(entry.resref);
            if (!item) {
                continue;
            }
            // The guest's client sets the stack; the item's base type bounds it.
            item->setStackSize(std::clamp<int>(entry.stack, 1, std::max(1, item->maxStackSize())));
            if (entry.upgrades != 0) {
                item->setRecordedUpgrades(entry.upgrades);
            }
            if (entry.modelVariation >= 0) {
                item->setModelVariation(entry.modelVariation);
            }
            if (entry.slot != kGuestInventory) {
                if (!creature->equip(entry.slot, item)) {
                    creature->addItem(item);
                }
            } else {
                creature->addItem(item);
            }
        }
        // Outside the party table (K2's puppet mechanism): scripts that count
        // or check the party still see the host's party.
        creature->setPuppet(true);
        // Counts as a friendly party character for collision/pass-through
        // parity on both host and clients (Creature::canPassThrough,
        // Area::ignoresCreatureCollision).
        creature->setCoopPartyCharacter(true);
        // Never in the host's save: the guest's machine keeps the character,
        // and a save leaves it in the world as it is (beginModuleSnapshot).
        creature->setSaveExcluded(true);
    } catch (const std::exception &e) {
        warn(std::string("Co-op: cannot build a guest's character: ") + e.what());
        return nullptr;
    }
    // Back after a scene or a save: where it stood, while that spot still
    // joins the leader; else beside the leader.
    bool returned = hostPlaceAtAwaySpot(client, *creature, leader);
    if (!returned) {
        hostPlaceBesideLeader(*creature, leader, index, client.name + "'s character");
        creature->setFacing(leader.getFacing());
    }
    area.add(creature);
    client.guestId = creature->id();
    client.guestSyncTick = _game.tickCount();
    _standInSource[creature->id()] = creature->id();
    if (client.carry.valid) {
        hostRestoreGuestCarry(client, *creature, guest);
    }
    if (pairedMode()) {
        // A bag and credits the character brought (a save or character file
        // from before Paired Mode shared the party's inventory, or the new
        // character's medpacs) go into the party's pool now, and the guest's
        // file is rewritten without them at once, so they move only once.
        hostSyncGuest(client, true);
    }
    // Its vitality as built, to set against what character generation showed
    // on the guest (#175).
    info("Co-op: " + client.name + "'s " + guest.name + " is in " + module->name() + " (id " + std::to_string(creature->id()) +
         ", level " + std::to_string(creature->attributes().getAggregateLevel()) + ", hp " +
         std::to_string(creature->currentHitPoints()) + "/" + std::to_string(creature->maxHitPoints()) + ", base " +
         std::to_string(creature->hitPoints()) + ", CON " + std::to_string(creature->attributes().getAbilityScore(Ability::Constitution)) +
         ")");
    return creature;
}

void CoopSession::hostAlignmentChanged(const Creature &creature) {
    if (!isHost() || !pairedMode()) {
        return;
    }
    auto pc = _game.party().actualPlayer();
    if (!pc || pc.get() != &creature) {
        return;
    }
    const int goodEvil = std::clamp(pc->goodEvil(), kMinGoodEvil, kMaxGoodEvil);
    for (auto &[connection, client] : _clients) {
        auto guest = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr;
        if (guest && guest.get() != pc.get() && guest->goodEvil() != goodEvil) {
            // As a shift of its own: Pure Good and Evil powers follow in KotOR.
            guest->modifyAlignment(goodEvil - guest->goodEvil(), true);
            debug(LogChannel::Global, "Co-op: %s's character follows the protagonist to good/evil %d", client.name, guest->goodEvil());
        }
        if (auto record = _guests.find(client.name); record != _guests.end()) {
            record->second.goodEvil = static_cast<uint8_t>(goodEvil);
        }
    }
}

void CoopSession::hostSyncGuest(HostClient &client, bool sendIt) {
    auto record = _guests.find(client.name);
    auto creature = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr;
    if (record == _guests.end()) {
        return;
    }
    auto &guest = record->second;
    if (creature && pairedMode()) {
        // Paired Mode shares the party's inventory: nothing stays in the
        // character's own bag, and the record keeps only what it wears.
        hostPoolPairedGuestBag(client);
    }
    if (creature) {
        writeAttributes(creature->attributes(), guest);
        guest.xp = static_cast<int32_t>(creature->xp());
        guest.baseHp = static_cast<int16_t>(std::clamp(creature->hitPoints(), 1, 32767));
        guest.currentHp = creature->isDead() ? 1 : static_cast<int16_t>(std::clamp(creature->currentHitPoints(), 1, 32767));
        guest.baseFp = static_cast<int16_t>(std::clamp(creature->forcePoints(), 0, 32767));
        guest.goodEvil = static_cast<uint8_t>(creature->goodEvil());
        // What the record does not keep, for the character built again after
        // a module change or a scene (hostRestoreGuestCarry). Each effect is a
        // copy of its own: the old module's teardown retires the originals.
        auto &carry = client.carry;
        carry.valid = true;
        carry.currentForce = creature->currentForce();
        carry.down = creature->isDead() || creature->isTemporarilyDead() || creature->currentHitPoints() <= 0;
        carry.effects.clear();
        for (auto effect : creature->saveEffectSnapshot()) {
            if (!effect.shouldRestoreOnLoad()) {
                continue; // rebuilt from its source (a feat, an item) or never restored
            }
            if (effect.effect) {
                effect.effect = effect.effect->cloneEffect();
            }
            carry.effects.push_back(std::move(effect));
        }
        guest.items.clear();
        for (const auto &[slot, item] : creature->equipment()) {
            auto resref = item ? guestItemResRef(_game, *item, pairedMode()) : std::string();
            if (!resref.empty() && slot >= 0 && slot <= 30 && guest.items.size() < kMaxGuestItems) {
                guest.items.push_back({resref, static_cast<uint16_t>(std::clamp(item->stackSize(), 1, 65535)), static_cast<uint8_t>(slot),
                                       item->recordedUpgrades(), static_cast<int16_t>(std::clamp(item->modelVariation(), -1, 1000))});
            }
        }
        for (const auto &item : creature->items()) {
            auto resref = item ? guestItemResRef(_game, *item, pairedMode()) : std::string();
            if (!resref.empty() && guest.items.size() < kMaxGuestItems) {
                guest.items.push_back({resref, static_cast<uint16_t>(std::clamp(item->stackSize(), 1, 65535)), kGuestInventory,
                                       item->recordedUpgrades(), static_cast<int16_t>(std::clamp(item->modelVariation(), -1, 1000))});
            }
        }
    }
    client.guestSyncTick = _game.tickCount();
    if (sendIt) {
        // The guest's machine keeps the character (Diablo-style): it saves
        // what the host sends.
        auto bytes = encode(guest);
        if (bytes != client.guestSent && bytes.size() <= kMaxGuestCharacterBytes) {
            client.guestSent = bytes;
            send(client.connection, bytes);
        }
    }
}

void CoopSession::hostRestoreGuestCarry(HostClient &client, Creature &creature, const net::GuestCharacter &guest) {
    auto carry = std::move(client.carry);
    client.carry = HostClient::GuestCarry();
    // As a companion made again from its roster record takes up its effects:
    // restored, not applied anew, so a timed one keeps the end it had. A
    // package keeps its members together under a new identity of its own.
    std::map<EffectId, EffectId> ids;
    size_t restored = 0;
    for (auto &effect : carry.effects) {
        if (effect.hasStableId()) {
            auto [it, inserted] = ids.try_emplace(effect.id, kUnassignedEffectId);
            if (inserted) {
                it->second = _game.allocateEffectId();
            }
            effect.id = it->second;
        }
        if (creature.restoreEffect(std::move(effect))) {
            ++restored;
        }
    }
    // Vitality after the effects, which move it with the maxima they change.
    // A character that was down comes back at 1, as the record keeps it: never
    // at full vitality for having died just before the module changed.
    const int maximum = std::max(1, creature.maxHitPoints());
    if (carry.down) {
        creature.setCurrentHitPoints(1);
    } else {
        creature.setCurrentHitPoints(guest.currentHp > 0 ? std::min<int>(guest.currentHp, maximum) : maximum);
    }
    creature.setCurrentForcePoints(carry.currentForce);
    info("Co-op: " + client.name + "'s character keeps " + std::to_string(restored) + " effect(s), Force " +
         std::to_string(creature.currentForce()) + "/" + std::to_string(creature.maxForcePoints()) + ", hp " +
         std::to_string(creature.currentHitPoints()) + (carry.down ? " (was down)" : ""));
}

void CoopSession::beforeModuleChange(bool carryOver) {
    if (!isHost()) {
        return;
    }
    _guestCarryArmed = carryOver;
    if (!carryOver) {
        return;
    }
    // The module's objects, the guests' characters among them, go before the
    // next tick could sync them: what they are now is what they take along.
    for (auto &[connection, client] : _clients) {
        auto creature = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr;
        if (creature && creature->isRuntimeLive()) {
            hostSyncGuest(client, true);
        }
    }
    // And those of players who are away: they take the same along.
    for (auto &[name, parked] : _parkedGuests) {
        hostSyncParkedGuest(name, parked);
    }
}

bool CoopSession::hostSceneIsCinematic() const {
    if (_standInPause == "cutscene") {
        return true; // a script holds the host's character for a scene
    }
    if (_standInPause != "conversation") {
        return false;
    }
    if (_game._conversation && _game._conversation->isAnimatedCutscene()) {
        return true;
    }
    return _game._cameraType == CameraType::Animated || _game._cameraType == CameraType::Static;
}

void CoopSession::hostHideGuestForScene(HostClient &client, Creature &creature, bool hide) {
    client.hiddenForScene = hide;
    creature.setPresent(!hide); // no model, no selection, no voice
    creature.setVisible(!hide); // and so on the guests' screens (kFlagVisible)
    info("Co-op: " + client.name + "'s character " + (hide ? "leaves the host's cinematic scene" : "is back after the scene") +
         " (id " + std::to_string(creature.id()) + ")");
}

void CoopSession::hostHoldGuestForScene(HostClient &client, Creature &creature) {
    // What a departure does for the guest's screens and its saved character,
    // but the creature stays where it is: a scripted jump of the leader takes
    // it along (hostMoveGuestsWith), and a scene that seals it away brings it
    // back (hostPullAlongSealedGuests).
    hostRememberAwaySpot(client, creature);
    hostSyncGuest(client, true);
    hostCloseGuestScreens(client);
    creature.clearAllActions();
    creature.setMovementType(Creature::MovementType::None);
    client.steer.moving = false;
    client.steerTimeline.stop();
    // Clearing its actions once was not enough: a fight that turns into a
    // scene (Brejik's betrayal, Calo Nord before Davik, the Sith Governor)
    // gave it new ones from the host's combat AI or its auto-combat round,
    // and it went on fighting through the scene. Held, it takes no orders
    // and its AI is off until the scene ends (hostReleaseGuestFromScene).
    client.sceneHoldCommandable = creature.isCommandable();
    client.sceneHoldAutoCombat = creature.autoCombat();
    creature.setAutoCombat(false);
    creature.setCommandable(false);
    info("Co-op: " + client.name + "'s character stays for the host's " + _standInPause + " (id " + std::to_string(creature.id()) + ")");
}

void CoopSession::hostReleaseGuestFromScene(HostClient &client, Creature &creature) {
    if (!client.heldForScene) {
        return;
    }
    client.heldForScene = false;
    creature.setCommandable(client.sceneHoldCommandable);
    creature.setAutoCombat(client.sceneHoldAutoCombat);
    client.sceneHoldCommandable = true;
    client.sceneHoldAutoCombat = false;
}

void CoopSession::hostCloseGuestScreens(HostClient &client) {
    if (client.storeOpen) {
        hostSendStore(client, false);
        client.storeOpen = 0;
    }
    if (client.benchOpen) {
        hostSendBench(client, false);
        client.benchOpen = 0;
    }
    if (client.viewing) {
        hostSendContainer(client, false);
        client.viewing = 0;
        client.viewSent.clear();
    }
}

void CoopSession::hostDespawnGuest(HostClient &client) {
    if (!client.guestId) {
        return;
    }
    if (client.heldForScene) {
        // Saved as the guest left it, not as the scene held it.
        if (auto held = _game.getObjectById<Creature>(client.guestId)) {
            hostReleaseGuestFromScene(client, *held);
        }
    }
    hostSyncGuest(client, true);
    hostCloseGuestScreens(client);
    uint32_t id = client.guestId;
    client.guestId = 0;
    client.heldForScene = false;
    if (client.hiddenForScene) {
        if (auto hidden = _game.getObjectById<Creature>(id)) {
            hostHideGuestForScene(client, *hidden, false); // a hidden character is never kept hidden
        }
        client.hiddenForScene = false;
    }
    _standInSource.erase(id);
    auto creature = _game.getObjectById<Creature>(id);
    auto module = _game.module();
    if (creature && module && module->area()) {
        hostRememberAwaySpot(client, *creature);
        creature->clearAllActions();
        module->area()->destroyObject(*creature);
        flushDestroyedObjects(*module->area());
    }
}

void CoopSession::hostDestroyGuestCreature(uint32_t id) {
    if (!id) {
        return;
    }
    _standInSource.erase(id);
    auto creature = _game.getObjectById<Creature>(id);
    auto module = _game.module();
    if (creature && module && module->area()) {
        creature->clearAllActions();
        module->area()->destroyObject(*creature);
        flushDestroyedObjects(*module->area());
    }
}

void CoopSession::hostParkGuest(HostClient &client) {
    // Only a character the host keeps for its player (hostDropClient retired
    // the record of a join it never approved, and hostHandleGuest gives a
    // record back only to its token).
    auto owner = _guestOwners.find(client.name);
    const bool kept = client.guestReceived && client.approved && client.rejoinToken && _guests.count(client.name) &&
                      owner != _guestOwners.end() && owner->second == client.rejoinToken &&
                      _rejoinTokens.count(client.rejoinToken);
    auto creature = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr;
    // It stays only where it could stand as it is: not through a scene (it
    // would be held or hidden for one, and nobody is there to tell), a save,
    // or while it is down.
    const bool stays = kept && creature && creature->isRuntimeLive() && !creature->isDead() && !creature->isTemporarilyDead() &&
                       !client.heldForScene && !client.hiddenForScene && _standInPause.empty() && !_inModuleSnapshot;
    const uint32_t id = client.guestId;
    if (stays) {
        // What a departure does for the record and the guest's screens, but
        // the creature stays where it is, standing.
        hostSyncGuest(client, true);
        hostCloseGuestScreens(client);
        creature->clearAllActions();
        creature->setMovementType(Creature::MovementType::None);
        client.guestId = 0;
    } else {
        hostDespawnGuest(client);
    }
    if (!kept) {
        return;
    }
    ParkedGuest parked;
    parked.token = client.rejoinToken;
    parked.creatureId = stays ? id : 0;
    parked.untilTick = _game.tickCount() +
                       static_cast<uint64_t>(std::ceil(kGuestParkSeconds * static_cast<float>(std::max(1, _game.tickRate()))));
    parked.away = client.away;
    parked.carry = std::move(client.carry);
    client.carry = HostClient::GuestCarry();
    parked.levelFloorChecked = client.levelFloorChecked;
    _parkedGuests[client.name] = std::move(parked);
    if (stays) {
        info("Co-op: " + client.name + "'s character waits where it stands for a rejoin (id " + std::to_string(id) + ")");
    }
}

void CoopSession::hostReturnParkedGuest(HostClient &client) {
    auto it = _parkedGuests.find(client.name);
    if (it == _parkedGuests.end()) {
        return;
    }
    ParkedGuest parked = std::move(it->second);
    _parkedGuests.erase(it);
    if (parked.token != client.rejoinToken) {
        hostDestroyGuestCreature(parked.creatureId); // not this player's: nothing of it is handed on
        return;
    }
    client.levelFloorChecked = parked.levelFloorChecked;
    auto creature = parked.creatureId ? _game.getObjectById<Creature>(parked.creatureId) : nullptr;
    if (creature && creature->isRuntimeLive() && !creature->isDead() && client.trusted) {
        // The same creature: its id, spot, vitality, effects and gear are
        // what they were. Only its tag names the player's new client id,
        // which is how the guest's game knows its own character.
        creature->setTag("coop_guest_" + std::to_string(client.clientId));
        client.guestId = creature->id();
        client.guestSyncTick = 0; // its record goes to the player's game on the next update
        info("Co-op: " + client.name + " takes up the character that waited (id " + std::to_string(creature->id()) + ")");
        return;
    }
    if (parked.creatureId) {
        hostRemoveParkedGuest(client.name, parked);
    }
    // Built again from its record (hostSpawnGuest): where it stood, with
    // what it carried.
    client.away = parked.away;
    client.carry = std::move(parked.carry);
}

void CoopSession::hostSyncParkedGuest(const std::string &name, ParkedGuest &parked) {
    auto creature = parked.creatureId ? _game.getObjectById<Creature>(parked.creatureId) : nullptr;
    if (!creature || !creature->isRuntimeLive()) {
        return;
    }
    // As for a player who is here, without anyone to send it to.
    HostClient absent;
    absent.name = name;
    absent.guestId = parked.creatureId;
    hostSyncGuest(absent, false);
    hostRememberAwaySpot(absent, *creature);
    parked.away = absent.away;
    parked.carry = std::move(absent.carry);
}

void CoopSession::hostRemoveParkedGuest(const std::string &name, ParkedGuest &parked) {
    hostSyncParkedGuest(name, parked);
    hostDestroyGuestCreature(parked.creatureId);
    parked.creatureId = 0;
}

void CoopSession::hostUpdateParkedGuests() {
    const uint64_t tick = _game.tickCount();
    for (auto &[name, parked] : _parkedGuests) {
        if (!parked.creatureId) {
            continue;
        }
        auto creature = _game.getObjectById<Creature>(parked.creatureId);
        if (!creature || !creature->isRuntimeLive()) {
            // Something else took it out of the world: nowhere to come back to.
            _standInSource.erase(parked.creatureId);
            parked.creatureId = 0;
            parked.away = HostClient::AwaySpot();
            continue;
        }
        const bool waited = tick >= parked.untilTick;
        if (waited || creature->isDead() || creature->isTemporarilyDead() || !_standInPause.empty()) {
            info("Co-op: " + name + "'s character leaves the world (id " + std::to_string(parked.creatureId) + "): " +
                 (waited ? std::string("its player did not come back in time") : !_standInPause.empty() ? "the host's " + _standInPause : std::string("it went down")));
            hostRemoveParkedGuest(name, parked);
        }
    }
}

void CoopSession::onPartyXP(int amount) {
    if (!isHost() || !usesGuestCharacters() || amount <= 0) {
        return;
    }
    // Design, "XP: mirrors the host": each guest gets the same award.
    for (auto &[connection, client] : _clients) {
        auto record = _guests.find(client.name);
        if (!client.guestReceived || record == _guests.end()) {
            continue;
        }
        auto creature = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr;
        // The live actor can have received targeted script XP since the last
        // periodic profile sync. Use that authoritative total when present.
        const int current = creature ? creature->xp() : record->second.xp;
        record->second.xp = static_cast<int32_t>(std::min<int64_t>(static_cast<int64_t>(current) + amount, INT32_MAX));
        if (creature) {
            creature->setXP(record->second.xp);
        }
    }
}

int CoopSession::hostPoolPairedGuestBag(HostClient &client) {
    if (!isHost() || !pairedMode()) {
        return 0;
    }
    auto record = _guests.find(client.name);
    auto creature = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr;
    auto pool = _game.party().actualPlayer();
    if (record == _guests.end() || !creature || !pool || creature == pool) {
        return 0; // nothing is moved until the character is built from its record
    }
    // The items move, never copy: each leaves the character's bag as it
    // joins the party's. The caller writes the record from the character
    // afterwards, so the record's own bag entries go with them.
    std::vector<std::shared_ptr<Item>> bag(creature->items().begin(), creature->items().end());
    auto &guest = record->second;
    // The first pooling after the guest's file arrived decides whether that
    // file was pooled before (#209). Later poolings (something a script put
    // in the character's bag) always move.
    const uint64_t fingerprint = client.bagFingerprint;
    client.bagFingerprint = 0;
    if (fingerprint != 0 && (!bag.empty() || guest.credits > 0)) {
        if (_pooledGuestFiles.count(fingerprint)) {
            // The host pooled this very file, then the guest dropped before
            // its rewritten file arrived. Its bag and credits are in the
            // party's pool already: drop them rather than add them again.
            int dropped = 0;
            for (const auto &item : bag) {
                if (item && creature->removeItemStack(item)) {
                    _game.destroyRuntimeObjectGraph(item);
                    ++dropped;
                }
            }
            warn("Co-op: " + client.name + "'s " + guest.name + " brings a character file whose " + std::to_string(dropped) +
                 " item(s) and " + std::to_string(std::max(guest.credits, 0)) +
                 " credits this campaign has already put into the party's shared inventory; not adding them again");
            guest.credits = 0;
            ++_pairedRepoolsRefused;
            return 0;
        }
        _pooledGuestFiles.insert(fingerprint);
        while (_pooledGuestFiles.size() > kMaxPooledGuestFiles) {
            _pooledGuestFiles.erase(_pooledGuestFiles.begin());
        }
    }
    int moved = 0;
    for (const auto &item : bag) {
        if (!item || !creature->removeItemStack(item)) {
            continue;
        }
        pool->addItem(item);
        ++moved;
    }
    const int32_t credits = guest.credits;
    if (credits > 0) {
        _game.party().giveGold(credits);
    }
    guest.credits = 0;
    if (moved > 0 || credits > 0) {
        _pairedBagItemsPooled += moved;
        _pairedCreditsPooled += std::max(credits, 0);
        info("Co-op: " + client.name + "'s " + guest.name + " put " + std::to_string(moved) + " item(s) and " +
             std::to_string(std::max(credits, 0)) + " credits into the party's shared inventory");
    }
    return moved;
}

uint64_t CoopSession::hostPairedGuestFileFingerprint(const GuestCharacter &guest) {
    const auto bytes = encode(guest);
    net::Fnv1a64 hash;
    hash.update(bytes.data(), bytes.size());
    return hash.value() != 0 ? hash.value() : 1;
}

void CoopSession::hostSendGuestInventory(HostClient &client) {
    auto creature = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr;
    auto record = _guests.find(client.name);
    if (!client.welcomed || client.moduleGeneration != _generation || !creature || record == _guests.end()) {
        return;
    }
    // Free Mode: a guest's own bag and credits (design, "separate per
    // player"). Paired Mode shares the party's (hostSendInventories).
    SharedInventory inventory;
    inventory.owner = creature->id();
    inventory.credits = record->second.credits;
    for (const auto &item : creature->items()) {
        auto resref = item ? guestItemResRef(_game, *item, pairedMode()) : std::string();
        if (resref.empty() || inventory.items.size() >= kMaxInventoryItems) {
            continue;
        }
        InventoryItem entry;
        entry.id = item->id();
        entry.resref = resref;
        entry.stack = static_cast<uint16_t>(std::clamp(item->stackSize(), 1, 65535));
        entry.flags = item->activateSpell() ? kInventoryUsable : 0;
        inventory.items.push_back(std::move(entry));
    }
    auto bytes = encode(inventory);
    if (bytes != client.inventorySent) {
        client.inventorySent = bytes;
        send(client.connection, bytes);
    }
}

// Stores (design, "Stores": Free Mode guests buy and sell with their own
// credits, Story and Paired Mode players with the party's; the stock is
// shared, so a unique item one player buys is gone for everyone)

bool CoopSession::hostOpenGuestStore(HostClient &client, const std::shared_ptr<Object> &merchant) {
    auto module = _game.module();
    if (!merchant || !module || !module->area()) {
        return false;
    }
    auto &area = *module->area();
    std::shared_ptr<Store> store;
    auto tag = storeTagFromDialog(_game, merchant->conversation());
    if (!tag.empty()) {
        store = std::dynamic_pointer_cast<Store>(area.getObjectByTag(tag));
    }
    if (!store) {
        auto stores = area.getObjectsByType(ObjectType::Store);
        if (stores.size() == 1) {
            store = std::static_pointer_cast<Store>(stores.front());
        }
    }
    if (!store) {
        warn("Co-op: no store found for " + merchant->tag() + (tag.empty() ? std::string() : " (tag " + tag + ")"));
        return false;
    }
    client.storeOpen = store->id();
    client.storeSent.clear();
    info("Co-op: " + client.name + " browses " + store->tag());
    hostSendStore(client, true);
    return true;
}

void CoopSession::hostSendStore(HostClient &client, bool open) {
    StoreView view;
    view.store = client.storeOpen;
    view.open = open;
    // Free Mode: the guest's own wallet and bag. Story and Paired Mode: the
    // party's credits and shared inventory.
    auto record = _guests.find(client.name);
    const bool guest = guestsOwnInventories();
    view.credits = guest ? (record != _guests.end() ? record->second.credits : 0) : _game.party().gold();
    auto store = open ? _game.getObjectById<Store>(client.storeOpen) : nullptr;
    auto actor = hostControlledId(client) ? _game.getObjectById<Creature>(hostControlledId(client)) : nullptr;
    std::shared_ptr<Object> bag = guest ? _game.getObjectById<Creature>(client.guestId)
                                        : _game.party().sharedInventoryReceiver(actor);
    if (!view.store) {
        return;
    }
    if (store && actor && bag) {
        // Prices are the store's own (mark-ups, script bonuses, ChangeItemCost).
        for (const auto &item : store->items()) {
            auto resref = item && !item->plotFlag() ? itemResRef(*item) : std::string();
            if (resref.empty() || store->onlyBuys() || view.stock.size() >= kMaxStoreItems) {
                continue;
            }
            view.stock.push_back({item->id(), resref, static_cast<uint16_t>(std::clamp(item->stackSize(), 1, 65535)),
                                  store->buyPrice(*item)});
        }
        for (const auto &item : bag->items()) {
            auto resref = item ? itemResRef(*item) : std::string();
            if (resref.empty() || !StoreSession::isSellable(*item) || !StoreSession::buysFromParty(*store) ||
                view.sellable.size() >= kMaxStoreItems) {
                continue;
            }
            view.sellable.push_back({item->id(), resref, static_cast<uint16_t>(std::clamp(item->stackSize(), 1, 65535)),
                                     store->sellPrice(*item)});
        }
    } else {
        view.open = false;
    }
    auto bytes = encode(view);
    if (bytes != client.storeSent) {
        client.storeSent = bytes;
        send(client.connection, bytes);
    }
}

CommandReject CoopSession::hostStoreCommand(HostClient &client, const Command &command, bool &handled) {
    handled = true;
    if (command.type != CommandType::StoreBuy && command.type != CommandType::StoreSell && command.type != CommandType::StoreClose) {
        handled = false;
        return CommandReject::None;
    }
    if (!client.storeOpen || command.target != client.storeOpen) {
        return CommandReject::StoreClosed;
    }
    if (command.type == CommandType::StoreClose) {
        hostSendStore(client, false);
        client.storeOpen = 0;
        return CommandReject::None;
    }
    const uint32_t controlled = hostControlledId(client);
    const bool story = !guestsOwnInventories(); // the party's credits and inventory
    if (pairedMode() && command.actor != controlled) {
        return CommandReject::NotControlled;
    }
    auto store = _game.getObjectById<Store>(client.storeOpen);
    auto actor = _game.getObjectById<Creature>(controlled);
    auto record = _guests.find(client.name);
    std::shared_ptr<Object> inventoryOwner = story ? _game.party().sharedInventoryReceiver(actor)
                                                   : _game.getObjectById<Creature>(client.guestId);
    if (!store || !actor || actor->isDead() || actor->isTemporarilyDead() || !inventoryOwner ||
        (!story && record == _guests.end())) {
        return CommandReject::StoreClosed;
    }
    auto item = _game.getObjectById<Item>(static_cast<uint32_t>(command.param));
    if (command.type == CommandType::StoreBuy) {
        const auto &stock = store->items();
        if (store->onlyBuys()) {
            return CommandReject::StoreClosed;
        }
        if (!item || item->plotFlag() || std::find(stock.begin(), stock.end(), item) == stock.end()) {
            return CommandReject::ItemUnavailable; // someone else bought it first
        }
        int price = store->buyPrice(*item);
        int credits = story ? _game.party().gold() : record->second.credits;
        if (credits < price) {
            return CommandReject::NotEnoughCredits;
        }
        if (story) {
            _game.party().takeGold(price);
        } else {
            record->second.credits -= price;
        }
        // The store sells one unit into the buyer's items: the shared party
        // inventory in Story and Paired Mode, the guest's own in Free Mode.
        const std::string tag = item->tag();
        store->sellItem(item, actor);
        info("Co-op: " + client.name + " bought " + tag + " for " + std::to_string(price) + " (" +
             std::to_string(credits - price) + " left)");
    } else {
        const auto &owned = inventoryOwner->items();
        if (!StoreSession::buysFromParty(*store)) {
            return CommandReject::StoreClosed;
        }
        if (!item || std::find(owned.begin(), owned.end(), item) == owned.end() || !StoreSession::isSellable(*item)) {
            return CommandReject::ItemUnavailable;
        }
        int price = store->sellPrice(*item);
        const std::string tag = item->tag();
        // One of a stack is sold, or else the whole item (upstream's StoreGUI::sell).
        std::shared_ptr<Item> sold = item;
        if (item->stackSize() > 1) {
            sold = _game.newItemClone(*item);
            sold->setStackSize(1);
            item->setStackSize(item->stackSize() - 1);
        } else {
            inventoryOwner->removeItemStack(item);
        }
        store->acquireItem(sold);
        if (story) {
            _game.party().giveGold(price);
        } else {
            record->second.credits = std::min(kCoopGuestCreditsCap, record->second.credits + price);
        }
        info("Co-op: " + client.name + " sold " + tag + " for " + std::to_string(price));
    }
    hostSendStore(client, true);
    // Every other guest trading here sees the stock change.
    for (auto &[connection, other] : _clients) {
        if (&other != &client && other.storeOpen == client.storeOpen) {
            hostSendStore(other, true);
        }
    }
    return CommandReject::None;
}

std::vector<GuestRosterEntry> CoopSession::guestList() const {
    std::vector<GuestRosterEntry> result;
    if (!usesGuestCharacters()) {
        return result;
    }
    if (isClient()) {
        for (const auto &entry : _roster) {
            if (entry.name != _guest.name) {
                result.push_back(entry);
            }
        }
        return result;
    }
    for (const auto &[connection, client] : _clients) {
        auto record = _guests.find(client.name);
        if (!client.welcomed || !client.guestReceived || record == _guests.end()) {
            continue;
        }
        GuestRosterEntry entry;
        entry.name = record->second.name.substr(0, 32);
        int level = 0;
        for (const auto &clazz : record->second.classes) {
            level += clazz.level;
        }
        entry.hp = record->second.currentHp > 0 ? record->second.currentHp : record->second.baseHp;
        entry.maxHp = record->second.baseHp;
        entry.present = false;
        if (auto creature = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr) {
            entry.hp = static_cast<int16_t>(std::clamp(creature->currentHitPoints(), -32768, 32767));
            entry.maxHp = static_cast<int16_t>(std::clamp(creature->maxHitPoints(), 0, 32767));
            level = creature->attributes().getAggregateLevel();
            entry.present = true;
        }
        entry.level = static_cast<uint8_t>(std::clamp(level, 1, 50));
        if (result.size() < 16) {
            result.push_back(std::move(entry));
        }
    }
    return result;
}

void CoopSession::hostSendRoster() {
    GuestRoster roster;
    roster.entries = guestList();
    auto bytes = encode(roster);
    if (bytes == _rosterSent) {
        return;
    }
    _rosterSent = bytes;
    for (auto &[connection, client] : _clients) {
        if (client.welcomed) {
            send(connection, bytes);
        }
    }
}

// Store and minigame prompts (design, "Store and minigame prompts for
// non-hosts"): a guest who clicks an NPC whose conversation leads to a
// store or a minigame gets a prompt instead. The dialog's own scripts never
// run, so no story state changes; a guest's Pazaak wagers only its own
// credits, and module minigames (swoop races, turrets) stay the host's.

namespace {

/** Largest Pazaak wager a guest's own game takes. */
constexpr int32_t kGuestPazaakMaxWager = 100;

OfferKind offerKindFromDialog(Game &game, const std::string &dialogResRef) {
    if (dialogResRef.empty()) {
        return OfferKind::None;
    }
    auto &routines = game.routines();
    int openStore = routines.getIndexByName("OpenStore");
    int playPazaak = routines.getIndexByName("PlayPazaak");
    int startNewModule = routines.getIndexByName("StartNewModule");
    OfferKind kind = OfferKind::None;
    try {
        auto dialog = game.services().resource.dialogs.get(boost::to_lower_copy(dialogResRef));
        if (!dialog) {
            return OfferKind::None;
        }
        for (const auto *nodes : {&dialog->entries, &dialog->replies}) {
            for (const auto &node : *nodes) {
                for (const auto *name : {&node.script, &node.script2}) {
                    if (name->empty()) {
                        continue;
                    }
                    auto program = game.services().resource.scripts.get(boost::to_lower_copy(*name));
                    if (!program) {
                        continue;
                    }
                    bool minigameModule = false;
                    for (const auto &instruction : program->instructions()) {
                        if (instruction.type == script::InstructionType::CONSTS) {
                            auto value = boost::to_lower_copy(instruction.strValue);
                            minigameModule = minigameModule || (value.size() > 2 && value.compare(value.size() - 2, 2, "mg") == 0);
                        } else if (instruction.type == script::InstructionType::ACTION) {
                            if (instruction.routine == openStore) {
                                return OfferKind::Store;
                            }
                            if (instruction.routine == playPazaak) {
                                kind = OfferKind::Pazaak;
                            } else if (instruction.routine == startNewModule && minigameModule && kind == OfferKind::None) {
                                kind = OfferKind::MiniGame;
                            }
                        }
                    }
                }
            }
        }
    } catch (const std::exception &) {
        return OfferKind::None;
    }
    return kind;
}

std::string refusalText(const Object &npc, OfferKind kind) {
    auto name = npc.name().empty() ? npc.tag() : npc.name();
    return name.substr(0, 64) + (kind == OfferKind::Pazaak ? " won't play Pazaak right now" : " won't trade right now");
}

} // namespace

bool CoopSession::hostDialogReaches(HostClient &client, const Object &npc, OfferKind kind) {
    uint32_t saved = _pcSpeaker;
    _pcSpeaker = hostControlledId(client);
    bool reaches = coopDialogReachesOffer(_game, npc, kind);
    _pcSpeaker = saved;
    return reaches;
}

bool CoopSession::hostRefusesTrade(HostClient &client, const Object &merchant) {
    if (offerKindFromDialog(_game, merchant.conversation()) != OfferKind::Store || hostDialogReaches(client, merchant, OfferKind::Store)) {
        return false;
    }
    hostNotice(client, NoticeKind::Refusal, refusalText(merchant, OfferKind::Store));
    info("Co-op: " + merchant.tag() + " won't trade with " + client.name + " right now");
    return true;
}

bool CoopSession::hostOfferGuest(HostClient &client, const std::shared_ptr<Object> &npc) {
    if (!npc) {
        return false;
    }
    auto kind = offerKindFromDialog(_game, npc->conversation());
    if (kind == OfferKind::None) {
        return false;
    }
    if ((kind == OfferKind::Store || kind == OfferKind::Pazaak) && !hostDialogReaches(client, *npc, kind)) {
        // The retail conversation would not get there now (a quest not done,
        // a merchant who refuses): no prompt, a notice instead.
        if (kind == OfferKind::Store && hostDialogReaches(client, *npc, OfferKind::Pazaak)) {
            kind = OfferKind::Pazaak;
        } else {
            hostNotice(client, NoticeKind::Refusal, refusalText(*npc, kind));
            client.offer = Offer();
            info("Co-op: " + npc->tag() + " won't " + (kind == OfferKind::Store ? "trade" : "play Pazaak") + " with " + client.name + " right now");
            return true;
        }
    }
    auto record = _guests.find(client.name);
    Offer offer;
    offer.kind = kind;
    offer.target = npc->id();
    offer.name = (npc->name().empty() ? npc->tag() : npc->name()).substr(0, 64);
    offer.maximumWager = kind == OfferKind::Pazaak && record != _guests.end() ? std::min(record->second.credits, kGuestPazaakMaxWager) : 0;
    client.offer = offer;
    client.pazaakPlaying = false;
    send(client.connection, encode(offer));
    info("Co-op: offered " + client.name + " a " +
         (kind == OfferKind::Store ? "store" : kind == OfferKind::Pazaak ? "Pazaak game" : "minigame") + " at " + npc->tag());
    return true;
}

CommandReject CoopSession::hostOfferCommand(HostClient &client, const Command &command, bool &handled) {
    handled = true;
    if (command.type == CommandType::PickReply) {
        // A reply in the terminal session the host handed this guest.
        bool active = false;
        if (client.terminalControl && _game.currentScreen() == Game::Screen::Conversation && _game._conversation) {
            auto state = _game._conversation->inspectionState();
            active = state.owner && state.owner->id() == client.terminalControl;
        }
        if (!active) {
            return CommandReject::NotYourTerminal;
        }
        return _game._conversation->pickReplyAtRow(command.param) ? CommandReject::None : CommandReject::TargetInvalid;
    }
    if (command.type != CommandType::OfferAnswer && command.type != CommandType::PazaakResult) {
        handled = false;
        return CommandReject::None;
    }
    if (!freeMode() || client.offer.kind == OfferKind::None || command.target != client.offer.target) {
        return CommandReject::NoOffer;
    }
    if (command.type == CommandType::OfferAnswer) {
        if (command.param != 1) {
            client.offer = Offer();
            return CommandReject::None;
        }
        switch (client.offer.kind) {
        case OfferKind::Store: {
            auto npc = _game.getObjectById(client.offer.target);
            client.offer = Offer();
            return npc && hostOpenGuestStore(client, npc) ? CommandReject::None : CommandReject::StoreClosed;
        }
        case OfferKind::Pazaak:
            client.pazaakPlaying = true;
            info("Co-op: " + client.name + " plays Pazaak at their own table (no story effect)");
            return CommandReject::None;
        default:
            return hostRequestGuestMiniGame(client);
        }
    }
    // The guest's own Pazaak game ended: settle its own credits, nothing else.
    if (!client.pazaakPlaying) {
        return CommandReject::NoOffer;
    }
    int32_t delta = command.param;
    auto record = _guests.find(client.name);
    if (record == _guests.end() || std::abs(delta) > client.offer.maximumWager || record->second.credits + delta < 0) {
        client.offer = Offer();
        client.pazaakPlaying = false;
        return CommandReject::NoOffer;
    }
    record->second.credits += delta;
    client.offer = Offer();
    client.pazaakPlaying = false;
    info("Co-op: " + client.name + (delta >= 0 ? " won " : " lost ") + std::to_string(std::abs(delta)) + " credits at Pazaak");
    return CommandReject::None;
}

void CoopSession::clientHandleOffer(const Offer &offer) {
    _offer = offer;
    if (offer.kind == OfferKind::MiniGame) {
        // A prompt like the others: the answer starts the minigame on the host, which this player then drives.
        if (!showsPrompts()) {
            return; // headless: coopoffer answers
        }
        if (!_game._confirmPopup) {
            _game._confirmPopup = _game.tryLoadGUI<ConfirmPopup>();
        }
        if (_game._confirmPopup) {
            _game._confirmPopup->showChoices(offer.name + " offers a race.",
                                             {{"Race", [this]() { clientAnswerOffer(true); }}, {"Cancel", [this]() { clientAnswerOffer(false); }}});
        }
        return;
    }
    if (!showsPrompts()) {
        return; // headless: coopoffer answers
    }
    if (!_game._confirmPopup) {
        _game._confirmPopup = _game.tryLoadGUI<ConfirmPopup>();
    }
    if (!_game._confirmPopup) {
        return;
    }
    bool store = offer.kind == OfferKind::Store;
    _game._confirmPopup->showChoices(store ? offer.name + " has goods for sale." : offer.name + " offers a game of Pazaak.",
                                     {{store ? "Browse store" : "Play Pazaak", [this]() { clientAnswerOffer(true); }},
                                      {"Cancel", [this]() { clientAnswerOffer(false); }}});
}

bool CoopSession::clientAnswerOffer(bool yes) {
    if (!isClient() || _offer.kind == OfferKind::None) {
        return false;
    }
    submitRequest(CommandType::OfferAnswer, _offer.target, yes ? 1 : 0);
    if (yes && _offer.kind == OfferKind::Pazaak) {
        // A Pazaak game of this guest's own, on its own machine: it runs no
        // script, so the host's story never hears of it.
        int wager = std::min<int>(_offer.maximumWager, _game.party().gold());
        _guestPazaak = _game.startDevelopmentPazaak(_offer.name, std::max(0, wager));
        if (!_guestPazaak) {
            _offer = Offer();
        }
        return true;
    }
    _offer = Offer();
    return true;
}

void CoopSession::clientPazaakFinished(bool won, int wager) {
    if (!_guestPazaak) {
        return;
    }
    _guestPazaak = false;
    submitRequest(CommandType::PazaakResult, _offer.target, won ? wager : -wager);
    _offer = Offer();
}

// Computer terminals in Free Mode (design, "Computer terminals" item 5):
// guests use story terminals only through the host's hand-over; info-only
// terminals (logs, messages) can be read by anyone at any time. A story
// terminal is one whose dialog's scripts change story state or journal.

namespace {

/** 0: not a terminal; 1: info-only; 2: a story terminal. Read from the data, never run. */
int terminalKind(Game &game, const std::string &dialogResRef) {
    static std::map<std::string, int> cache;
    auto key = boost::to_lower_copy(dialogResRef);
    if (key.empty()) {
        return 0;
    }
    auto cached = cache.find(key);
    if (cached != cache.end()) {
        return cached->second;
    }
    int kind = 0;
    try {
        auto dialog = game.services().resource.dialogs.get(key);
        if (dialog && dialog->conversationType == resource::ConversationType::Computer) {
            kind = 1;
            for (const auto *nodes : {&dialog->entries, &dialog->replies}) {
                for (const auto &node : *nodes) {
                    if (!node.quest.empty() || coopScriptChangesStory(game, node.script) || coopScriptChangesStory(game, node.script2)) {
                        kind = 2;
                    }
                }
            }
        }
    } catch (const std::exception &) {
        kind = 0;
    }
    cache[key] = kind;
    return kind;
}

} // namespace

CommandReject CoopSession::hostGuestTerminal(HostClient &client, const std::shared_ptr<Object> &terminal) {
    int kind = terminalKind(_game, terminal->conversation());
    if (kind == 0) {
        return CommandReject::HostLeadsConversation;
    }
    if (kind == 1) {
        // Changes nothing: the guest reads it on its own screen.
        hostNotice(client, NoticeKind::TerminalRead, std::to_string(terminal->id()) + " " + boost::to_lower_copy(terminal->conversation()));
        info("Co-op: " + client.name + " reads " + terminal->tag());
        return CommandReject::None;
    }
    if (!client.handedOver.count(terminal->id())) {
        hostPromptHandOver(client, *terminal);
        return CommandReject::NotHandedOver;
    }
    if (_game.currentScreen() == Game::Screen::Conversation || client.terminalControl) {
        return CommandReject::Busy;
    }
    // The host's own session of the terminal, shown to everyone as
    // conversations are; the guest makes the choices and its character's
    // skills make the checks.
    _pcSpeaker = client.guestId;
    client.terminalControl = terminal->id();
    client.terminalStartTick = _game.tickCount();
    _game.startDialog(terminal, terminal->conversation());
    hostNotice(client, NoticeKind::TerminalControl, "on");
    info("Co-op: " + client.name + " operates " + terminal->tag());
    return CommandReject::None;
}

void CoopSession::hostUpdateTerminals() {
    for (auto &[connection, client] : _clients) {
        if (!client.terminalControl) {
            continue;
        }
        bool active = false;
        if (_game.currentScreen() == Game::Screen::Conversation && _game._conversation) {
            auto state = _game._conversation->inspectionState();
            active = state.owner && state.owner->id() == client.terminalControl;
        }
        if (!active && _heldConversation.active) {
            // The terminal's session waits, held for players still loading
            // the module (holdConversation): it has not started yet, so its
            // grace to start counts from its release.
            auto held = _heldConversation.owner.lock();
            if (held && held->id() == client.terminalControl) {
                client.terminalStartTick = _game.tickCount();
                continue;
            }
        }
        if (active || _game.tickCount() < client.terminalStartTick + 30) {
            continue;
        }
        client.terminalControl = 0;
        _pcSpeaker = 0;
        hostNotice(client, NoticeKind::TerminalControl, "off");
    }
}

void CoopSession::clientHandleTerminalNotice(const Notice &notice) {
    if (notice.kind == NoticeKind::TerminalControl) {
        _clientTerminal = notice.text == "on";
        showNotice(NoticeKind::Info, _clientTerminal ? "You operate the terminal" : "The terminal session ended");
        return;
    }
    auto space = notice.text.find(' ');
    if (space == std::string::npos) {
        return;
    }
    uint32_t host = 0;
    try {
        host = static_cast<uint32_t>(std::stoul(notice.text.substr(0, space)));
    } catch (const std::exception &) {
        return;
    }
    auto dialog = notice.text.substr(space + 1);
    auto local = localObjectForHost(host);
    if (!local || dialog.empty() || dialog.size() > 16) {
        return;
    }
    // An info-only terminal read on this machine: this client runs no
    // scripts, so reading it changes nothing anywhere.
    _terminalRead = dialog;
    _game.startDialog(local, dialog);
}

bool CoopSession::clientPickReply(int row) {
    if (!isClient() || !_clientTerminal || row < 0) {
        return false;
    }
    submitRequest(CommandType::PickReply, 0, row);
    return true;
}

bool CoopSession::setGuestCredits(uint32_t clientId, int credits) {
    for (auto &[connection, client] : _clients) {
        auto record = _guests.find(client.name);
        if (client.clientId == clientId && record != _guests.end()) {
            record->second.credits = std::clamp(credits, 0, kCoopGuestCreditsCap);
            return true;
        }
    }
    return false;
}

// Client

std::filesystem::path CoopSession::guestPath() const {
    std::string name;
    for (char c : _config.playerName) {
        name += std::isalnum(static_cast<unsigned char>(c)) ? c : '_';
    }
    const std::string prefix = pairedMode() ? "coop_paired_guest_" : "coop_guest_";
    return std::filesystem::current_path() / (prefix + (name.empty() ? std::string("player") : name) + ".bin");
}

void CoopSession::clientSaveGuest() const {
    auto bytes = encode(_guest);
    try {
        auto path = guestPath();
        auto temp = path;
        temp += ".tmp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        }
        std::filesystem::rename(temp, path);
    } catch (const std::exception &e) {
        warn(std::string("Co-op: could not save the guest character: ") + e.what());
    }
}

bool CoopSession::clientCreatingGuest() const {
    if (!isClient() || _guestSent || !_guestCreating) {
        return false;
    }
    // Character generation was left some other way (its Cancel on a first
    // join goes to the main menu): nothing is being made any more.
    return !_game._charGen || _game.currentScreen() == Game::Screen::CharacterGeneration;
}

void CoopSession::clientAfterWelcomeFree() {
    if (_guestSent) {
        // A reconnect: the host keeps our character; say who we are again.
        send(_hostConnection, encode(_guest));
        return;
    }
    if (clientCreatingGuest()) {
        // #175: a reconnect while character generation makes this game's
        // character. Neither the saved file nor the choice comes back: the
        // file went to the host at once on a token rejoin, and the host keeps
        // the first character it gets, so the new one was ignored and the
        // guest played its old character (a Scoundrel's CON 10 and 6 hit
        // points where character generation showed 15 and 8).
        info("Co-op: back while character generation is open; the new character goes to the host when it is accepted");
        return;
    }
    std::vector<uint8_t> bytes;
    try {
        std::ifstream in(guestPath(), std::ios::binary);
        if (in) {
            bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
    } catch (const std::exception &) {
        bytes.clear();
    }
    GuestCharacter guest;
    if (!bytes.empty() && decode(bytes, guest)) {
        // Paired: the saved character follows this player's name from game
        // to game, so the player says whether this game gets it or a new one.
        // Not when the host recognised our rejoin token: it holds our
        // character for its session and keeps that copy (hostHandleGuest),
        // so a new one would be ignored. Headless runs continue.
        const bool rejoin = _helloToken && _welcome.rejoinToken == _helloToken;
        if (pairedMode() && !rejoin && showsPrompts()) {
            info("Co-op: a saved character (" + coopGuestSummary(guest) + ") exists; asking whether to continue or create a new one");
            _savedGuest = guest;
            _guestCreating = false;
            clientOfferGuestChoice();
            return;
        }
        info("Co-op: bringing " + guest.name + " from " + guestPath().string());
        clientSetGuest(guest);
        return;
    }
    // First join: full character generation (design, "Created with the full
    // K1 character creation"). Headless runs use the newgame command.
    info("Co-op: no guest character yet; character generation makes one");
    if (!_game._options.graphics.headless) {
        _guestCreating = true;
        clientOpenGuestCreation();
    }
}

void CoopSession::clientOfferGuestChoice() {
    if (!_savedGuest || _guestSent || !showsPrompts()) {
        return;
    }
    if (!_game._confirmPopup) {
        _game._confirmPopup = _game.tryLoadGUI<ConfirmPopup>();
    }
    if (!_game._confirmPopup) {
        return;
    }
    if (_game._confirmPopup->isVisible()) {
        return; // ours, or another prompt: this asks once it is gone
    }
    _game._confirmPopup->showChoices(
        "You have a saved character. Continue with it in this game, or create a new one?",
        {{"Continue as " + coopGuestSummary(*_savedGuest), [this]() { clientChooseGuest(false); }},
         {"Create a new character", [this]() { clientChooseGuest(true); }}});
    _guestChoiceSerial = _game._confirmPopup->serial();
}

bool CoopSession::clientChooseGuest(bool newCharacter) {
    if (!clientGuestChoicePending()) {
        return false;
    }
    if (_game._confirmPopup && _game._confirmPopup->isVisible() && _game._confirmPopup->serial() == _guestChoiceSerial) {
        _game._confirmPopup->hide();
    }
    if (newCharacter) {
        info("Co-op: creating a new character; the saved one stays until the new one is accepted");
        _guestCreating = true;
        clientOpenGuestCreation();
        return true;
    }
    auto guest = *_savedGuest;
    _savedGuest.reset();
    _guestCreating = false;
    info("Co-op: continuing as " + guest.name + " from " + guestPath().string());
    clientSetGuest(guest);
    return true;
}

bool CoopSession::clientCancelGuestCreation() {
    if (!clientGuestChoicePending()) {
        return false;
    }
    info("Co-op: new character cancelled; back to the choice");
    _guestCreating = false;
    if (_game.currentScreen() == Game::Screen::CharacterGeneration) {
        _game.openMainMenu();
    }
    clientOfferGuestChoice();
    return true;
}

void CoopSession::clientSetNewGuest(const GuestCharacter &guest) {
    // The character this one replaces is kept: one saved for another game
    // is never lost to a new one. An older .previous moves aside, dated.
    try {
        const auto path = guestPath();
        if (std::filesystem::exists(path)) {
            auto previous = path;
            previous += ".previous";
            if (std::filesystem::exists(previous)) {
                auto older = previous;
                older += "." + std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                                         std::chrono::system_clock::now().time_since_epoch()).count());
                std::filesystem::rename(previous, older);
            }
            std::filesystem::rename(path, previous);
            info("Co-op: the replaced character is kept as " + previous.string());
        }
    } catch (const std::exception &e) {
        warn(std::string("Co-op: could not keep the replaced guest character: ") + e.what());
    }
    _savedGuest.reset();
    _guestCreating = false;
    clientSetGuest(guest);
}

void CoopSession::clientOpenGuestCreation() {
    // Character generation without starting a new game: nothing of the
    // host's world is touched, and finishing hands the character to co-op.
    if (!_game._charGen) {
        _game._charGen = _game.tryLoadGUI<CharacterGeneration>();
    }
    if (_game._charGen) {
        // A fresh creation sets up the class buttons (only startCreation does).
        _game._charGen->startCreation();
        _game.changeScreen(Game::Screen::CharacterGeneration);
    }
}

void CoopSession::clientSetGuest(const GuestCharacter &guest) {
    _guest = guest;
    clientSaveGuest();
    ++_guestSaves;
    if (_hostConnection && _clientState == ClientState::Joined) {
        send(_hostConnection, encode(_guest));
        _guestSent = true;
    }
    std::string classes;
    for (const auto &entry : guest.classes) {
        classes += (classes.empty() ? "" : "/") + std::to_string(entry.clazz) + ":" + std::to_string(entry.level);
    }
    info("Co-op: playing " + guest.name + " (class " + classes + ", base hp " + std::to_string(guest.baseHp) + ", CON " +
         std::to_string(guest.abilities[static_cast<int>(Ability::Constitution)]) + ", " + std::to_string(guest.feats.size()) + " feats)");
    // The held module loads on the next network poll, not from inside the
    // character generation screen that called this.
}

void CoopSession::clientHandleGuest(const GuestCharacter &guest) {
    _guest = guest;
    clientSaveGuest();
    ++_guestSaves;
}

void CoopSession::clientHandleStore(const StoreView &view) {
    _storeView = view;
    if (!view.open) {
        _storeView.open = false;
        if (_game.currentScreen() == Game::Screen::Store) {
            _game.closeStore();
        }
        return;
    }
    auto store = std::dynamic_pointer_cast<Store>(_localStore);
    if (!store || !store->isRuntimeLive()) {
        store = _game.newStore();
        store->setTag("coop_store");
        _localStore = store;
    }
    // The local shell holds the host's stock, from this install's templates.
    std::vector<std::shared_ptr<Item>> old(store->items().begin(), store->items().end());
    for (auto &item : old) {
        store->removeItemStack(item);
        _game.destroyRuntimeObjectGraph(item);
    }
    _storeLocal.clear();
    for (const auto &entry : view.stock) {
        auto item = _game.newItemFromBlueprint(entry.resref);
        if (!item) {
            continue;
        }
        item->setStackSize(entry.stack);
        store->addItem(item);
        _storeLocal[item->id()] = entry.id;
    }
    if (_game.currentScreen() != Game::Screen::Store) {
        auto leader = _game.party().getLeader();
        _game.openStore(store, leader, 0, 0);
    } else if (auto *gui = _game.storeGUI()) {
        gui->relistAll();
    }
}

bool CoopSession::clientStoreBuy(uint32_t localItemId) {
    auto it = _storeLocal.find(localItemId);
    if (!clientStoreOpen() || it == _storeLocal.end()) {
        return clientStoreOpen();
    }
    submitRequest(CommandType::StoreBuy, _storeView.store, static_cast<int32_t>(it->second));
    return true;
}

bool CoopSession::clientStoreSell(uint32_t localItemId) {
    uint32_t host = clientHostItemId(localItemId);
    if (!clientStoreOpen()) {
        return false;
    }
    if (host) {
        submitRequest(CommandType::StoreSell, _storeView.store, static_cast<int32_t>(host));
    }
    return true;
}

bool CoopSession::clientStoreClosed() {
    if (!clientStoreOpen()) {
        return false;
    }
    _storeView.open = false;
    submitRequest(CommandType::StoreClose, _storeView.store, 0);
    return true;
}

} // namespace game

} // namespace reone
