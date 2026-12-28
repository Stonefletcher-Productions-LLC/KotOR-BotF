/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/coopreplication.h"
#include "reone/game/combatqueue.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include <boost/algorithm/string.hpp>

#include "reone/game/coopsession.h"
#include "reone/game/game.h"
#include "reone/game/object.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/item.h"
#include "reone/game/object/placeable.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/lipanimation.h"
#include "reone/scene/node/model.h"
#include "reone/system/logutil.h"

using namespace reone::net;

namespace reone {

namespace game {

std::string coopItemResRef(const Item &item) {
    auto ref = boost::to_lower_copy(item.blueprintResRef().empty() ? item.tag() : item.blueprintResRef());
    if (ref.empty() || ref.size() > 16 || !std::all_of(ref.begin(), ref.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        })) {
        return {};
    }
    return ref;
}

namespace {

std::string itemRef(const std::shared_ptr<Item> &item) {
    if (!item) {
        return std::string();
    }
    return coopItemResRef(*item);
}

int16_t clamp16(int value) {
    return static_cast<int16_t>(std::clamp(value, -32768, 32767));
}

std::shared_ptr<scene::ModelSceneNode> modelOf(const Object &object) {
    return std::dynamic_pointer_cast<scene::ModelSceneNode>(object.sceneNode());
}

/** Bring one equipment slot to the host's template, by the client's own item. */
void syncSlot(Game &game, Creature &creature, int slot, const std::string &want) {
    auto have = creature.getEquippedItem(slot);
    if (boost::iequals(itemRef(have), want)) {
        return;
    }
    if (have) {
        if (auto taken = creature.takeEquippedItem(have)) {
            game.destroyRuntimeObjectGraph(taken);
        }
    }
    if (want.empty()) {
        return;
    }
    auto item = game.newItemFromBlueprint(boost::to_lower_copy(want));
    if (item && !creature.equip(slot, item)) {
        game.destroyRuntimeObjectGraph(item);
    }
}

} // namespace

static const scene::ModelSceneNode::AnimationChannel *replicatedChannel(const scene::ModelSceneNode &model);

EntityState CoopReplication::captureCorpse(const Object &object, const std::string &key, const scene::ModelSceneNode *body) {
    auto s = capture(object, key);
    s.dead = true;
    s.hp = 0;
    // It lies as the host's body does: a guest that never saw it die is
    // given the dead pose of the body's clip, not the death (Creature::setReplicaDead).
    // The clip goes at the body's time and flags too. The dead pose is the
    // last frame of a clip played once and held; sent at time 0 with no
    // flags, the guest showed the clip's first frame, and the host's resend
    // of a time that never moved put it back there every quarter second:
    // corpse after corpse stood hunched over (playtest v0.2.17, 2026-12-07,
    // Taris), those the guest had watched die too, once the host's body
    // became a kept corpse.
    s.anim.clear();
    s.animTime = 0.0f;
    s.animFlags = 0;
    s.animSpeed = 1.0f;
    s.animLength = 0.0f;
    s.animFinished = true;
    if (body) {
        if (const auto *channel = replicatedChannel(*body)) {
            s.anim = channel->anim->name().substr(0, kMaxStringBytes);
            s.animTime = std::isfinite(channel->time) ? std::clamp(channel->time, 0.0f, 3600.0f) : 0.0f;
            s.animFlags = static_cast<uint16_t>(channel->properties.flags & 0xffff);
            s.animSpeed = std::isfinite(channel->properties.speed) ? std::clamp(channel->properties.speed, 0.0f, 100.0f) : 1.0f;
            const float rawLength = channel->lipAnim ? channel->lipAnim->length() : channel->anim->length();
            s.animLength = std::isfinite(rawLength) ? std::max(0.0f, rawLength) : 0.0f;
            s.animFinished = channel->finished || channel->freeze;
        }
    }
    // A body is no longer anybody to pick, fight or follow.
    s.flags = kFlagVisible;
    s.attackTarget = 0;
    s.lit = 0;
    s.progress = 0;
    s.queue.clear();
    return s;
}

static const scene::ModelSceneNode::AnimationChannel *replicatedChannel(const scene::ModelSceneNode &model) {
    // The one clip a client plays is the body's. Layers ride on top of it
    // (the talk layer, a scripted overlay gesture) and an overlay set is the
    // body clip under the head's talk clip: sending the front channel gave
    // the client the head alone, and a talking creature stood in its bind
    // pose (alpha-0.4.5 Trask in Story Mode).
    const auto &channels = model.animationChannels();
    const scene::ModelSceneNode::AnimationChannel *body = nullptr;
    if (auto base = model.baseAnimationChannel()) {
        body = &base->get();
        if (body->properties.flags & scene::AnimationFlags::overlay) {
            body = &channels.back();
        }
        if (!body->anim) {
            body = nullptr;
        }
    }
    // A one-shot the host plays as a layer is the exception
    // (Creature::playTopFireForgetAnimation, playsAsOverlay): a grenade throw
    // (10129/10130), an injection (10070), a greeting or salute (10029/10034),
    // a damage flinch (10302). Sent the pause under it alone, a guest never
    // saw anybody throw ("didnt see it queed or thrown, it blew up") or take
    // a hit (v0.2.17 playtest). It goes in place of a clip the creature only
    // stands in, a pause, a talk or listen loop or its ready stance: an
    // attack, a death, a walk, a cast or any other clip of the body is the
    // one a guest is sent, whatever plays over it.
    if (!body || CoopReplication::isStandingLoop(body->anim->name()) || CoopReplication::isReadyStance(body->anim->name())) {
        for (const auto &channel : channels) {
            if (!(channel.properties.flags & scene::AnimationFlags::layer)) {
                break; // the layers come first
            }
            if (channel.anim && !channel.finished && CoopReplication::isReplicatedLayerClip(channel.anim->name())) {
                return &channel;
            }
        }
    }
    return body;
}

/**
 * The body talk loop a client shows for a creature that talks standing in its
 * pause, or empty. The host shows that pause under the head's talk layer
 * (upstream's rule); a client is sent the body clip alone and would show an
 * idle creature with a still mouth, so it gets the talk loop the pause stands
 * for (tlknorm, or talkinj for the injured pause) when the model has it.
 */
std::string replicatedTalkPose(const Creature &creature, const scene::ModelSceneNode &model, const std::string &body) {
    if (!creature.isTalking() || creature.movementType() != Creature::MovementType::None || creature.isDead() ||
        creature.isInCombat()) {
        return std::string();
    }
    const Object &object = creature;
    std::string talk;
    if (boost::iequals(body, object.getAnimationName(AnimationType::LoopingPause))) {
        talk = object.getAnimationName(AnimationType::LoopingTalkNormal);
    } else if (boost::iequals(body, "pauseinj")) {
        talk = object.getAnimationName(AnimationType::LoopingTalkInjured);
    }
    if (talk.empty() || !model.model().getAnimation(talk)) {
        return std::string();
    }
    return talk;
}

bool CoopReplication::isReplicated(const Object &object) {
    switch (object.type()) {
    case ObjectType::Creature:
    case ObjectType::Door:
    case ObjectType::Placeable:
        return true;
    default:
        return false;
    }
}

uint8_t CoopReplication::wireDoorTransition(DoorTransition transition) {
    switch (transition) {
    case DoorTransition::Opening1:
        return kDoorOpening1;
    case DoorTransition::Opening2:
        return kDoorOpening2;
    case DoorTransition::Closing:
        return kDoorClosing;
    default:
        return kDoorStill;
    }
}

DoorTransition CoopReplication::doorTransitionFromWire(uint8_t value) {
    switch (value) {
    case kDoorOpening1:
        return DoorTransition::Opening1;
    case kDoorOpening2:
        return DoorTransition::Opening2;
    case kDoorClosing:
        return DoorTransition::Closing;
    default:
        return DoorTransition::None;
    }
}

EntityState CoopReplication::capture(const Object &object, const std::string &key) {
    EntityState s;
    s.id = object.id();
    s.type = static_cast<uint8_t>(object.type());
    // Strings over the wire limit would make the client drop the whole snapshot.
    s.key = key.substr(0, kMaxStringBytes);
    s.tag = object.tag().substr(0, kMaxStringBytes);
    s.resref = object.blueprintResRef().substr(0, kMaxStringBytes);
    s.position = {object.position().x, object.position().y, object.position().z};
    s.facing = dequantizeFacing(quantizeFacing(object.getFacing()));
    if (auto model = modelOf(object)) {
        if (const auto *body = replicatedChannel(*model)) {
            const auto &channel = *body;
            s.anim = channel.anim->name().substr(0, kMaxStringBytes);
            // The reader's bounds (and no NaN): an out-of-range clip time drops the snapshot.
            s.animTime = std::isfinite(channel.time) ? std::clamp(channel.time, 0.0f, 3600.0f) : 0.0f;
            s.animFlags = static_cast<uint16_t>(channel.properties.flags & 0xffff);
            s.animSpeed = std::isfinite(channel.properties.speed) ? std::clamp(channel.properties.speed, 0.0f, 100.0f) : 1.0f;
            const float rawLength = channel.lipAnim ? channel.lipAnim->length() : channel.anim->length();
            s.animLength = std::isfinite(rawLength) ? std::max(0.0f, rawLength) : 0.0f;
            s.animFinished = channel.finished || channel.freeze;
            if (object.type() == ObjectType::Creature) {
                const auto talk = replicatedTalkPose(static_cast<const Creature &>(object), *model, s.anim);
                if (!talk.empty()) {
                    s.anim = talk.substr(0, kMaxStringBytes);
                    const float length = model->model().getAnimation(talk)->length();
                    s.animLength = std::isfinite(length) ? std::max(0.0f, length) : 0.0f;
                    s.animTime = s.animLength > 0.0f ? std::fmod(s.animTime, s.animLength) : 0.0f;
                }
            }
        }
    }
    uint8_t flags = 0;
    if (object.visible()) {
        flags |= kFlagVisible;
    }
    if (object.isSelectable()) {
        flags |= kFlagSelectable;
    }
    switch (object.type()) {
    case ObjectType::Creature: {
        auto &creature = static_cast<const Creature &>(object);
        s.appearance = creature.appearance();
        s.gender = static_cast<uint8_t>(creature.gender());
        s.displayName = creature.name().substr(0, kMaxStringBytes);
        s.hp = clamp16(creature.currentHitPoints());
        s.maxHp = clamp16(creature.maxHitPoints());
        s.dead = creature.isDead();
        s.rightWeapon = itemRef(creature.getEquippedItem(InventorySlots::rightWeapon));
        s.leftWeapon = itemRef(creature.getEquippedItem(InventorySlots::leftWeapon));
        s.armor = itemRef(creature.getEquippedItem(InventorySlots::body));
        s.headgear = itemRef(creature.getEquippedItem(InventorySlots::head));
        // Which lightsabers are lit: a client's copy draws the hilt alone
        // otherwise, as the host's scripts and combat light them.
        if (creature.isHandLightsaberLit(InventorySlots::rightWeapon)) {
            s.lit |= kLitRight;
        }
        if (creature.isHandLightsaberLit(InventorySlots::leftWeapon)) {
            s.lit |= kLitLeft;
        }
        if (creature.isInCombat()) {
            flags |= kFlagInCombat;
        }
        if (creature.isInConversation()) {
            flags |= kFlagInConversation;
        }
        if (creature.isStealthed()) {
            flags |= kFlagStealthed;
        }
        if (creature.autoCombat()) {
            flags |= kFlagAutoCombat;
        }
        if (auto target = creature.getAttackTarget()) {
            s.attackTarget = target->id();
        }
        // The HUD's level-up icon: a client computes nothing from its own copy.
        if (creature.isLevelUpPending()) {
            s.progress |= kProgressLevelUp;
        }
        // Its good/evil: the client's copy of the host's character (and of a
        // saved creature or stand-in it builds without a template) has none of
        // its own, and good/evil picks the head's dark side texture.
        s.goodEvil = static_cast<uint8_t>(std::clamp(creature.goodEvil(), kMinGoodEvil, kMaxGoodEvil));
        // The faction the host's reputation rules use: a guest's client runs
        // no scripts, so ChangeToStandardFaction and friends reach it here.
        // Party members and Free Mode guests are the player faction.
        {
            int faction = static_cast<int>(creature.reputationFaction());
            s.faction = faction >= 0 && faction < static_cast<int>(kMaxFactions) ? static_cast<uint8_t>(faction) : kNoFaction;
        }
        // The HUD's combat queue of a player's character: a guest's client
        // runs none of its actions, so the host says what is queued.
        if (creature.isInCombat() && creature.reputationFaction() == Faction::Player) {
            s.queue = combatqueue::entriesOf(creature.game(), creature);
        }
        break;
    }
    case ObjectType::Door: {
        auto &door = static_cast<const Door &>(object);
        s.open = door.isOpen();
        s.locked = door.isLocked();
        {
            int state = static_cast<int>(door.state());
            s.doorState = state >= 0 && state <= kMaxDoorState ? static_cast<uint8_t>(state) : 0;
        }
        s.doorTransition = wireDoorTransition(door.transition());
        s.hp = clamp16(door.currentHitPoints());
        s.maxHp = clamp16(door.maxHitPoints());
        s.dead = door.isDead();
        break;
    }
    case ObjectType::Placeable: {
        auto &placeable = static_cast<const Placeable &>(object);
        if (s.resref.empty()) {
            // Built in code (a body bag): no template to name, so the client
            // builds its own from the appearance row.
            s.resref = kAppearancePrefix + std::to_string(placeable.appearance());
        }
        s.open = placeable.isOpen();
        s.locked = placeable.isLocked();
        s.hp = clamp16(placeable.currentHitPoints());
        s.maxHp = clamp16(placeable.maxHitPoints());
        s.dead = placeable.isDead();
        break;
    }
    default:
        break;
    }
    s.flags = flags;
    return s;
}

bool CoopReplication::updateShownVisuals(Object &object, float dt) {
    if (object._shownVisuals.empty()) {
        return false;
    }
    object.updateShownVisuals(dt);
    return !object._shownVisuals.empty();
}

void CoopReplication::apply(Game &game, Object &object, const EntityState &state, uint16_t fields) {
    if ((fields & kFieldIdentity) && object.type() == ObjectType::Creature && state.appearance >= 0) {
        auto &creature = static_cast<Creature &>(object);
        creature.setName(state.displayName);
        creature.setGender(static_cast<Gender>(state.gender));
        // On the creature's own scene node: the one the area draws.
        creature.setReplicaAppearance(state.appearance);
    }
    if (fields & kFieldPosition) {
        object.setPosition(glm::vec3(state.position.x, state.position.y, state.position.z));
    }
    if (fields & kFieldFacing) {
        object.setFacing(state.facing);
    }
    if (fields & kFieldFlags) {
        object.setVisible((state.flags & kFlagVisible) != 0);
        if (object.type() == ObjectType::Creature) {
            auto &creature = static_cast<Creature &>(object);
            // The host's word on Stealth Mode: the HUD toggle and walking.
            // The shimmer arrives as the host's VfxBegin.
            creature.setReplicaStealthMode((state.flags & kFlagStealthed) != 0);
            // And on auto-combat: the player's HUD toggle shows it lit.
            creature.setAutoCombat((state.flags & kFlagAutoCombat) != 0);
            // Party members and co-op player characters pass through one
            // another on the client just as they do on the host.
            creature.setCoopPartyCharacter((state.flags & (kFlagPartyMember | kFlagPlayer)) != 0);
        }
    }
    if (fields & kFieldVitals) {
        if (object.type() == ObjectType::Creature) {
            auto &creature = static_cast<Creature &>(object);
            creature.setReplicaHitPoints(state.hp, state.maxHp);
            // A creature that died before this client saw it lies in its dead
            // pose: it never plays the death here.
            creature.setReplicaDead(state.dead, state.anim);
        } else {
            object._currentHitPoints = state.hp;
            object._maxHitPoints = state.maxHp;
            object._dead = state.dead;
        }
    }
    if (fields & kFieldOpenLock) {
        object._open = state.open;
        if (auto *door = dynamic_cast<Door *>(&object)) {
            door->setLocked(state.locked);
        } else if (auto *placeable = dynamic_cast<Placeable *>(&object)) {
            placeable->setLocked(state.locked);
        }
    }
    if ((fields & kFieldFaction) && object.type() == ObjectType::Creature) {
        auto &creature = static_cast<Creature &>(object);
        creature.setFaction(state.faction == kNoFaction ? Faction::Invalid : static_cast<Faction>(state.faction));
    }
    if ((fields & kFieldProgress) && object.type() == ObjectType::Creature) {
        // The host's word on a level being due: the client's copy of a
        // creature has its own template XP and classes, not the host's.
        auto &creature = static_cast<Creature &>(object);
        creature.setReplicaLevelUp((state.progress & kProgressLevelUp) != 0);
        // The host's good/evil, and the head and body textures it picks.
        const int was = creature.goodEvil();
        creature.setReplicaGoodEvil(state.goodEvil);
        if (creature.goodEvil() != was) {
            debug(LogChannel::Global, "Co-op: %s good/evil %d -> %d (appearance %d, head texture '%s')",
                  creature.tag(), was, creature.goodEvil(), creature.appearance(), creature.headAlignmentTexture());
        }
    }
    if ((fields & kFieldWeapons) && object.type() == ObjectType::Creature) {
        auto &creature = static_cast<Creature &>(object);
        syncSlot(game, creature, InventorySlots::body, state.armor);
        syncSlot(game, creature, InventorySlots::rightWeapon, state.rightWeapon);
        syncSlot(game, creature, InventorySlots::leftWeapon, state.leftWeapon);
        syncSlot(game, creature, InventorySlots::head, state.headgear);
    }
    if ((fields & (kFieldLook | kFieldWeapons)) && object.type() == ObjectType::Creature && state.look.bodyVariation >= 0) {
        // A stand-in: the whole look the host built (head, the other
        // equipment slots, the body model and texture), in the same order.
        auto &creature = static_cast<Creature &>(object);
        const auto &look = state.look;
        for (int slot : {InventorySlots::hands, InventorySlots::leftArm, InventorySlots::rightArm, InventorySlots::implant,
                         InventorySlots::belt, InventorySlots::rightWeapon2, InventorySlots::leftWeapon2}) {
            std::string want;
            for (const auto &entry : look.slots) {
                if (entry.slot == slot) {
                    want = entry.item;
                }
            }
            syncSlot(game, creature, slot, want);
        }
        if (look.headRow >= 0 && creature.headRow() != look.headRow) {
            creature.setHeadOverride(look.headRow);
        }
        creature.setReplicaBodyLook(look.bodyVariation, look.textureVariation);
    }
    if ((fields & kFieldLook) && object.type() == ObjectType::Creature && state.look.bodyVariation < 0 && state.look.headRow >= 0) {
        // The host's player from a template: only its head row travels.
        auto &creature = static_cast<Creature &>(object);
        if (creature.headRow() != state.look.headRow) {
            creature.setHeadOverride(state.look.headRow);
        }
    }
    if ((fields & (kFieldWeapons | kFieldLook)) && object.type() == ObjectType::Creature) {
        // The host's lit lightsabers, once the hands hold the host's weapons:
        // with the power-up only for a change seen live, not a first look.
        auto &creature = static_cast<Creature &>(object);
        creature.setReplicaHandsLit((state.lit & kLitRight) != 0, (state.lit & kLitLeft) != 0, !(fields & kFieldIdentity));
    }
    if ((fields & kFieldDoor) && object.type() == ObjectType::Door) {
        auto &door = static_cast<Door &>(object);
        auto transition = doorTransitionFromWire(state.doorTransition);
        auto resting = static_cast<DoorState>(state.doorState);
        // Upstream's door has two opening sides; the door swings or rests itself.
        door.applyReplicatedState(resting, transition);
    }
    if (fields & kFieldAnim) {
        auto model = modelOf(object);
        if (model && !state.anim.empty() && (state.animFlags & scene::AnimationFlags::layer)) {
            // A layer the host sends (a grenade throw, a flinch:
            // isReplicatedLayerClip) plays over the body's clip, which goes on underneath, from the
            // time the host is into it; once it runs it goes on by itself.
            const auto &channels = model->animationChannels();
            const bool running = std::any_of(channels.begin(), channels.end(), [&state](const auto &channel) {
                return channel.anim && !channel.finished && boost::iequals(channel.anim->name(), state.anim);
            });
            if (!running) {
                scene::AnimationProperties properties;
                properties.flags = state.animFlags;
                properties.speed = state.animSpeed;
                properties.startTime = state.animTime;
                model->playAnimation(state.anim, nullptr, properties);
            }
        } else if (model && !state.anim.empty()) {
            scene::AnimationProperties properties;
            properties.flags = state.animFlags;
            properties.speed = state.animSpeed;
            // The host's clip is the body's: compared with the base channel and
            // timed on it. A layer over it (the talking head the client's own
            // conversation screen plays for the speaker) is no body clip; taken
            // for one, every change of the host's walk pace started the walk
            // over and it stood still at its first frame, and the host's time
            // went to the head (playtest 2026-12-06, v0.2.14: guest NPCs slid
            // around in conversations).
            const auto base = model->baseAnimationChannel();
            bool same = base && base->get().anim && base->get().anim->name() == state.anim &&
                        base->get().properties.flags == properties.flags;
            if (object.type() == ObjectType::Creature) {
                // A walk or run takes the talk or listen loop away, as it does
                // on the host, and keeps the client's poses off until it stops.
                static_cast<Creature &>(object).setReplicaWalking(isLocomotionClip(state.anim));
            }
            if (!same) {
                model->playAnimation(state.anim, nullptr, properties);
            } else {
                // The host paces a walk or run without restarting it: a walk
                // that sets off again starts at the pace its last stop braked
                // to (a tenth) and picks up over half a second. Sent again only
                // for its speed, the clip takes the speed here too; kept at its
                // first speed, a walker that stopped and went on (the Taris
                // apartments' Quarren on its walkway) slid along in an all but
                // still walk.
                model->setAnimationSpeed(state.anim, properties.speed);
            }
            model->setBaseAnimationTime(state.animTime);
        }
    }
    if (object.type() == ObjectType::Creature) {
        // A corpse whose model shows nothing of the host's (built or rebuilt
        // after the host's clip arrived, or without that clip) lies dead rather
        // than standing in its bind pose.
        static_cast<Creature &>(object).holdDeadPoseIfBare();
    }
    if (auto model = modelOf(object)) {
        model->setPickable(pickable(game, object));
    }
}

bool CoopReplication::pickable(const Game &game, const Object &object) {
    if (!object.isSelectable()) {
        return false;
    }
    const auto *coop = game.coop();
    return !(coop && coop->isOtherPlayersCharacter(object));
}

bool CoopReplication::isLocomotionClip(const std::string &clip) {
    static const char *const kClips[] = {"walk",   "walkss", "walkst", "walkds",  "walkrf", "walkinj",  "run",
                                         "runss",  "runst",  "runds",  "runrf",   "runinj", "stealth",  "cwalk",
                                         "crun",   "cwalkinj"};
    for (const char *name : kClips) {
        if (boost::iequals(clip, name)) {
            return true;
        }
    }
    return false;
}

static bool isWieldClip(const std::string &lowerName, char kind) {
    const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    const size_t pos = lowerName.find(kind);
    return lowerName.size() >= 4 && lowerName[0] == 'g' && pos != std::string::npos && pos >= 2 &&
           pos + 2 == lowerName.size() && digit(lowerName[pos + 1]) &&
           std::all_of(lowerName.begin() + 1, lowerName.begin() + pos, digit);
}

bool CoopReplication::isReplicatedLayerClip(const std::string &clip) {
    // The grenade throws of an item use (castspell.cpp itemUsePresentation)
    // and its injection, the greeting and salute of a script or a dialog,
    // and the damage flinch of a creature model.
    static const char *const kClips[] = {"throwgren", "throwgren1", "b11a3", "inject", "greeting", "salute", "cdamages"};
    for (const char *name : kClips) {
        if (boost::iequals(clip, name)) {
            return true;
        }
    }
    // The damage flinch of a character model, by what its hands hold:
    // g<wield>d1 (Creature::getDamageFlinchAnimation; TSL's g10d1).
    return isWieldClip(boost::to_lower_copy(clip), 'd');
}

bool CoopReplication::isStandingLoop(const std::string &clip) {
    const auto name = boost::to_lower_copy(clip);
    return boost::starts_with(name, "pause") || boost::starts_with(name, "cpause") || boost::starts_with(name, "tlk") ||
           name == "talkinj" || name == "listen" || name == "listeninj" || name == "clisten";
}

bool CoopReplication::isRunClip(const std::string &clip) {
    const auto name = boost::to_lower_copy(clip);
    return isLocomotionClip(clip) && (boost::starts_with(name, "run") || boost::starts_with(name, "crun"));
}

bool CoopReplication::isReadyStance(const std::string &clip) {
    const auto name = boost::to_lower_copy(clip);
    // Creature::getAnimationName(CombatAnimation::Ready): g<wield>r1 (including TSL's g10r1), creadyr.
    return name == "creadyr" || isWieldClip(name, 'r');
}

// A remote model can be rebuilt after the host sent its clip, or lack a
// weapon-specific variant. A clip name on the wire is not evidence that
// the local model is playing it.
static std::string localGait(const Creature &creature, const scene::ModelSceneNode &model, bool run) {
    auto clip = creature.gaitAnimationName(run);
    if (model.model().getAnimation(clip)) {
        return clip;
    }
    for (const char *fallback : {run ? "run" : "walk", run ? "crun" : "cwalk"}) {
        if (model.model().getAnimation(fallback)) {
            return fallback;
        }
    }
    return run ? localGait(creature, model, false) : std::string();
}

static std::string localRest(const scene::ModelSceneNode &model) {
    for (const char *clip : {"pause1", "cpause1", "default"}) {
        if (model.model().getAnimation(clip)) {
            return clip;
        }
    }
    return {};
}

static bool permitsGait(const EntityState &host) {
    return host.anim.empty() || host.anim == "default" || CoopReplication::isStandingLoop(host.anim) ||
           CoopReplication::isReadyStance(host.anim) || CoopReplication::isLocomotionClip(host.anim);
}

static void restoreHostClip(Game &game, Creature &creature, scene::ModelSceneNode &model, const EntityState &host) {
    if (!host.anim.empty() && model.model().getAnimation(host.anim)) {
        CoopReplication::apply(game, creature, host, kFieldAnim);
        return;
    }
    creature.setReplicaWalking(false);
    auto rest = localRest(model);
    if (!rest.empty()) {
        model.playAnimation(rest, nullptr, scene::AnimationProperties::fromFlags(
            scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate));
    }
}

static void playLocalGait(Creature &creature, scene::ModelSceneNode &model, const std::string &clip,
                          bool moving, float speed) {
    auto properties = scene::AnimationProperties::fromFlags(scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate);
    properties.speed = speed;
    creature.setReplicaWalking(moving);
    const auto base = model.baseAnimationChannel();
    if (base && base->get().anim && boost::iequals(base->get().anim->name(), clip) &&
        base->get().properties.flags == properties.flags) {
        // A track can have braked the same clip to a standstill before a
        // switch of control. Resume it without rewinding its phase.
        if (base->get().properties.speed != speed) {
            model.setAnimationSpeed(clip, speed);
        }
    } else {
        model.playAnimation(clip, nullptr, properties);
    }
}

bool CoopReplication::presentGait(Game &game, Creature &creature, const EntityState &host, float speed, bool shown) {
    auto model = modelOf(creature);
    if (!model || creature.isDead() || creature.isStuntMode() || !permitsGait(host)) {
        return false;
    }
    const bool moving = std::isfinite(speed) && speed > (shown ? kGaitStopSpeed : kGaitStartSpeed);
    if (!moving) {
        if (shown) {
            restoreHostClip(game, creature, *model, host);
        }
        return false;
    }
    if (isLocomotionClip(host.anim) && host.animSpeed > 0.0f && model->model().getAnimation(host.anim)) {
        // Respect the track's pace, including a zero speed when buffering.
        const auto base = model->baseAnimationChannel();
        if (shown || !base || !base->get().anim || !boost::iequals(base->get().anim->name(), host.anim)) {
            apply(game, creature, host, kFieldAnim);
        }
        return false;
    }
    const float walk = creature.walkSpeed() > 0.0f ? creature.walkSpeed() : 1.75f;
    const float run = creature.runSpeed() > walk ? creature.runSpeed() : 5.4f;
    const auto clip = localGait(creature, *model, speed > 0.5f * (walk + run));
    if (clip.empty()) {
        if (shown) {
            restoreHostClip(game, creature, *model, host);
        }
        return false;
    }
    playLocalGait(creature, *model, clip, true, std::clamp(speed / (isRunClip(clip) ? run : walk), 0.3f, 2.5f));
    return true;
}

bool CoopReplication::presentOwnGait(Game &game, Creature &creature, const EntityState &host, bool moving, bool run, bool shown) {
    auto model = modelOf(creature);
    if (!model || creature.isDead() || creature.isStuntMode()) {
        return false;
    }
    const bool hostMoves = isLocomotionClip(host.anim);
    if (!permitsGait(host)) {
        if (shown) {
            apply(game, creature, host, kFieldAnim);
        }
        return false; // an attack, hit, cast or scripted gesture
    }
    if (moving && hostMoves && isRunClip(host.anim) == run && host.animSpeed > 0.0f && model->model().getAnimation(host.anim)) {
        const auto base = model->baseAnimationChannel();
        if (shown || !base || !base->get().anim || !boost::iequals(base->get().anim->name(), host.anim) ||
            base->get().properties.speed <= 0.0f) {
            apply(game, creature, host, kFieldAnim);
        }
        return false;
    }
    const auto clip = moving ? localGait(creature, *model, run) : hostMoves ? localRest(*model) : std::string();
    if (clip.empty()) {
        if (shown) {
            restoreHostClip(game, creature, *model, host);
        }
        return false;
    }
    playLocalGait(creature, *model, clip, moving, 1.0f);
    return true;
}

void CoopReplication::paceClip(Creature &creature, const std::string &clip, float speed) {
    if (auto model = modelOf(creature)) {
        model->setAnimationSpeed(clip, std::isfinite(speed) ? std::clamp(speed, 0.0f, 100.0f) : 1.0f);
    }
}

bool CoopReplication::playingAnimation(const Object &object, std::string &name, float &time) {
    auto model = modelOf(object);
    if (!model) {
        return false;
    }
    const auto *channel = replicatedChannel(*model);
    if (!channel) {
        // No base clip: whatever plays on top (an overlay set the host sent alone).
        for (const auto &candidate : model->animationChannels()) {
            if (candidate.anim) {
                channel = &candidate;
                break;
            }
        }
    }
    if (!channel) {
        return false;
    }
    name = channel->anim->name();
    time = channel->time;
    return true;
}

bool CoopReplication::equipmentRebuiltWithoutClip(const Object &object, const EntityState &state, uint16_t fields) {
    if (object.type() != ObjectType::Creature || state.anim.empty() || (fields & kFieldAnim) ||
        !(fields & (kFieldWeapons | kFieldLook | kFieldIdentity))) {
        return false;
    }
    std::string playing;
    float time = 0.0f;
    // The model's own "default" (its bind pose) is no clip of the host's.
    return !playingAnimation(object, playing, time) || playing == "default";
}

bool CoopReplication::animationDue(const EntityState &sent, const EntityState &current, uint32_t tick, float tickSeconds,
                                   bool clientHasNoBase) {
    if (current.anim.empty() || current.animFinished || current.animLength <= 0.0f) {
        return false;
    }
    if (clientHasNoBase) {
        return true;
    }
    const float elapsed = tick >= sent.animSentTick ? static_cast<float>(tick - sent.animSentTick) * tickSeconds : 0.0f;
    float expected = sent.animTime + elapsed * sent.animSpeed;
    if (current.animFlags & scene::AnimationFlags::loop) {
        const float length = current.animLength;
        expected = std::fmod(expected, length);
        if (expected < 0.0f) {
            expected += length;
        }
        float actual = std::fmod(current.animTime, length);
        if (actual < 0.0f) {
            actual += length;
        }
        float diff = std::fabs(actual - expected);
        diff = std::min(diff, length - diff);
        return diff > kAnimResync;
    }
    return std::fabs(current.animTime - expected) > kAnimResync;
}

void CoopReplication::presentTransform(Object &object, const Vec3 &position, float facing) {
    auto node = object.sceneNode();
    if (!node || object._stunt) {
        return;
    }
    glm::mat4 transform = glm::translate(glm::mat4(1.0f), glm::vec3(position.x, position.y, position.z));
    transform *= glm::mat4_cast(glm::quat(glm::vec3(0.0f, 0.0f, facing)));
    node->setLocalTransform(transform);
}

void CoopReplication::restoreTransform(Object &object) {
    object.updateTransform();
}

} // namespace game

} // namespace reone
