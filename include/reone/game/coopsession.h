/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <boost/json.hpp>
#include <glm/vec3.hpp>
#include <glm/vec2.hpp>

#include "reone/net/protocol.h"
#include "reone/net/transport.h"

#include "coopcommand.h"
#include "coopcommandfeedback.h"
#include "cooploot.h"
#include "coopflow.h"
#include "coopminigame.h"
#include "coopownmotion.h"
#include "dedicated.h"
#include "globalfade.h"
#include "coopidmap.h"
#include "coopplayback.h"
#include "coopjoinqueue.h"
#include "coopjoinstatus.h"
#include "cooplogshare.h"
#include "guestbenchscreen.h"
#include "coopvisual.h"
#include "visualeffectpresenter.h"

#include "reone/game/effect.h"
#include "reone/game/coopchat.h"
#include "reone/game/cooppredict.h"
#include "reone/game/coopstandin.h"

namespace reone {

namespace scene {
class ModelSceneNode;
}

namespace game {

class Area;
struct Character;
struct ContextAction;
class Creature;
class CreatureAttributes;
class Item;
class Game;
class Module;
class Object;
class Projectile;
struct Portrait;
class Trigger;

/** Free Mode: guests level up to the game's cap, independently of the host. */
constexpr int kCoopGuestLevelCap = 50;
constexpr int32_t kCoopGuestCreditsCap = 10000000;

enum class CoopRole {
    None,
    Host,
    Client
};

const char *coopRoleName(CoopRole role);

struct CoopConfig {
    CoopRole role {CoopRole::None};
    // "paired" (Host Co-op) or "free" (dedicated hosts). Story Mode is gone
    // (issue #245); a "story" from an older caller plays Paired Mode.
    std::string mode {"paired"};
    std::string playerName;
    std::string build;        // must match the peer's exactly
    net::Fingerprint k1;
    net::Fingerprint k2;
    int maxClients {1}; // Host Co-op: the host and one guest (Free Mode's dedicated hosts take more)
    // Host options (CO-OP_DESIGN.md)
    bool hostOnlyTransitions {false}; // only the host's exit moves the party
    bool hostOnlyScenes {true};       // only the host's character starts scripted conversations and cutscenes (both modes)
    bool noPause {false};             // "No pause in co-op"
    float pauseCooldown {0.0f};       // seconds between one player's pauses
    float enemyScaling {1.0f};        // strength of the per-player enemy curve; 0 off
    // Guest minigames (swoop races a guest starts, turrets the host hands over)
    bool guestMinigames {true};            // Free Mode: a guest may start a minigame from an NPC's prompt
    int guestRacePrize {100};              // credits a swoop race a guest finishes pays that guest
    bool guestMinigamesAffectStory {false}; // keep the story changes a guest's minigame scripts make (off: undone)
    // Host: every new player waits for the host's Accept / Decline (design,
    // "Handshake" step 4). Off in headless runs unless asked for; a player
    // rejoining with their rejoin token is let back in without asking.
    bool askToJoin {false};
    // Dedicated host (docs/dedicated_host.md): no local player. The host is not
    // a participant in ready checks, and the story driver (the guest longest
    // in the session) makes the choices in conversations and terminals.
    bool dedicated {false};
    // The session password. Host: guests must present it (empty: open).
    // Client: what is sent with the Hello.
    std::string password;
    // Client: where the rejoin token is kept so a restarted game can reclaim
    // its companion (coop_rejoin.json next to reone.cfg), and what names the
    // session it belongs to (the join code, or the host address). Either empty
    // keeps the token in memory only.
    std::filesystem::path rejoinStore;
    std::string sessionKey;
    // Host: snapshots are superseded state, so none is queued to a guest whose
    // send queue already holds more than this many bytes of them (the link's
    // send rate is capped): the next goes once it drains, and is fresh.
    // Reliable messages waiting do not count: snapshots are sent ahead of
    // them (net::ITransport::pendingUnreliableBytes).
    size_t snapshotBacklogBytes {32 * 1024};
    // Host: a delta snapshot is kept to this many bytes, so that it travels
    // in one packet (net::kUnfragmentedMessageBytes, 1032). What would take
    // it over waits a few ticks: the position, facing and animation of
    // objects away from the guest's character, longest-waiting first. The
    // guest's own character, its target, whoever attacks it and everything
    // within snapshotNearMetres always go, and so does every other field
    // (hit points, doors, equipment, a new or removed object). 0: no budget.
    size_t snapshotBudgetBytes {1000};
    float snapshotNearMetres {20.0f};
    // Host: no object's movement waits longer than this many ticks for room
    // in a snapshot (half a second); then it goes, over the budget if need be.
    uint32_t snapshotMaxDeferTicks {15};
    // Host: nor does it wait once the object is further than this from where
    // the guest has it. The guest draws each creature between the states it
    // is sent and takes a step of more than half a metre in a tick for a
    // jump (coopplayback.h, kTeleportMetresPerTick): an object that ran
    // while its movement waited arrived as one such step, and was drawn
    // standing, then somewhere else. With this the step that ends a wait is
    // this much and one tick's movement, so anything that moves faster than
    // this in a tick (a run is 0.18 m) never waits at all: the budget thins
    // out slow movement, turning and animation, and a crowd that runs goes
    // over it.
    float snapshotMaxDeferMetres {0.15f};
    // Host: a guest still loading the module (no state of this visit
    // acknowledged) drops every snapshot it gets; full snapshots travel
    // reliably on lane 1, so retries are held while reliable bytes are still
    // pending/unacked and paced to at most once every loadingSnapshotSeconds.
    // Only a loading guest is paced like this: one that has loaded and lost
    // its delta base is sent a full snapshot at once and deltas again from its ack.
    float loadingSnapshotSeconds {1.0f};
    // Host: an accepted connection that never finishes the Hello handshake
    // within this many seconds is closed so handshake slots stay free.
    float helloTimeoutSeconds {8.0f};
    // Sharing logs with the host (cooplogshare.h). Host: the folder this
    // session's shared logs go in, one subfolder per guest; empty keeps none.
    // Client: the log this game writes (engine.log), streamed to the host
    // while the player's answer to the prompt is yes; empty sends nothing.
    std::filesystem::path logInbox;
    std::filesystem::path logFile;
};

/** How long a saved rejoin token stays good. */
constexpr int64_t kRejoinTokenLifetimeSeconds = 2 * 60 * 60;

/**
 * The client's saved rejoin tokens, one per session and player name. The host
 * keeps the matching table in memory, so a token only works for the host
 * process that issued it; a stranger who reuses the name does not have it.
 * Expired entries are dropped when read. `now` is Unix seconds.
 */
uint64_t loadRejoinToken(const std::filesystem::path &store, const std::string &sessionKey, const std::string &playerName, int64_t now);
void saveRejoinToken(const std::filesystem::path &store, const std::string &sessionKey, const std::string &playerName, uint64_t token, int64_t now);
void forgetRejoinToken(const std::filesystem::path &store, const std::string &sessionKey, const std::string &playerName);

/** What the command line asks for: --host, --join, --coop-mode and friends. */
struct CoopLaunch {
    CoopRole role {CoopRole::None};
    uint16_t port {0};    // host: UDP port to listen on (0 with a join code: P2P only)
    std::string address;  // client: host "ip:port"
    std::string code;     // client: a join code instead of an address
    std::string service;  // the join-code service (--coop-server); a host with one gets a code
    bool relayOnly {false}; // ICE relay candidates only (TURN-forced tests)
    int askToJoin {-1};   // host: -1 follows the display (ask unless headless), 0 never, 1 always
    std::string mode {"paired"}; // Host Co-op, the one mode (issue #245)
    std::string playerName;
    std::filesystem::path gamePath;
    std::filesystem::path k2Path; // empty unless --k2game
    std::filesystem::path executablePath;
    bool hostOnlyTransitions {false};
    bool hostOnlyScenes {true};
    bool noPause {false};
    float pauseCooldown {0.0f};
    float enemyScaling {1.0f};
    // Dedicated host (docs/dedicated_host.md): Free Mode with no local player.
    bool dedicated {false};
    int maxPlayers {7};      // guests a dedicated host takes; its host seat is not a player
    std::string password;    // host: required of guests; client: sent with the Hello
};

/** A join request as the host's Accept/Decline prompt would show it. */
struct CoopJoinRequest {
    uint32_t clientId {0};
    std::string playerName;
    std::string companionTag;
};

/** Returns true to accept. The MVP default accepts everyone. */
using CoopJoinApprover = std::function<bool(const CoopJoinRequest &)>;

/** Opens a new client transport for a reconnect after a drop, or null with error set. */
using CoopTransportFactory = std::function<std::unique_ptr<net::ITransport>(std::string &error)>;

/**
 * A co-op session: Host Co-op (Paired Mode) or a dedicated host's Free Mode
 * (eval/spec/coop_net.md). Story Mode went with issue #245.
 *
 * Host: runs the full single-player simulation untouched. Between ticks it
 * applies the input commands its clients sent, after validating each
 * against that client's creature; after each tick it sends every client a
 * delta snapshot of the replicated state.
 *
 * Client: a thin viewer. It loads the host's module from its own install,
 * runs no scripts and no simulation, binds its copy of each object to the
 * host's id, applies snapshots on its own ticks and interpolates between
 * them through Game::tickAlpha(). Its player sends commands.
 *
 * With no session, Game behaves exactly as single-player.
 */
class TestCoopSession;

class CoopSession {
public:
    CoopSession(Game &game, CoopConfig config, std::unique_ptr<net::ITransport> transport);
    ~CoopSession();

    CoopRole role() const { return _config.role; }
    bool isHost() const { return _config.role == CoopRole::Host; }

    /** Free Mode loot taken by each guest; persisted in the host's saves (CoopLootLedger::kSaveFileName). */
    CoopLootLedger &lootLedger() { return _lootLedger; }
    const CoopLootLedger &lootLedger() const { return _lootLedger; }
    /** Paired Mode, #209: what identifies a guest's character file (FNV-1a 64 of its encoding; never 0). */
    static uint64_t hostPairedGuestFileFingerprint(const net::GuestCharacter &guest);
    /** Paired Mode, #209: the files this campaign pooled, as saved (test hook). */
    const std::set<uint64_t> &pooledGuestFiles() const { return _pooledGuestFiles; }
    std::string serializePartyPreferences() const;
    bool restorePartyPreferences(const std::string &text);
    static constexpr const char *kPartyPreferencesFile = "coop_party.json";
    bool isClient() const { return _config.role == CoopRole::Client; }
    /**
     * Whether the game keeps running frames while its window has no focus
     * (input::FocusTracker::sleepsUnfocused). A host simulates for its
     * guests. A client takes the host's stream off the network only in its
     * frames: asleep, the stream piles up unread until the network library
     * refuses more (1 MB), and the host, without acks, falls back to a full
     * snapshot every loading interval meanwhile (issue #171).
     */
    bool runsUnfocused() const { return isHost() || isClient(); }
    /**
     * Client: the host's movie still plays, as far as this guest knows, and
     * the host is there to end it. Meanwhile this guest shows it: started
     * again if a load here ended it, and, if its own copy ends first, on its
     * last picture rather than the world under the fade the movie froze.
     */
    bool hostMoviePlays() const;
    /**
     * Client: this guest's copy of the host's movie has ended first, and its
     * last picture is held for the host's to end. Times out on its own: the
     * host may go without saying the movie is over (a script's EndGame goes
     * straight to the menu). True when the copy is to be held this frame.
     */
    bool holdFinishedGuestMovie();
    /** Client: the movie on show here is that finished copy, held for the host's. */
    bool guestMovieHeld() const;
    /** Client: the content toggles the host's last ModuleInfo carried (game::ContentToggles bits), if any. */
    std::optional<uint8_t> hostContentToggleBits() const { return _module.contentToggles; }

    // Game hooks

