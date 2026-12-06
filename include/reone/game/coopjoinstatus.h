/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <cstdint>
#include <string>

namespace reone::game {

/**
 * Where a joining guest stands, as the host sees it (issue #168): the Co-op
 * screen's player list, the host's status lines and netstatus. It is worked
 * out from what the host already knows, so it needs no message of its own:
 * a guest character (paired and Free Mode) reaches the host when character
 * generation finishes, and a guest acknowledges a state of the module visit
 * once it has loaded it.
 */
enum class CoopGuestStage {
    Connected,         // welcomed; no module to load yet (the host is in the menus)
    Ready,             // the host is in the menus and let this player in: they join its first module (the lobby)
    CreatingCharacter, // paired and Free Mode: its character has not reached the host yet
    LoadingModule,     // sent the host's module; no state of this visit acknowledged yet
    WaitingForAnswer,  // the host has not answered its join request yet
    InGame             // has the host's current module loaded
};

struct CoopGuestStageInput {
    bool waitingForAnswer {false};
    bool accepted {false};         // the host let this player in (or asks nobody)
    bool needsCharacter {false};   // the mode uses guest characters
    bool characterReceived {false};
    uint32_t hostGeneration {0};   // the host's module visit; 0 before any module
    uint32_t moduleGeneration {0}; // the visit this guest was sent
    uint32_t loadedGeneration {0}; // the visit this guest acknowledged a state of
};

/** The answer comes first: it is the one stage the host has to act on. */
inline CoopGuestStage coopGuestStage(const CoopGuestStageInput &in) {
    if (in.waitingForAnswer) {
        return CoopGuestStage::WaitingForAnswer;
    }
    if (in.needsCharacter && !in.characterReceived) {
        return CoopGuestStage::CreatingCharacter;
    }
    if (in.hostGeneration == 0) {
        return in.accepted ? CoopGuestStage::Ready : CoopGuestStage::Connected;
    }
    if (in.loadedGeneration == in.hostGeneration) {
        return CoopGuestStage::InGame;
    }
    if (in.moduleGeneration == in.hostGeneration) {
        return CoopGuestStage::LoadingModule;
    }
    return CoopGuestStage::Connected;
}

/** A short name, for netstatus. */
inline const char *coopGuestStageName(CoopGuestStage stage) {
    switch (stage) {
    case CoopGuestStage::Ready: return "ready";
    case CoopGuestStage::CreatingCharacter: return "creatingCharacter";
    case CoopGuestStage::LoadingModule: return "loadingModule";
    case CoopGuestStage::WaitingForAnswer: return "waitingForAnswer";
    case CoopGuestStage::InGame: return "inGame";
    default: return "connected";
    }
}

/** The stage as the Co-op screen's player list says it; empty when in the game. */
inline std::string coopGuestStageText(CoopGuestStage stage, const std::string &module) {
    switch (stage) {
    case CoopGuestStage::Connected: return "connected";
    case CoopGuestStage::Ready: return "ready, joins when you start or load";
    case CoopGuestStage::CreatingCharacter: return "creating a character";
    case CoopGuestStage::LoadingModule: return module.empty() ? "loading the module" : "loading " + module;
    case CoopGuestStage::WaitingForAnswer: return "waiting for your answer";
    default: return std::string();
    }
}

/**
 * One status line on the host's screen for a guest who is not in the game
 * yet; empty once it is. The host sees who is on the way without opening the
 * Co-op screen.
 */
inline std::string coopHostGuestLine(const std::string &name, CoopGuestStage stage, const std::string &module) {
    const std::string who = name.empty() ? std::string("A player") : name;
    switch (stage) {
    case CoopGuestStage::Connected: return who + " has connected";
    case CoopGuestStage::Ready: return who + " is ready and joins when you start or load a game";
    case CoopGuestStage::CreatingCharacter: return who + " is creating a character";
    case CoopGuestStage::LoadingModule: return who + " is loading " + (module.empty() ? std::string("the module") : module);
    case CoopGuestStage::WaitingForAnswer: return who + " is waiting for you to accept them";
    default: return std::string();
    }
}

/**
 * No dot, then one, two and three in turn, two steps a second, padded to
 * three characters so a centred line keeps its width: it moves while work
 * goes on.
 */
inline std::string coopProgressDots(double seconds) {
    const size_t steps = seconds > 0.0 ? static_cast<size_t>(seconds * 2.0) % 4 : 0;
    return std::string(steps, '.') + std::string(3 - steps, ' ');
}

/**
 * The guest's line while its files are checked before it connects. The
 * total is not known before the scan ends, so it counts what is done.
 */
inline std::string coopPreparingLine(uint64_t filesChecked, uint64_t bytesRead, double seconds) {
    std::string line = "Preparing co-op files" + coopProgressDots(seconds);
    if (filesChecked > 0 || bytesRead > 0) {
        line += " " + std::to_string(filesChecked) + " files checked, " + std::to_string(bytesRead / (1024 * 1024)) + " MiB read";
    }
    return line;
}

/** Where a guest's own join stands, for the line on its screen. */
enum class CoopClientStage {
    None,         // nothing to say: playing, or a screen that says it already
    Connecting,   // opening the connection and handshaking
    Waiting,      // joined; the host has not let this player in yet
    // Paired and Free Mode, nobody asked or the host accepted: the host has
    // not brought the guest's character into its world yet.
    WaitingForScene, // the host is in a conversation, cutscene or movie; the character comes in when it ends
    Arriving,        // anything else that holds it (a module change, a screen of the host's)
    Reconnecting, // the connection dropped; trying to get back in
    // The lobby: the host is still in its menus, no module to load yet.
    Asked,        // the request is with the host, unanswered
    Accepted,     // the host let this player in; the first module it starts or loads brings them in
    Lobby         // nobody needs to answer: the host has not started or loaded the game yet
};

/**
 * Paired and Free Mode, in the host's game, with no character of the guest's
 * there yet. Only a request the host has not answered waits for the host to
 * accept; with ask-to-join off, or once accepted, the host brings the
 * character in as soon as nothing holds it: a guest who joined during the
 * host's conversation waits for the conversation to end, not for an answer
 * nobody is asked for.
 */
inline CoopClientStage coopGuestCharacterWait(bool asked, bool hostInScene) {
    if (asked) {
        return CoopClientStage::Waiting;
    }
    return hostInScene ? CoopClientStage::WaitingForScene : CoopClientStage::Arriving;
}

inline std::string coopClientLine(CoopClientStage stage, bool ownCharacters, double seconds) {
    switch (stage) {
    case CoopClientStage::Connecting: return "Connecting to the host" + coopProgressDots(seconds);
    case CoopClientStage::Waiting:
        return (ownCharacters ? std::string("Waiting for the host to accept you")
                              : std::string("Waiting for the host to accept you or free a companion")) +
               coopProgressDots(seconds);
    case CoopClientStage::WaitingForScene:
        return "The host is in a conversation or cutscene. You join when it ends" + coopProgressDots(seconds);
    case CoopClientStage::Arriving: return "Joining the host's game" + coopProgressDots(seconds);
    case CoopClientStage::Reconnecting: return "Connection to the host lost. Reconnecting" + coopProgressDots(seconds);
    case CoopClientStage::Asked: return "Waiting for the host to accept you" + coopProgressDots(seconds);
    case CoopClientStage::Accepted: return "Accepted. Waiting for the host to start or load the game" + coopProgressDots(seconds);
    case CoopClientStage::Lobby: return "Waiting for the host to start or load the game" + coopProgressDots(seconds);
    default: return std::string();
    }
}

} // namespace reone::game
