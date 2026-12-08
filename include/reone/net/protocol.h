/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "reone/net/bytes.h"

namespace reone {

namespace net {

/**
 * Co-op wire protocol (eval/spec/coop_net.md).
 *
 * Host-authoritative: the host simulates, clients send input commands and
 * render the snapshots the host sends back. Every message starts with a
 * MessageType byte. Every decoder rejects truncated input, trailing bytes,
 * over-long strings, oversized lists, out-of-range enums and non-finite
 * floats, so nothing malformed reaches the game.
 */

constexpr uint16_t kProtocolVersion = 31; // 31: the host tells guests each hit and miss of a player's side (EventKind::CombatText 7: the target, who dealt it, the amount, whose side and whether it missed), so a guest floats the numbers of its own hits and the other player's, which its copies of the host's vitals could not attribute; a 30 peer would refuse the event kind; 30: a spell's projectile the host releases (a thrown grenade, a power's bolt) goes to guests as a one-shot event (EventKind::SpellProjectile 6), so a guest sees a grenade fly; a 29 peer would refuse the event kind; 29: the host sends its quest journal (JournalState, id 200) and the new lines of its message log (MessageLines, id 201), so a guest's Quests and Messages screens show the campaign's (playtest 2026-12-07); a 28 peer would refuse both as message types a host may not send; 28: two-player only (issue #245): a SlotRequest carries no companion tag (Story Mode's choice), SlotStatus 5 (StandIn) is gone, and an install whose file check failed is refused as FilesUnchecked (11, detail "guest" or "host"), so a 27 peer would read a SlotRequest as malformed or the new reject as unknown; and guest client-side prediction: a Steer carries the guest's input tick it applies from and the seq of the newest start or stop it sent, and each Snapshot ends in the guest's own steering acknowledgement (OwnSteerAck: the newest input seq and tick the host stepped, whether it steers, holds or is idle, and the creature's run and walk speeds), so a guest moves its own creature at once and the host's states put it right; a 27 peer would read the extra bytes as trailing and refuse both; 27: a visual a script plays at a point (ApplyEffectAtLocation, PlayVisualAreaEffect) goes to guests as a one-shot event (EventKind::VfxAt 5), so a guest sees the Endar Spire explosions; a 26 peer would refuse the event kind; 26: kFieldProgress also carries the creature's good/evil (0-100), so a client's copy of the host's character shows the head of its alignment rather than the very-evil head of 0, and kFieldWeapons which hands' lightsabers are lit (kLitRight/kLitLeft), so a client shows their blades; a 25 peer would read both as trailing bytes; 25: the host tells a guest where its join request stands (JoinStatus, id 190: asked, accepted), so a guest accepted from the host's menus waits in the lobby knowing it, and a guest asks to be brought back beside the host's leader (Command Regroup 36, reject RegroupRefused 44), which a 24 peer would refuse as an unknown message, command or reject; 24: a guest that agreed to share its log streams it to the host (LogChunk, id 180), which a 23 host would refuse as a message type a client may not send; 23: campaign credits are part of world snapshots (kWorldCredits, bit 11); 22: paired co-op mode and companion offers and replies (171/172); 21: Bonds commands and steering carry the module generation, ready votes identify their check, and replicated identities describe saved creatures; 20: the map's return trip: a player asks for it (Command ReturnTrip 35, reject TravelRefused 43) and the world state carries the return button as the host's scripts set it (kWorldReturn, world field bit 10), which a 19 peer would refuse as an unknown command or world field; 19: MiniGameControl ends in brake (the TSL swoop jump), which an 18 peer would refuse as trailing bytes; 18: MapState's cells are upstream's AreaMapState grid (#448: (MapResX + 1) x (rows + 1) as stored, its own cell order), which a 17 peer would draw at the wrong place; 17: the world state carries the host area's battle music on/off (kWorldBattleMusic, world field bit 7), its music and ambient tracks (kWorldAreaMusic, bit 8) and the traps and mines the host's party sees (kWorldTraps, bit 9), which a 16 peer would refuse as unknown world fields; 16: the move onto upstream (modawan/master): ModuleInfo may end in the content-toggle pair (kContentTogglesMarker 0x43, the bits), and a door's transition on the wire may be kDoorOpening2 (3, upstream's second door side), so a 15 peer would refuse both as malformed; 15: creatures carry their combat queue (kFieldQueue, entity field bit 14) so a guest sees its own queued actions; 14: creatures carry the host's level-up state (kFieldProgress, entity field bit 13), so a client's HUD level-up icons match the host's, and the shared area map (MapState, id 170: the explored grid and the enabled map notes); 13: (two branch builds, never released: level-up-state-only or map-only); 12: a stand-in's template field may end in :<template> (a companion copy, or coop_shepard for the generic character), which the client builds it from; 4: VfxBegin carries a beam source; 5: guest minigames (MiniGameControl/State, MiniGameQuit); 6: text chat and pings (ChatSend/ChatMessage/PingSend/PingMarker, ids 100+), optional Hello password and Reject BadPassword (dedicated hosts); 7: the conversation carries the script's placeable camera (SetDialogPlaceableCamera); 8: (two branch builds, never released: faction-only or stealth-only); 9: creatures carry their faction (kFieldFaction, entity field bit 11) and the host sends its reputation table (ReputationTable, id 120), plus Stealth Mode (Command Stealth 33, entity flag Stealthed bit 6, rejects StealthUnavailable 40/StealthInCombat 41); 10: (three branch builds, never released: control-only, scenes-only or presence-only); 11: direct steering for a guest's movement keys (Steer, id 130), entity flag AutoCombat bit 7, creatures carry a look (kFieldLook, entity field bit 12: a player's name and chat colour, and the head, body and extra equipment of a stand-in), reject ItemEquippedByPlayer 42

/** A client message is small: a hello, a slot request or one command. */
constexpr size_t kMaxClientMessageBytes = 2048;
/** A full snapshot of a large area stays well under this. */
constexpr size_t kMaxHostMessageBytes = 1024 * 1024;
constexpr size_t kMaxStringBytes = 128;
constexpr size_t kMaxEntities = 4096;
constexpr size_t kMaxEvents = 1024;
constexpr size_t kMaxReplies = 64;
constexpr size_t kMaxPartyEntries = 16;
constexpr size_t kMaxTrapMarkers = 64;
constexpr size_t kMaxContainerItems = 256;
constexpr size_t kMaxReadyPlayers = 16;
constexpr size_t kMaxInventoryItems = 1024;
constexpr size_t kMaxSheetEntries = 1024; // feats or powers on a character sheet
constexpr size_t kMaxSheetEquipment = 24;
/** Log sharing: one chunk of a guest's log may be larger than a client's other messages. */
constexpr size_t kMaxLogChunkBytes = 8192;
/** The text one LogChunk carries at most (the message less its header). */
constexpr size_t kMaxLogChunkText = kMaxLogChunkBytes - 64;
/** Free Mode: a guest's character travels whole, so it may be larger than a client's other messages. */
constexpr size_t kMaxGuestCharacterBytes = 16384;
constexpr size_t kMaxGuestItems = 400;
constexpr size_t kMaxStoreItems = 400;

enum class MessageType : uint8_t {
    Hello = 1,         // client -> host
    Welcome = 2,       // host -> client
    Reject = 3,        // host -> client
    SlotRequest = 4,   // client -> host
    SlotAssign = 5,    // host -> client
    ModuleInfo = 6,    // host -> client
    Snapshot = 7,      // host -> client
    Command = 8,       // client -> host
    CommandResult = 9, // host -> client
    Bye = 10,          // either way
    Notice = 11,       // host -> client: a line for the player (refusals, who paused)
    ContainerView = 12, // host -> client: a container this client has open, and its contents
    ReadyCheck = 13,   // host -> client: the area-exit ready check
    // N3 (eval/spec/coop_online.md): snapshots travel unreliably, deltas
    // against the last one the client acknowledged; events stay reliable.
    SnapshotAck = 14,  // client -> host, unreliable: the newest snapshot the client holds
    Events = 15,       // host -> client, reliable: one tick's VFX and projectile events
    // Co-op completeness (eval/spec/coop_net.md): numbered apart from the
    // online work's so the two can grow side by side.
    SharedInventory = 20, // host -> client: the shared party inventory (Paired Mode), when it changes
    CharacterSheet = 21,  // host -> client: the sheet of the creature the client controls
    Bark = 22,            // host -> client: a one-line bark the host's HUD shows
    // Free Mode (eval/spec/coop_net.md, "Free Mode")
    GuestCharacter = 23,  // either way: a guest's own character (client: at join; host: its saved state)
    StoreView = 24,       // host -> client: the store a guest trades with, priced for them
    GuestRoster = 25,     // host -> client: every guest's name, hit points and level, for the HUD list
    Offer = 26,           // host -> client: a store or minigame prompt instead of a conversation
    BenchView = 27,       // host -> client: the workbench or lab a guest uses, with what it can do there
    // Guest minigames (swoop races, turret sequences): the host simulates, the owner steers
    MiniGameControl = 28, // client -> host: the owner's input for the running minigame
    MiniGameState = 29,   // host -> client: what a client needs to draw the running minigame
    // Text chat and pings: numbered from 100 so in-flight branches do not collide.
    ChatSend = 100,       // client -> host: a chat line to relay
    ChatMessage = 101,    // host -> client: a relayed chat line
    PingSend = 102,       // client -> host: mark a point or object in the world
    PingMarker = 103,     // host -> client: a short-lived marker to draw
    // Factions: numbered from 120 so in-flight branches do not collide.
    ReputationTable = 120, // host -> client: the host's faction reputation table, when it changes
    // Guest control (playtest 2026-10-22): numbered from 130 so in-flight branches do not collide.
    Steer = 130, // client -> host: the movement keys, as a direction and walk/run, or a stop
    // Shared map (playtest 2026-10-24): numbered from 170 so in-flight branches do not collide.
    MapState = 170, // host -> client: the current area's explored grid and enabled map notes, when they change
    PartnerChoice = 171, // host -> client: offer two paired-mode companions, or close the offer
    PartnerPick = 172,   // client -> host: select a companion from the offer
    // Log sharing (docs/COOP.md, "Sharing logs with the host"): numbered from 180 so in-flight branches do not collide.
    LogChunk = 180, // client -> host: the next lines of a guest's log, only when its player agreed to share it
    // The menu lobby: numbered from 190 so in-flight branches do not collide.
    JoinStatus = 190, // host -> client: where this player's join request stands (asked, accepted)
    // The host's logs (playtest 2026-12-07): numbered from 200 so in-flight branches do not collide.
    JournalState = 200, // host -> client: the host's quest journal, when it changes
    MessageLines = 201  // host -> client, reliable: the lines the host's message log gained (dialog, feedback, combat)
};

/** The largest message a client may send, by its leading type byte. */
inline size_t clientMessageLimit(uint8_t type) {
    if (type == static_cast<uint8_t>(MessageType::GuestCharacter)) {
        return kMaxGuestCharacterBytes;
    }
    return type == static_cast<uint8_t>(MessageType::LogChunk) ? kMaxLogChunkBytes : kMaxClientMessageBytes;
}


/** Message types a host accepts from a client. Anything else is a violation. */
bool isClientMessage(MessageType type);
/** Message types a client accepts from the host. */
bool isHostMessage(MessageType type);

/** First byte of a message, if it is a known type. */
std::optional<MessageType> peekType(const std::vector<uint8_t> &bytes);

const char *messageTypeName(MessageType type);

struct Vec3 {
    float x {0.0f};
    float y {0.0f};
    float z {0.0f};