    /** Once per frame: transport events and messages. */
    void pollNetwork(float frameSeconds = 0.0f);
    /** Host, before each simulation tick: apply queued client commands. */
    void beforeTick();
    /**
     * Host, after each simulation tick: slots, then snapshots.
     *
     * \p moreTicksFollow: the frame runs another tick right after this one
     * (it is catching up after a slow frame). This tick's snapshot is then
     * left out: it would reach the guest in the same instant as the next
     * one's, which carries the newer state and the tick it is of. Its events
     * still go, each batch with its own tick.
     */
    void afterTick(bool moreTicksFollow = false);
    /**
     * Host, once the frame has run its ticks (\p ticks of them, 0 on a frame
     * too short for one): sends the snapshot a tick left to a later one that
     * did not run after all (a movie began, a load), and counts the frame.
     */
    void afterTicks(int ticks);
    /** Client, once per frame before the ticks: the movement keys go out as they change. */
    void clientSteerFrame(float frameSeconds);
    /** Client, on each of its own ticks: apply received snapshots. */
    void clientTick(float dt);
    /** Client, per frame: interpolate replicated transforms. */
    void present(float alpha);
    /**
     * Client: where this frame draws a creature of the host's that is played
     * back between the host's states (present), for a camera that follows
     * it. Nothing for one drawn where the object stands.
     */
    std::optional<glm::vec3> presentedPosition(const Object &object) const;
    /** Both: the area's GIT objects exist and no script has run yet. */
    void onModuleStructureLoaded();
    /** Client: a world click turns into a command. True when consumed. */
    bool interceptClick(const std::shared_ptr<Object> &object, bool sound = true);
    /**
     * Client: another player's character (the host's, or another guest's):
     * the host's player this client keeps in its presentation party, and any
     * creature the host names a player over that is not this player's own.
     * Nothing a click or a use does applies to it (the host answers
     * not_supported), so the pointer passes over it and it is offered as no
     * target. False on a host and in single player.
     */
    bool isOtherPlayersCharacter(const Object &object) const;
    /** Host: one of our fire-and-forget rows started (hit sparks); replicated with its target. */
    void onVisualEffectBegin(const std::shared_ptr<VisualEffectPresenter::Request> &request);
    /** Host: upstream's VisualEffect was applied; guests present it with the same code (VfxApply). */
    void onVisualEffectApplied(const std::shared_ptr<CoopVisualApplication> &application);
    /**
     * Host: a visual played once at a point in the area (Area::playVisualAt:
     * a script's ApplyEffectAtLocation, PlayVisualAreaEffect); guests play
     * it with the same code (VfxAt).
     */
    void onVisualEffectAt(int row, const glm::vec3 &position);
    /**
     * Host: \p creature is destroyed (Area::doDestroyObject) dead or downed.
     * When a guest has not yet been sent that state (a script killed and
     * destroyed it in the same frame), the creature stays in the snapshots
     * as it died until every guest has acknowledged one, so the guest's copy
     * falls, and cries, before it goes.
     */
    void onFallenCreatureDestroyed(const Creature &creature);
    /**
     * Host: \p creature is destroyed (Area::doDestroyObject) standing, with no
     * fade and no corpse (DestroyObject's bNoFade), so it leaves no body
     * here. A removal alone tells a guest nothing of the fade, and its copy
     * left a body that stood 8 s and faded over 2 more. When a guest was sent
     * the creature shown, it stays in the snapshots hidden (kFlagVisible
     * clear) until every guest has acknowledged one; a guest drops a copy
     * last shown hidden without a body (clientApplyEntity).
     */
    void onCreatureDestroyedWithoutFade(const Creature &creature);
    /** Host: the destroyed creatures kept in the snapshots as they died or hidden (inspection). */
    size_t hostFallenLingerCount() const { return _hostFallenLingers.size(); }
    /**
     * Client: the visualeffects.2da rows it presents from the host's
     * applications on \p localId and not yet ended (inspection).
     */
    std::vector<uint32_t> clientVisualRows(uint32_t localId) const;
    /** Client: the kept copy under the host's handle shows nothing (a second Speed Knight visual; inspection). */
    bool clientVisualPassedOver(uint32_t handle) const;
    /**
     * The trap and mine triggers the host's party sees (kWorldTraps): on the
     * host those of its current area now, on a guest the host's last list,
     * which it draws (inspection).
     */
    std::vector<net::TrapMarker> visibleTraps() const;
    /** Client: the host's traps it draws a model for (none without a model to draw). */
    int clientTrapModelsDrawn() const;
    /** Host: a projectile left a weapon. */
    void onProjectileFired(const Creature &attacker, const Object &target, bool offhand, bool miss);
    /**
     * Host: a spell's projectile was released (Projectiles::releaseSpell): a
     * thrown grenade, a power's bolt. Guests fly their own copy of it, from
     * \p caster to \p target (none: to \p destination), for \p seconds.
     */
    void onSpellProjectileReleased(const Object &caster, const Object *target, const glm::vec3 &destination, int spell,
                                   int path, float seconds);
    /**
     * Host: \p source hit \p target for \p amount, or missed it
     * (FloatingText::addDamage and addMiss, which every hit and miss the
     * host's screen may float passes through). When a player's side dealt it,
     * guests are told (EventKind::CombatText) and float it themselves: they
     * run no damage, and their copies of the host's vitals name no damager.
     */
    void onCombatText(const Object &target, uint32_t source, int amount, bool miss);
    /**
     * Host: whose side \p creatureId fights on: net::kCombatTextGuestSide for
     * a guest's character or its paired partner, net::kCombatTextHostSide for
     * the host's character and companions, 0 for anything else.
     */
    uint8_t hostCombatSide(uint32_t creatureId) const;
    /**
     * Host: \p creatureId is on the other player's side as this screen sees
     * it, so what it deals floats in that side's colour. A guest's screen
     * takes this from the host's events (clientApplyEvent): false there.
     */
    bool isOtherPlayerSide(uint32_t creatureId) const;
    /**
     * Host: a conversation is starting (Game::startDialog). Right after a module load, while a
     * guest is still loading that module, it waits (true: not started now) until every guest
     * has its first state or kConversationHoldSeconds pass, so nobody misses its first line.
     */
    bool holdConversation(const std::shared_ptr<Object> &owner, const std::string &resRef, const GlobalFade::DialogTicket &admission);
    /** Host: a conversation waits for guests to load (statusJson "heldConversation"). */
    bool conversationHeld() const { return _heldConversation.active; }
    /** Host: a module's opening conversation is under way but not started (its speaker walks up); it will be held. */
    bool openingConversationPending() const;
    /**
     * Host: a movie playing as a module opens (K1's crawl before end_m01aa) keeps
     * the module's opening window open, so the conversation after it is still held.
     */
    void hostKeepOpeningThroughMovie();
    /**
     * Host (R): a movie that starts while another holds the ticks (the next
     * of back-to-back transition movies) goes to the guests at once; no tick
     * would carry it.
     */
    void hostSendMovieChange();
    /** Host: a movie started; clients play the same one from their install. */
    void onMovieStarted(const std::string &name);
    /**
     * Host: a script jumped actor (JumpToLocation, JumpToObject and their
     * Action forms) from `from` to its new position. In Free Mode, a jump of
     * the host's leader in a shared scene takes the guests in the area along
     * (docs/guest_scenes.md).
     */
    void onScriptedJump(const Object &actor, const glm::vec3 &from, const glm::vec3 &to);
    /** Host: guests moved by scene jumps, and guests pulled out of sealed spots, this session. */
    uint64_t guestSceneJumps() const { return _guestSceneJumps; }
    uint64_t guestsPulledAlong() const { return _guestsPulledAlong; }
    /** Client: reputation tables received from the host and applied. */
    uint64_t reputationTablesApplied() const { return _reputationTablesApplied; }
    /** Client: host journals that changed this client's quest list. */
    uint64_t journalsApplied() const { return _journalsApplied; }
    /** Client: lines of the host's message log added to this client's lists. */
    uint64_t messageLinesApplied() const { return _messageLinesApplied; }

    /**
     * The pause key (design, "Pause"): any player pauses for everyone and any
     * player resumes. A client asks the host. True when co-op handled it.
     */
    bool handlePauseKey();

    /**
     * Host: a player-initiated area exit (a transition trigger the leader
     * walked into, a transition door clicked). With clients present it
     * starts or joins the ready check instead, and returns true; the party
     * moves when the check passes. False: go ahead as single-player does.
     */
    bool interceptTransition(const std::string &module, const std::string &entry, uint32_t clickTrigger, uint32_t triggerer);

    /** Host: damage an enemy deals, scaled for the number of players. */
    int scaleEnemyDamage(const Object *attacker, const Object &target, int amount) const;

    /** Client: the container screen's buttons. True when the client handled them. */
    bool clientContainerTakeAll();
    bool clientContainerClose();
    bool clientContainerView() const { return isClient() && _clientViewing != 0; }
    /** A guest's empty local inventory is not evidence of an empty container. */
    bool clientContainerKnownEmpty(uint32_t localId) const;

    void setJoinApprover(CoopJoinApprover approver) { _approver = std::move(approver); }

    /** Client: how to reach the host again after a drop (the AI keeps the companion meanwhile). */
    void setReconnect(CoopTransportFactory factory) { _reconnect = std::move(factory); }

    /** Party wipe: host, the party is down and not yet reloaded; client, the host is choosing. */
    bool partyDefeated() const { return isHost() ? _hostDefeated : _defeatShown; }

    /** Client test seam: close the connection with no Bye, as a lost network would. */
    void simulateDrop();

    /** Host: answer a pending join request (the Accept / Decline prompt, the Co-op screen, or the harness). */
    bool answerJoin(uint32_t clientId, bool accept);
    /**
     * Host: bring a player's character (its own in paired co-op, the
     * companion it controls in Three-Player) back beside the host's leader,
     * as a join places it. Refused with a reason in \p why during combat, a
     * conversation or cutscene, a movie, an area transition, within the
     * cooldown, or with no free walkable spot beside the leader.
     */
    bool regroup(uint32_t clientId, std::string &why);
    /** Client: ask the host to bring this player's character back beside its leader (Command Regroup). */
    uint32_t clientRegroup();
    /** A regroup is refused for this long after the last one of the same player. */
    static constexpr float kRegroupCooldownSeconds = 5.0f;

    /** Host: the join requests waiting for an answer, oldest first (the Co-op screen's Accept / Decline). */
    std::vector<uint32_t> pendingJoins() const;

    /**
     * Client: welcomed, and the host has sent no module yet: it is still in
     * its menus (the lobby). The first module it starts or loads brings this
     * player in as a normal join.
     */
    bool clientInLobby() const;
    /**
     * Client: the host's first state of this module visit has been applied:
     * its objects are bound or built. Until then the loading screen stays up
     * (Game::updateCoopArrivalHold).
     */
    bool clientFirstStateApplied() const { return _applied && _firstStateSettled; }
    /** Client: the host's last word on this player's join request (JoinStatus); empty before it said any. */
    std::optional<net::JoinAnswer> joinAnswer() const { return _joinAnswer; }

    // Join codes and the Co-op screens

    /** The transport's join-code state; online false for a direct ip:port session. */
    net::OnlineStatus onlineStatus() const;
    /** Client of a multi-route invite: the routes being tried, or the one that connected (issue #49). */
    std::string connectionRoutes() const;
    /** Host: a new join code; the old one stops working. */
    void reissueCode();

    /** Client: where joining stands, for the Connecting... screen. */
    enum class JoinProgress {
        Connecting,   // resolving the code, opening the connection, handshaking
        Waiting,      // welcomed; waiting for the host to accept or a companion to free up
        Joined,       // playing
        Reconnecting, // the connection dropped; trying to get back in
        Failed        // for good: failureMessage() says why
    };
    JoinProgress joinProgress() const;
    /** Client: the host said goodbye (it quit or stopped hosting); there is nothing to reconnect to. */
    bool hostEnded() const { return _hostEnded; }

    /** Host: the connected players, for the Co-op screen. */
    struct PlayerSummary {
        uint32_t clientId {0};
        std::string name;
        std::string companion; // tag of the companion they control; empty while waiting
        bool waiting {false};  // waiting for the host's Accept / Decline
        bool accepted {false}; // let in: the host accepted them, or asks nobody
        CoopGuestStage stage {CoopGuestStage::Connected}; // where the join stands (issue #168)
    };
    std::vector<PlayerSummary> players() const;
    /** Host: the module guests load, for "loading <module>"; empty in the menus. */
    std::string hostModuleName() const;
    /** Host: one line per guest still on its way into the game, for the host's screen. */
    std::vector<std::string> hostJoiningLines() const;

    /** Client: where this player's own join stands, for the line on its screen. */
    CoopClientStage clientStage() const;
    /** The last notice shown and how long ago, so a screen without the HUD's bubble can show it too. */
    const std::string &lastNotice() const { return _lastNotice; }
    double lastNoticeSeconds() const;

    // Dedicated host (coopdedicated.cpp)

    bool dedicated() const { return _config.dedicated; }
    /** Host: remove a player (the admin interface). False when no such client. */
    bool kick(uint32_t clientId);
    /** Host, dedicated: the client who makes story choices (see StoryDriverTracker); 0 for none. */
    uint32_t storyDriver() const { return _storyDrivers.driver(); }
    /** A sentence for the player: bad code, version mismatch, files mismatch naming the file, host full, timed out... */
    std::string failureMessage() const;

    /**
     * Host: a connected client controls this creature, so the party AI must
     * leave it alone (no follow, no combat orders). False once the client
     * drops: the AI takes the companion over until the player rejoins.
     */
    bool isPlayerControlled(uint32_t creatureId) const;

    /**
     * Host: shows a notice to the player whose client controls this creature
     * (a guest's door that would not open, say). False when no client does:
     * the host's own creatures tell the host's screen as before.
     */
    bool tellController(uint32_t creatureId, net::NoticeKind kind, const std::string &text);

    /** Host: a player's stand-in (design item 12): outside the party, driven by its player. */
    bool isStandIn(uint32_t creatureId) const;

    /** Host: every connected player's character (a slot's companion, a stand-in, a Free Mode guest), host ids. */
    std::vector<uint32_t> playerCreatureIds() const;

    /**
     * The map's return button pressed and confirmed (KotOR). A client asks the
     * host (Command ReturnTrip); a host with guests starts the trip's ready
     * check, as an exit does. False when the trip should simply run here (single
     * player in effect, or the host option "Host-only transitions").
     */
    bool requestReturnTrip();
    /** Return trips the host has started after a ready check, this session. */
    uint32_t returnTripsStarted() const { return _returnTripsStarted; }

    /**
     * Host: an easter-egg stage prop (easteregg.h) goes out to guests as an
     * ownerless stand-in whose template field names its row. Forget it when
     * it is removed: the guest drops its replica with the host's object.
     */
    void hostRegisterStageProp(uint32_t creatureId, const std::string &templ);
    void hostForgetStageProp(uint32_t creatureId);

    /**
     * Host: a module snapshot (a save, or leaving the module) is about to be
     * taken, and has been. In between, stand-ins are gone and scaled enemies
     * carry their base hit points, so neither reaches the saved state.
     */
    void beginModuleSnapshot();
    void endModuleSnapshot();

    // Co-op completeness (coopinventory.cpp)

    /** Host: a one-line bark on the host's HUD; clients show it too. */
    void onBark(const std::string &text, float duration);
    // Text chat and pings (coopchatsession.cpp). The host validates and relays; a client shows what it is sent.

    /** Say a line to everyone, or to the team (Free Mode). The host's own line and a client's request. False: not connected or nothing to send. */
    bool chatSay(const std::string &text, net::ChatChannel channel = net::ChatChannel::All);
    /** Mark a point, or an object (a local object id on a client; the host then uses the object's own position), for everyone to see. */
    bool pingAt(const glm::vec3 &point, uint32_t objectId = 0);
    /** Host: stop or allow a player (by name) to chat and ping. */
    bool chatMute(const std::string &name, bool muted);
    ChatLog &chatLog() { return _chatLog; }
    PingBoard &pingBoard() { return _pingBoard; }
    CoopChatPolicy &chatPolicy() { return _chatPolicy; }
    /** Seconds on the clock the chat log and ping board run on. */
    double chatNow() const;

