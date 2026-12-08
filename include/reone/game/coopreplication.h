/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <string>

#include "reone/net/protocol.h"

#include "reone/game/types.h"

namespace reone {

namespace scene {
class ModelSceneNode;
}

namespace game {

class Game;
class Object;
class Item;
class Creature;

/** Template name for replication, using a valid item tag when a retail save omitted it. */
std::string coopItemResRef(const Item &item);

/**
 * Reads replicated state off host objects and writes it onto client copies.
 *
 * A friend of Object and Door: the client sets hit points, death and door
 * state directly, because the setters a simulation uses also run the rules
 * (death handling, door events) that only the host may run.
 */
/** Template field of a placeable that has none: "@appearance:<placeables.2da row>". */
constexpr const char *kAppearancePrefix = "@appearance:";

class CoopReplication {
public:
    /** A door transition as the wire carries it (net::DoorTransitionWire), and back. */
    static uint8_t wireDoorTransition(DoorTransition transition);
    static DoorTransition doorTransitionFromWire(uint8_t value);

    /** Host: one object's replicated state. */
    static net::EntityState capture(const Object &object, const std::string &key);

    /**
     * A destroyed creature whose body the host keeps (Area::keptCorpses): dead, lying as
     * \p body shows it (its clip; none: the plain dead pose) and nothing else going on. A
     * guest that joins or rejoins later builds it from this and lays it down (#210).
     */
    static net::EntityState captureCorpse(const Object &object, const std::string &key, const scene::ModelSceneNode *body);

    /**
     * Client: apply the named fields of a replicated state to the local copy.
     * No scripts, no actions, no dice; presentation follows the host.
     */
    static void apply(Game &game, Object &object, const net::EntityState &state, uint16_t fields);

    /**
     * Client: whether the pointer picks this object's model. A selectable
     * object's, except another player's character: a click passes through it
     * to what stands behind (CoopSession::isOtherPlayersCharacter).
     */
    static bool pickable(const Game &game, const Object &object);

    /** Client: the object's scene node at an interpolated transform. */
    static void presentTransform(Object &object, const net::Vec3 &position, float facing);

    /** Client: put the scene node back on the object's own transform. */
    static void restoreTransform(Object &object);

    /**
     * Host: must this snapshot carry the creature's clip and time (kFieldAnim) though the clip
     * is the one last sent? The client runs the clip on from the time it was sent, so only
     * drift past kAnimResync needs it; but while the client holds no state of this module visit
     * (still loading, just joined: every send is full) it always goes, at the host's time now,
     * so the client starts the animation where the host is rather than where it was.
     */
    static bool animationDue(const net::EntityState &sent, const net::EntityState &current, uint32_t tick, float tickSeconds,
                             bool clientHasNoBase);

    /** Animation drift, in seconds, past which the host resends the time. */
    static constexpr float kAnimResync = 0.25f;

    /** The body clip the object's model plays now and the time into it, as capture() reads it (diagnostics). */
    static bool playingAnimation(const Object &object, std::string &name, float &time);

    /**
     * Client: did applying \p fields (a weapon, look or identity change, not
     * a clip of its own) leave the creature's rebuilt model without the
     * host's clip \p state names? Rebuilding a model drops what it played.
     */
    static bool equipmentRebuiltWithoutClip(const Object &object, const net::EntityState &state, uint16_t fields);

    /** A walk or run clip (any weapon's, injured, sneaking or a creature model's). */
    static bool isLocomotionClip(const std::string &clip);

    /**
     * A one-shot the host plays as a layer over the body's clip that a guest
     * is sent in place of the body's clip while it runs: a grenade throw
     * (throwgren, throwgren1; TSL's wrist launch b11a3), an injection
     * (inject), a greeting or salute, a damage flinch (g<wield>d1, cdamages).
     * It goes in place of a clip the creature only stands in (isStandingLoop,
     * isReadyStance), never of an attack, a death or a walk. Every other
     * layer (the talking head) stays the host's own.
     */
    static bool isReplicatedLayerClip(const std::string &clip);

    /**
     * A loop a creature stands in: a pause, a talk or a listen loop. A
     * replica the host moves while it sends one of these shows its own gait
     * (presentGait); any other clip of the host's is a pose it means.
     */
    static bool isStandingLoop(const std::string &clip);

    /** A run clip among the locomotion clips (run, runss, crun...), not a walk. */
    static bool isRunClip(const std::string &clip);

    /** A combat ready stance (Creature::getAnimationName(CombatAnimation::Ready): g<n>r1, creadyr): not an attack. */
    static bool isReadyStance(const std::string &clip);

    /**
     * Client: the walk or run a creature's copy shows while the host moves it
     * at \p speed (metres a second, from the host's positions) and the
     * host's clip \p host is one it stands in: the walk or run by speed, its
     * pace scaled to the speed. Once it slows down it shows the host's clip
     * again. \p shown says whether it shows its own gait now; returns whether
     * it does after this.
     */
    static bool presentGait(Game &game, Creature &creature, const net::EntityState &host, float speed, bool shown);

    /**
     * Client: the clip a guest's own predicted creature shows (cooppredict.h):
     * its walk or run while the keys move it, its pause loop when they let
     * go, in the frame they change, where the host's state still shows the
     * other. Whatever else the host shows (an attack, a hit, a cast) and
     * whatever the host's clip already matches is the host's. \p shown says
     * whether it shows its own clip now; returns whether it does after this.
     */
    static bool presentOwnGait(Game &game, Creature &creature, const net::EntityState &host, bool moving, bool run, bool shown);

    /**
     * Client: the pace of the clip \p clip the creature's copy plays (the host's walk or run),
     * when its copy is drawn to move faster or slower than the host moves it.
     */
    static void paceClip(Creature &creature, const std::string &clip, float speed);

    /** Speeds, in metres a second, at which a copy's own gait starts and stops (presentGait). */
    static constexpr float kGaitStartSpeed = 0.6f;
    static constexpr float kGaitStopSpeed = 0.25f;

    /** Client: does this object take part in replication at all? */
    static bool isReplicated(const Object &object);
    /**
     * Co-op guest: runs the visuals \p object shows once (upstream's
     * VisualEffect, presented from the host's VfxApply), which a viewer's
     * object does not update itself. False when it shows none.
     */
    static bool updateShownVisuals(Object &object, float dt);
};

} // namespace game

} // namespace reone