    bool operator==(const Vec3 &o) const { return x == o.x && y == o.y && z == o.z; }
    bool operator!=(const Vec3 &o) const { return !(*this == o); }
};

// Handshake

/** Install fingerprint: hashes over chitin.key, the module list and dialog.tlk. */
struct Fingerprint {
    bool present {false};
    uint64_t key {0};
    uint64_t modules {0};
    uint64_t tlk {0};

    bool operator==(const Fingerprint &o) const {
        return present == o.present && key == o.key && modules == o.modules && tlk == o.tlk;
    }
    bool operator!=(const Fingerprint &o) const { return !(*this == o); }
};

struct Hello {
    uint16_t protocol {kProtocolVersion};
    std::string build;
    std::string mode; // "paired" (Host Co-op) or "free" (dedicated hosts); empty follows the host
    std::string playerName;
    Fingerprint k1;
    Fingerprint k2;
    // The token a previous Welcome gave this player, 0 on a first join. A
    // reconnect presenting it replaces a connection the host still thinks
    // is alive, and gets the same companion back.
    uint64_t rejoinToken {0};
    // The session password (dedicated hosts, --coop-password). Appended after
    // the other fields and sent only when set, so a Hello without one is the
    // same bytes as before and the protocol version did not change.
    std::string password;
};

struct Welcome {
    uint32_t clientId {0};
    uint32_t hostTick {0};
    uint16_t tickRate {30};
    std::string mode;
    uint64_t rejoinToken {0}; // for Hello::rejoinToken after a drop
};

enum class RejectReason : uint8_t {
    ProtocolMismatch = 1,
    BuildMismatch = 2,
    FilesMismatchK1 = 3,
    FilesMismatchK2 = 4,
    ModeMismatch = 5,
    SessionFull = 6,
    Declined = 7,
    Malformed = 8,
    Kicked = 9,
    BadPassword = 10, // the host needs a password and this one is missing or wrong
    // One side has no install fingerprint (its file check failed), so nothing
    // can be compared and the guest never joins. Detail "guest" or "host" says
    // whose (protocol 28).
    FilesUnchecked = 11
};

const char *rejectReasonName(RejectReason reason);

struct Reject {
    RejectReason reason {RejectReason::Malformed};
    std::string detail;
};

/**
 * The client asks for its place in the session. Since protocol 28 it carries
 * nothing: Host Co-op's guest brings its own character and the host gives it
 * its partner (Story Mode's companion choice went with issue #245).
 */
struct SlotRequest {
};

enum class SlotStatus : uint8_t {
    Assigned = 1, // the client controls creatureId
    Waiting = 2,  // accepted, but no companion is free yet
    Released = 3, // the companion left the party; waiting again
    Declined = 4, // the host declined the request
    // 5 was StandIn (Story Mode's stand-in outside the party); refused since protocol 28.
    Guest = 6     // the client controls creatureId, its own character, outside the party;
                  // in Paired Mode npc is its partner's roster number (-1: none)
};

const char *slotStatusName(SlotStatus status);

struct SlotAssign {
    SlotStatus status {SlotStatus::Waiting};
    int32_t npc {-1};
    uint32_t creatureId {0};
    std::string tag;
};

/** Where a player's join request stands with the host (JoinStatus). */
enum class JoinAnswer : uint8_t {
    Asked = 1,   // the host has the request and has not answered it yet
    Accepted = 2 // the host let this player in; before any module, they wait in the lobby
};

/** Host -> client: the request is with the host, or the host accepted it. A decline is a Reject. */
struct JoinStatus {
    JoinAnswer answer {JoinAnswer::Asked};
};

struct PartnerOption {
    int32_t npc {-1};
    std::string name;
};

/** A one-time offer to choose one of the two current campaign companions. */
struct PartnerChoice {
    uint32_t id {0}; // zero closes the current offer
    std::array<PartnerOption, 2> options;
};

struct PartnerPick {
    uint32_t choiceId {0};
    int32_t npc {-1};
};

/** What the client needs to build the host's player character locally. */
struct PlayerLook {
    uint32_t hostId {0};
    int32_t appearance {0};
    uint8_t gender {0};
    std::string name;
    int32_t portrait {-1}; // portraits.2da row, for the client's HUD
};

/** The host entered a module: the client loads it from its own install. */
/** Marks ModuleInfo's optional trailing content-toggle byte ('C'). */
constexpr uint8_t kContentTogglesMarker = 0x43;

struct ModuleInfo {
    uint32_t generation {0};
    std::string module;
    PlayerLook player;
    /**
     * The host's content toggles for this module (game::ContentToggles::toBits),
     * optional trailing bytes (kContentTogglesMarker, the bits) sent only when
     * set (protocol 16: a 15 peer rejects the pair, eval/spec/protocol_registry.md);
     * absent, a guest uses its own settings.
     */
    std::optional<uint8_t> contentToggles;
};

// Snapshots

/** EntityState::progress bits. */
constexpr uint8_t kProgressLevelUp = 1 << 0;
/** EntityState::goodEvil: its range and the neutral value a creature starts at. */
constexpr uint8_t kMaxGoodEvilOnWire = 100;
constexpr uint8_t kNeutralGoodEvilOnWire = 50;
/** EntityState::lit bits, with kFieldWeapons (25). */
constexpr uint8_t kLitRight = 1 << 0;
constexpr uint8_t kLitLeft = 1 << 1;

enum EntityField : uint16_t {
    kFieldIdentity = 1 << 0, // type, key, tag, template: sent once per module visit
    kFieldPosition = 1 << 1,
    kFieldFacing = 1 << 2,
    kFieldAnim = 1 << 3, // animation name and the time into it
    kFieldVitals = 1 << 4,
    kFieldWeapons = 1 << 5, // main hand, off hand and body armor templates, and which hands' lightsabers are lit (25)
    kFieldOpenLock = 1 << 6,
    kFieldDoor = 1 << 7,
    kFieldFlags = 1 << 8,
    kFieldRemoved = 1 << 9,
    kFieldTarget = 1 << 10,
    kFieldFaction = 1 << 11, // creatures: the faction the host's reputation rules use for it
    kFieldLook = 1 << 12,    // creatures: a player's name and chat colour; a stand-in's whole look
    kFieldProgress = 1 << 13, // creatures: the host's level-up state (kProgressLevelUp) and good/evil (25)
    kFieldQueue = 1 << 14,    // creatures: the front of a player character's combat queue (QueueEntry, up to kMaxQueueEntries)
    kFieldAllMask = (1 << 15) - 1
};

/** EntityState::faction of an object that has none (game::Faction::Invalid). */
constexpr uint8_t kNoFaction = 0xff;
/** The largest faction table a host sends: repute.2da rows, saved factions included. */
constexpr size_t kMaxFactions = 64;

enum EntityFlag : uint8_t {
    kFlagVisible = 1 << 0,
    kFlagSelectable = 1 << 1,
    kFlagInCombat = 1 << 2,
    kFlagInConversation = 1 << 3,
    // Map markers (eval/spec/p2_ui.md, "Party markers"): a member of the
    // host's party, and a player's character (the host's leader or a
    // connected client's).
    kFlagPartyMember = 1 << 4,
    kFlagPlayer = 1 << 5,
    kFlagStealthed = 1 << 6, // in Stealth Mode (eval/spec/stealth.md)
    kFlagAutoCombat = 1 << 7 // auto-combat is on: the player's HUD toggle shows it lit (protocol 11)
};

/** What one slot of a player character's combat queue shows on the HUD. */
enum QueueKind : uint8_t {
    kQueueNone = 0,
    kQueueAttack = 1,
    kQueueFeat = 2,  // param: the feat
    kQueueSpell = 3, // param: the power
    kQueueSwap = 4,  // a queued weapon switch
    kQueueOther = 5  // an order with no icon of its own
};

/**
 * A door's transition on the wire (kFieldDoor, second byte). Fixed values,
 * not the game's DoorTransition: 0..2 keep their meaning from before
 * upstream's two-sided doors (#357), Opening2 took the next free value.
 */
enum DoorTransitionWire : uint8_t {
    kDoorStill = 0,
    kDoorOpening1 = 1,
    kDoorClosing = 2,
    kDoorOpening2 = 3
};

constexpr uint8_t kMaxDoorState = 3;      // Closed, Opened1, Opened2, Destroyed
constexpr uint8_t kMaxDoorTransition = kDoorOpening2;

/** The HUD shows four queue slots. */
constexpr size_t kMaxQueueEntries = 4;

struct QueueEntry {
    uint8_t kind {kQueueNone};
    uint16_t param {0};