    /** Host: hand a story terminal or console to a player, or take it back ("Hand over terminal"). */
    bool handOver(uint32_t clientId, uint32_t objectId, bool on);

    // Minigames (swoop races, turrets). The host simulates; a guest who owns the running
    // minigame steers it with MiniGameControl messages.

    /** Host: give the running minigame (a turret, usually) to a guest, or take it back with on false. */
    bool handMiniGame(uint32_t clientId, bool on);
    bool waitForGunner();
    /** Host: the game started / ended a minigame; the session decides who drives it and what its end means. */
    void onMiniGameStarted(MinigameType type, const std::string &module);
    void onMiniGameEnded(const MinigameSession &session);
    /** Host: a guest drives the running minigame, so the host's own keys are ignored. */
    bool miniGameRemoteOwned() const { return isHost() && _miniGame.remoteOwned(); }
    /** Host: once per minigame tick, before the simulation reads its input. */
    void applyMiniGameInput(MinigameInput &input);
    const CoopMiniGame &miniGame() const { return _miniGame; }
    /** Client: the newest state of the running minigame the host sent (active false once it ended). */
    const net::MiniGameState &miniGameState() const { return _miniGameState; }
    /** Client: send the owner's input; false unless this player drives the running minigame. */
    bool clientSendMiniGameControl(net::MiniGameControl control);
    bool clientQuitMiniGame();
    /** Client: the host's states, for drawing the running minigame. */
    MiniGameReplay &miniGameReplay() { return _miniGameReplay; }
    /** Client: the result line drawn over a minigame that has just ended, while it is held on screen. */
    const std::string &clientMiniGameBanner() const {
        static const std::string none;
        return isClient() && _miniGameResultHold > 0.0f ? _miniGameResult : none;
    }
    /** Client: this player drives the running minigame. */
    bool clientOwnsMiniGame() const;
    /**
     * Client, once a tick: the owner's local input goes to the host as MiniGameControl (one-shot
     * aim deltas are then spent); nothing is sent for a minigame this player only watches.
     */
    void clientMiniGameInput(MinigameInput &input, glm::vec2 rateStep = glm::vec2(0.0f));
    /** Host: a sound the running minigame played; it goes out with the next state. */
    void onMiniGameSound(const std::string &resRef);
    /** Client: the host's minigame sounds received since the last call. */
    std::vector<std::string> takeMiniGameSounds();
    /** Client: the owner's turret aim drawn ahead of the sampled state by the aim not yet used on the host. */
    void clientPredictMiniGame(net::MiniGameState &sample);
    /** Host: the running minigame's scripts animated an actor; it goes out with the next state. */
    void onMiniGameAnimation(size_t actor, const std::string &name, uint8_t flags);
    /** Client: the host's animations received since the last call, in order. */
    std::vector<net::MiniGameAnimation> takeMiniGameAnimations();
    /** The co-op side of the running minigame, for the harness (coopmg). */
    boost::json::object miniGameJson() const;

    /** Client: the action bar used an item from the shared inventory. True when co-op handled it. */
    bool clientUseItem(const std::shared_ptr<Item> &localItem, uint32_t targetHostId);
    /** Client: the equipment screen put an item in a slot of the companion (null clears it). */
    bool clientEquip(const std::shared_ptr<Item> &localItem, int slot);
    /** Client: the host's sheet allows a level-up now (a level is due, within the host's level). */
    bool clientMayLevelUp() const;
    /** Client: the level-up screens finished: the host checks and applies the choices. */
    bool clientLevelUp(const CreatureAttributes &before, const CreatureAttributes &after, int clazz);
    /** Client: the host id of a local copy of a shared inventory item, 0 for none. */
    uint32_t clientHostItemId(uint32_t localItemId) const;
    /** The host id of an item the controlled creature wears on an arm or the belt (0 when it is not worn there). */
    uint32_t clientWornHostItemId(const Item &localItem) const;

    // Free Mode (coopfree.cpp)

    const std::string &pauseOwner() const { return isClient() ? _world.pausedBy : _pausedBy; }
    bool hasReadyPrompt() const;
    bool pairedMode() const { return _config.mode == "paired"; }
    /**
     * Host, Paired Mode: a creature's good/evil changed. The guests make no
     * dialogue choices, so each guest's character follows the host's
     * protagonist; anything else changes nothing.
     */
    void hostAlignmentChanged(const Creature &creature);
    // HUD only. A guest's presentation party omits the host's companion.
    std::vector<std::shared_ptr<Creature>> pairedRemoteTeam() const;
    int pairedGuestNpc() const { return _pairedGuestNpc; }
    bool isPairedGuestCompanion(uint32_t creatureId) const;
    std::shared_ptr<Creature> pairedGuestMain() const;
    /**
     * Host, Paired Mode: the holder of the party's shared inventory (the host's player character)
     * when this creature is a guest's own character or the companion a guest plays, else null.
     * Paired guests draw on the party's one inventory and credits, as companions do in
     * single-player KotOR.
     */
    std::shared_ptr<Creature> pairedGuestInventoryOwner(uint32_t creatureId) const;
    void removePairedGuests();
    /**
     * Host, as the game leaves its module (before the old module's objects go):
     * records each guest's character as it is now, so the next module builds it
     * with the same Force points, down state and effects. \p carryOver is false
     * for a save load, which starts the guests' characters from their records.
     */
    void beforeModuleChange(bool carryOver);
    bool usesGuestCharacters() const { return freeMode() || pairedMode(); }
    /**
     * Each guest keeps its own bag and credits (Free Mode only). Story Mode and Paired Mode
     * share the party's inventory and credits.
     */
    bool guestsOwnInventories() const { return freeMode(); }
    void requestCompanionSwitch();
    std::shared_ptr<Creature> pairedFollowLeader(uint32_t creatureId) const;

    bool freeMode() const { return _config.mode == "free"; }
    /** Host: a container screen opened on the host (Free Mode keeps a copy of what it held for the guests). */
    void onContainerOpened(const Object &container);
    /** The guests the HUD lists (Free Mode): the host sees all, a guest the others. */
    std::vector<net::GuestRosterEntry> guestList() const;
    /** Client: answer the store or minigame prompt the host offered. */
    bool clientAnswerOffer(bool yes);
    /** Client: its own Pazaak game (a prompt's) ended; the credits won or lost go to the host. */
    void clientPazaakFinished(bool won, int wager);
    /** Host: the creature a handed-over terminal session speaks as (GetPCSpeaker), 0 for the host's own. */
    uint32_t pcSpeaker() const { return _pcSpeaker; }
    /** Client: a reply row in the host's terminal session this player operates. True when co-op handled it. */
    bool clientPickReply(int row);
    /** Harness: show the prompts (Accept / Decline, store) in a headless run, for screenshots. */
    void setForcePrompts(bool force) { _forcePrompts = force; }
    /** Client: the target menu's action on the selected object, as a command. True when co-op handled it. */
    bool clientContextAction(const ContextAction &action, const std::shared_ptr<Object> &target);
    /**
     * Host: the object a door or trigger script sees as the one entering or
     * opening. A player-controlled creature (a companion, stand-in or guest)
     * counts as the PC, as the party leader does in KotOR 2, so scripts that
     * test GetFirstPC fire for it. A script that names the creature's tag
     * (GetTag(GetEnteringObject()) == "t3m4") sees the creature itself.
     */
    uint32_t scriptActor(uint32_t objectId, const std::string &script = std::string()) const;
    /**
     * Host, option hostOnlyScenes: a player's creature (not the host's own) entering or
     * clicking a trigger whose script starts a conversation or a cutscene does not run it;
     * the scene starts when the host's character arrives.
     */
    bool hostHoldsScene(uint32_t objectId, const std::string &script) const;
    /**
     * Host, Paired Mode, option hostOnlyScenes: the guest's own character walked into a
     * trigger whose enter script changes the story (coopScriptChangesStory). The script
     * does not run for it; it runs when the host's character arrives
     * (coopcontrol::storyTriggerWaitsForHost).
     */
    bool hostHoldsStoryTrigger(uint32_t objectId, const std::string &script) const;
    /**
     * Host: a player's creature (a guest's companion or stand-in, never the host's own)
     * walked into a trigger whose enter script takes the party to another module (the
     * Ebon Hawk's ramp). It goes as any guest exit does: the script waits for a ready
     * check, which runs it when it passes. True when the trigger must not run it now.
     */
    bool hostHoldsScriptedExit(const Trigger &trigger, uint32_t enteredId);
    /** Client: the host says this local creature is in combat. */
    bool clientInCombat(uint32_t localId) const;
    /** The host's combat queue for a creature this client sees (net::QueueEntry slots), empty when none. */
    std::vector<net::QueueEntry> clientQueue(uint32_t localId) const;
    /**
     * Client: the action queue to draw for a creature. The host's queue as the
     * picture has it, and, for this player's own creature, the orders it gave
     * that the host has not listed yet (pending; coopcommandfeedback.h).
     */
    std::vector<CoopShownQueueEntry> clientShownQueue(uint32_t localId) const;
    /**
     * Client, per frame: commands the host has not answered. Says once when
     * the host is slow to answer and when a command is given up.
     */
    void clientCommandFrame(float frameSeconds);
    /**
     * Client: did the last input handed to the session (interceptClick,
     * clientContextAction, submitCommand) go to the host, or count as a press
     * already on its way? False for one that was dropped, which said why.
     */
    bool clientInputTaken() const { return _inputTaken; }
    /** Client: the commands on their way to the host (diagnostics and tests). */
    const CoopCommandFeedback &commandFeedback() const { return _commandFeedback; }
    /** Host test seam: a guest's credits. */
    bool setGuestCredits(uint32_t clientId, int credits);
    /** Host: every XP award the party gets goes to each guest too (design, "XP: mirrors the host"). */
    void onPartyXP(int amount);
    /** Client: the character this player brings (made with character generation, or loaded). Saved locally and sent. */
    void clientSetGuest(const net::GuestCharacter &guest);
    /**
     * Client, character generation accepted: this player's new character. The
     * saved one it replaces is kept beside it (guestPath() + ".previous").
     */
    void clientSetNewGuest(const net::GuestCharacter &guest);
    /** Client: a guest character is needed and none is loaded yet. */
    bool clientNeedsGuest() const { return isClient() && usesGuestCharacters() && !_guestSent; }
    /**
     * Client, paired: a saved character exists and this player has not said
     * yet whether to continue with it or create a new one for this game.
     */
    bool clientGuestChoicePending() const { return isClient() && !_guestSent && _savedGuest.has_value(); }
    /**
     * Client: character generation is open making this game's character
     * (a first join, or "Create a new character"). A reconnect meanwhile
     * neither sends the saved character nor offers the choice again (#175).
     */
    bool clientCreatingGuest() const;
    /** Client: answer that choice (the prompt's buttons, the harness). False when there is none. */
    bool clientChooseGuest(bool newCharacter);
    /**
     * Client: character generation for the guest was cancelled. With a saved
     * character, the choice comes back; true when co-op handled the cancel.
     */
    bool clientCancelGuestCreation();
    /** Client: the store screen's buttons for a guest's store. True when co-op handled them. */
    bool clientStoreBuy(uint32_t localItemId);
    bool clientStoreSell(uint32_t localItemId);
    bool clientStoreClosed();
    bool clientStoreOpen() const { return isClient() && _storeView.store != 0 && _storeView.open; }
    /** Client: the workbench or lab screen's buttons for a guest's bench. True when a request went out. */
    bool clientBenchOpen() const { return isClient() && _benchView.bench != 0 && _benchView.open; }
    const net::BenchView &benchView() const { return _benchView; }
    bool clientBenchUpgrade(uint32_t itemId, uint32_t partId);
    bool clientBenchRemove(uint32_t itemId, int slotIndex);
    bool clientBenchCraft(const std::string &resref, int material);
    bool clientBenchBreak(uint32_t itemId);
    bool clientBenchClose();
    /** Client: the bench screen's model (the view, its stand-in items, the last rejection). */
    GuestBenchScreen &benchScreen() { return _benchScreen; }
    /** Client: the local holder of the bench's stand-in items, or null. */
    std::shared_ptr<Object> benchHolder() const;
    /** Client: send one of the bench screen's requests. False when no bench is open. */
    bool clientBenchRequest(const BenchRequest &request);
    /**
     * Host, Story and Paired Mode: a guest's character has this item equipped now, so the host's own
     * bench leaves it alone (wearer: that player's name). Free Mode benches never share items.
     */
    bool hostItemWornByGuest(uint32_t itemId, std::string &wearer) const;
    /** Where this player's guest character file lives. */
    std::filesystem::path guestPath() const;

    /**
     * Carry out the area's pending object removals now. Area::update does it
     * on the host; a client never updates its area, so it flushes them.
     */
    static void flushDestroyedObjects(Area &area);
    /**
     * What Area::update does for a viewer, once per client tick: the pending
     * removals, the rooms and objects shown, what the pointer can select, and
     * what a removal leaves behind. The body of a creature the host destroyed
     * where it stood fades out as on the host, and spent effect models go.
     * Nothing that simulates.
     */
    static void presentAreaForViewer(Area &area, float dt);

    // Client input

    /** Send a command for the controlled creature. Returns its sequence number. */
    uint32_t submitCommand(net::Command command, std::optional<net::QueueEntry> shownAs = std::nullopt);
    uint32_t controlledHostId() const {
        return _slot.status == net::SlotStatus::Assigned || _slot.status == net::SlotStatus::Guest
                   ? _slot.creatureId
                   : 0;
    }
    /** Client: a host id from a host id or a tag of a replicated object. */
    uint32_t resolveHostId(const std::string &idOrTag) const;
    std::shared_ptr<Object> localObjectForHost(uint32_t hostId) const;

    // Harness

    /** A character the map marks beyond the local party (p2_ui.md). */
    struct MapMarker {
        std::shared_ptr<Object> object;
        bool player {false}; // a player's character; else a party member
        uint8_t colour {0};  // the player's chat colour index (players only)
    };
    /**
     * Host: the characters connected clients control. Client: the host's
     * party and the players' characters, less the one this client controls.
     */
    std::vector<MapMarker> mapMarkers() const;

    /** A creature a player plays, for name tags and the HUD portraits of guest characters. */
    struct Presence {
        std::shared_ptr<Object> object;
        std::string name;
        uint8_t colour {0};    // the player's chat colour index
        bool own {false};      // the creature this screen's player controls
        bool outsideParty {false}; // absent from this screen's party portraits
    };
    /** Every player's character in the loaded area, on this screen's own objects. */
    std::vector<Presence> presences() const;
    /** Fill a creature's look for the wire: the player (if any), and a stand-in's whole look. */
    void hostFillLook(const Creature &creature, net::EntityLook &look) const;

    /**
     * What the harness, the screens and the recorder show. includeRoute asks
     * the transport for each connection's route, a detailed status that takes
     * the network stack's own lock and formats a long string: the recorder
     * writes no route, so it asks for none (once a second).
     */
    boost::json::object statusJson(bool includeRoute = true) const;
    /** Client: every replicated object as its host state and local binding. */
    boost::json::object dumpJson() const;
    /** Last command result the host sent for a sequence number. */
    const net::CommandResult *commandResult(uint32_t seq) const;

    /** Answer the running ready check (host or client). False when none runs. */
    bool answerReady(bool ready);
    /** Host: move the party now. */
    bool forceTransition();
    /** Client: a session request (Ready, Pause, TakeItem, CloseContainer, PickSlot). */
    uint32_t submitRequest(net::CommandType type, uint32_t target, int32_t param, const std::string &item = std::string());
    /** Client: host id of the local copy of an item in the open container. */
    uint32_t hostItemId(uint32_t localItemId) const;

private:
    struct HostClient {
        net::ConnectionId connection {0};
        uint32_t clientId {0};
        std::string name;
        std::string address;
        std::chrono::steady_clock::time_point connectedAt;
        bool welcomed {false};
        bool slotRequested {false};
        bool slotAnswered {false};
        net::SlotAssign slot;
        // Paired Mode: the companion the guest was last told is their partner
        // (-1: none yet). A forced party change that hands the guest another
        // companion tells them so once.
        int partnerNoticeNpc {-1};
        bool playingCompanion {false};
        uint32_t moduleGeneration {0};
        uint32_t loadedGeneration {0}; // the module visit this client acknowledged a state of: it has loaded it
        CoopRateLimiter limiter;
        std::deque<net::Command> pending;
        uint32_t violations {0};
        bool sawCommand {false};
        uint32_t lastCommandSeq {0}; // commands arrive in order, so a seq at or below this is a replay
        uint64_t commandsAccepted {0};
        uint64_t commandsRejected {0};
        std::map<uint8_t, uint64_t> rejectCounts;
        uint64_t snapshotsSent {0};
        uint64_t snapshotBytes {0};
        uint64_t maxSnapshotBytes {0};
        uint64_t fullSnapshotBytes {0};
        // Pacing (statusJson "pacing"): how the snapshots sent fit the packet.
        uint64_t lastSnapshotBytes {0};
        uint64_t snapshotPackets {0};      // packets all snapshots took (net::packetsForMessage)
        uint64_t maxSnapshotPackets {0};
        uint64_t multiPacketSnapshots {0}; // snapshots that took more than one
        uint64_t deltaSnapshots {0};
        uint64_t deltaSnapshotBytes {0};
        uint64_t maxDeltaSnapshotBytes {0};
        uint64_t overBudgetSnapshots {0};  // deltas over the byte budget (what had to go did not fit)
        uint64_t movesDeferred {0};        // times an object's movement waited for the next snapshot
        uint64_t movesForced {0};          // times one went over the budget, having waited its longest
        uint32_t maxDeferTicks {0};        // the longest any waited
        double buildMsTotal {0.0};         // host time building and encoding its snapshots
        double buildMsMax {0.0};
        double simToSendMsTotal {0.0};     // from the end of a tick's simulation to its snapshot handed to the transport
        double simToSendMsMax {0.0};
        double simToSendMsLast {0.0};
        uint32_t viewing {0}; // container this client has open
        std::vector<net::ContainerItem> viewSent;
        uint32_t insideExit {0}; // transition trigger the client's creature stands in
        uint32_t readySent {0};  // ready check id + state last sent
        net::ReadyState readyStateSent {net::ReadyState::Idle};
        uint16_t readySecondsSent {0};
        // N3: the last snapshot the client acknowledged (the delta base,
        // always the front while ackedTick is set, and kept however long
        // nothing newer is acknowledged) and the newest sent since, each as
        // the client will hold it once decoded.
        struct Sent {
            using State = std::shared_ptr<const net::EntityState>;
            uint32_t tick {0};
            // By id, in order. A state is shared with the entries before and
            // after it for as long as nothing of the object is sent anew, so
            // an entry costs a pointer per object, not a copy of the area,
            // and two entries holding the same pointer differ in nothing.
            std::vector<std::pair<uint32_t, State>> entities;
            net::WorldState world;
            net::OwnSteerAck own; // this client's own steering at that tick

            const State *shared(uint32_t id) const {
                auto it = std::lower_bound(entities.begin(), entities.end(), id,
                                           [](const auto &entry, uint32_t value) { return entry.first < value; });
                return it != entities.end() && it->first == id ? &it->second : nullptr;
            }
            const net::EntityState *find(uint32_t id) const {
                auto state = shared(id);
                return state ? state->get() : nullptr;
            }
        };
        std::deque<Sent> history;
        // Objects whose movement waits for room in a snapshot (the byte
        // budget), and the tick each has waited since.
        std::map<uint32_t, uint32_t> deferredSince;
        uint32_t ackedTick {0};
        // The client acknowledged a state newer than the base that the
        // history no longer holds, and nothing usable since: it may be
        // telling us the base is gone on its side. The next snapshot is full.
        bool baseDoubt {false};
        uint32_t lastFullTick {0}; // tick of the last full snapshot sent
        uint64_t keyframes {0};    // full snapshots sent after it had loaded (its base was lost)
        std::map<uint32_t, uint8_t> animSerials;
        std::chrono::steady_clock::time_point lastSnapshotSent;
        uint64_t acks {0};
        uint64_t resends {0};
        // Send queue (statusJson "sendQueue", the "netq" log line): what was
        // sent by message type, in all and since the last netq line.
        struct TypeTally {
            uint64_t bytes {0};
            uint64_t messages {0};
        };
        std::map<uint8_t, TypeTally> sentByType;
        std::map<uint8_t, TypeTally> sentSinceLog;
        size_t pendingBytes {0};    // queued to this client, not yet on the wire (the last afterTick)
        size_t maxPendingBytes {0}; // the most ever queued
        bool queueLogged {false};   // the last netq line showed a backlog: the next shows its drain
        uint64_t sendsRefused {0};  // messages the transport would not queue (its buffer was full)
        uint64_t snapshotsHeld {0}; // ticks whose snapshot was not sent: the queue was backed up, or the client was loading
        uint64_t rejoinToken {0};
        // Paired: a fingerprint of the character file this guest brought
        // (hostPairedGuestFileFingerprint), until its bag is pooled or refused.
        uint64_t bagFingerprint {0};
        bool trusted {false};  // came back with the token of a join the host approved: no prompt
        bool replaced {false}; // dropped because the same player reconnected: its token stays
        bool approved {false}; // the host let this player in (see hostMarkApproved)
        float regroupAt {-1.0e9f}; // host time of this player's last regroup (the cooldown)
        uint64_t requestOrder {0}; // when its join request's message arrived (slot request, Free Mode character)
        enum class Approval {
            None,
            Pending,
            Accepted,
            Declined
        };
        Approval approval {Approval::None};
        std::string approvalTag;  // the companion the prompt names
        std::string approvalName; // and its display name
        // Where this player's character (stand-in or guest) stood when it last went away for
        // a scene or a save in this module visit, and where the leader stood then: it comes
        // back there while that spot still joins the leader (docs/guest_scenes.md).
        struct AwaySpot {
            bool valid {false};
            glm::vec3 position {0.0f};
            float facing {0.0f};
            glm::vec3 leader {0.0f};
        };
        AwaySpot away;
        net::SlotAssign slotSent; // the slot as this client was last told it
        bool slotSentValid {false};
        // Completeness: the inventory and sheet this client was last sent,
        // and the story terminals the host handed it.
        std::vector<uint8_t> inventorySent;
        std::vector<uint8_t> sheetSent;
        uint32_t sheetCreatureSent {0};
        int sheetLevelSent {-1};
        int sheetXpSent {-1};
        size_t sheetEquipCountSent {0};
        int sheetHostLevelSent {-1};
        uint32_t guestInventoryOwnerSent {0};
        size_t guestItemCountSent {0};
        int32_t guestCreditsSent {0};
        std::set<uint32_t> handedOver;
        // Free Mode: the guest's own character, its creature in this module
        // (0 while away), the store it trades with, and what it was last sent.
        bool guestReceived {false};
        uint32_t guestId {0};
        uint32_t storeOpen {0};
        std::vector<uint8_t> storeSent;
        // The workbench or lab this player has open (either mode), and what it was last sent.
        uint32_t benchOpen {0};
        net::BenchKind benchKind {net::BenchKind::Workbench};
        std::vector<uint8_t> benchSent;
        uint64_t miniGameIgnored {0}; // minigame inputs from this player that nobody was listening for
        std::vector<uint8_t> guestSent;
        uint64_t guestSyncTick {0};
        // What the guest's character was when last seen, beyond what its
        // record (net::GuestCharacter) keeps: its current Force points, whether
        // it was down, and its effects (a disease, a poison, a stim, a long
        // buff). The host's own party crosses a module change as it is; the
        // guest's character is built again from its record in the next one,
        // and takes these back (hostSpawnGuest). Kept on the host only, for
        // this session: a host's save load clears it.
        struct GuestCarry {
            bool valid {false};
            int currentForce {0};
            bool down {false};
            std::vector<EffectInstance> effects;
        };
        GuestCarry carry;
        bool levelFloorChecked {false};
        net::Offer offer;          // the prompt this guest has open, or answered with yes (Pazaak)
        bool pazaakPlaying {false};
        uint32_t terminalControl {0}; // the handed-over terminal whose session this guest runs now
        // Paired Mode: the guest's character stays in the world through a host
        // conversation or cutscene, held still and taking no orders (#172).
        bool heldForScene {false};
        // What the hold took away, given back when it ends: the character is
        // not commandable and its auto-combat is off while held, so neither
        // the host's combat AI nor the round script gives it new orders.
        bool sceneHoldCommandable {true};
        bool sceneHoldAutoCombat {false};
        bool hiddenForScene {false}; // Paired Mode: left out of the host's cinematic scene (item 8)
        uint64_t terminalStartTick {0};
        std::vector<uint8_t> reputationSent; // the reputation table this client was last sent
        std::vector<uint8_t> mapSent;        // the shared-map message this client was last sent
        std::vector<uint8_t> journalSent;    // the journal this client was last sent (coopjournal.cpp)
        // The host's message log as this client was last sent it: how many
        // lines each list had been written, and how many times the lists had
        // been emptied. Nothing sent yet: the next message is the whole log.
        bool messagesStarted {false};
        uint64_t messageEntriesSent {0};
        uint64_t messageDialogSent {0};
        uint64_t messageClearsSent {0};
        // Direct steering (net::Steer): the movement keys as last received,
        // applied each tick until a stop or until they stop coming.
        net::Steer steer;
        bool steerSeen {false};
        uint64_t steerTick {0};     // host tick the last moving update arrived
        bool steerApplied {false};  // the creature moved under steering last tick
        CoopRateLimiter steerLimiter;
        uint64_t steersReceived {0};
        uint64_t steersDropped {0};  // stale or for a creature that is not theirs
        uint64_t steersStale {0};
        uint64_t steersRateLimited {0}; // arrived over the rate (a burst after a stall): counted, the newest still wins
        uint64_t steersForeign {0};
        uint64_t steersEarly {0}; // keepalives dropped ahead of the reliable steer before them
        cooppredict::SteerOrder steerOrder; // for the connection: kept through slot and module changes
        std::map<std::string, uint64_t> steerRefused; // ticks a steer could not move the creature, by reason
        uint64_t steerTicks {0};     // ticks a creature moved under steering
        uint64_t steerTurned {0};    // of those, ticks something in the way turned its step (driveLeader slid it)
        uint64_t steerStayed {0};    // of those, ticks it did not move at all
        int steerStayRun {0};        // ticks in a row it did not move (stuck where it was put)
        uint64_t steerUnstuck {0};   // times it was moved to a free spot because it could not step
        // Protocol 28: the inputs stepped in the client's input-tick order,
        // and what the client is told of it (Snapshot::own).
        cooppredict::HostSteerTimeline steerTimeline;
        uint64_t steerHeldUntil {0}; // host tick until which the client hears "held"
        bool steerSteppedLastTick {false};
        uint64_t steerRewound {0};   // steps taken back for an input that arrived after its tick
        uint64_t steerCatchUps {0};  // ticks it took two steps to catch up with the client
        uint64_t steerRewindsKept {0}; // late inputs not rewound past a step into or out of a trigger
        uint64_t steerRewindsRefused {0}; // late inputs not rewound at all: the creature led the host's party
        uint64_t steerSkipped {0};    // input ticks skipped unstepped: further behind than the saved ticks pay for
        uint64_t slotResendTick {0}; // the last time a stale actor id made the host repeat the slot
    };

    /**
     * Host: a guest's character whose player is away (a dropped link, a quick
     * reconnect), by player name. The creature stays in the world for a short
     * while (creatureId), so the player who comes back with the rejoin token
     * takes up the same creature where it stands; once that wait is over, or
     * a scene or a module change takes it away, the entry keeps what the
     * record (net::GuestCharacter) does not, for the character built again.
     */
    struct ParkedGuest {
        uint64_t token {0};
        uint32_t creatureId {0};  // 0: no longer in the world
        uint64_t untilTick {0};   // the host tick the creature leaves the world
        HostClient::AwaySpot away;
        HostClient::GuestCarry carry;
        bool levelFloorChecked {false};
    };