    bool operator==(const QueueEntry &o) const { return kind == o.kind && param == o.param; }
};

/** The most extra equipment slots a look names (the four in kFieldWeapons are not repeated). */
constexpr size_t kMaxLookSlots = 16;

/** Equipment in a slot kFieldWeapons does not carry (belt, implant, gloves, arms). */
struct LookSlot {
    uint8_t slot {0};
    std::string item; // template resref

    bool operator==(const LookSlot &o) const { return slot == o.slot && item == o.item; }
};

/**
 * What identifies a creature as a player's, and how a stand-in looks. Empty
 * for every other creature. The name tags, the HUD portraits of guest
 * characters and the stand-in's model are built from it on every screen.
 */
struct EntityLook {
    std::string playerName; // the player who plays this creature; empty for no player
    uint8_t colour {0};     // that player's chat colour index
    int16_t headRow {-1};   // heads.2da row, -1 for the appearance's own
    int16_t bodyVariation {-1};    // -1: from the body armour
    int16_t textureVariation {-1}; // -1: from the body armour
    std::vector<LookSlot> slots;

    bool operator==(const EntityLook &o) const {
        return playerName == o.playerName && colour == o.colour && headRow == o.headRow && bodyVariation == o.bodyVariation &&
               textureVariation == o.textureVariation && slots == o.slots;
    }
    bool operator!=(const EntityLook &o) const { return !(*this == o); }
};

/** Replicated state of one object, keyed by the host's object id. */
struct EntityState {
    uint32_t id {0};
    uint8_t type {0}; // game::ObjectType
    std::string key;  // stable load key: matches the client's own copy
    std::string tag;
    std::string resref;
    int32_t appearance {-1}; // creature appearance.2da row; -1 for non-creatures
    uint8_t gender {0};
    std::string displayName; // creature name, independent of the controlling player
    Vec3 position;
    float facing {0.0f};
    std::string anim;
    float animTime {0.0f};
    uint16_t animFlags {0}; // scene::AnimationFlags of the playing channel
    float animSpeed {1.0f};
    uint8_t animSerial {0};    // changes whenever the host (re)starts the clip, so a restart is never mistaken for a resend
    uint32_t animSentTick {0}; // host bookkeeping, not on the wire: the tick animTime was taken at
    float animLength {0.0f};   // host bookkeeping, not on the wire: playing clip length in seconds
    bool animFinished {false}; // host bookkeeping, not on the wire: channel has stopped advancing
    int16_t hp {0};
    int16_t maxHp {0};
    bool dead {false};
    std::string rightWeapon;
    std::string leftWeapon;
    std::string armor;
    std::string headgear; // head slot: masks and helmets show on the model
    uint8_t lit {0};      // kLitRight | kLitLeft: the lightsaber in that hand is lit, its blade shown (25)
    bool open {false};
    bool locked {false};
    uint8_t doorState {0};
    uint8_t doorTransition {0};
    uint8_t flags {0};
    uint32_t attackTarget {0};
    // The host's reputationFaction() of a creature: party members and
    // guests are the player faction. kNoFaction for everything else.
    uint8_t faction {kNoFaction};
    EntityLook look;
    uint8_t progress {0}; // creatures: kProgressLevelUp when the host says a level is due
    // Creatures: the host's good/evil, 0-100 (25). It picks the head's and body's alignment
    // textures; a client's own copy of a creature without a template would otherwise be 0.
    uint8_t goodEvil {kNeutralGoodEvilOnWire};
    // Creatures: the first actions of a player character's combat queue while it fights (empty
    // otherwise), so the guest's HUD shows what the host will run for it.
    std::vector<QueueEntry> queue;
};

/** One entity in a snapshot: the id and the fields that changed. */
struct EntityRecord {
    uint16_t fields {0};
    EntityState state;
};

enum WorldField : uint16_t {
    kWorldScreen = 1 << 0,
    kWorldFade = 1 << 1,
    kWorldMovie = 1 << 2,
    kWorldCamera = 1 << 3,
    kWorldConversation = 1 << 4,
    kWorldParty = 1 << 5,
    kWorldPause = 1 << 6, // tactical pause and who paused
    kWorldBattleMusic = 1 << 7, // the host area's battle music on or off
    kWorldAreaMusic = 1 << 8,   // the host area's music and ambient tracks (17)
    kWorldTraps = 1 << 9,       // the traps and mines the host's party sees (17)
    kWorldReturn = 1 << 10,     // the map's return button as the host's scripts set it (20)
    kWorldCredits = 1 << 11,
    kWorldAllMask = (1 << 12) - 1
};

/**
 * The host area's music and ambient settings as upstream's Area holds them
 * (ambientmusic.2da / ambientsound.2da rows), which scripts change
 * (MusicBackgroundChangeDay, MusicBattleChange, AmbientSoundChangeDay...).
 */
struct AreaMusicState {
    int32_t musicDay {0};
    int32_t musicNight {0};
    int32_t musicBattle {0};
    int32_t musicDelay {0};
    bool musicPlaying {false};
    int32_t ambientDay {0};
    int32_t ambientNight {0};
    int32_t ambientDayVolume {0};
    bool ambientPlaying {false};