    struct Replica {
        net::EntityState state;
        uint32_t localId {0};
        net::Vec3 previousPosition;
        float previousFacing {0.0f};
        bool interpolate {false};
        bool spawned {false}; // created by the client from its template
        bool containerKnownEmpty {false}; // confirmed by this player's host-side loot view
        // The host's flags last came with kFlagVisible clear: a removal then
        // leaves no body (onCreatureDestroyedWithoutFade).
        bool hidden {false};
        // The clip: the host tick its time was sent for, whether the local model plays it, and
        // the tick a late start was last tried (a model that was not ready when it came).
        uint32_t animTick {0};
        bool animShown {false};
        uint32_t animTried {0};
        // Its speed over the ground (metres a second, smoothed) from the
        // host's positions, and whether it shows its own walk or run for it.
        float gaitSpeed {0.0f};
        bool gaitShown {false};
        // Another's creature (not this player's own): where it is drawn at
        // the playback clock's time (coopplayback.h), at the end of this
        // tick; previousPosition and previousFacing say where at its start.
        // tracked: drawn from the track, each frame, by presentTracks.
        coopplayback::Track track;
        net::Vec3 shownPosition;
        float shownFacing {0.0f};
        bool tracked {false};
        bool trackMoving {false}; // drawn somewhere else than a tick ago
        bool presented {false};   // its scene node stands where presentTracks put it, not on the object
        glm::vec3 framePosition {0.0f}; // where the last frame drew it
        // The pace of the host's walk or run clip here, as a share of the
        // host's: it follows how fast the creature is drawn to move.
        float clipPace {1.0f};
    };

    // A host bolt or spell projectile is drawn through upstream's IProjectiles
    // (launchSafeProjectile / beginSpell + releaseSpell); this ages it to keep
    // IProjectiles::update running while any is in flight and cap how many are
    // active.
    struct ClientProjectile {
        float age {0.0f};
        float maxAge {5.0f};
    };
    static constexpr size_t kMaxClientProjectiles = 64;

    Game &_game;
    CoopConfig _config;
    int _pairedGuestNpc {-1};
    net::PartnerChoice _partnerChoice;
    std::string _partnerChoiceModule;
    uint32_t _partnerChoiceGeneration {0};
    uint32_t _nextPartnerChoiceId {1};
    uint32_t _partnerOfferClient {0};
    uint32_t _partnerOfferGeneration {0};
    uint64_t _partnerPopupSerial {0};
    bool _partnerChoicePending {false};
    // The two companions in the party when last seen with two (-1: not yet).
    // When a forced party change leaves out the guest's chosen companion, the
    // pick is offered again (hostUpdatePartnerChoice).
    std::array<int, 2> _partnerChoiceRoster {-1, -1};
    std::unique_ptr<net::ITransport> _transport;
    CoopJoinApprover _approver;
    CoopTransportFactory _reconnect;

    // Host
    std::map<net::ConnectionId, HostClient> _clients;
    uint32_t _nextClientId {1};
    uint32_t _generation {0};
    // A module change the game announced (beforeModuleChange) whose guests'
    // characters carry their state over; any other module change clears it.
    bool _guestCarryArmed {false};
    // The module the clients were last told about. Held weakly, not by
    // address: a new module can be allocated where the old one was freed,
    // and an address compare then misses the change.
    std::weak_ptr<Module> _hostModule;
    bool hasHostModule() const { return !_hostModule.expired(); }
    std::map<uint32_t, std::string> _hostKeys; // host id -> load key
    /** Players who dropped: name -> the companion tag they get back on rejoin. */
    std::map<std::string, std::string> _reservations;
    // Save-wide NPC slots, not runtime objects, tags, or authentication grants.
    /**
     * A rejoin token handed out this session. Holding one proves who a player
     * is; it does not make them a member. Only a join the host actually let
     * in (approved) comes back trusted; a pending one comes back pending.
     */
    struct RejoinToken {
        std::string name;
        bool approved {false};
    };
    std::map<uint64_t, RejoinToken> _rejoinTokens;
    /** The order tokens were issued in, oldest first, for evicting when the table is full. */
    std::deque<uint64_t> _rejoinTokenOrder;
    // Join requests waiting for the host's Accept / Decline, oldest first, and
    // the one prompt up for them; prompts something else took down unanswered
    // (a screen change, a message box) are counted and asked again first.
    CoopJoinQueue _joinQueue;
    uint64_t _nextRequestOrder {1};
    std::chrono::steady_clock::time_point _joinClockStart {std::chrono::steady_clock::now()};
    double joinClock() const;
    /** Queue a client's pending join request (once), oldest first. */
    void hostQueueJoin(const HostClient &client);
    /** Tell the player where its join request stands (asked, accepted). */
    void hostSendJoinStatus(HostClient &client, net::JoinAnswer answer);
    // Ready check (area exits)
    CoopReadyCheck _ready;
    uint32_t _nextReadyId {1};
    struct PendingExit {
        std::string module;
        std::string entry;
        uint32_t clickTrigger {0};
        uint32_t enterTrigger {0}; // a trigger whose enter script leaves the module (hostHoldsScriptedExit)
        uint32_t triggerer {0};
        bool returnTrip {false}; // the map's return: module is the button's caption, the script picks the destination
    };
    PendingExit _pendingExit;
    uint64_t _readyPromptSerial {0};
    uint32_t _readyOutcomeSent {0};
    // Pause
    std::string _pausedBy;
    bool _lastPaused {false};
    bool _shownPause {false};
    std::string _shownPausedBy;
    CoopPauseCooldown _pauseCooldown;
    // Enemy scaling: creature id -> base hit points before scaling, and the factor applied
    struct Scaled {
        int base {0};
        float factor {1.0f};
    };
    std::map<uint32_t, Scaled> _scaled;
    int _scalePlayers {1};
    CoopEnemyScale _scale;
    std::vector<net::NetEvent> _pendingEvents;
    // Host pacing (statusJson "pacing").
    std::chrono::steady_clock::time_point _tickEnded; // when the newest tick's simulation ended (afterTick began)
    bool _snapshotPending {false};                    // a tick's snapshot was left to a later tick of its frame
    uint64_t _snapshotsSuperseded {0};                // ticks whose snapshot a later tick of the same frame replaced
    std::array<uint64_t, 4> _frameTicks {};           // frames that ran 0, 1, 2 and 3 or more ticks
    int _maxFrameTicks {0};
    uint64_t _captures {0};
    double _captureMsTotal {0.0}; // host time capturing the area's objects and the world, once a tick for every guest
    double _captureMsMax {0.0};
    /**
     * A creature destroyed as it fell, still sent as it died
     * (onFallenCreatureDestroyed), or destroyed with no fade, still sent
     * hidden (onCreatureDestroyedWithoutFade).
     */
    struct FallenLinger {
        net::EntityState state;
        uint32_t sinceTick {0}; // a snapshot of this tick or later carries it
    };
    std::map<uint32_t, FallenLinger> _hostFallenLingers;
    struct HostVfx {
        uint32_t handle {0};
        std::shared_ptr<VisualEffectPresenter::Request> request;
    };
    std::vector<HostVfx> _hostVfx;
    struct HostVisual {
        uint32_t handle {0};
        std::shared_ptr<CoopVisualApplication> application;
    };
    std::vector<HostVisual> _hostVisuals;
    uint32_t _nextVfxHandle {1};
    // A conversation held at a module load until guests have loaded (holdConversation).
    struct HeldConversation {
        bool active {false};
        bool hadOwner {false};
        std::weak_ptr<Object> owner;
        std::string resRef;
        GlobalFade::DialogTicket admission;
        std::chrono::steady_clock::time_point since;
        bool waitedForPrompt {false};
    };
    HeldConversation _heldConversation;
    bool _releasingConversation {false};
    uint64_t _conversationsHeld {0};
    /** Opening conversations (soon after a load) that found every player loaded: nothing held. */
    uint64_t _openingsAllLoaded {0};
    std::chrono::steady_clock::time_point _moduleChangedAt;
    bool hostGuestsLoading() const;
    CoopGuestStage hostGuestStage(const HostClient &client) const;
    void hostUpdateHeldConversation();
    // What the host sends as "@standin:" replicas (coopStandInResRef): guests'
    // characters and easter-egg stage props. Host id -> the source id the
    // template field names (the creature itself for both).
    std::map<uint32_t, uint32_t> _standInSource;
    // Those built from a template (a stage prop): host id -> the template,
    // which the client builds it from too.
    std::map<uint32_t, std::string> _standInTemplate;
    std::string _standInPause; // why stand-ins are away now (status); empty when they may be out
    // Guest scenes (coopscene.cpp): the last host tick a shared scene was
    // running, whether one ran on the previous tick, and the counters.
    uint64_t _sceneTick {0};
    bool _sceneWasOn {false};
    uint64_t _guestSceneJumps {0};
    uint64_t _guestsPulledAlong {0};
    // Factions (coopscene.cpp): host, the table as last encoded and when it
    // was checked; client, the host's table, applied again after each load.
    std::vector<uint8_t> _reputationBytes;
    uint64_t _reputationCheckTick {0};
    std::optional<net::ReputationTable> _hostReputation;
    // Shared map (coopmap.cpp): host, the message as last encoded and when it
    // was checked; client, the host's latest, applied whenever its area is loaded.
    std::vector<uint8_t> _mapBytes;
    uint64_t _mapCheckTick {0};
    // Shared inventory & character sheets (coopinventory.cpp): background check
    // cadence, dirty flags, and O(1) fast-path state to avoid walking and
    // serializing every item at 30 Hz when nothing changed.
    static constexpr uint64_t kInventoryCheckTicks = 6;
    static constexpr uint64_t kSheetCheckTicks = 6;
    std::vector<uint8_t> _sharedInventoryBytes;
    uint64_t _inventoryCheckTick {0};
    uint64_t _sheetCheckTick {0};
    bool _inventoryDirty {true};
    bool _sheetDirty {true};
    uint32_t _sharedInventoryOwner {0};
    size_t _sharedInventoryCount {0};
    int32_t _sharedInventoryGold {0};
    std::optional<net::MapState> _hostMap;
    uint64_t _mapsApplied {0};
    // The host's logs (coopjournal.cpp): host, the journal as last encoded
    // and when it was checked; client, the host's journal, applied again
    // after each load, and the counts of journals and log lines applied.
    std::vector<uint8_t> _journalBytes;
    uint64_t _journalCheckTick {0};
    std::optional<net::JournalState> _hostJournal;
    // A guest applies the host's journal only when one arrives or its own
    // journal was reset (a load), not every check: replaceQuests scans the
    // quest list.
    uint64_t _hostJournalRevision {0};
    uint64_t _hostJournalRevisionApplied {0};
    uint64_t _journalResetsSeen {0};
    uint64_t _journalsApplied {0};
    uint64_t _messageLinesApplied {0};
    // Client: the host's lines as received, one list per MessageLog list and
    // kept to its size, put back when this client's own lists are emptied (a
    // reset of its game). A flood of combat lines must not push the dialog
    // history out.
    std::deque<net::MessageLine> _hostMessageLinesDialog;
    std::deque<net::MessageLine> _hostMessageLinesMessages;
    std::deque<net::MessageLine> _hostMessageLinesCombat;
    uint64_t _messageClearsSeen {0};
    uint64_t _reputationTablesApplied {0};
    struct SnapshotHp {
        int base {0};
        int current {0};
    };
    std::map<uint32_t, SnapshotHp> _snapshotHp;
    bool _inModuleSnapshot {false};
    // Free Mode: each container's contents when a player first opened it,
    // the copy every guest loots from.
    struct LootEntry {
        uint32_t item {0};
        std::string resref;
        std::string tag;
        uint16_t stack {1};
        bool plot {false};
        bool credits {false};
    };
    std::map<uint32_t, std::vector<LootEntry>> _lootBaseline;
    // What each guest took, per module and container, for the session: a
    // revisit restores it (object ids change, the ledger keys by tag and place).
    CoopLootLedger _lootLedger;
    std::string lootModule() const;
    std::string lootKey(const Object &container) const;
    // Free Mode, host: each guest's character by player name, kept current
    // from its creature, so it survives transitions, drops and rejoins.
    std::map<std::string, net::GuestCharacter> _guests;
    // The rejoin token each record belongs to. A name is only a label: the
    // record goes back to whoever holds that token, and retires with it.
    std::map<std::string, uint64_t> _guestOwners;
    // Characters of approved players who are away (see ParkedGuest).
    std::map<std::string, ParkedGuest> _parkedGuests;
    /** Forget a guest's record (and, with \p loot, what it took). */
    void hostRetireGuest(const std::string &name, bool loot);
    /** Keep at most kMaxAbsentGuests records of players who are away. */
    void hostTrimAbsentGuests();
    /** Forget a token with everything tied to it: reservation, guest record, loot. */
    void hostRetireToken(uint64_t token);
    // Free Mode, client
    bool _guestSent {false};
    // Paired: the saved character the player may continue with, until they choose.
    std::optional<net::GuestCharacter> _savedGuest;
    bool _guestCreating {false};       // character generation is open for this game's character (first join or "Create a new character")
    uint64_t _guestReplacementsIgnored {0}; // host: characters a guest sent after the one the host kept (#175)
    uint64_t _guestChoiceSerial {0};   // the confirm popup showing the choice
    uint64_t _helloToken {0};          // the rejoin token the hello presented
    bool _moduleHeld {false}; // a ModuleInfo waiting for the guest character
    net::GuestCharacter _guest;
    net::StoreView _storeView;
    net::BenchView _benchView;
    // Minigames: who drives the running one, a request a guest made that has not started yet, and (client) the state sent.
    CoopMiniGame _miniGame;
    struct PendingMiniGame {
        uint32_t client {0};
        std::string module;
        StoryState story;
    };
    PendingMiniGame _pendingMiniGame;
    net::MiniGameState _miniGameState;
    uint32_t _miniGameControlSeq {0};
    MiniGameReplay _miniGameReplay;
    uint64_t _miniGameControlsSent {0};
    uint64_t _miniGameControlsAccepted {0}; // host: owner inputs used
    std::string _miniGameResult;            // client: the line shown when the last one ended
    std::vector<net::MiniGameAnimation> _miniGameAnimations; // host: for the next state; client: to play
    uint64_t _miniGameAnimationsDropped {0};
    MiniGameAimPrediction _miniGameAim;
    std::vector<std::string> _miniGameSounds; // host: for the next state; client: to play
    uint64_t _miniGameSoundsHeard {0};
    // Client: the finished minigame (and its result line) stays up this long before the
    // module the host moved on to is loaded.
    float _miniGameResultHold {0.0f};
    std::shared_ptr<Object> _localStore;
    GuestBenchScreen _benchScreen;
    std::shared_ptr<Object> _benchHolder; // a local store shell holding the bench's stand-ins
    std::map<uint32_t, uint32_t> _storeLocal; // local store item id -> host item id
    // Dedicated host (coopdedicated.cpp)
    StoryDriverTracker _storyDrivers;
    ConversationFallback _conversationFallback;
    uint32_t _driverNoticed {0};
    uint64_t _guestSaves {0};
    std::vector<net::GuestRosterEntry> _roster;  // client: from the host
    std::vector<uint8_t> _rosterSent;            // host: the last list sent
    net::Offer _offer;                           // client: the prompt the host offered
    bool _offerPrompted {false};
    bool _guestPazaak {false};                   // client: its own Pazaak game from a prompt is on
    uint32_t _pcSpeaker {0};                     // host: a guest's creature running a handed-over terminal
    bool _clientTerminal {false};
    bool _forcePrompts {false};
    bool _steering {false};     // client: movement keys held, Steer updates going out
    float _steerTimer {0.0f};   // client: seconds since the last Steer went out
    float _steerFacing {0.0f};  // client: the direction last sent
    bool _steerRun {true};
    float _steerHeld {0.0f};    // client: seconds the keys have been held
    uint32_t _steerSeq {0};
    uint32_t _steerReliableSeq {0}; // the newest start or stop sent on this connection (net::Steer.reliableSeq)
    cooppredict::StallHold _stallHold; // the prediction held through a stalled link
    uint32_t _stallSeenTick {0};       // the newest host state it has seen
    uint64_t _steerCommands {0}; // client: Steer messages sent
    uint64_t _inputDropped {0};  // client: frames the keys were held with nothing to drive
    std::string _inputDroppedWhy;
    float _noControlNoticeTimer {0.0f};
    // Client: the creature this player controls takes the newest state
    // received (not the jitter-delayed one); while its keys steer it, the
    // prediction below moves it (the host stays authoritative).
    uint32_t _ownTick {0};
    uint32_t _ownId {0};
    net::Vec3 _ownPrevious;
    float _ownPreviousFacing {0.0f};
    bool _ownInterpolate {false};
    bool _predictShown {false}; // the own creature's drawn place is the prediction's, not its own
    glm::vec3 _predictFramePosition {0.0f}; // where present() drew it this frame (presentedPosition)
    uint64_t _ownEarly {0}; // states of the own creature shown ahead of the jitter buffer
    // Client-side prediction of the own creature (protocol 28, cooppredict.h):
    // stepped here as the keys go, put right by the host's states.
    cooppredict::GuestPredictor _predictor;
    uint32_t _inputTick {0};          // this client's input tick (one per tick)
    cooppredict::GuestInputs _guestInputs; // the inputs sent, by the input tick they apply from
    uint32_t _predictAckTick {0};     // the snapshot tick of the last host word reconciled
    uint32_t _predictGeneration {0};  // the module visit the prediction belongs to
    uint32_t _predictOwner {0};       // the host id of the creature it predicts
    uint64_t _predictDropped {0};     // the clock's dropped ticks already counted in _inputTick
    bool _predictDroppedKnown {false};
    float _predictMovieSeconds {0.0f}; // a movie's time not yet counted in whole input ticks
    float _predictSecondMax {0.0f};   // the largest correction this second, metres
    double _predictLastSum {0.0};
    // The .jsonl diagnostics: the last whole second, and the counts at its start.
    cooppredict::PredictStats _predictSecond;
    cooppredict::PredictStats _predictSecondStart;
    uint64_t _predictWhyChangesSecond {0};
    uint64_t _predictWhyChangesStart {0};
    float _predictSecondTimer {0.0f};
    std::string _terminalRead;                   // client: the info-only terminal last opened here

    // Client
    enum class ClientState {
        Connecting,
        Handshaking,
        Joined,
        Rejected,
        Disconnected,
        Reconnecting
    };
    ClientState _clientState {ClientState::Connecting};
    net::ConnectionId _hostConnection {0};
    net::Welcome _welcome;
    net::Reject _reject;
    std::string _disconnectReason;
    std::string _disconnectRoutes; // the transport's route status when the connection closed
    net::SlotAssign _slot;
    net::ModuleInfo _module;
    std::optional<net::JoinAnswer> _joinAnswer; // where the host says the join request stands (JoinStatus)
    uint32_t _loadedGeneration {0};
    bool _moduleLoaded {false};
    std::map<std::string, uint32_t> _localKeys; // load key -> local id
    std::map<uint32_t, std::string> _localKeyById;
    friend class TestCoopSession; // test/game/coopnet.cpp: drives the client side without a host

    NetIdMap _ids;
    std::map<uint32_t, Replica> _replicas; // host id -> replica
    // N3 snapshots: decoded states by host tick. _recon keeps the delta
    // bases: the one the host sends against and every state decoded since
    // (the host moves to the newest of them it gets an ack for); _buffer is
    // the jitter buffer of states not yet applied; _applied is the state the
    // world shows now.
    struct Recon {
        using State = std::shared_ptr<const net::EntityState>;
        uint32_t tick {0};
        // By host id. Unchanged entities share their EntityState pointer with
        // the delta base, avoiding a full-area deep copy per snapshot and
        // letting clientApplyRecon short-circuit unchanged diffs by pointer equality.
        std::map<uint32_t, State> entities;
        net::WorldState world;
        net::OwnSteerAck own;
    };
    std::map<uint32_t, std::shared_ptr<const Recon>> _recon;
    std::map<uint32_t, std::shared_ptr<const Recon>> _buffer;
    std::shared_ptr<const Recon> _applied;
    std::deque<net::EventBatch> _eventQueue;
    uint32_t _playTick {0};
    // The playback clock (coopplayback.h): how far behind the host the
    // world is shown, and how the playhead gets there. _clientTime is this
    // client's own time in ticks, the sum of its ticks' lengths;
    // _presentAlpha how far the last frame drawn was into the next tick.
    coopplayback::Clock _clock;
    // The first state of a visit takes a load's time to apply (it binds and
    // builds every object), and the states the host sent meanwhile arrive
    // together after it. The tick after the next poll starts the clock from
    // those (clientTick), behind the loading screen still: the screen waits
    // for it (clientFirstStateApplied), so nothing catches up or jumps in view.
    bool _firstStatePolled {false};
    bool _firstStateSettled {false};
    double _clientTime {0.0};
    float _presentAlpha {0.0f};
    float _pendingFrameTicks {0.0f};
    // Non-delayed smoothing for the guest's own creature when not steered by
    // the predictor (e.g. click-to-move): carries briefly through a late packet
    // and blends out multi-tick jitter bursts without adding playback delay.
    struct OwnSmoother {
        uint32_t hostId {0};
        uint32_t lastHostTick {0};
        glm::vec3 hostPos {0.0f};
        glm::vec3 velocity {0.0f};
        glm::vec3 prevDrawn {0.0f};
        glm::vec3 drawn {0.0f};
        glm::vec3 offset {0.0f};
        float prevFacing {0.0f};
        float facing {0.0f};
        int missedTicks {0};
        bool valid {false};
        bool active {false};
        glm::vec3 framePosition {0.0f};
        void reset() { *this = OwnSmoother(); }
    };
    OwnSmoother _ownSmooth;
    bool _ownSmoothPresented {false};
    uint64_t _trackJumps {0};
    uint64_t _animShifts {0};
    uint64_t _clientTicks {0};
    uint64_t _lastArrivalClientTick {0};
    uint32_t _lastArrivalTick {0};
    uint64_t _baseMissing {0};
    uint64_t _acksSent {0};
    bool _coalescingAcks {false};
    std::optional<net::SnapshotAck> _pendingSnapshotAck;
    uint32_t _hostBaseTick {0};          // the base of the host's latest delta: nothing older is a base again
    // Reconnect after a drop
    uint64_t _rejoinToken {0};
    bool _everJoined {false};
    // Client: this game's logs on their way to the host (cooplogshare.h).
    std::unique_ptr<CoopLogFeed> _logFeed;
    std::chrono::steady_clock::time_point _logSendNext;
    bool _logShareAnnounced {false};
    // Host: each guest's shared logs, by client id.
    std::map<uint32_t, CoopLogInbox> _logInboxes;
    bool _reconnecting {false}; // from a drop until the host welcomes us back
    bool _lostShown {false};    // the "connection lost" popup went up
    bool _reconnectPromptShown {false}; // the "Reconnecting..." box with Leave went up for this drop
    uint64_t _reconnectPromptSerial {0}; // the popup's serial while that box shows
    bool _defeatShown {false};  // client: "Party defeated: the host is choosing..." is up
    bool _hostDefeated {false}; // host: the party is down and the host has not chosen yet
    bool _hostEnded {false};
    std::chrono::steady_clock::time_point _reconnectDeadline;
    std::chrono::steady_clock::time_point _nextReconnect;
    int _reconnects {0};
    net::WorldState _world;
    uint32_t _appliedTick {0};
    uint64_t _snapshotsApplied {0};
    uint64_t _snapshotsDropped {0};
    uint64_t _bytesReceived {0};
    uint64_t _messagesFromHost {0};
    /** Silences in what comes from the host: a link that holds packets, then releases them in a batch. */
    net::ReceiveGapTracker _hostGap;
    uint32_t _nextSeq {1};
    std::deque<net::CommandResult> _results;
    /** Client: commands sent and not yet answered, and what they show meanwhile. */
    CoopCommandFeedback _commandFeedback;
    bool _inputTaken {false};
    /** Client: a refusal or a wait the player is told about, the same text once in a while. */
    void clientCommandNotice(const std::string &text);
    std::map<uint32_t, std::shared_ptr<VisualEffectPresenter::Request>> _clientVfx; // by host handle
    /** The host's kept VisualEffect applications this guest presents, by host handle (coopsession.cpp). */
    struct ClientVisual;
    std::map<uint32_t, std::shared_ptr<ClientVisual>> _clientVisuals;
    /** Local objects showing visuals this guest presents (shown-once ones run on the object itself). */
    std::set<uint32_t> _clientVisualHolders;
    void clientApplyVisual(const net::NetEvent &event);
    void clientEndCorpseVisuals(Object &object);
    void clientUpdateVisuals(float dt);
    void clientClearVisuals();
    std::vector<ClientProjectile> _projectiles;
    uint32_t _unmatchedSpawns {0};
    uint32_t _spawnFailures {0};
    uint32_t _idsEqual {0};
    uint32_t _idsBoundByKey {0};
    uint32_t _hostMessageViolations {0};
    std::string _replicaDialog;
    net::ReadyCheck _clientReady;
    bool _clientReadyAnswered {false};
    uint32_t _clientViewing {0}; // host id of the container this client has open
    std::map<uint32_t, uint32_t> _clientItems; // local item id -> host item id
    net::SlotStatus _lastSlotStatus {net::SlotStatus::Waiting};
    uint32_t _lastSlotCreature {0};
    uint32_t _standInSpawns {0};
    // Completeness (client)
    std::map<uint32_t, uint32_t> _invLocal; // local item id -> host item id
    std::map<uint32_t, uint32_t> _invHost;  // host item id -> local item id
    int32_t _inventoryCredits {0};
    uint64_t _inventoryUpdates {0};
    int64_t _pairedBagItemsPooled {0}; ///< host: items paired guests' bags put into the party's pool
    int64_t _pairedCreditsPooled {0};  ///< host: credits paired guests' wallets put into the party's
    int64_t _pairedRepoolsRefused {0}; ///< host: guest files whose bag this campaign had pooled already (#209)
    /**
     * Host, Paired Mode: the guest character files whose bag and credits went
     * into the party's pool in this campaign, by fingerprint. Saved with the
     * host's party preferences (coop_party.json), so a guest that drops before
     * receiving its rewritten file and later joins with the old one is not
     * pooled a second time (#209).
     */
    std::set<uint64_t> _pooledGuestFiles;
    static constexpr size_t kMaxPooledGuestFiles = 256;
    net::CharacterSheet _sheet;
    bool _sheetValid {false};
    uint64_t _sheetUpdates {0};
    std::map<int, uint32_t> _equipHostIds; // slot -> host item id
    uint64_t _barksReceived {0};
    std::string _lastBark;
    uint64_t _barksSent {0}; // host
    CoopChatPolicy _chatPolicy; // host
    ChatLog _chatLog;
    PingBoard _pingBoard;
    uint64_t _chatsRelayed {0};  // host
    uint64_t _chatsRefused {0};  // host
    uint64_t _pingsRelayed {0};  // host
    uint64_t _chatsReceived {0}; // client
    std::chrono::steady_clock::time_point _chatEpoch {std::chrono::steady_clock::now()};
    std::string _hostMovieName;
    /** Client: the host's movie this install has no copy of (not looked for again until it ends). */
    std::string _clientMovieMissing;
    std::string _clientMovieShown; // the host's movie this guest is showing (R: the next one replaces it)
    /** Client: since when this guest's finished copy of the host's movie has been held; none when it is not. */
    std::optional<std::chrono::steady_clock::time_point> _clientMovieHeldSince;
    std::string _lastNotice;
    std::chrono::steady_clock::time_point _lastNoticeAt {};
    std::deque<std::string> _notices;