    bool operator==(const AreaMusicState &o) const {
        return musicDay == o.musicDay && musicNight == o.musicNight && musicBattle == o.musicBattle &&
               musicDelay == o.musicDelay && musicPlaying == o.musicPlaying && ambientDay == o.ambientDay &&
               ambientNight == o.ambientNight && ambientDayVolume == o.ambientDayVolume && ambientPlaying == o.ambientPlaying;
    }
    bool operator!=(const AreaMusicState &o) const { return !(*this == o); }
};

/** A trap or mine trigger the host's party sees: shown on every guest. */
struct TrapMarker {
    uint32_t id {0};       // the host's trigger
    int16_t trapType {0};  // traps.2da row
    Vec3 position;

    bool operator==(const TrapMarker &o) const { return id == o.id && trapType == o.trapType && position == o.position; }
    bool operator!=(const TrapMarker &o) const { return !(*this == o); }
};

struct ConversationState {
    bool active {false};
    uint8_t kind {0}; // 0 dialog, 1 computer
    std::string dialog;
    int32_t entry {-1};
    uint32_t owner {0};
    std::string speaker;
    std::vector<int32_t> replies; // reply node indices, in list order
    bool entryEnded {false};
    int32_t placeableCamera {-1}; // SetDialogPlaceableCamera's camera, -1 for the node's own camera

    bool operator==(const ConversationState &o) const {
        return active == o.active && kind == o.kind && dialog == o.dialog && entry == o.entry &&
               owner == o.owner && speaker == o.speaker && replies == o.replies && entryEnded == o.entryEnded &&
               placeableCamera == o.placeableCamera;
    }
    bool operator!=(const ConversationState &o) const { return !(*this == o); }
};

/** The map's return button (SetReturnStrref), as the host's scripts last set it (kWorldReturn). */
struct ReturnOption {
    bool offered {true};
    int32_t strRef {0};
    int32_t queryStrRef {0};

    bool operator==(const ReturnOption &o) const {
        return offered == o.offered && strRef == o.strRef && queryStrRef == o.queryStrRef;
    }
    bool operator!=(const ReturnOption &o) const { return !(*this == o); }
};

struct PartyEntry {
    int8_t npc {-1};
    uint32_t id {0};

    bool operator==(const PartyEntry &o) const { return npc == o.npc && id == o.id; }
};

struct CreditsState {
    uint32_t sequence {0}; // zero means the overlay is closed
    bool transparentBackground {false};
    std::string music;

    bool operator!=(const CreditsState &other) const {
        return sequence != other.sequence || transparentBackground != other.transparentBackground || music != other.music;
    }
};

struct WorldState {
    uint8_t screen {0}; // game::Game::Screen
    float fadeOpacity {0.0f};
    Vec3 fadeColor;
    bool movie {false};
    std::string movieName; // the movie the host is playing, from the client's own install
    uint8_t cameraType {0};
    uint32_t cameraId {0};
    ConversationState conversation;
    std::vector<PartyEntry> party;
    uint32_t leader {0};
    bool paused {false};
    std::string pausedBy; // player name
    bool battleMusic {false}; // the host's current area has its battle music on
    AreaMusicState areaMusic; // the host's current area's music and ambient tracks
    std::vector<TrapMarker> traps; // at most kMaxTrapMarkers, by host id
    ReturnOption returnOption; // the map's return button
    CreditsState credits;
};

enum class EventKind : uint8_t {
    VfxBegin = 1,  // one of our fire-and-forget rows (hit sparks): handle, row, a: target (0: at location),
                   // location, facing; b and flags are 0 (since 16; they named a beam source before)
    VfxEnd = 2,    // handle: a VfxBegin's request or a VfxApply's application ended
    Projectile = 3, // a: attacker, b: target, flags: bit0 offhand, bit1 miss
    VfxApply = 4,  // upstream's VisualEffect applied on the host (16): handle, row, a: target (0: the area),
                   // b: its source (beam effector or creator, 0: none), flags: the source's BodyNode (0-4),
                   // mode: bits 0-1 duration type (0 instant, 1 temporary, 2 permanent), bit 2 a miss,
                   // duration: seconds, location: a miss's point
    VfxAt = 5,     // a visual a script played once at a point on the host (27): row, location; handle 0.
                   // The guest plays it with the same code (Area::presentVisualAt): its location model and impact sound
    SpellProjectile = 6, // a spell's projectile released on the host (30): row: the spell, a: caster, b: target (0: none),
                         // location: where it flies to, mode: its ProjectilePathType, duration: its flight in seconds; handle 0.
                         // The guest flies it with the same code (IProjectiles::beginSpell, releaseSpell)
    CombatText = 7       // a hit or a miss by a player's side on the host (31): a: target, b: who dealt it,
                         // row: the amount (0 for a miss), flags: kCombatTextSideMask (whose side b is on) and
                         // kCombatTextMiss; handle 0. The guest floats the number or "Miss" over its copy of a
};

/** The largest ProjectilePathType a SpellProjectile may name (game::ProjectilePathType::Grenade). */
constexpr uint8_t kMaxProjectilePath = 11;
/** The longest flight a SpellProjectile may carry, in seconds. */
constexpr float kMaxProjectileSeconds = 60.0f;

/** CombatText flags: the side of the creature that dealt it, and a miss. */
constexpr uint8_t kCombatTextSideMask = 0x03;
constexpr uint8_t kCombatTextHostSide = 1;  // the host's character or one of its companions
constexpr uint8_t kCombatTextGuestSide = 2; // a guest's character or its paired partner
constexpr uint8_t kCombatTextMiss = 0x04;

/** VfxApply mode bits. */
constexpr uint8_t kVfxApplyDurationMask = 0x03;
constexpr uint8_t kVfxApplyMiss = 0x04;

/** The largest BodyNode a VfxBegin may name (game::BodyNode::HandRight). */
constexpr uint8_t kMaxVfxBodyNode = 4;

struct NetEvent {
    EventKind kind {EventKind::VfxBegin};
    uint32_t handle {0};
    uint32_t row {0};
    uint32_t a {0};
    uint32_t b {0};
    Vec3 location;
    float facing {0.0f};
    uint8_t flags {0};
    uint8_t mode {0};       // VfxApply
    float duration {0.0f};  // VfxApply
};

/**
 * The host's word on the receiving client's own steering, at a snapshot's
 * tick (protocol 28): the client starts from its creature's state in that
 * snapshot and replays the steering inputs the host has not stepped yet.
 */
struct OwnSteerAck {
    uint32_t seq {0};  // newest Steer seq the host applied
    uint32_t tick {0}; // newest input tick the host stepped (or stopped at)
    uint8_t state {0}; // 0 idle, 1 steering, 2 held (the host owns its movement)
    float runSpeed {0.0f};  // m/s of a run step (the walk speed when it may not run)
    float walkSpeed {0.0f}; // m/s of a walk step

    bool operator==(const OwnSteerAck &o) const {
        return seq == o.seq && tick == o.tick && state == o.state && runSpeed == o.runSpeed && walkSpeed == o.walkSpeed;
    }
};

constexpr uint8_t kOwnSteerStates = 3;

/**
 * The replicated state at one host tick, as a delta against the snapshot
 * of baseTick the client acknowledged (0: against nothing, a full one).
 * Sent unreliably: a lost one is superseded by the next, and the host keeps
 * sending against the last acknowledged base until a newer ack arrives.
 */
struct Snapshot {
    uint32_t tick {0};
    uint32_t generation {0};
    uint32_t baseTick {0};
    uint16_t worldFields {0};
    WorldState world;
    std::vector<EntityRecord> entities;
    OwnSteerAck own; // the receiving client's own steering (protocol 28)

    bool full() const { return baseTick == 0; }
};

/** Client -> host: the newest snapshot the client has decoded and keeps as a base. */
struct SnapshotAck {
    uint32_t generation {0};
    uint32_t tick {0};
};

/** The events of one host tick, sent reliably next to its snapshot. */
struct EventBatch {
    uint32_t generation {0};
    uint32_t tick {0};
    std::vector<NetEvent> events;
};

// Input

enum class CommandType : uint8_t {
    MoveTo = 1,
    Attack = 2,
    UseObject = 3,
    OpenDoor = 4,
    Cancel = 5,
    UseItem = 6,
    UseFeat = 7,
    UsePower = 8,
    UseSkill = 9, // param: skill id, on a door, placeable or mine (Security on a locked door)
    // Session requests (N2): not orders for the creature, so they need no slot.
    Ready = 10,          // param: 1 ready, 0 not ready, for the running area-exit check
    Pause = 11,          // param: 1 pause, 0 resume
    TakeItem = 12,       // target: the container this client has open; param: host item id, 0 for all
    CloseContainer = 13, // target: the container this client has open
    PickSlot = 14,       // item: companion tag wanted when the current one is gone
    // Orders for the companion itself (co-op completeness)
    Equip = 15,          // param: host item id from the shared inventory, 0 to clear; item: the slot number
    LevelUp = 16,        // item: the level's choices (coopprogress.h)
    // Free Mode stores: target the store, param the host item id
    StoreBuy = 17,
    StoreSell = 18,
    StoreClose = 19,
    // Free Mode prompts (design, "Store and minigame prompts for non-hosts")
    OfferAnswer = 20,    // target: the NPC of the pending offer; param: 1 yes, 0 no
    PazaakResult = 21,   // param: the credits the guest won (+) or lost (-) at its own Pazaak table
    PickReply = 22,      // param: the reply row, in a terminal session the host handed to this player
    // Orders from the HUD and key binds (input audit, eval/spec/coop_input_audit.md)
    SwitchWeapons = 23,  // the weapon-set swap
    AutoCombat = 24,     // param: 1 on, 0 off (the HUD's AI toggle)
    SetMine = 25,        // param: host item id of the mine; point: where to lay it
    DisarmTrap = 26,     // target: the detected trap trigger to disarm
    // Workbenches and lab stations (Free and Story Mode guests); target is the bench this guest has open
    BenchUpgrade = 27,   // param: host id of the item to upgrade; item: decimal host id of the upgrade part to install
    BenchRemove = 28,    // param: host id of the item; item: decimal slot index (BenchItem::slots) to empty
    BenchCraft = 29,     // param: material (0 components, 1 chemicals); item: the recipe's template
    BenchBreak = 30,     // param: host id of the item to break down
    BenchClose = 31,
    MiniGameQuit = 32,   // the owner of the running minigame leaves it
    Stealth = 33,        // param: 1 enter Stealth Mode, 0 leave it (eval/spec/stealth.md)
    SelectMode = 34,     // item: "implant" (param: implant mode 1-4) or "behavior" (param: party AI style); a form is UsePower with a form row
    ReturnTrip = 35,     // the map's return button pressed and confirmed: the host starts the trip's ready check (protocol 20)
    Regroup = 36         // bring this player's character back beside the host's leader (stuck behind a door; protocol 25)
};

const char *commandTypeName(CommandType type);

/** One input command. The host checks it against the sender's creature. */
struct Command {
    uint32_t seq {0};
    CommandType type {CommandType::Cancel};
    uint32_t actor {0};  // host id of the creature the client claims to control
    uint32_t target {0}; // host id, 0 for none
    Vec3 point;
    bool run {true};
    int32_t param {0};  // feat, spell or skill id
    std::string item;   // item tag or template for UseItem
    uint32_t generation {0}; // module visit that supplied actor/target IDs
};

enum class CommandReject : uint8_t {
    None = 0,
    NoSlot = 1,          // the client controls nothing yet
    NotControlled = 2,   // actor is not the client's creature
    ActorUnavailable = 3, // dead, gone, or not in the area
    TargetInvalid = 4,
    TargetTooFar = 5,
    PointInvalid = 6,
    Busy = 7,            // a conversation, cutscene or load is running
    RateLimited = 8,
    NotSupported = 9,
    ItemUnavailable = 10,
    FeatUnavailable = 11,
    PowerUnavailable = 12,
    SkillUnavailable = 13,
    HostLeadsConversation = 14, // "The host leads conversations"
    StoreUnavailable = 15,      // a store or minigame NPC: no guest flow yet
    PauseDisabled = 16,         // host option "No pause in co-op"
    PauseCooldown = 17,         // host's per-player pause cooldown
    NoReadyCheck = 18,          // an answer with no check running
    HostOnlyTransitions = 19,   // host option "Host-only transitions"
    ContainerNotOpen = 20,      // take/close for a container this client does not have open
    LevelUpUnavailable = 21,    // no level due, or the host's level is the cap
    LevelUpInvalid = 22,        // a choice the rules do not allow
    EquipRejected = 23,         // the item does not go in that slot for this character
    NotHandedOver = 24,         // a story terminal the host has not handed to this player
    NotEnoughCredits = 25,      // Free Mode: the guest's own credits do not cover it
    StoreClosed = 26,           // Free Mode: no store open for this guest, or it does not trade that way
    NoOffer = 27,               // an answer or a result with no matching prompt
    GuestsCannotRace = 28,      // module minigames (swoop races, turrets) are the host's
    NotYourTerminal = 29,       // a reply pick with no terminal session handed to this player
    ClassLocked = 30,           // a level-up into a class the story or prestige unlock has not opened for this character
    ClassAlignment = 31,        // a prestige class the character's alignment does not qualify for
    ClassSlotsFull = 32,        // a level-up into a new class with no class slot free
    BenchClosed = 33,           // no workbench or lab open for this guest, or it does not do that
    UpgradeIncompatible = 34,   // the part does not fit the item, or the slot is taken
    NotEnoughMaterial = 35,     // not enough components or chemicals
    SkillTooLow = 36,           // the crafter's skill does not reach the recipe
    NotBreakable = 37,          // the item cannot be broken down, or has nothing to remove
    NotYourMiniGame = 38,       // a minigame command from a player who is not driving it
    MiniGameBusy = 39,          // a minigame is running already, or the host does not allow guest minigames now
    StealthUnavailable = 40,    // no stealth unit equipped, or no points in Stealth (TLK 38062)
    StealthInCombat = 41,       // "You cannot enter stealth mode while in combat." (TLK 1452)
    ItemEquippedByPlayer = 42,  // Story Mode bench: another player has that item equipped (protocol 11)
    TravelRefused = 43,         // the map's return: travel is refused on the host or the return is not offered (protocol 20)
    RegroupRefused = 44         // no regroup now (combat, a scene, a transition, the cooldown, no free spot); a Notice says why (protocol 25)
};

const char *commandRejectName(CommandReject reason);

struct CommandResult {
    uint32_t seq {0};
    bool accepted {false};
    CommandReject reason {CommandReject::None};
    uint32_t hostTick {0};
};

struct Bye {
    std::string reason;
};

enum class NoticeKind : uint8_t {
    Info = 0,
    Refusal = 1,
    Pause = 2,
    Defeat = 3, // the whole party is down; the host is choosing (text empty: it chose)
    // Free Mode terminals (design, "Computer terminals" item 5)
    TerminalRead = 4,   // read an info-only terminal on your own screen: "<host object id> <dialog>"
    TerminalControl = 5 // you make the choices in the host's terminal session now ("on"), or no longer ("off")
};

/** A line the client shows its player (a refusal, who paused). */
struct Notice {
    NoticeKind kind {NoticeKind::Info};
    std::string text;
};

struct ContainerItem {
    uint32_t id {0}; // host item id
    std::string resref;
    std::string tag;
    uint16_t stack {1};
};

/**
 * A container the client has open (design items 14-15). The host owns the
 * contents; it resends them whenever they change while the screen is open,
 * so every viewer's list stays live. open false closes the client's screen.
 */
struct ContainerView {
    uint32_t container {0};
    bool open {true};
    std::vector<ContainerItem> items;
};

enum class ReadyState : uint8_t {
    Idle = 0,      // no check running (the last one ended)
    Active = 1,    // waiting for answers
    Passed = 2,    // the party moves
    Cancelled = 3  // not enough players ready in time, or the exit went away
};

enum class ReadyAnswer : uint8_t {
    Pending = 0,
    Ready = 1,
    NotReady = 2
};

struct ReadyPlayer {
    std::string name;
    ReadyAnswer answer {ReadyAnswer::Pending};
    bool busy {false}; // in a menu or conversation: gets the prompt on return
};

/** The area-exit ready check (design item 8), sent whenever it changes. */
struct ReadyCheck {
    uint32_t id {0};
    ReadyState state {ReadyState::Idle};
    std::string initiator;
    std::string destination; // module name
    uint16_t secondsLeft {0};
    std::vector<ReadyPlayer> players;
};

/** InventoryItem::flags */
constexpr uint8_t kInventoryUsable = 1 << 0; // has an Activate Item power (medpacs, grenades, shields)

struct InventoryItem {
    uint32_t id {0}; // host item id
    std::string resref;
    uint16_t stack {1};
    uint8_t flags {0};
};

/** The shared party inventory (design item 4), resent whenever it changes. */
struct SharedInventory {
    uint32_t owner {0}; // the host creature holding it (the player character)
    int32_t credits {0};
    std::vector<InventoryItem> items;
};

struct SheetClass {
    int16_t clazz {0};
    int16_t level {0};
};

struct SheetEquipment {
    uint8_t slot {0};
    uint32_t id {0}; // host item id
    std::string resref;
};

/**
 * What the client's character, equipment and level-up screens need of the
 * creature it controls, resent whenever it changes. levelUp: a level is
 * due and the host's cap allows it (design item 5).
 */
struct CharacterSheet {
    uint32_t creature {0};
    int32_t xp {0};
    bool levelUp {false};
    std::vector<SheetClass> classes;
    uint8_t abilities[6] {};
    uint8_t skills[8] {};
    std::vector<uint16_t> feats;
    std::vector<uint16_t> spells;
    int16_t baseHp {0};
    int16_t baseFp {0};
    std::vector<SheetEquipment> equipment;
};

/** A guest's item: slot is an equipment slot, or kGuestInventory for the bag. */
constexpr uint8_t kGuestInventory = 255;

struct GuestItem {
    std::string resref;
    uint16_t stack {1};
    uint8_t slot {kGuestInventory};
    uint32_t upgrades {0};       // installed upgrade rows (upgrade.2da bits), set at a workbench
    int16_t modelVariation {-1}; // a lightsaber's blade colour from a colour crystal, or -1
};

/**
 * Free Mode: a guest's own character (design, "Guest characters"), saved on
 * the guest's machine in this same encoding. The host checks it on join and
 * sends it back as it changes, so the guest's file stays current.
 */
struct GuestCharacter {
    std::string name;
    int32_t appearance {0};
    uint8_t gender {0};
    int32_t portrait {-1};
    std::vector<SheetClass> classes;
    uint8_t abilities[6] {};
    uint8_t skills[8] {};
    std::vector<uint16_t> feats;
    std::vector<uint16_t> spells;
    int32_t xp {0};
    int32_t credits {0};
    int16_t baseHp {0};
    int16_t currentHp {0};
    int16_t baseFp {0};
    uint8_t goodEvil {50};
    std::vector<GuestItem> items;
    int32_t components {0}; // crafting material this guest holds (Free Mode: not the party's)
    int32_t chemicals {0};
};

struct StoreEntry {
    uint32_t id {0}; // host item id: the store's, or the guest's for selling
    std::string resref;
    uint16_t stack {1};
    int32_t price {0};
};

/** Free Mode: the store a guest trades with, resent after each trade; open false closes it. */
struct StoreView {
    uint32_t store {0};
    bool open {true};
    int32_t credits {0};
    std::vector<StoreEntry> stock;
    std::vector<StoreEntry> sellable;
};

constexpr size_t kMaxBenchItems = 128;
constexpr size_t kMaxBenchSlots = 8;
constexpr size_t kMaxBenchCandidates = 64;
constexpr size_t kMaxBenchRecipes = 192;
constexpr size_t kMaxBenchBreakdown = 256;
constexpr size_t kMaxBenchParts = 128;

enum class BenchKind : uint8_t {
    Workbench = 1, // upgrades, and crafting and breakdown of both materials
    Lab = 2        // crafting and breakdown with chemicals
};

/** A slot of an upgradeable item and the inventory parts that could go in it now. */
struct BenchSlot {
    uint8_t type {0};            // upgradetypes.2da row the slot takes
    bool color {false};          // a lightsaber's colour crystal slot
    int16_t installedRow {-1};   // upgrade.2da row in it, or -1
    std::vector<uint32_t> candidates; // host ids of BenchView::parts that fit
};

struct BenchItem {
    uint32_t id {0};
    std::string resref;
    uint8_t category {0}; // UpgradeCategory: 1 lightsaber, 2 ranged, 3 melee, 4 armor
    bool equipped {false};
    uint32_t upgrades {0};
    int16_t modelVariation {-1};
    std::vector<BenchSlot> slots;
};

struct BenchBreakdown {
    uint32_t id {0};
    std::string resref;
    uint16_t stack {1};
    uint16_t yield {0};   // what breaking one down gives this crafter
    uint8_t material {0}; // 0 components, 1 chemicals
};

struct BenchRecipe {
    std::string resref;
    uint8_t material {0};
    int32_t cost {0};
    bool skilled {false};
    bool affordable {false};
};

/**
 * Workbenches and lab stations for a guest: what they may upgrade, break down and make, all
 * computed on the host (Free Mode from the guest's own bag, Story Mode from the shared
 * inventory). Resent after each command; open false closes it.
 */
struct BenchView {
    uint32_t bench {0};
    BenchKind kind {BenchKind::Workbench};
    bool open {true};
    int32_t components {0};
    int32_t chemicals {0};
    std::vector<BenchItem> items;
    std::vector<StoreEntry> parts; // upgrade parts in the inventory (price unused, 0)
    std::vector<BenchBreakdown> breakdown;
    std::vector<BenchRecipe> recipes;
};

/** Limits on a minigame input: nothing outside them is ever sent. */
constexpr float kMaxMiniGameDelta = 45.0f; // degrees of one-shot aim in a message
constexpr size_t kMaxMiniGameActors = 160;
constexpr size_t kMaxMiniGameAnimations = 64;
constexpr size_t kMaxMiniGameSounds = 16;

/**
 * Client -> host: the input of the player who owns the running minigame (a guest racing
 * a swoop or aiming a turret the host handed over). The host uses the newest one it has;
 * input that stops arriving decays to neutral. Mirrors MinigameInput (steer, fire, turret
 * aim directions and one-shot aim deltas).
 */
struct MiniGameControl {
    uint32_t seq {0};     // rises with each message; an old one is dropped
    float steer {0.0f};   // -1 left .. +1 right
    bool fire {false};
    float pitchRate {0.0f}; // -1 .. +1, the turret's aim keys
    float yawRate {0.0f};
    float pitchDelta {0.0f}; // degrees, one shot (mouse)
    float yawDelta {0.0f};
    bool brake {false};   // the swoop's brake key held: the TSL jump (OnBrake runs once per press)
};

/**
 * The guest's movement keys (WASD, mouse-look walk): the host moves the
 * guest's creature through the same direct control its own keys use
 * (Area::moveCreature at the creature's own walk or run speed), each tick
 * until a stop or until updates stop coming (kSteerTimeoutSeconds). Sent
 * when the direction or the gait changes and as a keepalive while moving;
 * the newest seq wins, so updates may travel unreliably.
 */
struct Steer {
    uint32_t seq {0};
    uint32_t actor {0};   // host id of the creature the client steers
    bool moving {false};  // false: stop
    float facing {0.0f};  // radians, as Player::requestedMove: direction (-sin, cos)
    bool run {true};
    uint32_t generation {0}; // module visit that supplied the actor ID
    uint32_t tick {0};       // the client's input tick this applies from (protocol 28: the host steps in that order)
    /**
     * Protocol 28: the seq of the newest start or stop sent up to this one
     * (both go reliably; this one's own seq when it is one; 0: none since
     * the client joined). The host drops a steer that overtook that one
     * until it is in, so a keepalive never resumes a run the client had let
     * go of. A change is not named: a keepalive carries all the keys.
     */
    uint32_t reliableSeq {0};
};

/** The largest Steer.tick a decode accepts: half the range, so the host's tick arithmetic never wraps. */
constexpr uint32_t kMaxSteerTick = 0x7FFFFFFFu;

/** A steering creature with no update for this long stops on its own. */
constexpr float kSteerTimeoutSeconds = 0.4f;
/**
 * Steer messages a client is expected to send per second at most. More than
 * this (a stalled link delivering seconds of them at once) is counted, never
 * dropped: the newest seq always wins.
 */
constexpr int kMaxSteersPerSecond = 40;

enum class MiniGameKind : uint8_t {
    SwoopRace = 1,
    Turret = 2
};

enum class MiniGameRole : uint8_t {
    Player = 0,
    Enemy = 1,   // a rival, a pad or a turret target
    Obstacle = 2
};

/** A unit rotation (x, y, z, w), sent as four 16-bit fractions. */
struct MiniGameRotation {
    float x {0.0f};
    float y {0.0f};
    float z {0.0f};
    float w {1.0f};
};

/** An animation the minigame's scripts played (or removed) on an actor's models since the last state. */
struct MiniGameAnimation {
    enum Flags : uint8_t {
        Looping = 1,
        Queue = 2,
        Overlay = 4,
        Remove = 8
    };
    uint16_t actor {0}; // index into MiniGameState::actors
    std::string name;
    uint8_t flags {0};
};

struct MiniGameActorState {
    MiniGameRole kind {MiniGameRole::Enemy};
    int16_t hp {0};
    bool dead {false};
    Vec3 position;
    MiniGameRotation rotation; // the actor's track frame (a swoop's hook, a fighter's heading)
};

/**
 * Host -> client: the running minigame, about ten times a second, for the client to draw
 * (and for the results). `owner` names the player driving it, empty for the host.
 */
struct MiniGameState {
    bool active {true}; // false once it has ended
    MiniGameKind kind {MiniGameKind::SwoopRace};
    std::string module;
    std::string owner;
    uint32_t tick {0};      // simulation ticks since it started
    float elapsed {0.0f};   // seconds
    float speed {0.0f};     // the swoop's current speed
    Vec3 offset;            // the player's offset from its track (the turret's aim in degrees)
    int16_t hp {0};
    int16_t maxHp {0};
    bool finished {false};  // the player's part is over (ended, or killed)
    bool quit {false};      // the owner left it
    bool firing {false};    // the player's fire input this tick (clients draw its shots)
    uint32_t controlSeq {0}; // the owner's newest MiniGameControl the host has used (0: none)
    int32_t prize {0};      // credits this player was paid, set on the final message
    std::vector<MiniGameActorState> actors;
    std::vector<MiniGameAnimation> animations; // in the order the scripts played them
    std::vector<std::string> sounds;           // sound resrefs the host played since the last state
};

struct GuestRosterEntry {
    std::string name;
    int16_t hp {0};
    int16_t maxHp {0};
    uint8_t level {1};
    bool present {true}; // in the world now (not away for a scene)
};

/** Free Mode: the guests the HUD lists beside the party portraits (design, "HUD"). */
struct GuestRoster {
    std::vector<GuestRosterEntry> entries;
};

enum class OfferKind : uint8_t {
    None = 0,
    Store = 1,   // "Browse store"
    Pazaak = 2,  // "Play Pazaak"
    MiniGame = 3 // a minigame module (swoop race, turret): the host's only
};

/** A prompt a guest gets instead of a conversation (design, "Store and minigame prompts"). */
struct Offer {
    OfferKind kind {OfferKind::None};
    uint32_t target {0}; // the NPC
    std::string name;    // its name, for the prompt
    int32_t maximumWager {0};
};

// Chat and pings

/** The longest chat line, in UTF-8 bytes, after the host has accepted it. */
constexpr size_t kMaxChatBytes = 200;
/** The longest chat line a client may put on the wire, so the host can answer "too long" instead of dropping it. */
constexpr size_t kMaxChatWireBytes = 512;
constexpr uint8_t kChatColours = 16; // colour indices 0..15; the palette is the client's
constexpr float kMaxPingCoordinate = 100000.0f;
constexpr float kMaxPingSeconds = 60.0f;

enum class ChatChannel : uint8_t {
    All = 0,
    Team = 1 // Free Mode: the sender's own side (party or guests); Story Mode: same as All
};

/** Client -> host. The text is raw: the host validates and cleans it. */
struct ChatSend {
    ChatChannel channel {ChatChannel::All};
    std::string text;
};

/** Host -> client. sender 0 is the host. The text is already valid UTF-8 without control characters. */
struct ChatMessage {
    uint32_t sender {0};
    std::string name;
    uint8_t colour {0};
    ChatChannel channel {ChatChannel::All};
    std::string text;
};

/** Which of a guest's logs a LogChunk continues. */
enum class LogFile : uint8_t {
    Current = 0, // this run's engine.log, as it grows
    Previous = 1 // the run before's (engine.prev.log): a crash's log survives the restart
};

/**
 * Client -> host: the next whole lines of one of a guest's logs. Each file's
 * chunks are numbered from 0 per connection, so the host refuses a gap or a
 * replay; the text is the log's bytes after redaction (cooplogshare.h).
 */
struct LogChunk {
    LogFile file {LogFile::Current};
    uint32_t seq {0};
    std::string text;
};

/** Client -> host: target 0 marks the point, otherwise the object (the host uses the object's own position). */
struct PingSend {
    Vec3 position;
    uint32_t target {0};
};

/** Host -> client: a marker for every player to draw for a few seconds. */
struct PingMarker {
    uint32_t sender {0};
    std::string name;
    uint8_t colour {0};
    Vec3 position;
    uint32_t target {0};
    std::string targetName; // empty for a bare point
    float seconds {0.0f};
};

/**
 * Host -> client: the host's reputation table, values[source][target] in
 * 0..100 (the source faction's view of the target), so a client that runs
 * no scripts sees AdjustReputation and saved reputations as the host does.
 */
struct ReputationTable {
    std::vector<std::vector<uint8_t>> values; // square, at most kMaxFactions rows
};

constexpr size_t kMaxMapColumns = 256;
constexpr size_t kMaxMapRows = 256;
constexpr size_t kMaxMapNotes = 128;

/**
 * Host -> client: the explored grid of the area the host is in (the union of
 * every player's reveals) and the tags of the waypoints whose map note is
 * enabled. Presentation only: a client never reveals cells of its own.
 */
struct MapState {
    std::string area;
    uint16_t columns {0};
    uint16_t rows {0};
    std::vector<uint8_t> cells; // AreaMapState::bytes(): one bit per stored cell, row-major, least significant bit first: (columns * rows + 7) / 8 bytes
    std::vector<std::string> notes; // tags of enabled map notes
};

/** True for well-formed UTF-8 (no overlong forms, surrogates or code points past U+10FFFF). */
bool validUtf8(const std::string &text);

/** A one-line bark on the host's HUD (BarkString and friends). */
struct Bark {
    std::string text;
    float duration {0.0f};
};

constexpr size_t kMaxJournalQuests = 512;
constexpr size_t kMaxPlotIdBytes = 64;

/** One quest of the host's journal: its plot ID, the entry it is at and when it got there. */
struct JournalQuest {
    std::string plotId;
    int32_t state {0};
    uint32_t date {0};
    uint32_t time {0};