    // Host
    void hostHandleConnected(const net::TransportEvent &event);
    void hostHandleDisconnected(const net::TransportEvent &event);
    void hostHandleMessage(HostClient &client, const std::vector<uint8_t> &data);
    void hostHandleHello(HostClient &client, const net::Hello &hello);
    void hostReject(HostClient &client, net::RejectReason reason, const std::string &detail);
    void hostViolation(HostClient &client, const std::string &what);
    void hostUpdateSlots();
    void hostUpdatePartnerChoice();
    void hostTrackPartnerRoster();
    void hostReturnLeaderFromGuestPartner();
    void hostHandlePartnerPick(HostClient &client, const net::PartnerPick &pick);
    void clientReceivePartnerChoice(net::PartnerChoice choice);
    void clientPromptPartnerChoice();
    void clientClosePartnerChoice();
    /** A companion held for a player who dropped: only that player, proving it with their rejoin token, may take it. */
    void hostIssueRejoinToken(HostClient &client);
    void hostForgetRejoinToken(const HostClient &client);
    /** The host let this client in (a companion, a stand-in, a guest character, or an Accept). */
    void hostMarkApproved(HostClient &client);
    /** May this client act in the session yet (Pause, Ready)? */
    bool hostApproved(const HostClient &client) const;
    void hostTakeControl(Creature &creature);
    int hostPlayerCount() const;
    bool showsPrompts() const;
    void bark(const std::string &text, float duration);
    float hostNow() const;

    // N2 flows (coopflows.cpp)
    net::CommandReject hostSessionCommand(HostClient &client, const net::Command &command, bool &handled);
    void hostCarryOutUse(HostClient &client, const net::Command &command, const CoopCommandTargets &targets);
    void hostOpenContainer(uint32_t clientId, const std::shared_ptr<Object> &container, uint32_t actor);
    void hostUpdateContainers();
    void hostSendContainer(HostClient &client, bool open);
    void hostStartReadyCheck(uint32_t initiator, const PendingExit &exit);
    void hostUpdateReadyCheck();
    void hostSendReady(HostClient &client, bool force);
    void hostPromptReady();
    void closeReadyPrompt();
    void hostCheckClientExits();
    void hostUpdatePause();
    void hostUpdateScaling();
    // Stand-ins (coopstandin.cpp)
    bool hostEligibleCompanion(int npc, const std::shared_ptr<Creature> &creature) const;
    uint32_t hostControlledId(const HostClient &client) const;
    net::SlotAssign hostEffectiveSlot(const HostClient &client) const;
    void hostSendSlot(HostClient &client, bool force);
    std::string hostStandInPause() const;
    /**
     * Host: the one placement check behind every spot a player's character is
     * put on (a join, a rejoin, Regroup, a scene's jump, the return after a
     * scene or a save, and the move of a guest that cannot step). The spot
     * nearest \p around, no further than \p reach from it, where the creature
     * fits (Area::isFreeCreatureSpot: walkable ground, outside every
     * placeable's and door's footprint, clear of every creature) and from
     * which it can walk to \p joins: straight when some spot can, else by a
     * planned way, so it is not put in a pocket behind furniture or across a
     * wall. Nothing when no spot fits.
     */
    std::optional<glm::vec3> hostFreeSpotNear(Area &area, const Creature &creature, const glm::vec3 &around,
                                              const glm::vec3 &joins, float reach) const;
    /**
     * Host: moves a creature to the spot hostFreeSpotNear gives round where
     * it stands. False, and nothing moves, when there is none within reach.
     */
    bool hostMoveToFreeSpot(Creature &creature, const glm::vec3 &joins, float reach);
    /**
     * Host: puts a stand-in or a guest's character at its spot beside the
     * leader (coopStandInOffsets, chosen by coopPickPlacementSpot: clear of
     * the area's exits), each spot checked by hostFreeSpotNear; when none of
     * them fits (furniture all round the leader), the free spot nearest the
     * leader on rings around it. False when no spot fits: it is left on the
     * leader's spot.
     */
    bool hostPlaceBesideLeader(Creature &creature, const Creature &leader, int index, const std::string &who);
    /**
     * Host, Paired Mode: a guest's character held (and perhaps hidden) for a
     * scene takes orders again. A spot the scene left it on where it does not
     * fit (inside furniture, on someone the scene moved there) is exchanged
     * for the nearest that does, else for one beside the leader.
     */
    void hostSettleGuestAfterScene(HostClient &client, Creature &creature, const Creature &leader, int index);
    /** Guests' characters moved off a spot they did not fit on after a scene, this session. */
    uint64_t _guestsSettled {0};
    /** An exit of the area (a transition, or a trigger whose script leaves the module) and its outline on the ground. */
    struct HostExit {
        const Trigger *trigger;
        std::vector<glm::vec2> outline;
    };
    std::vector<HostExit> hostAreaExits(Area &area) const;
    /** What the exits make of a spot (landed is left false); nearest is the nearest exit, if any. */
    static CoopSpotFacts hostSpotExitFacts(const std::vector<HostExit> &exits, const glm::vec3 &position,
                                           const Trigger *&nearest);
    /** Logs the spots before pick (every one when none was picked) passed over for an exit's mouth. */
    static void logPassedOverSpots(const std::string &who, const std::vector<glm::vec3> &positions,
                                   const std::vector<CoopSpotFacts> &spots,
                                   const std::vector<const Trigger *> &nearestExits, int pick, float clearance);
    /**
     * Host: where a guest's character goes with a scene to anchor (the
     * leader's destination, or the leader's spot after a scene): the first of
     * the stand-ins' formation spots round anchor, each made free of other
     * creatures, that the anchor joins and that keeps clear of the area's
     * exits (coopPickPlacementSpot), else the free spot nearest the anchor.
     * With anchorFirst that nearest free spot is offered first (it was the
     * only spot before), and the formation only when it lies by an exit.
     */
    glm::vec3 hostSceneSpot(Area &area, Creature &creature, const Creature &leader, const glm::vec3 &anchor, int index,
                            bool anchorFirst, const std::string &who);
    std::shared_ptr<Object> clientSpawnStandIn(Replica &replica);
    /**
     * The portraits.2da row a creature this client builds without a template
     * shows (coopPortraitRow): this player's own character (coop_guest_<id>)
     * the one its record names, any other its appearance's; -1 for none.
     */
    int clientPortraitRow(const std::string &tag, int appearance) const;
    /** An easter-egg prop the host announced (easteregg.cpp): built from its row here. */
    std::shared_ptr<Object> clientSpawnStageProp(Replica &replica, int row);
    void hostReleaseStandInIds(uint32_t id);
    // Completeness (coopinventory.cpp)
    net::CommandReject hostCompanionCommand(HostClient &client, const net::Command &command, bool &handled);
    void hostSendInventories();
    void hostSendSheets();
    /**
     * The guest's character walks to the placeable and uses it. Paired Mode: a story
     * placeable the host handed over runs its OnUsed with the host's leader as the user,
     * as the host's own click does, so a script that checks for the PC does its work.
     */
    void hostUsePlaceable(HostClient &client, const std::shared_ptr<Creature> &actor, const std::shared_ptr<Object> &target,
                          bool story = false);
    /** Host: ask the host to hand a story placeable over; never mid-fight (the guest is told to ask again after it). */
    void hostPromptHandOver(HostClient &client, const Object &object);
    /** Host: the host's party is fighting (its leader or a member is in combat). */
    bool hostPartyFighting() const;
    // Minigames
    net::CommandReject hostMiniGameCommand(HostClient &client, const net::Command &command, bool &handled);
    net::CommandReject hostRequestGuestMiniGame(HostClient &client);
    void hostHandleMiniGameControl(HostClient &client, const net::MiniGameControl &control);
    void hostSendMiniGame(const net::MiniGameState &state);
    void hostBroadcastMiniGame();
    void hostPromptMiniGameHandOver();
    void clientHandleMiniGameState(const net::MiniGameState &state);
    void clientHandleInventory(const net::SharedInventory &inventory);
    void clientHandleSheet(const net::CharacterSheet &sheet);
    void clientHandleBark(const net::Bark &bark);
    void hostHandleChat(HostClient &client, const net::ChatSend &chat);
    void hostHandlePing(HostClient &client, const net::PingSend &ping);
    void hostHandleLogChunk(HostClient &client, const net::LogChunk &chunk);
    void hostRelayChat(uint32_t sender, const std::string &name, net::ChatChannel channel, const std::string &text);
    void hostRelayPing(uint32_t sender, const std::string &name, const glm::vec3 &point, uint32_t objectId);
    void chatReceived(const net::ChatMessage &message);
    void pingReceived(const net::PingMarker &marker);
    // Free Mode (coopfree.cpp)
    std::string hostCheckGuest(const net::GuestCharacter &guest) const;
    int32_t hostProtagonistXP() const;
    void hostHandleGuest(HostClient &client, const net::GuestCharacter &guest);
    void hostUpdateGuests();
    std::shared_ptr<Creature> hostGuestAnchor() const;
    std::shared_ptr<Creature> hostSpawnGuest(HostClient &client, const Creature &leader, int index);
    void hostSyncGuest(HostClient &client, bool send);
    /** Gives a guest's character, built again from its record, what it carried (HostClient::carry). */
    void hostRestoreGuestCarry(HostClient &client, Creature &creature, const net::GuestCharacter &guest);
    void hostDespawnGuest(HostClient &client);
    /**
     * The player of a guest's character left: the character stays where it
     * stands for a rejoin (kGuestParkSeconds), or leaves the world as before
     * when it cannot (a scene, a character that is down, a join the host
     * never approved). Either way what it was is kept for the same player.
     */
    void hostParkGuest(HostClient &client);
    /** The same player is back (the record's token): they take up the character they left, or what it carried. */
    void hostReturnParkedGuest(HostClient &client);
    /** Each tick: a parked character leaves the world when its wait is over, a scene begins or it goes down. */
    void hostUpdateParkedGuests();
    /** Brings the record, spot and carried state up to date from a parked creature. */
    void hostSyncParkedGuest(const std::string &name, ParkedGuest &parked);
    /** Takes a parked creature out of the world; the entry keeps its spot and what it carried. */
    void hostRemoveParkedGuest(const std::string &name, ParkedGuest &parked);
    void hostDestroyGuestCreature(uint32_t id);
    /** Paired Mode: a host scene begins with the guest's character in the world; it stays, held still (#172). */
    void hostHoldGuestForScene(HostClient &client, Creature &creature);
    /** Paired Mode: the scene is over; the held character is commandable and on its own auto-combat setting again. */
    void hostReleaseGuestFromScene(HostClient &client, Creature &creature);
    /** Host: close the store, bench and container this guest has open (its character leaves, or a scene holds it). */
    void hostCloseGuestScreens(HostClient &client);
    /**
     * Paired Mode (item 8): the host's scene is staged for the campaign's own
     * party: a scripted cutscene, an animated-cutscene conversation, or a
     * conversation shot through a placed or animated camera. A conversation
     * through the ordinary dialog camera (a shopkeeper's) is not.
     */
    bool hostSceneIsCinematic() const;
    /** Paired Mode: leave the guest's character out of the scene, or bring it back; it is never despawned. */
    void hostHideGuestForScene(HostClient &client, Creature &creature, bool hide);
    /** Paired Mode: the guest's character stays for a host scene and takes no orders (#172). */
    bool hostGuestHeldForScene(const HostClient &client, uint32_t controlled) const {
        return client.heldForScene && controlled != 0 && controlled == client.guestId;
    }
    // Stores: opening one is mode-agnostic (an area lookup); hostSendStore and
    // hostStoreCommand trade against the guest's own wallet/items in Free
    // Mode, or the shared party pool/inventory in Story Mode.
    bool hostOpenGuestStore(HostClient &client, const std::shared_ptr<Object> &merchant);
    void hostSendStore(HostClient &client, bool open);
    net::CommandReject hostStoreCommand(HostClient &client, const net::Command &command, bool &handled);
    // Workbenches and lab stations: a guest uses one through its own view (GuestBench).
    void hostUseBench(HostClient &client, const std::shared_ptr<Creature> &actor, const std::shared_ptr<Object> &bench);
    bool hostOpenGuestBench(HostClient &client, const std::shared_ptr<Object> &bench);
    void hostSendBench(HostClient &client, bool open);
    net::CommandReject hostBenchCommand(HostClient &client, const net::Command &command, bool &handled);
    void clientHandleBench(const net::BenchView &view);
    /** Story Mode benches: a player other than client (null: the host) wears this item now. */
    bool hostOtherPlayerWears(const HostClient *client, uint32_t itemId, std::string &wearer) const;
    /** The holder of the bag and material a guest's bench uses: its own (Free Mode), the party's (Paired Mode), or null (Story Mode). */
    std::shared_ptr<Creature> hostBenchHolder(const HostClient &client) const;
    /** The creatures whose equipped items a guest's bench lists (Free and Paired Mode). */
    std::vector<uint32_t> hostBenchWearers(const HostClient &client) const;
    void hostSendGuestInventory(HostClient &client);
    /**
     * Paired Mode: move a guest's separate bag and credits (from a save or character file made
     * before the party shared one inventory, or anything left on its character) into the party's
     * pool, once: the record keeps only what the character wears. Returns the items moved.
     * A character file this campaign has pooled before (#209) gives nothing: its bag is
     * already in the party's pool, so it is dropped instead.
     */
    int hostPoolPairedGuestBag(HostClient &client);
    void hostSendRoster();
    // Guest scenes and factions (coopscene.cpp)
    bool hostSharedScene() const;
    void hostUpdateScenes();
    void hostMoveGuestsWith(const Creature &leader, const glm::vec3 &destination);
    void hostPullAlongSealedGuests(const Creature &leader);
    /** Paired Mode in a duel ring's hub (coopStandInDuelRing): the leader's jumps into the ring leave the guests' characters behind. */
    bool hostGuestsStayOutsideRing() const;
    /** A player's character goes away for a scene or a save: remember its spot. */
    void hostRememberAwaySpot(HostClient &client, const Creature &creature);
    /** Coming back: the remembered spot when still valid and joined to the leader (true), else nothing changes. */
    bool hostPlaceAtAwaySpot(HostClient &client, Creature &creature, const Creature &leader);
    /** Players' characters that came back where they stood after a scene or a save, this session. */
    uint64_t _guestsReturned {0};
    void hostSendReputation();
    // Shared map (coopmap.cpp)
    void hostSendMap();
    void clientApplyMap();
    // The host's logs (coopjournal.cpp): its quest journal and message log
    void hostSendJournal();
    void clientApplyJournal();
    void hostSendMessageLines();
    void clientHandleMessageLines(const net::MessageLines &lines);
    void clientRestoreMessageLines();
    // The map's return button (returntrip.h): the host runs k_sup_guiopen when
    // the module or the globals it reads change, so the world state carries the
    // button guests see.
    void hostRefreshReturn();
    uint64_t _returnCheckTick {0};
    std::string _returnKey;
    uint32_t _returnTripsStarted {0};
    /** Host: start the trip's ready check for initiator (0: the host). */
    void hostStartReturnTrip(uint32_t initiator);
    void clientApplyReputation();
    bool hostOfferGuest(HostClient &client, const std::shared_ptr<Object> &npc);
    // Would npc's conversation, as things stand, reach its store (or Pazaak)
    // node? Its Active conditions run with the client's creature as the PC
    // speaker; its action scripts never run.
    bool hostDialogReaches(HostClient &client, const Object &npc, net::OfferKind kind);
    // Story Mode: a merchant whose conversation would not open its store now
    // refuses with a notice (true) instead of opening it.
    bool hostRefusesTrade(HostClient &client, const Object &merchant);
    net::CommandReject hostOfferCommand(HostClient &client, const net::Command &command, bool &handled);
    void clientHandleOffer(const net::Offer &offer);
    // Terminals (design, "Computer terminals")
    net::CommandReject hostGuestTerminal(HostClient &client, const std::shared_ptr<Object> &terminal);
    void hostUpdateTerminals();
    void hostUpdateDedicated();
    net::CommandReject hostDriverConversation(HostClient &client, const std::shared_ptr<Object> &target);
    void clientHandleTerminalNotice(const net::Notice &notice);
    void hostCaptureLoot(const Object &container);
    std::vector<net::ContainerItem> hostContainerView(HostClient &client, const Object &container);
    net::CommandReject hostGuestTake(HostClient &client, Object &container, Creature &actor, int32_t param);
    void clientHandleGuest(const net::GuestCharacter &guest);
    void clientHandleStore(const net::StoreView &view);
    void clientSaveGuest() const;
    void clientSteer(float dt);
    /** The creature this player's keys steer, when it is here. */
    std::shared_ptr<Creature> clientSteeredCreature();
    /** Whether the keys may steer now (in game, joined, not paused). */
    bool clientSteerInGame() const;
    /** Why the prediction may not run now (nullptr: it may). */
    const char *clientPredictBlocker() const;
    /** Each client tick: the next input tick, and its predicted step (protocol 28, cooppredict.h). */
    void clientPredictTick(float dt);
    void clientPredictStep(const cooppredict::Input &input);
    /** The step drawn in progress until the next tick (`retarget`: a new input between ticks, at `alpha`). */
    void clientPredictLookAhead(bool retarget, float alpha);
    /** Where \p hostId's creature is drawn now (\p t between its last two states), to take over from; \p fallback without a replica. */
    glm::vec3 clientPredictShown(uint32_t hostId, const glm::vec3 &fallback, float t) const;
    /** The own creature as the prediction sees it (cooppredict::Body). */
    cooppredict::FunctionBody clientPredictBody(const std::shared_ptr<Creature> &creature);
    /** The host's pose of the own creature, as the newest state has it (`creature`'s own without one). */
    cooppredict::Pose clientHostOwnPose(const Creature &creature) const;
    /** The host's pose of the creature with host id `hostId`. */
    cooppredict::Pose clientHostPoseOf(uint32_t hostId, const Creature &creature) const;
    /** Ends the prediction of the creature with host id `hostId`, putting it where the host has it (another creature). */
    void clientPredictRelease(uint32_t hostId, const char *why);
    /** Sends a Steer and schedules it (false: not joined, nothing sent). */
    bool clientSendSteer(bool moving, float facing, bool run, bool reliable, bool startOrStop = false);
    void clientResolveControlled();
    void clientApplyOwnState();
    void clientUpdatePrediction(float dt);
    void hostHandleSteer(HostClient &client, const net::Steer &steer);
    void hostApplySteering();
    /** What the client hears of its own steering in a snapshot (protocol 28). */
    net::OwnSteerAck hostOwnSteerAck(const HostClient &client) const;
    /** The host's time for the steering timelines: its ticks, with those a frame hitch dropped. */
    uint64_t hostSteerNow() const;
    void clientAfterWelcomeFree();
    /** Paired: show (again) the continue / create-new choice while it is open. */
    void clientOfferGuestChoice();
public:
    /** Client: open character generation for this player's guest character. */
    void clientOpenGuestCreation();
    /**
     * Client: the host's cinematic camera while it shows a placed or animated
     * shot. False during ordinary play, so the guest's own view stands.
     */
    bool clientCameraOverride(CameraType &type, int &cameraId) const;

private:
    void hostNotice(HostClient &client, net::NoticeKind kind, const std::string &text);
    std::vector<CoopReadyCheck::Player> hostReadyPlayers() const;
    void clientHandleContainer(const net::ContainerView &view);
    void clientHandleReady(const net::ReadyCheck &check);
    void clientPromptReady();
    void clientHandleNotice(const net::Notice &notice);
    void clientShowRejection(const net::CommandResult &result);
    void hostSendModuleInfo(HostClient &client);
    void hostDetectModuleChange();
    std::map<uint32_t, net::EntityState> hostCaptureEntities() const;
    net::EntityState hostCaptureEntity(const Object &object) const;
    void hostPruneFallenLingers();
    net::WorldState hostCaptureWorld() const;
    void hostSendSnapshot(HostClient &client, const std::map<uint32_t, net::EntityState> &entities,
                          const net::WorldState &world);
    /** The tick's state to every guest in the module, captured once; then the tick's events, if any. */
    void hostSendTick(const std::vector<uint8_t> &eventBytes);
    /** The state the client last acknowledged, which deltas are sent against; null without one. */
    static const HostClient::Sent *hostSnapshotBase(const HostClient &client);
    std::vector<uint8_t> hostEncodeSnapshot(const HostClient &client, const HostClient::Sent &target) const;
    std::vector<uint8_t> hostEncodeSnapshot(const HostClient &client, const HostClient::Sent &target,
                                            const std::vector<uint16_t> *precomputedMasks) const;
    void hostHandleAck(HostClient &client, const net::SnapshotAck &ack);
    void hostResendSnapshots();
    void hostDropUnwelcomed();
    bool hostHoldsSnapshot(const HostClient &client) const;
    /** Whether the client has acknowledged a state of the module visit it was sent: it is in, not loading. */
    static bool hostClientLoaded(const HostClient &client);
    /** Snapshots sent to the client since the one it last acknowledged. */
    static size_t hostUnackedSnapshots(const HostClient &client);
    /** Host ticks from one snapshot to the next while this many are unacknowledged: 1 until the link looks stalled. */
    static uint32_t hostStallIntervalTicks(const HostClient &client);
    bool hostSend(HostClient &client, const std::vector<uint8_t> &data, net::SendMode mode);
    void hostLogSendQueues();
    void hostDropClient(net::ConnectionId connection, const std::string &reason);
    void hostPromptJoin();
    /** How often a player whose join request waits hears that it still does. */
    static constexpr double kJoinReminderSeconds = 60.0;
    /** The host is in play this long, with no conversation coming, before a join prompt goes up. */
    static constexpr double kJoinPromptSettleSeconds = 1.0;
    /** A conversation said to be coming holds a join prompt back this long at most. */
    static constexpr double kJoinPromptMaxDeferSeconds = 10.0;
    void hostUpdateServiceLock();
    void hostPartyDefeated();
    void hostCollectVfxEnds();
    void send(net::ConnectionId connection, const std::vector<uint8_t> &data);