    bool operator==(const JournalQuest &o) const {
        return plotId == o.plotId && state == o.state && date == o.date && time == o.time;
    }
    bool operator!=(const JournalQuest &o) const { return !(*this == o); }
};

/**
 * Host -> client: the host's quest journal, in the order the quests arrived.
 * A client runs no scripts, so AddJournalQuestEntry and a conversation's
 * quest entries happen only on the host; this is what the client's journal
 * shows.
 */
struct JournalState {
    std::vector<JournalQuest> quests; // at most kMaxJournalQuests
};

constexpr size_t kMaxMessageLines = 256;
constexpr size_t kMaxMessageLineBytes = 4096;

/** A line of the host's message log. */
struct MessageLine {
    bool dialog {false}; // a conversation line (speaker and text); otherwise a feedback or combat line
    uint32_t type {0};   // MessageLog's type flags (a feedback line's)
    uint8_t style {0};   // MessageLog::Style
    uint8_t buffer {0};  // MessageLog::Buffer
    std::string speaker; // a conversation line's speaker
    std::string text;
};

/**
 * Host -> client, reliable: the lines the host's message log gained since the
 * last MessageLines this client was sent. With reset set, the lines are the
 * host's whole log, and the client's lists start over from them (a join, or
 * the host's log cleared by a load). Encoding drops control bytes other than
 * tab and line breaks from a line (a decoder refuses a line that holds one),
 * and clips each to kMaxMessageLineBytes.
 */
struct MessageLines {
    bool reset {false};
    std::vector<MessageLine> lines; // oldest first, at most kMaxMessageLines
};

// Encoding. encode* returns the whole message, type byte included.

std::vector<uint8_t> encode(const Hello &message);
std::vector<uint8_t> encode(const Welcome &message);
std::vector<uint8_t> encode(const Reject &message);
std::vector<uint8_t> encode(const SlotRequest &message);
std::vector<uint8_t> encode(const SlotAssign &message);
std::vector<uint8_t> encode(const PartnerChoice &message);
std::vector<uint8_t> encode(const PartnerPick &message);
std::vector<uint8_t> encode(const ModuleInfo &message);
std::vector<uint8_t> encode(const Snapshot &message);

/**
 * Writes a snapshot record by record, to the bytes encode(Snapshot) gives for
 * the same content, without building the Snapshot (a copy of every state it
 * carries). size() is the message's size so far, as a sender with a byte
 * budget needs it.
 */
class SnapshotWriter {
public:
    /** The bytes OwnSteerAck takes at the end of every snapshot. */
    static constexpr size_t kOwnSteerAckBytes = 17;

    SnapshotWriter(uint32_t tick, uint32_t generation, uint32_t baseTick, uint16_t worldFields, const WorldState &world,
                   const OwnSteerAck &own);

    /** One record: the fields of state named in fields (kFieldRemoved: its id alone). */
    void entity(const EntityState &state, uint16_t fields);

    /** With the own steering acknowledgement take() ends it in. */
    size_t size() const { return _writer.size() + kOwnSteerAckBytes; }
    uint16_t entities() const { return _count; }
    std::vector<uint8_t> take();

private:
    ByteWriter _writer;
    size_t _countOffset {0};
    uint16_t _count {0};
    OwnSteerAck _own;
};

/** Bytes one entity's record takes in a snapshot when it carries these fields (0 for none). */
size_t encodedEntityBytes(const EntityState &state, uint16_t fields);
std::vector<uint8_t> encode(const Command &message);
std::vector<uint8_t> encode(const CommandResult &message);
std::vector<uint8_t> encode(const Bye &message);
std::vector<uint8_t> encode(const Notice &message);
std::vector<uint8_t> encode(const ContainerView &message);
std::vector<uint8_t> encode(const ReadyCheck &message);
std::vector<uint8_t> encode(const SnapshotAck &message);
std::vector<uint8_t> encode(const EventBatch &message);
std::vector<uint8_t> encode(const SharedInventory &message);
std::vector<uint8_t> encode(const CharacterSheet &message);
std::vector<uint8_t> encode(const Bark &message);
std::vector<uint8_t> encode(const GuestCharacter &message);
std::vector<uint8_t> encode(const StoreView &message);
std::vector<uint8_t> encode(const GuestRoster &message);
std::vector<uint8_t> encode(const Offer &message);
std::vector<uint8_t> encode(const BenchView &message);
std::vector<uint8_t> encode(const MiniGameControl &message);
std::vector<uint8_t> encode(const Steer &message);
std::vector<uint8_t> encode(const MiniGameState &message);
std::vector<uint8_t> encode(const ChatSend &message);
std::vector<uint8_t> encode(const ChatMessage &message);
std::vector<uint8_t> encode(const PingSend &message);
std::vector<uint8_t> encode(const LogChunk &message);
std::vector<uint8_t> encode(const JoinStatus &message);
std::vector<uint8_t> encode(const PingMarker &message);
std::vector<uint8_t> encode(const ReputationTable &message);
std::vector<uint8_t> encode(const MapState &message);
std::vector<uint8_t> encode(const JournalState &message);
std::vector<uint8_t> encode(const MessageLines &message);

// Decoding: false for anything malformed; the output is then unspecified.

bool decode(const std::vector<uint8_t> &bytes, Hello &out);
bool decode(const std::vector<uint8_t> &bytes, Welcome &out);
bool decode(const std::vector<uint8_t> &bytes, Reject &out);
bool decode(const std::vector<uint8_t> &bytes, SlotRequest &out);
bool decode(const std::vector<uint8_t> &bytes, SlotAssign &out);
bool decode(const std::vector<uint8_t> &bytes, PartnerChoice &out);
bool decode(const std::vector<uint8_t> &bytes, PartnerPick &out);
bool decode(const std::vector<uint8_t> &bytes, ModuleInfo &out);
bool decode(const std::vector<uint8_t> &bytes, Snapshot &out);
/**
 * Why the last decode(Snapshot) on this thread failed: the section, entity
 * and field, and the reader's reason ("" after a success). For the log.
 */
const std::string &lastSnapshotDecodeError();
bool decode(const std::vector<uint8_t> &bytes, Command &out);
bool decode(const std::vector<uint8_t> &bytes, CommandResult &out);
bool decode(const std::vector<uint8_t> &bytes, Bye &out);
bool decode(const std::vector<uint8_t> &bytes, Notice &out);
bool decode(const std::vector<uint8_t> &bytes, ContainerView &out);
bool decode(const std::vector<uint8_t> &bytes, ReadyCheck &out);
bool decode(const std::vector<uint8_t> &bytes, SnapshotAck &out);
bool decode(const std::vector<uint8_t> &bytes, EventBatch &out);
bool decode(const std::vector<uint8_t> &bytes, SharedInventory &out);
bool decode(const std::vector<uint8_t> &bytes, CharacterSheet &out);
bool decode(const std::vector<uint8_t> &bytes, Bark &out);
bool decode(const std::vector<uint8_t> &bytes, GuestCharacter &out);
bool decode(const std::vector<uint8_t> &bytes, StoreView &out);
bool decode(const std::vector<uint8_t> &bytes, GuestRoster &out);
bool decode(const std::vector<uint8_t> &bytes, Offer &out);
bool decode(const std::vector<uint8_t> &bytes, BenchView &out);
bool decode(const std::vector<uint8_t> &bytes, MiniGameControl &out);
bool decode(const std::vector<uint8_t> &bytes, Steer &out);
bool decode(const std::vector<uint8_t> &bytes, MiniGameState &out);
bool decode(const std::vector<uint8_t> &bytes, ChatSend &out);
bool decode(const std::vector<uint8_t> &bytes, ChatMessage &out);
bool decode(const std::vector<uint8_t> &bytes, PingSend &out);
bool decode(const std::vector<uint8_t> &bytes, LogChunk &out);
bool decode(const std::vector<uint8_t> &bytes, JoinStatus &out);
bool decode(const std::vector<uint8_t> &bytes, PingMarker &out);
bool decode(const std::vector<uint8_t> &bytes, ReputationTable &out);
bool decode(const std::vector<uint8_t> &bytes, MapState &out);
bool decode(const std::vector<uint8_t> &bytes, JournalState &out);
bool decode(const std::vector<uint8_t> &bytes, MessageLines &out);

// Entity deltas

/** Fields of cur that differ from prev beyond the replication tolerances. */
uint16_t diffEntity(const EntityState &prev, const EntityState &cur);

/**
 * Fields of cur that differ from prev at all (the anim serial included).
 * For states that only ever change by whole fields a host sent, such as
 * two decoded snapshots.
 */
uint16_t exactDiffEntity(const EntityState &prev, const EntityState &cur);

/** World fields of cur that differ from prev at all. */
uint16_t exactDiffWorld(const WorldState &prev, const WorldState &cur);

/** Copy the world fields named in mask from src into dst. */
void mergeWorld(WorldState &dst, const WorldState &src, uint16_t mask);

/** Copy the fields named in mask from src into dst. */
void mergeEntity(EntityState &dst, const EntityState &src, uint16_t mask);

/** Facing is sent as a u16 over [0, 2pi). */
uint16_t quantizeFacing(float radians);
float dequantizeFacing(uint16_t value);

} // namespace net

} // namespace reone