    // Client
    void clientHandleMessage(const std::vector<uint8_t> &data);
    void clientEnterModule();
    void clientReceiveSnapshot(const net::Snapshot &snapshot);
    void clientSendSnapshotAck(uint32_t generation, uint32_t tick);
    void clientQueueSnapshotAck(uint32_t generation, uint32_t tick);
    void clientFlushSnapshotAck();
    void clientRepeatAck();
    /**
     * Applies \p recon; \p skipped are the states the jitter buffer passed
     * over on the way, oldest first.
     */
    void clientApplyRecon(const std::shared_ptr<const Recon> &recon,
                          const std::vector<std::shared_ptr<const Recon>> &skipped = {});
    void clientApplyDueEvents();
    void clientHandleDisconnect(const std::string &reason);
    /** Whether the "Reconnecting..." box this session put up still shows. */
    bool reconnectPromptUp() const;
    void clientUpdateReconnect();
    void clientSendHello();
    void clientTrackReceiveGap();
    void clientUpdateLogShare();
    void clientApplyEntity(const net::EntityRecord &record);
    /** A replica whose clip never reached its model (bound, or loaded, late): start it at the host's time now. */
    void clientStartMissedAnimations(uint32_t tick);
    /** Client: a clip applied some ticks after the host's state that started it goes on from where the host is into it. */
    void clientCatchUpClip(Replica &replica, Object &object);
    /**
     * Each creature's speed from the host's positions, and the walk or run a
     * copy shows while the host moves it in a loop it stands in
     * (CoopReplication::presentGait).
     */
    void clientPresentGaits(float dt);
    /** The own creature's walk, run or pause while it is predicted (CoopReplication::presentOwnGait). */
    void clientPresentOwnGait(Replica &replica);
    /** Client, each tick: non-delayed jitter smoothing for the guest's own creature when not WASD-steered. */
    void clientUpdateOwnSmoother(float dtTicks);
    /** Client, each tick: where every other creature is drawn at the playback clock's time. */
    void clientUpdateTracks(float dtTicks, bool clockSnapped);
    /** Client, per frame: those creatures' scene nodes, between this tick's place and the last one's. */
    void presentTracks(float alpha);
    uint32_t _applyingTick {0};
    uint64_t _lateAnimations {0};
    std::shared_ptr<Object> clientBind(Replica &replica);
    void clientApplyWorld(uint16_t fields, const net::WorldState &world);
    void clientApplyEvent(const net::NetEvent &event);
    void clientRetireUnbound();
    void clientMirrorParty();
    /**
     * Client, Paired Mode: the guest's character it does not play now, on
     * this screen: its partner while it plays its own character, its own
     * character while it plays the partner. Null when there is none here.
     */
    std::shared_ptr<Creature> clientPairedOther() const;
    void clientUpdateProjectiles(float dt);
    void clientClearProjectiles();
    void clientShowConversation(const net::ConversationState &conversation);
    void clientShowMovie();
    /** A finished copy of the host's movie held long enough without the host's state: let it go. */
    void clientReleaseHeldMovie();
    void clientShowPause();
    /** Battle music follows the host's: upstream's area music API, on the client's current area. */
    void clientShowBattleMusic();
    /** The area's music and ambient tracks follow the host's: upstream's Area setters, on a change only. */
    void clientShowAreaMusic();
    /** Draws the host party's traps (a guest runs no trigger updates, so its own stay hidden). */
    void clientShowTraps();
    void clientClearTraps();
    struct ClientTrap {
        net::TrapMarker marker;
        std::shared_ptr<scene::ModelSceneNode> model;
    };
    std::map<uint32_t, ClientTrap> _clientTraps;
    std::vector<net::TrapMarker> hostCaptureTraps() const;
    /** Upstream's area music starts on the guest's arrival: the host's first state of the visit. */
    void clientStartAreaMusic();
    void clientCloseContainerScreen(bool silent);
    void showNotice(net::NoticeKind kind, const std::string &text);
};

/**
 * The build identity compared in the handshake: the protocol version and a
 * hash of the engine executable, so only identical builds play together.
 */
std::string coopBuildVersion(const std::filesystem::path &executable);

/**
 * Client: what the player is told when its movement keys or a click have
 * nothing to drive (playtest 2026-10-22 row 13), or null when they do.
 * controlled is the host id the slot names, hasActor whether it is here.
 */
const char *coopNoControlNotice(uint32_t controlled, bool hasActor);

/** Free Mode: a new guest character from what character generation made. */
net::GuestCharacter coopGuestFromCharacter(Game &game, const Character &character);
/**
 * The portraits.2da row for a player's character built without a template (a
 * guest character, or a client's copy of the host's): \p portrait when it names
 * a row of \p rows, else the first row (player rows first) that shows
 * \p appearance, as character generation does; -1 when none does.
 */
int coopPortraitRow(const std::vector<Portrait> &rows, int portrait, int appearance);
/** A guest character in a few words for a button: "Bastila (Jedi Guardian, level 4)". */
std::string coopGuestSummary(const net::GuestCharacter &guest);
/** Paired mode: a level 1 guest the campaign has not seen keeps only the creation
 * kit (bounded stacks, no upgrades), no credits and at most the protagonist's XP. Other
 * characters are returned unchanged. */
net::GuestCharacter coopSanitizeNewPairedGuest(const net::GuestCharacter &guest, int32_t protagonistXP);

/**
 * Fingerprint the installs, open the transport and start a session on game.
 * Returns null with error set when the launch is invalid or the transport
 * cannot start. Nothing is created for CoopRole::None.
 */
std::shared_ptr<CoopSession> startCoopSession(Game &game, const CoopLaunch &launch, std::string &error);

/** The shared area map as the host sends it (coopmap.cpp): the explored grid and the enabled map notes. */
net::MapState coopMapState(Area &area);
/** A client applies the host's map to its own copy of the same area; false if the area or grid size differs. */
bool coopApplyMapState(Area &area, const net::MapState &state);

} // namespace game

} // namespace reone
