/* Copyright (c) 2026 The reone project contributors */

#include "reone/game/coopsession.h"
#include "reone/game/coopmodes.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <utility>

#include <boost/algorithm/string.hpp>
#include <glm/geometric.hpp>

#include "reone/game/attack.h"
#include "reone/game/d20/spell.h"
#include "reone/game/d20/spells.h"
#include "reone/game/projectiles.h"
#include "reone/game/coopprogress.h"
#include "reone/game/coopreplication.h"
#include "reone/game/coopstandin.h"
#include "reone/game/combat.h"
#include "reone/game/effect/visual.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/portraits.h"
#include "reone/game/gui/computer.h"
#include "reone/game/gui/confirmpopup.h"
#include "reone/game/gui/container.h"
#include "reone/game/gui/conversation.h"
#include "reone/game/gui/credits.h"
#include "reone/game/gui/dialog.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/location.h"
#include "reone/game/easteregg.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/trigger.h"
#include "reone/resource/exception/notfound.h"
#include "reone/game/party.h"
#include "reone/game/reputes.h"
#include "reone/game/script/runner.h"
#include "reone/game/visualeffects.h"
#include "reone/net/fingerprint.h"
#include "reone/net/joincode.h"
#include "reone/resource/dialog.h"
#include "reone/resource/gff.h"
#include "reone/resource/provider/dialogs.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/system/frameperf.h"
#include "reone/system/logutil.h"

using namespace reone::net;

namespace json = boost::json;

namespace reone {

namespace game {

namespace {

constexpr uint32_t kMaxViolations = 8;
constexpr size_t kMaxRejoinTokens = 256;
// Free Mode: characters kept for approved players who are away, for a rejoin.
constexpr size_t kMaxAbsentGuests = 32;
constexpr size_t kMaxPendingCommands = 32;
constexpr size_t kMaxResults = 64;

/**
 * A replica the host removed leaves the client's presentation party whatever
 * the roster rules say: those are the host's, and this party only shows
 * them. Left in, a destroyed replica's entry kept a second body of the
 * guest's character on screen (playtest 2026-12-06).
 */
void dropPresentationMember(Party &party, const std::shared_ptr<Creature> &creature) {
    if (!creature || creature == party.player() || !party.isMember(*creature)) {
        return;
    }
    if (party.getLeader() == creature) {
        party.setPartyLeader(kNpcPlayer);
    }
    party.removeMemberEntries(*creature);
    party.releaseRosterSlot(*creature);
}

std::string sanitizeName(const std::string &name) {
    std::string result;
    for (char c : name) {
        if (std::isprint(static_cast<unsigned char>(c)) && result.size() < 32) {
            result.push_back(c);
        }
    }
    return result.empty() ? std::string("Player") : result;
}

/** A name without the " (2)" suffix the host adds when two players share one. */
std::string baseName(const std::string &name) {
    auto open = name.rfind(" (");
    if (open != std::string::npos && name.size() > open + 3 && name.back() == ')') {
        bool digits = true;
        for (size_t i = open + 2; i + 1 < name.size(); ++i) {
            digits = digits && std::isdigit(static_cast<unsigned char>(name[i]));
        }
        if (digits) {
            return name.substr(0, open);
        }
    }
    return name;
}

json::array vec3Json(const Vec3 &v) {
    return json::array {v.x, v.y, v.z};
}

bool sameWorldFade(const WorldState &a, const WorldState &b) {
    return std::fabs(a.fadeOpacity - b.fadeOpacity) < 0.004f && a.fadeColor == b.fadeColor;
}

float lerpAngle(float from, float to, float alpha) {
    constexpr float kPi = 3.14159265358979f;
    float delta = std::fmod(to - from, 2.0f * kPi);
    if (delta > kPi) {
        delta -= 2.0f * kPi;
    } else if (delta < -kPi) {
        delta += 2.0f * kPi;
    }
    return from + delta * alpha;
}

} // namespace

const char *coopRoleName(CoopRole role) {
    switch (role) {
    case CoopRole::Host:
        return "host";
    case CoopRole::Client:
        return "client";
    default:
        return "none";
    }
}

namespace {

int64_t unixNow() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string rejoinEntryKey(const std::string &sessionKey, const std::string &playerName) {
    return sessionKey + "|" + playerName;
}

boost::json::object readRejoinStore(const std::filesystem::path &store) {
    try {
        std::ifstream in(store, std::ios::binary);
        if (in) {
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            auto value = boost::json::parse(text);
            if (value.is_object()) {
                return value.as_object();
            }
        }
    } catch (const std::exception &) {
    }
    return {};
}

void writeRejoinStore(const std::filesystem::path &store, const boost::json::object &entries) {
    try {
        if (entries.empty()) {
            std::error_code ec;
            std::filesystem::remove(store, ec);
            return;
        }
        std::ofstream out(store, std::ios::binary | std::ios::trunc);
        out << boost::json::serialize(entries);
    } catch (const std::exception &) {
    }
}

} // namespace

uint64_t loadRejoinToken(const std::filesystem::path &store, const std::string &sessionKey, const std::string &playerName, int64_t now) {
    if (store.empty() || sessionKey.empty()) {
        return 0;
    }
    auto entries = readRejoinStore(store);
    bool changed = false;
    uint64_t token = 0;
    for (auto it = entries.begin(); it != entries.end();) {
        const auto *entry = it->value().if_object();
        const auto *expires = entry ? entry->if_contains("expires") : nullptr;
        if (!expires || !expires->is_int64() || expires->as_int64() <= now) {
            it = entries.erase(it);
            changed = true;
            continue;
        }
        ++it;
    }
    if (auto found = entries.find(rejoinEntryKey(sessionKey, playerName)); found != entries.end()) {
        const auto *text = found->value().as_object().if_contains("token");
        if (text && text->is_string()) {
            try {
                token = std::stoull(std::string(text->as_string()));
            } catch (const std::exception &) {
            }
        }
    }
    if (changed) {
        writeRejoinStore(store, entries);
    }
    return token;
}

void saveRejoinToken(const std::filesystem::path &store, const std::string &sessionKey, const std::string &playerName, uint64_t token, int64_t now) {
    if (store.empty() || sessionKey.empty() || !token) {
        return;
    }
    auto entries = readRejoinStore(store);
    boost::json::object entry;
    entry["token"] = std::to_string(token); // a string: JSON numbers lose 64-bit values
    entry["expires"] = now + kRejoinTokenLifetimeSeconds;
    entries[rejoinEntryKey(sessionKey, playerName)] = entry;
    writeRejoinStore(store, entries);
}

void forgetRejoinToken(const std::filesystem::path &store, const std::string &sessionKey, const std::string &playerName) {
    if (store.empty() || sessionKey.empty()) {
        return;
    }
    auto entries = readRejoinStore(store);
    if (entries.erase(rejoinEntryKey(sessionKey, playerName)) > 0) {
        writeRejoinStore(store, entries);
    }
}

CoopSession::CoopSession(Game &game, CoopConfig config, std::unique_ptr<ITransport> transport) :
    _game(game),
    _config(std::move(config)),
    _transport(std::move(transport)) {
    // Two-player only (issue #245): Story Mode is no longer a session config.
    // An older caller, launcher or save that names it plays Host Co-op.
    _config.mode = coopPlayerHostMode(_config.mode);
    // Joins wait for the host's Accept / Decline when askToJoin is on
    // (hostPromptJoin); setJoinApprover replaces that with a rule.
    if (isClient()) {
        // A client never runs game scripts: the host owns every story decision.
        _game.scriptRunner().setSuppressed(true);
        // A restarted game proves who it is with the token it was given.
        _rejoinToken = loadRejoinToken(_config.rejoinStore, _config.sessionKey, _config.playerName, unixNow());
    } else if (isHost()) {
        if (pairedMode()) {
            _config.maxClients = 1;
        }
        // Party wipe (CO-OP_DESIGN.md): the host chooses; clients are told and
        // follow whatever the host loads.
        _game.setPartyDefeatHandler([this]() { hostPartyDefeated(); });
    }
    _pauseCooldown.setSeconds(_config.pauseCooldown);
    _scale = coopEnemyScale(1, _config.enemyScaling);
    info(std::string("Co-op: ") + coopRoleName(_config.role) + " session, mode " + _config.mode + ", over " +
         (_transport ? _transport->describe() : std::string("no transport")));
}

CoopSession::~CoopSession() {
    if (pairedMode()) {
        closeReadyPrompt();
    }
    if (_transport) {
        Bye bye {"session ended"};
        auto bytes = encode(bye);
        if (isHost()) {
            for (auto &[connection, client] : _clients) {
                _transport->send(connection, bytes, SendMode::Reliable);
            }
        } else if (_hostConnection) {
            _transport->send(_hostConnection, bytes, SendMode::Reliable);
        }
    }
    clientClearProjectiles();
    if (isClient()) {
        if (pairedMode()) {
            clientClosePartnerChoice();
        }
        // Back to single-player: the game's own scripts run again.
        _game.scriptRunner().setSuppressed(false);
    } else if (isHost()) {
        _game.setPartyDefeatHandler(nullptr); // the single-player death screen again
        // Characters waiting for players who are away have nobody to come
        // back to them now: they do not stay in the host's world.
        for (auto &[name, parked] : _parkedGuests) {
            hostDestroyGuestCreature(parked.creatureId);
            parked.creatureId = 0;
        }
    }
    if (_joinQueue.prompted() && _game._confirmPopup && _game._confirmPopup->isVisible() &&
        _game._confirmPopup->serial() == _joinQueue.promptSerial()) {
        _game._confirmPopup->hide();
    }
}

void CoopSession::send(ConnectionId connection, const std::vector<uint8_t> &data) {
    if (!_transport) {
        return;
    }
    if (isHost()) {
        if (auto it = _clients.find(connection); it != _clients.end()) {
            hostSend(it->second, data, SendMode::Reliable);
            return;
        }
    }
    _transport->send(connection, data, SendMode::Reliable);
}

bool CoopSession::hostSend(HostClient &client, const std::vector<uint8_t> &data, SendMode mode) {
    if (!_transport) {
        return false;
    }
    uint8_t type = data.empty() ? 0 : data[0];
    for (auto *tally : {&client.sentByType[type], &client.sentSinceLog[type]}) {
        tally->bytes += data.size();
        ++tally->messages;
    }
    if (!_transport->send(client.connection, data, mode)) {
        ++client.sendsRefused;
        return false;
    }
    return true;
}

namespace {

/** Ticks between two netq lines while a client's send queue holds a backlog. */
constexpr uint64_t kSendQueueLogTicks = 15;
/** A send queue this full (bytes) is a backlog worth a netq line. */
constexpr size_t kSendQueueLogBytes = 8 * 1024;

} // namespace

void CoopSession::hostLogSendQueues() {
    if (!_transport) {
        return;
    }
    bool due = _game.tickCount() % kSendQueueLogTicks == 0;
    for (auto &[connection, client] : _clients) {
        client.pendingBytes = _transport->pendingBytes(connection);
        client.maxPendingBytes = std::max(client.maxPendingBytes, client.pendingBytes);
        if (!due) {
            continue;
        }
        bool backlog = client.pendingBytes >= kSendQueueLogBytes;
        if (backlog || client.queueLogged) {
            // One line per window while backed up, and one more that shows it drained.
            std::string sent;
            for (const auto &[type, tally] : client.sentSinceLog) {
                if (!sent.empty()) {
                    sent += ", ";
                }
                auto known = net::peekType(std::vector<uint8_t> {type});
                sent += std::string(known ? net::messageTypeName(*known) : "?") + " " + std::to_string(tally.bytes) + "/" +
                        std::to_string(tally.messages);
            }
            info("Co-op: netq client " + std::to_string(client.clientId) + " tick " + std::to_string(_game.tickCount()) +
                 " generation " + std::to_string(client.moduleGeneration) + (client.loadedGeneration == client.moduleGeneration ? " loaded" : " loading") +
                 " acked " + std::to_string(client.ackedTick) + " pending " + std::to_string(client.pendingBytes) + " bytes (snapshots " +
                 std::to_string(_transport->pendingUnreliableBytes(connection)) + "), refused " +
                 std::to_string(client.sendsRefused) + ", snapshots held " + std::to_string(client.snapshotsHeld) + "; sent since last (bytes/messages): " + (sent.empty() ? "nothing" : sent));
        }
        client.queueLogged = backlog;
        client.sentSinceLog.clear();
    }
}

// Network

void CoopSession::pollNetwork(float frameSeconds) {
    if (isClient()) {
        const int speed = std::max(1, static_cast<int>(std::ceil(_game._gameSpeed)));
        const float maxFrameTicks = static_cast<float>(std::max(1, _game.options().game.maxTicksPerFrame) * speed);
        const float rawFrameTicks = frameSeconds > 0.0f
                                        ? frameSeconds * static_cast<float>(_game.tickRate()) * _game._gameSpeed
                                        : 0.0f;
        const float totalTicks = std::min(_presentAlpha + rawFrameTicks, maxFrameTicks);
        _pendingFrameTicks = std::max(0.0f, totalTicks - _presentAlpha);
    }
    if (isHost()) {
        hostDetectModuleChange(); // invalidate old-world input before receiving more
        hostKeepOpeningThroughMovie(); // ticks stop for a movie; polling does not
        hostSendMovieChange();
    }
    if (isClient() && _moduleHeld && _guestSent) {
        _moduleHeld = false;
        clientEnterModule();
        if (_game.currentScreen() == Game::Screen::CharacterGeneration) {
            _game.openInGame(); // the guest's character is made: into the host's world
        }
    }
    if (isClient() && _moduleLoaded) {
        clientReleaseHeldMovie(); // held long enough without the host's state: let it go
        if (!_game._movie && hostMoviePlays()) {
            clientShowMovie(); // the host's movie goes on after a load here ended this one
        }
    }
    if (isClient() && _clientState == ClientState::Reconnecting) {
        clientUpdateReconnect();
    }
    if (isClient() && _applied && !_firstStateSettled) {
        // What the host sent while the first state was applied comes in now.
        _firstStatePolled = true;
    }
    auto showLostConnection = [this]() {
        if (!_everJoined) {
            return;
        }
        const bool lost = _clientState == ClientState::Disconnected || _clientState == ClientState::Rejected;
        // The host's conversation on show ends with the game: its replica
        // swallows every click and Escape, and nobody is left to end it, so
        // the guest would sit on the conversation screen for good.
        if ((lost || _hostEnded) && _game._conversation && _game._conversation->isReplica()) {
            info("Co-op: the host is gone; its conversation on show ends");
            _game._conversation->endReplica();
            _replicaDialog.clear();
        }
        // In the lobby (no module came yet) the guest is in its menus: it
        // hears there too, unless the Co-op screen is open and says it.
        const bool lobby = _module.module.empty() && !_moduleLoaded && !_game.movie() && !_game.coopMenuOpen();
        // Reconnecting after a drop: nothing moves until the host is back,
        // which may be never (a host whose game closed without a goodbye).
        // Say so, and give a way out besides waiting out the window.
        if (_reconnecting && !_reconnectPromptShown && showsPrompts() && _game.currentScreen() == Game::Screen::InGame) {
            if (!_game._confirmPopup) {
                _game._confirmPopup = _game.tryLoadGUI<ConfirmPopup>();
            }
            if (_game._confirmPopup && !_game._confirmPopup->isVisible()) {
                _reconnectPromptShown = true;
                Game &game = _game;
                _game._confirmPopup->showChoices(
                    "Lost the connection to the host. Reconnecting...\n\nNothing moves until the host is back. "
                    "If the host has left, leave the game.",
                    // Escape answers as Cancel, the second choice: it keeps waiting.
                    {{"Leave the game", [&game]() { game.endCoopSession(); }}, {"Keep waiting", {}}});
                _reconnectPromptSerial = _game._confirmPopup->serial();
            }
        }
        if (_lostShown || !showsPrompts() || !lost ||
            (_game.currentScreen() != Game::Screen::InGame && (!pairedMode() || _game.movie()) && !lobby)) {
            return;
        }
        if (!_game._confirmPopup) {
            _game._confirmPopup = _game.tryLoadGUI<ConfirmPopup>();
        }
        if (_game._confirmPopup && (!_game._confirmPopup->isVisible() || (pairedMode() && _defeatShown) || reconnectPromptUp())) {
            _lostShown = true;
            Game &game = _game;
            _game._confirmPopup->showChoices(failureMessage(), {{"OK", [&game]() { game.endCoopSession(); }}});
        }
    };
    if (!_transport) {
        if (isClient()) {
            showLostConnection();
        }
        return;
    }
    std::vector<TransportEvent> events;
    _transport->poll(events);
    {
        struct AckBatchGuard {
            CoopSession &session;
            bool active {false};
            AckBatchGuard(CoopSession &s, bool enable) :
                session(s),
                active(enable && !s._coalescingAcks) {
                if (active) {
                    session._coalescingAcks = true;
                }
            }
            ~AckBatchGuard() {
                if (active) {
                    session._coalescingAcks = false;
                    session.clientFlushSnapshotAck();
                }
            }
        };
        AckBatchGuard ackBatch(*this, isClient());
        for (auto &event : events) {
            if (isHost()) {
                switch (event.type) {
                case TransportEventType::Connected:
                    hostHandleConnected(event);
                    break;
                case TransportEventType::Disconnected:
                    hostHandleDisconnected(event);
                    break;
                case TransportEventType::Message: {
                    auto it = _clients.find(event.connection);
                    if (it == _clients.end()) {
                        break;
                    }
                    // The transport refuses an oversized message before copying it;
                    // a transport that does not (loopback) is checked here.
                    size_t size = event.oversizedBytes ? event.oversizedBytes : event.data.size();
                    if (event.oversizedBytes || size > clientMessageLimit(event.data.empty() ? 0 : event.data[0])) {
                        hostViolation(it->second, "oversized message (" + std::to_string(size) + " bytes)");
                        break;
                    }
                    hostHandleMessage(it->second, event.data);
                    break;
                }
                }
            } else {
                switch (event.type) {
                case TransportEventType::Connected: {
                    _hostConnection = event.connection;
                    _pendingSnapshotAck.reset();
                    _clientState = ClientState::Handshaking;
                    _hostGap.reset();
                    clientSendHello();
                    info("Co-op: connected to host " + event.reason + "; handshaking");
                    break;
                }
                case TransportEventType::Disconnected:
                    clientHandleDisconnect(event.reason);
                    break;
                case TransportEventType::Message:
                    _bytesReceived += event.data.size();
                    ++_messagesFromHost;
                    clientHandleMessage(event.data);
                    break;
                }
                if (_clientState == ClientState::Reconnecting && !_transport) {
                    break; // the transport is gone; the rest of its events with it
                }
            }
        }
    }
    if (isHost()) {
        hostDropUnwelcomed();
        hostResendSnapshots();
        hostPromptJoin();
    } else {
        clientTrackReceiveGap();
        clientUpdateLogShare();
        showLostConnection();
        if (clientGuestChoicePending() && !_guestCreating) {
            clientOfferGuestChoice(); // something took the choice down unanswered
        }
    }
}

namespace {

std::string describeLink(const net::LinkQuality &link) {
    if (!link.valid) {
        return "link: unknown";
    }
    char text[320];
    std::snprintf(text, sizeof(text),
                  "link: ping %d ms, quality local %.2f remote %.2f, in %.0f packets/s %.1f KB/s, out %.0f packets/s %.1f KB/s, "
                  "send rate %d KB/s, queue %lld us, pending reliable %d unreliable %d, unacked %d",
                  link.pingMs, link.qualityLocal, link.qualityRemote, link.inPacketsPerSec, link.inBytesPerSec / 1024.0f,
                  link.outPacketsPerSec, link.outBytesPerSec / 1024.0f, link.sendRateBytesPerSec / 1024,
                  static_cast<long long>(link.queueTimeUsec), link.pendingReliable, link.pendingUnreliable, link.sentUnackedReliable);
    return text;
}

json::object linkJson(const net::LinkQuality &link) {
    json::object row;
    row["valid"] = link.valid;
    if (!link.valid) {
        return row;
    }
    row["pingMs"] = link.pingMs;
    row["qualityLocal"] = link.qualityLocal;
    row["qualityRemote"] = link.qualityRemote;
    row["inPacketsPerSec"] = link.inPacketsPerSec;
    row["outPacketsPerSec"] = link.outPacketsPerSec;
    row["inBytesPerSec"] = link.inBytesPerSec;
    row["outBytesPerSec"] = link.outBytesPerSec;
    row["sendRateBytesPerSec"] = link.sendRateBytesPerSec;
    row["pendingReliable"] = link.pendingReliable;
    row["pendingUnreliable"] = link.pendingUnreliable;
    row["sentUnackedReliable"] = link.sentUnackedReliable;
    row["queueTimeUsec"] = link.queueTimeUsec;
    // The transport's settings and its two lanes: a snapshot sent now waits
    // unreliableQueueUsec, whatever reliable traffic is queued.
    row["lanes"] = link.lanes;
    row["unreliableQueueUsec"] = link.unreliableQueueUsec;
    row["reliableQueueUsec"] = link.reliableQueueUsec;
    row["packetBytes"] = link.packetBytes;
    row["unfragmentedBytes"] = link.unfragmentedBytes;
    return row;
}

double steadySeconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

} // namespace

void CoopSession::clientTrackReceiveGap() {
    // Only where the host streams state: not in the lobby or a load, nor
    // while its world is paused or its movie plays (it sends nothing new).
    // Skipped frames read as a long frame of ours when tracking resumes, so
    // they never count as a silence of the host's.
    if (!_transport || !_hostConnection || _clientState != ClientState::Joined || !_moduleLoaded || _world.paused ||
        _world.movie) {
        return;
    }
    auto gap = _hostGap.update(steadySeconds(), _messagesFromHost, _bytesReceived);
    if (!gap) {
        return;
    }
    // A link that holds the host's packets and lets them through in a batch
    // reads as a frozen world on this side, while both games run smoothly
    // (v0.2.14 playtest: 2-5 s silences in combat, ~100 messages at once).
    char head[160];
    std::snprintf(head, sizeof(head), "Co-op: nothing from the host for %.2f s, then %llu messages (%.1f KB) at once; ", gap->seconds,
                  static_cast<unsigned long long>(gap->messages), gap->bytes / 1024.0);
    info(head + describeLink(_transport->linkQuality(_hostConnection)));
}

void CoopSession::clientSendHello() {
    Hello hello;
    hello.build = _config.build;
    hello.mode = _config.mode;
    hello.playerName = _config.playerName;
    hello.k1 = _config.k1;
    hello.k2 = _config.k2;
    hello.rejoinToken = _rejoinToken;
    _helloToken = _rejoinToken;
    hello.password = _config.password;
    send(_hostConnection, encode(hello));
}

namespace {

constexpr auto kReconnectWindow = std::chrono::seconds(90);
constexpr auto kReconnectFirst = std::chrono::milliseconds(1500);
constexpr auto kReconnectEvery = std::chrono::seconds(4);
/**
 * How long one attempt may take before the next replaces it. A relayed ICE
 * connection takes several seconds to come up (a TURN allocation, then the
 * checks through it); GNS gives up on its own after 20 s.
 */
constexpr auto kReconnectAttemptBudget = std::chrono::seconds(25);

/**
 * A guest's copy of the host's movie that ends first holds its last picture
 * this long at most while the host's state does not end it. The host can go
 * without ever saying so (a script's EndGame opens the main menu, with no
 * Bye), and the one unreliable state that would end it can be lost: without a
 * bound the guest would sit on that picture with no way out.
 */
constexpr auto kMovieHoldWithoutHost = std::chrono::seconds(10);

/** Service failures that another try cannot fix. */
bool finalServiceFailure(const std::string &reason) {
    return reason.rfind("service:bad_code", 0) == 0 || reason.rfind("service:version", 0) == 0 ||
           reason.rfind("service:bad_request", 0) == 0;
}

} // namespace

void CoopSession::clientHandleDisconnect(const std::string &reason) {
    if (pairedMode()) {
        closeReadyPrompt();
        _clientReady = {};
        clientReceivePartnerChoice({});
    }
    _hostConnection = 0;
    _pendingSnapshotAck.reset();
    clientClearProjectiles();
    _disconnectReason = reason;
    _disconnectRoutes = _transport ? _transport->connectionRoutes() : std::string();
    if (_clientState == ClientState::Rejected) {
        warn("Co-op: disconnected from host after a rejection: " + reason);
        return;
    }
    auto now = std::chrono::steady_clock::now();
    bool retry = _everJoined && _reconnect && !_hostEnded && !finalServiceFailure(reason);
    if (!retry) {
        _clientState = ClientState::Disconnected;
        _reconnecting = false;
        warn("Co-op: disconnected from host: " + reason);
        return;
    }
    if (!_reconnecting) {
        // Design item 10: meanwhile the AI plays the companion on the host.
        _reconnecting = true;
        _reconnectDeadline = now + kReconnectWindow;
        _nextReconnect = now + kReconnectFirst;
        showNotice(NoticeKind::Info, "Connection to the host lost: reconnecting...");
        warn("Co-op: lost the host (" + reason + "); reconnecting");
    } else if (now >= _reconnectDeadline) {
        _clientState = ClientState::Disconnected;
        _reconnecting = false;
        warn("Co-op: giving up on the host: " + reason);
        return;
    } else {
        _nextReconnect = now + kReconnectEvery; // this attempt failed: the next one soon
    }
    _clientState = ClientState::Reconnecting;
}

bool CoopSession::reconnectPromptUp() const {
    return _reconnectPromptShown && _game._confirmPopup && _game._confirmPopup->isVisible() &&
           _game._confirmPopup->serial() == _reconnectPromptSerial;
}

void CoopSession::simulateDrop() {
    if (isClient() && _transport && _hostConnection) {
        _transport->close(_hostConnection, "simulated drop");
    }
}

void CoopSession::clientUpdateReconnect() {
    auto now = std::chrono::steady_clock::now();
    if (now < _nextReconnect) {
        return;
    }
    if (now >= _reconnectDeadline) {
        _clientState = ClientState::Disconnected;
        _reconnecting = false;
        warn("Co-op: could not get back to the host in time");
        return;
    }
    _transport.reset();
    std::string error;
    auto transport = _reconnect(error);
    ++_reconnects;
    if (!transport) {
        warn("Co-op: reconnect attempt failed: " + error);
        _nextReconnect = now + kReconnectEvery;
        return;
    }
    info("Co-op: reconnect attempt " + std::to_string(_reconnects));
    _transport = std::move(transport);
    // The attempt runs until it connects or fails (clientHandleDisconnect
    // brings the next one forward); only a stuck one is replaced.
    _nextReconnect = now + kReconnectAttemptBudget;
    // Stay Reconnecting until the host welcomes us back; a failed attempt
    // lands in clientHandleDisconnect and schedules the next one.
}

// Host

void CoopSession::hostHandleConnected(const TransportEvent &event) {
    HostClient client;
    client.connection = event.connection;
    client.clientId = _nextClientId++;
    client.address = event.reason;
    client.connectedAt = std::chrono::steady_clock::now();
    _clients[event.connection] = std::move(client);
    info("Co-op: client connected from " + event.reason + "; awaiting hello");
}

void CoopSession::hostDropUnwelcomed() {
    if (_config.helloTimeoutSeconds <= 0.0f) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    std::vector<ConnectionId> timedOut;
    for (const auto &[connection, client] : _clients) {
        if (client.welcomed) {
            continue;
        }
        std::chrono::duration<float> elapsed = now - client.connectedAt;
        if (elapsed.count() >= _config.helloTimeoutSeconds) {
            timedOut.push_back(connection);
        }
    }
    for (auto connection : timedOut) {
        if (_transport) {
            _transport->close(connection, "hello timed out");
        }
        hostDropClient(connection, "hello timed out");
    }
}

void CoopSession::hostHandleDisconnected(const TransportEvent &event) {
    hostDropClient(event.connection, event.reason);
}

void CoopSession::hostDropClient(ConnectionId connection, const std::string &reason) {
    auto it = _clients.find(connection);
    if (it == _clients.end()) {
        return;
    }
    auto &client = it->second;
    info("Co-op: client " + std::to_string(client.clientId) + " (" + client.name + ") left: " + reason);
    uint64_t promptSerial = _joinQueue.promptSerial();
    bool queued = _joinQueue.contains(client.clientId);
    if (_joinQueue.remove(client.clientId)) {
        // Its prompt was up: it goes with the player (only if it is still that prompt).
        if (_game._confirmPopup && _game._confirmPopup->isVisible() && _game._confirmPopup->serial() == promptSerial) {
            _game._confirmPopup->hide();
        }
        info("Co-op: join prompt for client " + std::to_string(client.clientId) + " taken down: the player left");
    } else if (queued) {
        info("Co-op: join request of client " + std::to_string(client.clientId) + " dropped: the player left");
    }
    if (client.welcomed && client.steerApplied) {
        // The player's held movement key goes with them: the AI gets the creature standing.
        if (auto steered = _game.getObjectById<Creature>(hostControlledId(client)); steered && steered->isRuntimeLive()) {
            steered->setMovementType(Creature::MovementType::None);
        }
        client.steerApplied = false;
    }
    if (client.welcomed && client.slot.status == SlotStatus::Assigned) {
        // Design item 10: the AI takes the companion over (it is no longer
        // player-controlled, so its heartbeat and combat scripts run again),
        // and the same player gets it back on rejoin.
        _reservations[client.name] = client.slot.tag;
        info("Co-op: the AI takes over " + client.slot.tag + " until " + client.name + " rejoins");
    } else if (client.welcomed) {
        // Nothing here is worth coming back for, so the token is not kept: joining
        // and leaving over and over cannot fill the table real players need.
        bool keep = client.approval == HostClient::Approval::Accepted || client.guestId || client.slot.status == SlotStatus::Guest;
        if (!keep) {
            hostForgetRejoinToken(client);
        }
    }
    if (auto owner = _guestOwners.find(client.name); owner != _guestOwners.end() && owner->second == client.rejoinToken &&
                                                     !client.approved) {
        // Free Mode: a character the host never let in is not kept.
        hostRetireGuest(client.name, false);
    }
    if (_ready.active()) {
        if (pairedMode() && client.welcomed) {
            _ready.cancel();
            closeReadyPrompt();
        } else {
            _ready.removePlayer(client.clientId);
        }
    }
    if (_miniGame.running() && _miniGame.client() == client.clientId) {
        // The player who was steering is gone: the controls go back to the host.
        handMiniGame(client.clientId, false);
    }
    if (_pendingMiniGame.client == client.clientId) {
        _pendingMiniGame = PendingMiniGame();
    }
    if (client.guestReceived) {
        // A guest's character waits a short while for its player (the same
        // creature for a quick reconnect), then leaves; the host keeps its
        // state for a rejoin either way.
        hostParkGuest(client);
    }
    if (client.viewing) {
        if (auto placeable = _game.getObjectById<Placeable>(client.viewing); placeable && client.slot.status == SlotStatus::Assigned) {
            placeable->signalClosed(client.slot.creatureId);
        }
    }
    _chatPolicy.forget(client.clientId);
    _logInboxes.erase(client.clientId);
    _clients.erase(it);
    if (!_guests.empty()) {
        hostTrimAbsentGuests();
    }
}

void CoopSession::hostViolation(HostClient &client, const std::string &what) {
    ++client.violations;
    warn("Co-op: client " + std::to_string(client.clientId) + " sent " + what);
    if (client.violations >= kMaxViolations) {
        hostReject(client, RejectReason::Kicked, "too many malformed messages");
    }
}

void CoopSession::hostReject(HostClient &client, RejectReason reason, const std::string &detail) {
    Reject reject;
    reject.reason = reason;
    reject.detail = detail.substr(0, kMaxStringBytes);
    send(client.connection, encode(reject));
    warn(std::string("Co-op: rejecting client ") + std::to_string(client.clientId) + ": " + rejectReasonName(reason) +
         (detail.empty() ? "" : " (" + detail + ")"));
    auto connection = client.connection;
    _transport->close(connection, rejectReasonName(reason));
    // The Disconnected event the transport queues removes the entry.
}

void CoopSession::hostHandleMessage(HostClient &client, const std::vector<uint8_t> &data) {
    auto type = peekType(data);
    if (!type || !isClientMessage(*type)) {
        hostViolation(client, "a message type a client may not send");
        return;
    }
    switch (*type) {
    case MessageType::Hello: {
        Hello hello;
        if (client.welcomed || !decode(data, hello)) {
            hostViolation(client, client.welcomed ? "a second hello" : "a malformed hello");
            if (!client.welcomed) {
                hostReject(client, RejectReason::Malformed, "hello");
            }
            return;
        }
        hostHandleHello(client, hello);
        break;
    }
    case MessageType::SlotRequest: {
        SlotRequest request;
        if (!client.welcomed || !decode(data, request)) {
            hostViolation(client, "a slot request out of turn or malformed");
            return;
        }
        client.slotRequested = true;
        client.requestOrder = _nextRequestOrder++;
        info("Co-op: client " + std::to_string(client.clientId) + " asks for its place in the session");
        hostUpdateSlots();
        break;
    }
    case MessageType::Command: {
        Command command;
        if (!client.welcomed || !decode(data, command)) {
            hostViolation(client, "a command out of turn or malformed");
            return;
        }
        if (command.generation != _generation) {
            send(client.connection, encode(CommandResult {command.seq, false, CommandReject::Busy, static_cast<uint32_t>(_game.tickCount())}));
            ++client.commandsRejected;
            ++client.rejectCounts[static_cast<uint8_t>(CommandReject::Busy)];
            return; // delayed input is expected across a load, not a protocol violation
        }
        // Commands arrive in order, so one at or below the last is a replay or a
        // stray old packet: running it again would redo what the player already did.
        if (client.sawCommand && command.seq <= client.lastCommandSeq) {
            hostViolation(client, "a replayed or out-of-order command");
            return;
        }
        client.sawCommand = true;
        client.lastCommandSeq = command.seq;
        if (client.pending.size() >= kMaxPendingCommands) {
            CommandResult result {command.seq, false, CommandReject::RateLimited, static_cast<uint32_t>(_game.tickCount())};
            send(client.connection, encode(result));
            ++client.commandsRejected;
            ++client.rejectCounts[static_cast<uint8_t>(CommandReject::RateLimited)];
            return;
        }
        client.pending.push_back(command);
        break;
    }
    case MessageType::Steer: {
        Steer steer;
        if (!client.welcomed || !decode(data, steer)) {
            hostViolation(client, "a steer out of turn or malformed");
            return;
        }
        hostHandleSteer(client, steer);
        break;
    }
    case MessageType::MiniGameControl: {
        MiniGameControl control;
        if (!client.welcomed || !decode(data, control)) {
            hostViolation(client, "a minigame input out of turn or malformed");
            return;
        }
        hostHandleMiniGameControl(client, control);
        break;
    }
    case MessageType::ChatSend: {
        ChatSend chat;
        if (!client.welcomed || !decode(data, chat)) {
            hostViolation(client, "a chat line out of turn or malformed");
            return;
        }
        hostHandleChat(client, chat);
        break;
    }
    case MessageType::PingSend: {
        PingSend ping;
        if (!client.welcomed || !decode(data, ping)) {
            hostViolation(client, "a ping out of turn or malformed");
            return;
        }
        hostHandlePing(client, ping);
        break;
    }
    case MessageType::LogChunk: {
        LogChunk chunk;
        if (!client.welcomed || !decode(data, chunk)) {
            hostViolation(client, "a log chunk out of turn or malformed");
            return;
        }
        hostHandleLogChunk(client, chunk);
        break;
    }
    case MessageType::SnapshotAck: {
        SnapshotAck ack;
        if (!client.welcomed || !decode(data, ack)) {
            hostViolation(client, "a snapshot ack out of turn or malformed");
            return;
        }
        hostHandleAck(client, ack);
        break;
    }
    case MessageType::PartnerPick: {
        PartnerPick pick;
        if (!client.welcomed || !pairedMode() || !decode(data, pick)) {
            hostViolation(client, "a partner choice out of turn or malformed");
            return;
        }
        hostHandlePartnerPick(client, pick);
        break;
    }
    case MessageType::GuestCharacter: {
        GuestCharacter guest;
        if (!client.welcomed || !usesGuestCharacters() || !decode(data, guest)) {
            hostViolation(client, "a guest character out of turn or malformed");
            return;
        }
        hostHandleGuest(client, guest);
        break;
    }
    case MessageType::Bye: {
        Bye bye;
        decode(data, bye);
        info("Co-op: client " + std::to_string(client.clientId) + " says bye: " + bye.reason);
        _transport->close(client.connection, "bye");
        break;
    }
    default:
        break;
    }
}

void CoopSession::hostHandleAck(HostClient &client, const SnapshotAck &ack) {
    if (ack.generation != client.moduleGeneration || ack.tick <= client.ackedTick) {
        return; // an old module visit, or a late duplicate
    }
    auto it = std::find_if(client.history.begin(), client.history.end(), [&](const auto &sent) { return sent.tick == ack.tick; });
    if (it == client.history.end()) {
        if (client.history.empty() || ack.tick > client.history.back().tick) {
            hostViolation(client, "an ack for a snapshot never sent");
            return;
        }
        // Too old to be a delta base (it left the history while it waited in
        // the send queue), but the client decoded a state of this visit: it
        // has loaded. Without this a guest whose acks all came late was
        // "still loading" for good, and the module's opening conversation
        // waited out its whole hold (tat_m20aa, 10 s every run).
        client.loadedGeneration = ack.generation;
        // It holds a state newer than our base that we cannot send against.
        // After a long stall such acks come ahead of ones we can use, and
        // those clear this. If none does, this is a guest that no longer has
        // our base and names the newest state it holds (clientReceiveSnapshot):
        // deltas against the base would be dropped for good, so the next
        // snapshot is full.
        if (client.ackedTick) {
            client.baseDoubt = true;
        }
        return;
    }
    client.ackedTick = ack.tick;
    client.loadedGeneration = ack.generation; // it holds a state of this module visit: loaded
    client.baseDoubt = false;
    ++client.acks;
    // Everything older than the new base is no use as a base any more.
    client.history.erase(client.history.begin(), it);
}

namespace {

/** Compares without stopping at the first difference, so timing does not reveal how much matched. */
bool passwordsMatch(const std::string &given, const std::string &expected) {
    unsigned char diff = given.size() == expected.size() ? 0 : 1;
    for (size_t i = 0; i < expected.size(); ++i) {
        unsigned char a = i < given.size() ? static_cast<unsigned char>(given[i]) : 0;
        diff |= static_cast<unsigned char>(a ^ static_cast<unsigned char>(expected[i]));
    }
    return diff == 0;
}

} // namespace

void CoopSession::hostHandleHello(HostClient &client, const Hello &hello) {
    if (hello.protocol != kProtocolVersion) {
        hostReject(client, RejectReason::ProtocolMismatch,
                   "host protocol " + std::to_string(kProtocolVersion) + ", client " + std::to_string(hello.protocol));
        return;
    }
    if (hello.build != _config.build) {
        hostReject(client, RejectReason::BuildMismatch, "host build " + _config.build);
        return;
    }
    if (!hello.mode.empty() && hello.mode != _config.mode) {
        hostReject(client, RejectReason::ModeMismatch, "host mode " + _config.mode);
        return;
    }
    if (!_config.password.empty() && !passwordsMatch(hello.password, _config.password)) {
        hostReject(client, RejectReason::BadPassword, hello.password.empty() ? "this game needs a password" : "wrong password");
        return;
    }
    // No fingerprint is a state of its own (issue #245, after upstream 23aef97b6):
    // a side whose file check failed has nothing to compare, so the guest never
    // joins, and two unchecked installs are not a match. The detail says whose.
    if (!_config.k1.present || !hello.k1.present) {
        const bool host = !_config.k1.present;
        warn("Co-op: " + hello.playerName + " refused: " + (host ? "the host's" : "their") +
             " game files were not checked (no fingerprint), so nothing can be compared");
        hostReject(client, RejectReason::FilesUnchecked, host ? "host" : "guest");
        return;
    }
    // The BIF index and the modules must match; dialog.tlk is the game's language and may
    // differ (a French player and a German one play the same modules and scripts).
    if (!installsCompatible(_config.k1, hello.k1)) {
        hostReject(client, RejectReason::FilesMismatchK1, "K1 install differs: " + fingerprintDifference(_config.k1, hello.k1));
        return;
    }
    if (tlkDiffers(_config.k1, hello.k1)) {
        warn("Co-op: " + hello.playerName + "'s K1 dialog.tlk differs (another language or a text mod); joining anyway");
    }
    // Presence means an effective gameplay merge, not merely a K2 HUD path.
    // Merged classes, feats and powers affect gameplay on both peers.
    if (_config.k2.present != hello.k2.present) {
        hostReject(client, RejectReason::FilesMismatchK2, "K2 gameplay merge differs: enable the same merge configuration on both peers");
        return;
    }
    if (_config.k2.present && !installsCompatible(_config.k2, hello.k2)) {
        hostReject(client, RejectReason::FilesMismatchK2, "K2 gameplay resources differ: " + fingerprintDifference(_config.k2, hello.k2));
        return;
    }
    if (tlkDiffers(_config.k2, hello.k2)) {
        warn("Co-op: " + hello.playerName + "'s K2 dialog.tlk differs (another language or text mod); gameplay resources match");
    }
    // A player coming back after a drop may still have a connection here the
    // host has not timed out yet: the token they were given proves it is
    // theirs, so it goes now and its companion is kept for them. The token is
    // theirs only under the name it was issued to; anyone else presenting it
    // gets no say over that player's connection.
    std::string requestedName = sanitizeName(hello.playerName);
    auto token = hello.rejoinToken ? _rejoinTokens.find(hello.rejoinToken) : _rejoinTokens.end();
    bool owner = token != _rejoinTokens.end() && baseName(token->second.name) == requestedName;
    if (owner) {
        std::vector<ConnectionId> stale;
        for (const auto &[connection, other] : _clients) {
            if (connection != client.connection && other.welcomed && other.rejoinToken == hello.rejoinToken) {
                stale.push_back(connection);
            }
        }
        for (auto connection : stale) {
            // Its token stays: the same player is taking the connection over.
            // That carries no trust: a join still waiting for the host stays
            // waiting on the new connection (the token's approved flag decides).
            _clients[connection].replaced = true;
            _transport->close(connection, "replaced by the same player reconnecting");
            hostDropClient(connection, "replaced by the same player reconnecting");
        }
    }
    int welcomed = static_cast<int>(std::count_if(_clients.begin(), _clients.end(), [](const auto &entry) {
        return entry.second.welcomed;
    }));
    if (welcomed >= _config.maxClients) {
        hostReject(client, RejectReason::SessionFull, std::string(freeMode() ? "Free Mode" : "Co-op") + " takes " +
                   std::to_string(_config.dedicated ? _config.maxClients : _config.maxClients + 1) + " players");
        return;
    }
    auto nameTaken = [&](const std::string &name) {
        return std::any_of(_clients.begin(), _clients.end(), [&](const auto &entry) {
            return entry.second.welcomed && entry.second.name == name;
        });
    };
    // A name belongs to the player a token was issued to for as long as that
    // player is away: nobody else is given it, so they can still come back to it.
    auto heldForAbsentPlayer = [&](const std::string &name) {
        for (const auto &[issued, owned] : _rejoinTokens) {
            if (owned.name != name || (owner && issued == hello.rejoinToken)) {
                continue;
            }
            bool here = std::any_of(_clients.begin(), _clients.end(), [&](const auto &entry) {
                return entry.second.welcomed && entry.second.rejoinToken == issued;
            });
            if (!here) {
                return true;
            }
        }
        return false;
    };
    client.name = requestedName;
    if (owner && !nameTaken(token->second.name)) {
        client.name = token->second.name; // the name the token was issued to, suffix and all
    }
    // Names identify a player on rejoin, so two connected players never share one.
    for (int suffix = 2; nameTaken(client.name) || heldForAbsentPlayer(client.name); ++suffix) {
        client.name = requestedName + " (" + std::to_string(suffix) + ")";
    }
    client.welcomed = true;
    if (owner && token->second.name == client.name) {
        // The same player, back: same token. No Accept / Decline again, but
        // only if the host let them in before; a pending join stays pending.
        client.rejoinToken = token->first;
        client.trusted = token->second.approved;
        client.approved = client.trusted;
    } else {
        hostIssueRejoinToken(client);
    }
    Welcome welcome;
    welcome.clientId = client.clientId;
    welcome.hostTick = static_cast<uint32_t>(_game.tickCount());
    welcome.tickRate = static_cast<uint16_t>(_game.tickRate());
    welcome.mode = _config.mode;
    welcome.rejoinToken = client.rejoinToken;
    send(client.connection, encode(welcome));
    _inventoryDirty = true;
    _sheetDirty = true;
    info("Co-op: welcomed client " + std::to_string(client.clientId) + " (" + client.name + ")");
    if (_ready.active() && hostApproved(client)) {
        CoopReadyCheck::Player player;
        player.key = client.clientId;
        player.name = client.name;
        _ready.addPlayer(player);
        hostSendReady(client, true);
    }
    if (hasHostModule()) {
        hostSendModuleInfo(client);
    }
}

void CoopSession::hostSendModuleInfo(HostClient &client) {
    auto module = _game.module();
    if (!module) {
        return;
    }
    net::ModuleInfo message;
    message.generation = _generation;
    message.module = module->name();
    if (auto player = _game.party().player()) {
        message.player.hostId = player->id();
        message.player.appearance = player->appearance();
        message.player.gender = static_cast<uint8_t>(player->gender());
        message.player.name = player->name().substr(0, kMaxStringBytes);
        message.player.portrait = player->portraitId().value_or(-1);
    }
    // Guests play by the host's content toggles (content_toggles.md).
    message.contentToggles = _game.contentToggles().toBits();
    send(client.connection, encode(message));
    client.moduleGeneration = _generation;
    // A new module visit starts from nothing: the first snapshot is full.
    client.history.clear();
    client.deferredSince.clear();
    client.ackedTick = 0;
    client.baseDoubt = false;
    client.lastFullTick = 0;
    info("Co-op: client " + std::to_string(client.clientId) + " -> module " + message.module + " (generation " +
         std::to_string(_generation) + ")");
}

static bool isInArea(const Area &area, const Object &object) {
    const auto &objects = area.objects();
    return std::any_of(objects.begin(), objects.end(), [&object](const auto &o) { return o.get() == &object; });
}

void CoopSession::hostDetectModuleChange() {
    auto module = _game.module();
    std::shared_ptr<Module> current = module && module->area() ? module : nullptr;
    if (current == _hostModule.lock()) {
        return;
    }
    _hostModule = current;
    if (!current) {
        return;
    }
    ++_generation;
    _moduleChangedAt = std::chrono::steady_clock::now();
    _heldConversation = HeldConversation(); // its owner stayed in the old module
    if (_hostDefeated) {
        // The host chose a load: everyone follows it (the ModuleInfo below).
        _hostDefeated = false;
        info("Co-op: the host loaded after the party wipe; clients follow");
    }
    _hostVfx.clear();
    _pendingEvents.clear();
    _hostFallenLingers.clear(); // they lay in the old module
    _scaled.clear();
    _inventoryDirty = true;
    _sheetDirty = true;
    _sharedInventoryBytes.clear();
    // A module change the game announced carries each guest's character over
    // (beforeModuleChange); a save load, or one nobody announced, starts it
    // from its record as before.
    const bool carryOver = std::exchange(_guestCarryArmed, false);
    for (auto &[connection, client] : _clients) {
        if (!carryOver) {
            client.carry = HostClient::GuestCarry();
        }
        for (const auto &command : client.pending) {
            send(client.connection, encode(CommandResult {command.seq, false, CommandReject::Busy, static_cast<uint32_t>(_game.tickCount())}));
            ++client.commandsRejected;
            ++client.rejectCounts[static_cast<uint8_t>(CommandReject::Busy)];
        }
        client.pending.clear();
        client.steer = Steer();
        client.steerSeen = false;
        client.steerTimeline.reset();
        client.steerApplied = false;
        client.steerTick = 0;
        client.handedOver.clear(); // numeric terminal IDs belong to the old world

        client.viewing = 0;
        client.viewSent.clear();
        client.insideExit = 0;
        // A guest's creature stayed with the old module's objects.
        client.away = HostClient::AwaySpot(); // spots of the old module mean nothing here
        client.guestId = 0;
        client.storeOpen = 0;
        client.benchOpen = 0;
        client.benchSent.clear();
        // The client loads the new module: resend what its screens show.
        client.inventorySent.clear();
        client.sheetSent.clear();
        client.sheetCreatureSent = 0;
        client.guestInventoryOwnerSent = 0;
    }
    // Characters waiting for players who are away stayed there too; a host's
    // save load clears what they carried, as for the players who are here.
    for (auto &[name, parked] : _parkedGuests) {
        parked.creatureId = 0;
        parked.away = HostClient::AwaySpot();
        if (!carryOver) {
            parked.carry = HostClient::GuestCarry();
        }
    }
    // The stand-ins stayed with the old module's objects, except an
    // easter-egg prop (easteregg.h) the director already spawned in the new
    // one: the director can run in the frame the module changes before this
    // does, and a prop whose registration went here would reach guests with
    // no template to build it from.
    std::map<uint32_t, uint32_t> keptSource;
    std::map<uint32_t, std::string> keptTemplate;
    for (const auto &[id, source] : _standInSource) {
        auto templ = _standInTemplate.find(id);
        auto creature = _game.getObjectById<Creature>(id);
        const bool prop = templ != _standInTemplate.end() && stagePropRowForTemplate(templ->second) >= 0 && creature &&
                          creature->isStageProp();
        if (source == id && prop && isInArea(*current->area(), *creature)) {
            keptSource[id] = source;
            keptTemplate[id] = templ->second;
        }
    }
    _standInSource = std::move(keptSource);
    _standInTemplate = std::move(keptTemplate);
    _lootBaseline.clear();
    if (_ready.active()) {
        _ready.reset();
    }
    for (auto &[connection, client] : _clients) {
        if (client.welcomed) {
            hostSendModuleInfo(client);
            // Movies pause simulation, but network polling still runs. Publish the
            // new world's effective role now so guests do not display stale actors
            // until the first post-movie snapshot. Load the module before the role.
            hostSendSlot(client, true);
        }
    }
}

bool CoopSession::isPlayerControlled(uint32_t creatureId) const {
    if (!isHost() || creatureId == 0) {
        return false;
    }
    for (const auto &[connection, client] : _clients) {
        if (client.welcomed && hostControlledId(client) == creatureId) {
            return true;
        }
    }
    return false;
}

bool CoopSession::tellController(uint32_t creatureId, NoticeKind kind, const std::string &text) {
    if (!isHost() || creatureId == 0) {
        return false;
    }
    for (auto &[connection, client] : _clients) {
        if (client.welcomed && hostControlledId(client) == creatureId) {
            hostNotice(client, kind, text);
            return true;
        }
    }
    return false;
}

void CoopSession::hostIssueRejoinToken(HostClient &client) {
    std::random_device device;
    do {
        client.rejoinToken = (static_cast<uint64_t>(device()) << 32) | device();
    } while (!client.rejoinToken || _rejoinTokens.count(client.rejoinToken));
    if (_rejoinTokens.size() >= kMaxRejoinTokens) {
        // Make room by forgetting the oldest token whose player is not here now.
        for (auto it = _rejoinTokenOrder.begin(); it != _rejoinTokenOrder.end(); ++it) {
            uint64_t oldest = *it;
            bool inUse = std::any_of(_clients.begin(), _clients.end(), [&](const auto &entry) {
                return entry.second.welcomed && entry.second.rejoinToken == oldest;
            });
            if (inUse) {
                continue;
            }
            hostRetireToken(oldest);
            break;
        }
    }
    if (_rejoinTokens.size() < kMaxRejoinTokens) {
        _rejoinTokens[client.rejoinToken] = RejoinToken {client.name, false};
        _rejoinTokenOrder.push_back(client.rejoinToken);
    }
}

void CoopSession::hostMarkApproved(HostClient &client) {
    const bool wasApproved = hostApproved(client);
    client.approved = true;
    _inventoryDirty = true;
    _sheetDirty = true;
    if (auto token = _rejoinTokens.find(client.rejoinToken); token != _rejoinTokens.end() && token->second.name == client.name) {
        token->second.approved = true;
    }
    if (_ready.active() && !wasApproved) {
        CoopReadyCheck::Player player;
        player.key = client.clientId;
        player.name = client.name;
        _ready.addPlayer(player);
        hostSendReady(client, true);
    }
}

bool CoopSession::hostApproved(const HostClient &client) const {
    // With nobody to ask, everyone who is welcomed is in.
    return client.approved || client.trusted || (!_config.askToJoin && !_approver);
}

void CoopSession::hostForgetRejoinToken(const HostClient &client) {
    if (!client.rejoinToken || client.replaced) {
        return;
    }
    auto token = _rejoinTokens.find(client.rejoinToken);
    if (token == _rejoinTokens.end() || token->second.approved) {
        return;
    }
    hostRetireToken(client.rejoinToken);
}

void CoopSession::hostRetireToken(uint64_t token) {
    if (auto entry = _rejoinTokens.find(token); entry != _rejoinTokens.end()) {
        const auto &name = entry->second.name;
        _reservations.erase(name);
        if (auto owner = _guestOwners.find(name); owner != _guestOwners.end() && owner->second == token) {
            // The character and its loot go with the identity: whoever takes
            // the name next brings their own.
            hostRetireGuest(name, true);
        }
        _rejoinTokens.erase(entry);
    }
    _rejoinTokenOrder.erase(std::remove(_rejoinTokenOrder.begin(), _rejoinTokenOrder.end(), token), _rejoinTokenOrder.end());
}

void CoopSession::hostRetireGuest(const std::string &name, bool loot) {
    if (auto parked = _parkedGuests.find(name); parked != _parkedGuests.end()) {
        // Nobody can come back for it: a character still waiting leaves now.
        hostDestroyGuestCreature(parked->second.creatureId);
        _parkedGuests.erase(parked);
    }
    _guests.erase(name);
    _guestOwners.erase(name);
    if (loot) {
        _lootLedger.forgetGuest(name);
    }
}

void CoopSession::hostTrimAbsentGuests() {
    auto present = [&](uint64_t token) {
        return token && std::any_of(_clients.begin(), _clients.end(), [&](const auto &entry) {
            return entry.second.welcomed && entry.second.rejoinToken == token;
        });
    };
    // A record whose token is gone cannot be claimed by anyone: it goes now.
    for (auto it = _guests.begin(); it != _guests.end();) {
        auto owner = _guestOwners.find(it->first);
        uint64_t token = owner != _guestOwners.end() ? owner->second : 0;
        auto name = it->first;
        ++it;
        if (!present(token) && !_rejoinTokens.count(token)) {
            hostRetireGuest(name, true);
        }
    }
    auto absent = [&]() {
        size_t count = 0;
        for (const auto &[name, token] : _guestOwners) {
            count += present(token) ? 0 : 1;
        }
        return count;
    };
    // Oldest first, the way the token table makes room.
    for (size_t i = 0; i < _rejoinTokenOrder.size() && absent() > kMaxAbsentGuests;) {
        uint64_t token = _rejoinTokenOrder[i];
        auto entry = _rejoinTokens.find(token);
        bool owns = entry != _rejoinTokens.end() && _guestOwners.count(entry->second.name) &&
                    _guestOwners.at(entry->second.name) == token;
        if (owns && !present(token)) {
            hostRetireToken(token); // erases from the order: i now points at the next
        } else {
            ++i;
        }
    }
}

void CoopSession::hostTakeControl(Creature &creature) {
    // Drop what the party AI queued (a follow, a combat round) so the
    // player's first order is not fighting it; a scene's actions stay.
    if (creature.isCommandable() && !creature.isInConversation() &&
        !_game.combat().awaitsRoundEnd(creature, std::nullopt)) {
        creature.clearAllActions();
    }
}

void CoopSession::hostUpdateSlots() {
    // Host Co-op (Paired Mode): the guest plays its own character and is given
    // its partner, the companion the party sets aside for it. Free Mode guests
    // play their own characters only. Story Mode's companion slots (a guest
    // taking any free companion, hub leases, reservations) went with issue #245.
    auto &party = _game.party();
    for (auto &[connection, client] : _clients) {
        if (!client.welcomed || !client.slotRequested || client.slot.status == SlotStatus::Declined) {
            continue;
        }
        if (!pairedMode()) {
            if (!client.slotAnswered) {
                client.slotAnswered = true;
                client.slot.status = SlotStatus::Waiting;
                _inventoryDirty = true;
                _sheetDirty = true;
                hostSendSlot(client, false);
            }
            continue;
        }
        client.slotAnswered = true;
        const uint32_t previous = client.slot.creatureId;
        client.slot = SlotAssign();
        if (client.approved) {
            for (const auto &member : party.members()) {
                if (party.isPairedGuestMember(member)) {
                    client.slot = {SlotStatus::Assigned, member.npc, member.creature->id(), member.creature->tag()};
                    if (member.npc != client.partnerNoticeNpc) {
                        // A forced party change handed the guest another
                        // partner; the first one needs no notice.
                        if (client.partnerNoticeNpc >= 0) {
                            auto name = member.creature->name();
                            if (name.empty()) {
                                name = member.creature->tag();
                            }
                            hostNotice(client, NoticeKind::Info, name + " is your companion for now. Press Tab to switch.");
                        }
                        client.partnerNoticeNpc = member.npc;
                    }
                    break;
                }
            }
        }
        if (client.playingCompanion &&
            (previous != client.slot.creatureId ||
             (client.guestId && hostControlledId(client) != client.slot.creatureId))) {
            // The companion left the guest's hands (the story removed it): a
            // held movement key must not keep it running under the AI.
            if (client.steerApplied && previous) {
                if (auto old = _game.getObjectById<Creature>(previous); old && old->isRuntimeLive()) {
                    old->setMovementType(Creature::MovementType::None);
                }
            }
            client.playingCompanion = false;
            client.steer.moving = false;
            client.steerTimeline.stop();
            client.steerApplied = false;
            hostSendContainer(client, false);
        }
        if (previous != client.slot.creatureId) {
            _inventoryDirty = true;
            _sheetDirty = true;
        }
        hostSendSlot(client, false);
    }
}

bool CoopSession::answerJoin(uint32_t clientId, bool accept) {
    for (auto &[connection, client] : _clients) {
        if (client.clientId != clientId || client.approval != HostClient::Approval::Pending) {
            continue;
        }
        client.approval = accept ? HostClient::Approval::Accepted : HostClient::Approval::Declined;
        if (accept) {
            hostMarkApproved(client);
            // Before any module this is the lobby: the player hears it is in.
            hostSendJoinStatus(client, JoinAnswer::Accepted);
        } else if (client.slot.status != SlotStatus::Declined) {
            // Told at once, in the lobby too (hostUpdateGuests would say it
            // on the next tick); the connection closes after the Reject.
            client.slot = SlotAssign();
            client.slot.status = SlotStatus::Declined;
            send(client.connection, encode(client.slot));
            hostReject(client, RejectReason::Declined, "the host declined the request");
        }
        info("Co-op: the host " + std::string(accept ? "accepted " : "declined ") + client.name + " (client " +
             std::to_string(clientId) + ")");
        uint64_t promptSerial = _joinQueue.promptSerial();
        if (_joinQueue.remove(clientId)) {
            if (_game._confirmPopup && _game._confirmPopup->isVisible() && _game._confirmPopup->serial() == promptSerial) {
                // Answered elsewhere (the Co-op screen, the harness): the prompt goes.
                _game._confirmPopup->hide();
                info("Co-op: join prompt for client " + std::to_string(clientId) + " taken down: answered elsewhere");
            }
        }
        hostUpdateSlots();
        return true;
    }
    return false;
}

std::vector<uint32_t> CoopSession::pendingJoins() const {
    std::vector<std::pair<uint64_t, uint32_t>> pending;
    for (const auto &[connection, client] : _clients) {
        if (client.welcomed && client.approval == HostClient::Approval::Pending) {
            pending.emplace_back(client.requestOrder, client.clientId);
        }
    }
    std::sort(pending.begin(), pending.end());
    std::vector<uint32_t> result;
    for (const auto &entry : pending) {
        result.push_back(entry.second);
    }
    return result;
}

void CoopSession::hostSendJoinStatus(HostClient &client, JoinAnswer answer) {
    JoinStatus status;
    status.answer = answer;
    send(client.connection, encode(status));
}

bool CoopSession::regroup(uint32_t clientId, std::string &why) {
    why.clear();
    if (!isHost()) {
        why = "only the host moves characters";
        return false;
    }
    HostClient *client = nullptr;
    for (auto &[connection, candidate] : _clients) {
        if (candidate.clientId == clientId && candidate.welcomed) {
            client = &candidate;
        }
    }
    if (!client) {
        why = "no such player";
        return false;
    }
    auto refuse = [&](const char *reason) {
        why = reason;
        info("Co-op: regroup of " + client->name + " refused: " + why);
        return false;
    };
    auto module = _game.module();
    const auto screen = _game.currentScreen();
    if (!module || !module->area() || _game.isModuleTransitionScheduled() || !hasHostModule()) {
        return refuse("the area is changing");
    }
    if (_game.movie()) {
        return refuse("a movie is playing");
    }
    if (_game.isConversationActive() || _game.isDialogUnderWay() || conversationHeld() || !hostStandInPause().empty() ||
        (screen != Game::Screen::InGame && screen != Game::Screen::InGameMenu)) {
        return refuse("a conversation or cutscene is under way");
    }
    auto creature = _game.getObjectById<Creature>(hostControlledId(*client));
    auto leader = _game.party().getLeader();
    if (!creature || !creature->isRuntimeLive() || creature->isDead() || creature->isTemporarilyDead() ||
        !isInArea(*module->area(), *creature)) {
        return refuse("there is no character of yours here");
    }
    if (!leader || leader == creature) {
        return refuse("your character leads the party");
    }
    if (_game.party().isInCombat() || creature->isInCombat() || leader->isInCombat()) {
        return refuse("the party is in combat");
    }
    const float now = hostNow();
    if (now - client->regroupAt < kRegroupCooldownSeconds) {
        return refuse("wait a few seconds after the last regroup");
    }
    const glm::vec3 from = creature->position();
    const float facing = creature->getFacing();
    if (!hostPlaceBesideLeader(*creature, *leader, 0, client->name + "'s regroup")) {
        creature->setPosition(from); // nothing moves when no spot is found
        creature->setFacing(facing);
        return refuse("there is no free walkable spot beside the host");
    }
    creature->clearAllActions();
    creature->setMovementType(Creature::MovementType::None);
    creature->setFacing(leader->getFacing());
    client->regroupAt = now;
    client->steer = Steer();
    client->steerApplied = false;
    client->steerStayRun = 0;
    const glm::vec3 to = creature->position();
    char where[160];
    std::snprintf(where, sizeof(where), "from (%.2f, %.2f, %.2f) to (%.2f, %.2f, %.2f)", from.x, from.y, from.z, to.x, to.y, to.z);
    info("Co-op: " + client->name + " regroups " + creature->tag() + " (id " + std::to_string(creature->id()) + ") " + where +
         " beside " + leader->tag());
    return true;
}

uint32_t CoopSession::clientRegroup() {
    if (!isClient()) {
        return 0;
    }
    return submitRequest(CommandType::Regroup, 0, 0);
}

double CoopSession::joinClock() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - _joinClockStart).count();
}

void CoopSession::hostQueueJoin(const HostClient &client) {
    if (_joinQueue.request(client.clientId, joinClock(), client.requestOrder)) {
        info("Co-op: join request " + std::to_string(_joinQueue.size()) + " in line: client " + std::to_string(client.clientId) +
             " (" + client.name + ") at tick " + std::to_string(_game.tickCount()));
    }
}

void CoopSession::hostPromptJoin() {
    // The queue is the pending requests, oldest first: none missing (a request
    // made where nothing queued it), none stale (answered, or the player gone).
    for (auto &[connection, client] : _clients) {
        if (client.approval == HostClient::Approval::Pending && !_joinQueue.contains(client.clientId)) {
            hostQueueJoin(client);
        }
    }
    for (uint32_t id : _joinQueue.clients()) {
        bool pending = std::any_of(_clients.begin(), _clients.end(), [id](const auto &entry) {
            return entry.second.clientId == id && entry.second.approval == HostClient::Approval::Pending;
        });
        if (!pending) {
            uint64_t promptSerial = _joinQueue.promptSerial();
            if (_joinQueue.remove(id) && _game._confirmPopup && _game._confirmPopup->isVisible() &&
                _game._confirmPopup->serial() == promptSerial) {
                _game._confirmPopup->hide();
            }
        }
    }
    if (_joinQueue.empty()) {
        return;
    }
    // A request the host has not answered for a while: its player hears that
    // it is still waiting, instead of watching a join that seems stuck.
    double now = joinClock();
    for (uint32_t id : _joinQueue.overdue(now, kJoinReminderSeconds)) {
        for (auto &[connection, client] : _clients) {
            if (client.clientId == id) {
                int waited = static_cast<int>(_joinQueue.waited(id, now));
                info("Co-op: join request of client " + std::to_string(id) + " unanswered for " + std::to_string(waited) + " s");
                hostNotice(client, NoticeKind::Info,
                           "The host has not answered your request to join yet (" + std::to_string(waited) + " s); still waiting.");
            }
        }
    }
    bool visible = _game._confirmPopup && _game._confirmPopup->isVisible();
    uint64_t serial = _game._confirmPopup ? _game._confirmPopup->serial() : 0;
    if (uint32_t lost = _joinQueue.checkPrompt(visible, serial)) {
        // Something else took the prompt down unanswered: a screen change
        // (a cutscene's conversation starting), a message box or a tutorial
        // window in its place. Ask again once the game is back, first, instead
        // of leaving the player waiting with no way for the host to answer.
        info("Co-op: the join prompt for client " + std::to_string(lost) + " was taken down unanswered; asking again");
    }
    // One prompt at a time, in the game, when no other prompt is up, and not
    // in the moment a conversation is starting: the game settled in play first.
    bool inGame = _game.currentScreen() == Game::Screen::InGame && !_game.movie();
    bool conversationComing = _game.isConversationActive() || _game.isDialogUnderWay();
    // A conversation held for loading players is not about to start: it waits
    // for them, a joiner waiting for this answer among them, and it waits
    // while the prompt is up (hostUpdateHeldConversation).
    bool heldForPlayers = (conversationHeld() && !_game.isConversationActive()) || openingConversationPending();
    bool settled = _joinQueue.mayPrompt(inGame, conversationComing, now, kJoinPromptSettleSeconds, kJoinPromptMaxDeferSeconds,
                                        heldForPlayers);
    uint32_t id = _joinQueue.next();
    if (!id || !showsPrompts() || !settled) {
        return;
    }
    if (!_game._confirmPopup) {
        _game._confirmPopup = _game.tryLoadGUI<ConfirmPopup>();
    }
    if (!_game._confirmPopup || _game._confirmPopup->isVisible()) {
        return;
    }
    for (auto &[connection, client] : _clients) {
        if (client.clientId != id) {
            continue;
        }
        auto companion = client.approvalName.empty() ? client.approvalTag : client.approvalName;
        _game._confirmPopup->showChoices(
            client.name + (companion.empty() ? std::string(" wants to join.") : " wants to join as " + companion + "."),
            {{"Accept", [this, id]() { answerJoin(id, true); }},
             {"Decline", [this, id]() { answerJoin(id, false); }}});
        _joinQueue.shown(id, _game._confirmPopup->serial());
        info("Co-op: join prompt up for client " + std::to_string(id) + " (" + client.name + "), " +
             std::to_string(_joinQueue.size()) + " waiting");
        return;
    }
}

void CoopSession::hostPartyDefeated() {
    _hostDefeated = true;
    info("Co-op: the party is defeated; the host is choosing");
    for (auto &[connection, client] : _clients) {
        if (client.welcomed) {
            hostNotice(client, NoticeKind::Defeat, "Party defeated: the host is choosing...");
        }
    }
    _game.showDeathScreen();
}

void CoopSession::hostUpdateServiceLock() {
    // Design, "Code rules": the code locks while the session is full, so the
    // service turns joiners away before they reach the host.
    int welcomed = static_cast<int>(std::count_if(_clients.begin(), _clients.end(), [](const auto &entry) {
        return entry.second.welcomed;
    }));
    _transport->setJoinLocked(welcomed >= _config.maxClients);
}

std::vector<CoopSession::PlayerSummary> CoopSession::players() const {
    std::vector<PlayerSummary> result;
    for (const auto &[connection, client] : _clients) {
        if (!client.welcomed) {
            continue;
        }
        PlayerSummary player;
        player.clientId = client.clientId;
        player.name = client.name;
        player.companion = client.slot.status == SlotStatus::Assigned ? client.slot.tag : std::string();
        player.waiting = client.approval == HostClient::Approval::Pending;
        player.accepted = !player.waiting && client.approval != HostClient::Approval::Declined && hostApproved(client);
        player.stage = hostGuestStage(client);
        result.push_back(std::move(player));
    }
    return result;
}

CoopGuestStage CoopSession::hostGuestStage(const HostClient &client) const {
    CoopGuestStageInput in;
    in.waitingForAnswer = client.approval == HostClient::Approval::Pending;
    in.accepted = !in.waitingForAnswer && client.approval != HostClient::Approval::Declined && hostApproved(client);
    in.needsCharacter = usesGuestCharacters();
    in.characterReceived = client.guestReceived;
    in.hostGeneration = hasHostModule() ? _generation : 0;
    in.moduleGeneration = client.moduleGeneration;
    in.loadedGeneration = client.loadedGeneration;
    return coopGuestStage(in);
}

std::string CoopSession::hostModuleName() const {
    auto module = isHost() ? _hostModule.lock() : nullptr;
    return module ? module->name() : std::string();
}

std::vector<std::string> CoopSession::hostJoiningLines() const {
    std::vector<std::string> lines;
    if (!isHost()) {
        return lines;
    }
    const auto module = hostModuleName();
    for (const auto &player : players()) {
        auto line = coopHostGuestLine(player.name, player.stage, module);
        if (!line.empty()) {
            lines.push_back(std::move(line));
        }
    }
    return lines;
}

bool CoopSession::clientInLobby() const {
    return isClient() && _clientState == ClientState::Joined && !_reconnecting && !_moduleLoaded && _module.module.empty();
}

CoopClientStage CoopSession::clientStage() const {
    if (!isClient()) {
        return CoopClientStage::None;
    }
    switch (joinProgress()) {
    case JoinProgress::Connecting:
        return CoopClientStage::Connecting;
    case JoinProgress::Reconnecting:
        return CoopClientStage::Reconnecting;
    case JoinProgress::Failed:
        return CoopClientStage::None;
    default:
        break;
    }
    if (_clientState != ClientState::Joined) {
        return CoopClientStage::None;
    }
    // Character generation says what it is doing; a guest still making its
    // character has not asked to come in yet.
    if (usesGuestCharacters() && !_guestSent) {
        return CoopClientStage::None;
    }
    if (clientInLobby()) {
        // The host is still in its menus: say whether it has answered.
        if (_joinAnswer == JoinAnswer::Asked) {
            return CoopClientStage::Asked;
        }
        return _joinAnswer == JoinAnswer::Accepted ? CoopClientStage::Accepted : CoopClientStage::Lobby;
    }
    if (_slot.status == SlotStatus::Waiting || _slot.status == SlotStatus::Released) {
        if (usesGuestCharacters()) {
            // The host sends Asked only when it holds the request for an
            // answer (askToJoin). Otherwise the guest's character waits for
            // the host's scene to end: the host does not bring a new
            // character into a running conversation or cutscene
            // (hostUpdateGuests), and the slot stays waiting meanwhile.
            const bool asked = _joinAnswer == JoinAnswer::Asked;
            const bool hostInScene = _world.conversation.active || _world.movie;
            return coopGuestCharacterWait(asked, hostInScene);
        }
        return CoopClientStage::Waiting;
    }
    return CoopClientStage::None;
}

double CoopSession::lastNoticeSeconds() const {
    if (_lastNotice.empty()) {
        return 1.0e9;
    }
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - _lastNoticeAt).count();
}

OnlineStatus CoopSession::onlineStatus() const {
    return _transport ? _transport->onlineStatus() : OnlineStatus();
}

std::string CoopSession::connectionRoutes() const {
    return _transport ? _transport->connectionRoutes() : std::string();
}

void CoopSession::reissueCode() {
    if (isHost() && _transport) {
        _transport->reissueCode();
    }
}

CoopSession::JoinProgress CoopSession::joinProgress() const {
    if (_reconnecting) {
        return JoinProgress::Reconnecting;
    }
    switch (_clientState) {
    case ClientState::Connecting:
    case ClientState::Handshaking:
        return JoinProgress::Connecting;
    case ClientState::Joined:
        return _slot.status == SlotStatus::Assigned || _moduleLoaded ? JoinProgress::Joined : JoinProgress::Waiting;
    case ClientState::Reconnecting:
        return JoinProgress::Reconnecting;
    default:
        return JoinProgress::Failed;
    }
}

std::string CoopSession::failureMessage() const {
    if (_clientState == ClientState::Rejected) {
        switch (_reject.reason) {
        case RejectReason::ProtocolMismatch:
        case RejectReason::BuildMismatch:
            return "Version mismatch: you and the host have different releases. Compare the version in each launcher's title bar and update the older one.";
        case RejectReason::FilesMismatchK1:
        case RejectReason::FilesMismatchK2: {
            // The detail names what differs: chitin.key, dialog.tlk or the modules folder.
            std::string game = _reject.reason == RejectReason::FilesMismatchK1 ? "Knights of the Old Republic" : "Knights of the Old Republic II";
            std::string detail = _reject.detail;
            auto colon = detail.find(": ");
            std::string files = colon == std::string::npos ? detail : detail.substr(colon + 2);
            return "Your " + game + " files differ from the host's (" + files + "). Both players need the same version.";
        }
        case RejectReason::FilesUnchecked:
            if (_reject.detail == "host") {
                return "The host couldn't check its own game files, so nobody can join. The host should check its log and host again.";
            }
            return "Your game files couldn't be checked, so you can't join. Check your log and try again.";
        case RejectReason::ModeMismatch:
            return "The host is playing a different co-op mode.";
        case RejectReason::SessionFull:
            return "The host's game is full.";
        case RejectReason::Declined:
            return "The host declined your request to join.";
        case RejectReason::Kicked:
            return "The host removed you from the game.";
        case RejectReason::BadPassword:
            return _config.password.empty() ? "This game needs a password." : "That password is not right.";
        default:
            return "The host refused the connection (" + std::string(rejectReasonName(_reject.reason)) + ").";
        }
    }
    const auto &reason = _disconnectReason;
    auto starts = [&](const char *prefix) { return reason.rfind(prefix, 0) == 0; };
    if (starts("service:bad_code")) {
        return "No game has that code. Check the code and try again.";
    }
    // A direct host's transport closes a connection past its guest limit
    // itself, before the session could send SessionFull.
    if (starts("service:host_full") || reason == "session full") {
        return "The host's game is full.";
    }
    if (starts("service:host_left")) {
        return "The host closed the game.";
    }
    if (starts("service:rate_limited")) {
        return "Too many attempts. Wait a minute and try again.";
    }
    if (starts("service:version")) {
        return "Version mismatch with the co-op service: update the game.";
    }
    if (starts("service:unreachable")) {
        return "Cannot reach the co-op service. Check your connection.";
    }
    if (starts("service:server_full")) {
        return "The co-op service is busy. Try again later.";
    }
    if (starts("service:no_route")) {
        return "Could not connect to the host (no network path, even through the relay).";
    }
    if (_hostEnded) {
        // No module ever came: the host left its lobby.
        return _module.module.empty() && !_moduleLoaded ? "The host stopped hosting before the game started." : "The host ended the game.";
    }
    if (_everJoined) {
        return "Lost the connection to the host.";
    }
    // Which invite routes were tried (issue #49), after the reason; the Co-op
    // menu matches the reason's start for its Tailscale advice.
    const auto routes = _disconnectRoutes.empty() ? std::string() : "\n" + _disconnectRoutes;
    if (reason.find("imed out") != std::string::npos || reason.find("imeout") != std::string::npos) {
        return "Connecting timed out: the host did not answer." + routes;
    }
    return (reason.empty() ? "Could not connect to the host." : "Could not connect to the host (" + reason + ").") + routes;
}

void CoopSession::removePairedGuests() {
    if (!pairedMode() || !isHost()) {
        return;
    }
    for (auto &[connection, client] : _clients) {
        hostDespawnGuest(client);
    }
}

void CoopSession::beforeTick() {
    if (!isHost()) {
        return;
    }
    hostDetectModuleChange(); // a console/save load may occur after the network poll
    hostUpdateSlots(); // scripts may remove or replace actors before queued input drains
    hostUpdateHeldConversation();
    uint64_t tick = _game.tickCount();
    for (auto &[connection, client] : _clients) {
        while (!client.pending.empty()) {
            Command command = client.pending.front();
            client.pending.pop_front();
            CommandReject reason;
            CoopCommandTargets targets;
            bool session = false;
            if (command.generation != _generation) {
                reason = CommandReject::Busy;
            } else if (!client.limiter.allow(tick, _game.tickRate())) {
                reason = CommandReject::RateLimited;
            } else {
                reason = hostSessionCommand(client, command, session);
                if (!session) {
                    reason = hostStoreCommand(client, command, session);
                }
                if (!session) {
                    reason = hostBenchCommand(client, command, session);
                }
                if (!session) {
                    reason = hostMiniGameCommand(client, command, session);
                }
                if (!session) {
                    reason = hostOfferCommand(client, command, session);
                }
                if (!session) {
                    reason = hostCompanionCommand(client, command, session);
                }
                if (!session) {
                    uint32_t controlled = hostControlledId(client);
                    bool own = controlled != 0 && controlled == client.guestId;
                    reason = validateCoopCommand(_game, command, controlled, targets, own, guestsOwnInventories());
                    if (reason == CommandReject::None && hostGuestHeldForScene(client, controlled)) {
                        // Paired Mode: the character stays in the host's scene
                        // but takes no orders until it ends (#172).
                        reason = CommandReject::Busy;
                    }
                    if (reason == CommandReject::HostLeadsConversation && _config.dedicated && freeMode() && controlled == client.guestId &&
                        client.clientId == _storyDrivers.driver() && targets.target && !targets.target->conversation().empty()) {
                        // Dedicated host: nobody leads on the host's side, so the
                        // story driver talks to anyone (docs/dedicated_host.md).
                        reason = hostDriverConversation(client, targets.target);
                        if (reason == CommandReject::None) {
                            session = true;
                        }
                    }
                    if (reason == CommandReject::HostLeadsConversation && freeMode() && controlled == client.guestId &&
                        targets.target && targets.target->type() == ObjectType::Placeable) {
                        // Free Mode terminals: info-only ones are open to guests;
                        // story ones only through the host's hand-over.
                        reason = hostGuestTerminal(client, targets.target);
                        if (reason == CommandReject::None) {
                            session = true;
                        }
                    }
                    if (reason == CommandReject::StoreUnavailable && freeMode() && controlled == client.guestId &&
                        hostOfferGuest(client, targets.target)) {
                        // Free Mode: a guest gets a prompt ("Browse store", "Play
                        // Pazaak") instead of the conversation.
                        reason = CommandReject::None;
                        session = true;
                    }
                    if (reason == CommandReject::StoreUnavailable && !freeMode() &&
                        targets.target && hostRefusesTrade(client, *targets.target)) {
                        // Story Mode: the merchant's conversation would not
                        // open the store now; the refusal notice went out.
                        reason = CommandReject::None;
                        session = true;
                    }
                    if (reason == CommandReject::StoreUnavailable && !freeMode() &&
                        hostOpenGuestStore(client, targets.target)) {
                        // Any player may open a store directly.
                        reason = CommandReject::None;
                        session = true;
                    }
                    if (reason == CommandReject::None && targets.use == CoopUse::Transition && _config.hostOnlyTransitions) {
                        reason = CommandReject::HostOnlyTransitions;
                    }
                    // The terminal design: a console that changes story state
                    // is the host's until the host hands it over; one that
                    // only shows information is open to anyone.
                    if (reason == CommandReject::None && targets.use == CoopUse::Placeable && targets.story && targets.target &&
                        !client.handedOver.count(targets.target->id())) {
                        reason = CommandReject::NotHandedOver;
                        hostPromptHandOver(client, *targets.target);
                    }
                }
            }
            if (reason == CommandReject::None) {
                if (!session) {
                    if (targets.use == CoopUse::Normal) {
                        if (targets.actor && targets.target &&
                            (command.type == CommandType::Attack || command.type == CommandType::UseFeat)) {
                            const auto &actor = *targets.actor;
                            info("Co-op combat order seq=" + std::to_string(command.seq) +
                                 " actor=" + std::to_string(actor.id()) + " target=" + std::to_string(command.target) +
                                 " feat=" + std::to_string(command.type == CommandType::UseFeat ? command.param : -1) +
                                 " distance=" + std::to_string(glm::distance(actor.position(), targets.target->position())) +
                                 " actions=" + std::to_string(actor.actions().size()) +
                                 " scheduled=" + std::to_string(_game.combat().hasScheduled(actor)) +
                                 " awaitingRound=" + std::to_string(_game.combat().awaitsRoundEnd(actor, std::nullopt)));
                        }
                        executeCoopCommand(_game, command, targets);
                    } else {
                        hostCarryOutUse(client, command, targets);
                    }
                }
                ++client.commandsAccepted;
                _inventoryDirty = true;
                _sheetDirty = true;
            } else {
                ++client.commandsRejected;
                ++client.rejectCounts[static_cast<uint8_t>(reason)];
            }
            info(std::string("Co-op: client ") + std::to_string(client.clientId) + " command " + std::to_string(command.seq) +
                 " " + commandTypeName(command.type) + " target " + std::to_string(command.target) + " -> " +
                 (reason == CommandReject::None ? "accepted" : commandRejectName(reason)) + " before tick " +
                 std::to_string(tick + 1));
            CommandResult result {command.seq, reason == CommandReject::None, reason, static_cast<uint32_t>(tick + 1)};
            send(client.connection, encode(result));
        }
    }
    hostApplySteering();
}

std::map<uint32_t, EntityState> CoopSession::hostCaptureEntities() const {
    std::map<uint32_t, EntityState> result;
    auto module = _game.module();
    if (!module || !module->area()) {
        return result;
    }
    for (const auto &object : module->area()->objects()) {
        if (!object || !object->isRuntimeLive() || !CoopReplication::isReplicated(*object)) {
            continue;
        }
        result.emplace(object->id(), hostCaptureEntity(*object));
    }
    // A creature destroyed as it fell stays as it died until every guest
    // has it (onFallenCreatureDestroyed); one destroyed with no fade, hidden
    // (onCreatureDestroyedWithoutFade).
    for (const auto &[id, linger] : _hostFallenLingers) {
        result.emplace(id, linger.state);
    }
    // The bodies the host keeps of destroyed creatures (#210): a guest that
    // saw them die keeps its own until the host lets them fade, and one that
    // joins or rejoins later is sent them as dead creatures to lay down. They
    // are no objects of the area any more, so the loop above never sees them.
    auto player = _game.party().player();
    for (const auto &corpse : module->area()->keptCorpses()) {
        const auto &owner = corpse.owner;
        if (!owner || owner->type() != ObjectType::Creature || result.count(owner->id()) || owner == player) {
            continue;
        }
        std::string key;
        if (auto found = _hostKeys.find(owner->id()); found != _hostKeys.end()) {
            key = found->second;
        }
        auto state = CoopReplication::captureCorpse(*owner, key, corpse.model.get());
        hostFillLook(static_cast<const Creature &>(*owner), state.look);
        state.look.playerName.clear();
        result.emplace(owner->id(), std::move(state));
    }
    return result;
}

EntityState CoopSession::hostCaptureEntity(const Object &object) const {
    std::string key;
    // The host's player always travels as the reserved key, which a
    // client binds to its own player placeholder. Load keys built with
    // the player already in the area (hosting started after a save or
    // module load) give it an area key no client's fresh load has, and
    // the client then built a second host character beside its own.
    if (&object == _game.party().player().get()) {
        key = kPlayerLoadKey;
    } else if (auto found = _hostKeys.find(object.id()); found != _hostKeys.end()) {
        key = found->second;
    }
    auto state = CoopReplication::capture(object, key);
    if (auto source = _standInSource.find(object.id()); source != _standInSource.end()) {
        // A stand-in has no template: the client builds the same look.
        auto &creature = static_cast<const Creature &>(object);
        auto templ = _standInTemplate.find(object.id());
        state.resref = coopStandInResRef(creature.appearance(), static_cast<int>(creature.gender()), source->second,
                                         templ != _standInTemplate.end() ? templ->second : std::string());
    }
    if (object.type() == ObjectType::Creature) {
        const auto &creature = static_cast<const Creature &>(object);
        if (_game.party().isMember(object)) {
            state.flags |= kFlagPartyMember;
        }
        if (&object == _game.party().getLeader().get() || isPlayerControlled(object.id()) ||
            creature.isCoopPartyCharacter()) {
            state.flags |= kFlagPlayer;
        }
        hostFillLook(creature, state.look);
    }
    return state;
}

void CoopSession::onFallenCreatureDestroyed(const Creature &creature) {
    if (!isHost() || !creature.hasFallen() || !CoopReplication::isReplicated(creature)) {
        return;
    }
    auto state = hostCaptureEntity(creature);
    // Only a guest that was sent the creature standing (or less hurt) and
    // not yet as it died needs it kept: a corpse a script clears away later,
    // or a creature no guest has seen, goes at once.
    bool unsent = false;
    for (const auto &[connection, client] : _clients) {
        if (!client.welcomed || client.moduleGeneration != _generation || client.history.empty()) {
            continue;
        }
        const auto *sent = client.history.back().find(creature.id());
        if (sent && (sent->dead != state.dead || sent->hp != state.hp)) {
            unsent = true;
            break;
        }
    }
    if (!unsent) {
        return;
    }
    // The tick after this one, so a snapshot captured before the destroy in
    // this tick does not count as having carried it.
    FallenLinger linger;
    linger.state = std::move(state);
    linger.sinceTick = static_cast<uint32_t>(_game.tickCount()) + 1;
    _hostFallenLingers[creature.id()] = std::move(linger);
}

void CoopSession::onCreatureDestroyedWithoutFade(const Creature &creature) {
    if (!isHost() || creature.hasFallen() || creature.keepsCorpse() || !creature.deletesWithoutFade() ||
        !CoopReplication::isReplicated(creature)) {
        return;
    }
    auto state = hostCaptureEntity(creature);
    // The players' characters and the party come and go by their own paths.
    if (state.flags & (kFlagPlayer | kFlagPartyMember)) {
        return;
    }
    // Only a guest that was sent it shown needs to see it hidden first.
    bool shown = false;
    for (const auto &[connection, client] : _clients) {
        if (!client.welcomed || client.moduleGeneration != _generation || client.history.empty()) {
            continue;
        }
        const auto *sent = client.history.back().find(creature.id());
        if (sent && (sent->flags & kFlagVisible)) {
            shown = true;
            break;
        }
    }
    if (!shown) {
        return;
    }
    state.flags = static_cast<uint8_t>(state.flags & ~(kFlagVisible | kFlagSelectable));
    FallenLinger linger;
    linger.state = std::move(state);
    linger.sinceTick = static_cast<uint32_t>(_game.tickCount()) + 1;
    _hostFallenLingers[creature.id()] = std::move(linger);
}

void CoopSession::hostPruneFallenLingers() {
    // Kept until every guest in the visit has acknowledged a snapshot that
    // carries it, and no longer than a few seconds for one that never does.
    static constexpr uint32_t kMaxFallenLingerTicks = 300;
    const uint32_t tick = static_cast<uint32_t>(_game.tickCount());
    for (auto it = _hostFallenLingers.begin(); it != _hostFallenLingers.end();) {
        const uint32_t since = it->second.sinceTick;
        bool pending = false;
        for (const auto &[connection, client] : _clients) {
            if (client.welcomed && client.moduleGeneration == _generation && client.ackedTick < since) {
                pending = true;
                break;
            }
        }
        if (!pending || (tick > since && tick - since > kMaxFallenLingerTicks)) {
            it = _hostFallenLingers.erase(it);
        } else {
            ++it;
        }
    }
}

void CoopSession::hostFillLook(const Creature &creature, EntityLook &look) const {
    look = EntityLook();
    const HostClient *owner = nullptr;
    for (const auto &[connection, client] : _clients) {
        if (!client.welcomed) {
            continue;
        }
        // The name goes over the creature the player plays: the one the host
        // takes their orders for. The slot's creature is not always it (in
        // Paired Mode a guest's character plays while the slot names a
        // companion, or the slot kept an id from before a respawn), and a
        // guest's name floated over another creature or over nothing.
        const uint32_t controlled = hostControlledId(client);
        const bool plays = controlled ? controlled == creature.id()
                                      : client.guestId == creature.id();
        if (plays) {
            owner = &client;
            break;
        }
    }
    if (owner) {
        look.playerName = owner->name.substr(0, 32);
        look.colour = chatColourFor(owner->clientId);
    } else if (!_config.dedicated && _game.party().getLeader().get() == &creature) {
        look.playerName = (_config.playerName.empty() ? std::string("Host") : _config.playerName).substr(0, 32);
        look.colour = chatColourFor(0);
    }
    if (!isStandIn(creature.id()) && !creature.blueprintResRef().empty()) {
        // A party character from a template (the host's player after a warp,
        // p_carth, Taris's p_bastila, p_cand and p_t3m4, a companion a guest
        // plays) wears what the party gave it, not what its template does: a
        // client building it from the template showed the template's head,
        // body and armour (#210). An NPC from a template builds its own look.
        auto &party = _game.party();
        if (!party.isMember(creature) && party.getLeader().get() != &creature && !isPlayerControlled(creature.id())) {
            return;
        }
    }
    // Stand-ins, template-less retail save creatures and party characters
    // need the whole look.
    look.headRow = static_cast<int16_t>(std::clamp(creature.headRow(), -1, 32767));
    auto presentation = creature.presentation();
    look.bodyVariation = static_cast<int16_t>(std::clamp(presentation.bodyVariation, 0, 25));
    look.textureVariation = static_cast<int16_t>(std::clamp(presentation.textureVariation, 0, 255));
    for (const auto &[slot, item] : creature.equipment()) {
        if (!item || slot == InventorySlots::body || slot == InventorySlots::head || slot == InventorySlots::rightWeapon ||
            slot == InventorySlots::leftWeapon || look.slots.size() >= kMaxLookSlots) {
            continue;
        }
        std::string ref = item->blueprintResRef().empty() ? item->tag() : item->blueprintResRef();
        if (!ref.empty() && ref.size() <= kMaxStringBytes && slot >= 0 && slot < 256) {
            look.slots.push_back({static_cast<uint8_t>(slot), ref});
        }
    }
}

std::vector<CoopSession::Presence> CoopSession::presences() const {
    std::vector<Presence> result;
    if (isHost()) {
        auto module = _game.module();
        if (!module || !module->area()) {
            return result;
        }
        auto add = [&](const std::shared_ptr<Creature> &creature, bool own) {
            if (!creature || !creature->isRuntimeLive()) {
                return;
            }
            for (const auto &p : result) {
                if (p.object == creature) {
                    return;
                }
            }
            EntityLook look;
            hostFillLook(*creature, look);
            if (look.playerName.empty()) {
                return;
            }
            // A stand-in built from a template keeps its own name: "HK-47 (John)".
            auto label = _standInTemplate.count(creature->id()) ? coopStandInLabel(creature->name(), look.playerName) : look.playerName;
            result.push_back({creature, label, look.colour, own, !_game.party().isMember(*creature)});
        };
        add(_game.party().getLeader(), true);
        for (const auto &[connection, client] : _clients) {
            if (!client.welcomed) {
                continue;
            }
            for (uint32_t id : {client.guestId, client.slot.status == SlotStatus::Assigned ? client.slot.creatureId : 0u}) {
                if (id) {
                    add(_game.getObjectById<Creature>(id), false);
                }
            }
        }
        return result;
    }
    uint32_t controlled = controlledHostId();
    for (const auto &[hostId, replica] : _replicas) {
        if (replica.localId == 0 || replica.state.look.playerName.empty() || replica.state.type != static_cast<uint8_t>(ObjectType::Creature)) {
            continue;
        }
        if (auto object = _game.getObjectById(replica.localId); object && object->isRuntimeLive()) {
            std::string label = replica.state.look.playerName;
            int appearance = 0, gender = 0;
            uint32_t source = 0;
            std::string templ;
            if (parseCoopStandInResRef(replica.state.resref, appearance, gender, source, &templ) && !templ.empty()) {
                label = coopStandInLabel(static_cast<const Creature &>(*object).name(), label);
            }
            // The host can lead with a companion absent from the guest's
            // three local portraits. Only those portraits already show HP.
            const bool outsideParty = !_game.party().isMember(*object);
            result.push_back({std::move(object), label, replica.state.look.colour, hostId == controlled, outsideParty});
        }
    }
    return result;
}

std::vector<CoopSession::MapMarker> CoopSession::mapMarkers() const {
    std::vector<MapMarker> markers;
    if (isHost()) {
        for (const auto &[connection, client] : _clients) {
            if (!client.welcomed) {
                continue;
            }
            // Its party character, or the guest character it plays.
            for (uint32_t id : {client.slot.status == SlotStatus::Assigned ? client.slot.creatureId : 0u, client.guestId}) {
                auto object = id ? _game.getObjectById(id) : nullptr;
                if (!object || !object->isRuntimeLive()) {
                    continue;
                }
                bool seen = false;
                for (const auto &m : markers) {
                    seen = seen || m.object == object;
                }
                if (!seen) {
                    markers.push_back({std::move(object), true, chatColourFor(client.clientId)});
                }
            }
        }
        return markers;
    }
    uint32_t controlled = controlledHostId();
    for (const auto &[hostId, replica] : _replicas) {
        if (hostId == controlled || replica.localId == 0 ||
            (replica.state.flags & (kFlagPartyMember | kFlagPlayer)) == 0 || replica.state.dead) {
            continue;
        }
        if (auto object = _game.getObjectById(replica.localId)) {
            // A named character is a player's (the host's own included).
            markers.push_back({std::move(object), (replica.state.flags & kFlagPlayer) != 0 || !replica.state.look.playerName.empty(), replica.state.look.colour});
        }
    }
    return markers;
}

WorldState CoopSession::hostCaptureWorld() const {
    WorldState world;
    if (_game._credits) {
        world.credits = {_game._creditsSequence, _game._credits->transparentBackground(),
                         _game._credits->musicResRef().substr(0, kMaxStringBytes)};
    }
    world.screen = static_cast<uint8_t>(_game._screen);
    // std::clamp keeps a NaN, which the reader rejects: no fade then.
    float opacity = _game._globalFade.opacity();
    world.fadeOpacity = std::isfinite(opacity) ? std::clamp(opacity, 0.0f, 1.0f) : 0.0f;
    const auto &color = _game._globalFade.color();
    world.fadeColor = {color.x, color.y, color.z};
    world.movie = static_cast<bool>(_game._movie);
    if (world.movie) {
        world.movieName = _hostMovieName;
    }
    world.cameraType = static_cast<uint8_t>(_game._cameraType);
    if (_game._cameraType == CameraType::Static && _game._screen == Game::Screen::Conversation && _game._conversation) {
        // A placed shot: the guest needs its id to stand where the host does.
        int cameraId = 0;
        _game.getConversationCamera(cameraId);
        world.cameraId = cameraId > 0 ? static_cast<uint32_t>(cameraId) : 0;
    }
    bool personal = coopPersonalConversation(_game);
    if (personal) {
        // A workbench's own talk stays on the host's screen: the others play on.
        world.screen = static_cast<uint8_t>(Game::Screen::InGame);
        world.cameraType = static_cast<uint8_t>(CameraType::ThirdPerson);
        world.cameraId = 0;
    }
    if (!personal && _game._screen == Game::Screen::Conversation && _game._conversation) {
        auto state = _game._conversation->inspectionState();
        if (state.dialog) {
            auto &conversation = world.conversation;
            conversation.active = true;
            conversation.kind = _game._conversation == static_cast<Conversation *>(_game._dialog.get()) ? 0 : 1;
            conversation.dialog = state.dialog->resRef.substr(0, kMaxStringBytes);
            const auto &entries = state.dialog->entries;
            if (state.entry && !entries.empty() && state.entry >= entries.data() && state.entry < entries.data() + entries.size()) {
                conversation.entry = static_cast<int32_t>(state.entry - entries.data());
                conversation.speaker = state.entry->speaker.substr(0, kMaxStringBytes);
            }
            conversation.owner = state.owner ? state.owner->id() : 0;
            const auto &replies = state.dialog->replies;
            for (auto *reply : state.replies) {
                if (conversation.replies.size() >= kMaxReplies) {
                    break;
                }
                if (!replies.empty() && reply >= replies.data() && reply < replies.data() + replies.size()) {
                    conversation.replies.push_back(static_cast<int32_t>(reply - replies.data()));
                }
            }
            conversation.entryEnded = state.entryEnded;
            if (auto camera = _game._conversation->placeableCamera()) {
                conversation.placeableCamera = *camera;
            }
        }
    }
    for (const auto &member : _game.party().members()) {
        if (member.creature && world.party.size() < kMaxPartyEntries) {
            world.party.push_back({static_cast<int8_t>(member.npc), member.creature->id()});
        }
    }
    if (auto leader = _game.party().getLeader()) {
        world.leader = leader->id();
    }
    world.paused = _game.isPaused();
    if (world.paused) {
        world.pausedBy = _pausedBy.substr(0, kMaxStringBytes);
    }
    // Guests do not simulate combat, so they hear battle music when the host does.
    if (auto module = _game.module(); module && module->area()) {
        const auto &audio = module->area()->ambientAudio();
        world.battleMusic = audio.battleMusicPlaying;
        // Scripts change the tracks on the host only (MusicBattleChange and the like).
        auto &music = world.areaMusic;
        music.musicDay = audio.musicDay;
        music.musicNight = audio.musicNight;
        music.musicBattle = audio.musicBattle;
        music.musicDelay = audio.musicDelay;
        music.musicPlaying = audio.musicPlaying;
        music.ambientDay = audio.ambientSoundDay;
        music.ambientNight = audio.ambientSoundNight;
        music.ambientDayVolume = std::clamp(audio.ambientSoundDayVolume, 0, 100);
        music.ambientPlaying = audio.ambientSoundPlaying;
    }
    world.traps = hostCaptureTraps();
    // The map's return button as k_sup_guiopen last set it on the host
    // (hostRefreshReturn): a guest's client runs no scripts of its own.
    const auto &party = _game.party();
    world.returnOption.offered = party.isReturnOffered();
    world.returnOption.strRef = std::max(0, party.returnStrRef());
    world.returnOption.queryStrRef = std::max(0, party.returnQueryStrRef());
    return world;
}

// As the host draws a trap (Trigger::updateTrapPresentation): flagged, found,
// or not hostile to the leader (the party's own mines); here found by anyone
// in the party, guests' characters included. A mine standing for a trapped
// door or placeable is the door's or placeable's and is not drawn.
std::vector<TrapMarker> CoopSession::hostCaptureTraps() const {
    std::vector<TrapMarker> traps;
    auto module = _game.module();
    if (!module || !module->area()) {
        return traps;
    }
    auto leader = _game.party().getLeader();
    for (const auto &object : module->area()->getObjectsByType(ObjectType::Trigger)) {
        const auto &trigger = static_cast<const Trigger &>(*object);
        if (!trigger.isTrapped() || (!trigger.trapDetectable() && !trigger.trapDisarmable())) {
            continue;
        }
        const bool seen = trigger.isTrapDetectedByParty() || (leader && !trigger.isTrapHostileTo(*leader));
        if (!seen) {
            continue;
        }
        TrapMarker marker;
        marker.id = trigger.id();
        marker.trapType = static_cast<int16_t>(std::clamp(trigger.trapBaseType(), 0, 32767));
        const glm::vec3 position = trigger.trapModelPosition();
        marker.position = {position.x, position.y, position.z};
        traps.push_back(marker);
    }
    std::sort(traps.begin(), traps.end(), [](const TrapMarker &a, const TrapMarker &b) { return a.id < b.id; });
    if (traps.size() > kMaxTrapMarkers) {
        traps.resize(kMaxTrapMarkers);
    }
    return traps;
}

std::vector<TrapMarker> CoopSession::visibleTraps() const {
    return isHost() ? hostCaptureTraps() : _world.traps;
}

int CoopSession::clientTrapModelsDrawn() const {
    return static_cast<int>(std::count_if(_clientTraps.begin(), _clientTraps.end(), [](const auto &entry) {
        return static_cast<bool>(entry.second.model);
    }));
}

void CoopSession::hostCollectVfxEnds() {
    for (auto it = _hostVisuals.begin(); it != _hostVisuals.end();) {
        // Removed (its cessation began), or the effect is gone.
        if (!it->application || it->application->ended || it->application.use_count() == 1) {
            NetEvent event;
            event.kind = net::EventKind::VfxEnd;
            event.handle = it->handle;
            _pendingEvents.push_back(event);
            it = _hostVisuals.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = _hostVfx.begin(); it != _hostVfx.end();) {
        // Ended by the simulation, or finished and dropped by the presenter.
        if (!it->request || it->request->ended || it->request.use_count() == 1) {
            NetEvent event;
            event.kind = net::EventKind::VfxEnd;
            event.handle = it->handle;
            _pendingEvents.push_back(event);
            it = _hostVfx.erase(it);
        } else {
            ++it;
        }
    }
}

void CoopSession::onVisualEffectBegin(const std::shared_ptr<VisualEffectPresenter::Request> &request) {
    if (!isHost() || !request || !request->desc || _pendingEvents.size() >= kMaxEvents / 2) {
        return;
    }
    NetEvent event;
    event.kind = net::EventKind::VfxBegin;
    event.handle = _nextVfxHandle++;
    event.row = request->desc->id;
    event.a = request->targetId;
    event.location = {request->location.x, request->location.y, request->location.z};
    event.facing = request->facing;
    _pendingEvents.push_back(event);
    _hostVfx.push_back({event.handle, request});
}

void CoopSession::onVisualEffectApplied(const std::shared_ptr<CoopVisualApplication> &application) {
    if (!isHost() || !application || _pendingEvents.size() >= kMaxEvents / 2) {
        return;
    }
    NetEvent event;
    event.kind = net::EventKind::VfxApply;
    event.handle = _nextVfxHandle++;
    event.row = static_cast<uint32_t>(std::max(0, application->row));
    event.a = application->targetId;
    event.b = application->sourceId;
    event.flags = static_cast<uint8_t>(std::clamp(application->sourceBodyNode, 0, static_cast<int>(net::kMaxVfxBodyNode)));
    uint8_t duration = 0;
    switch (application->durationType) {
    case DurationType::Instant:
        duration = 0;
        break;
    case DurationType::Temporary:
        duration = 1;
        break;
    default:
        duration = 2; // permanent, equipped, innate: kept until removed
        break;
    }
    event.mode = static_cast<uint8_t>(duration | (application->miss ? net::kVfxApplyMiss : 0));
    event.duration = std::isfinite(application->duration) ? std::max(0.0f, application->duration) : 0.0f;
    event.location = {application->missPoint.x, application->missPoint.y, application->missPoint.z};
    _pendingEvents.push_back(event);
    _hostVisuals.push_back({event.handle, application});
}

void CoopSession::onVisualEffectAt(int row, const glm::vec3 &position) {
    if (!isHost() || row < 0 || _pendingEvents.size() >= kMaxEvents / 2) {
        return;
    }
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) {
        return;
    }
    // Nothing on the host holds it and it never ends: no handle.
    NetEvent event;
    event.kind = net::EventKind::VfxAt;
    event.row = static_cast<uint32_t>(row);
    event.location = {position.x, position.y, position.z};
    _pendingEvents.push_back(event);
}

// A guest's copy of one of the host's kept VisualEffect applications: the
// same effect code, on the guest's own object, updated by the session.
struct CoopSession::ClientVisual {
    uint32_t localId {0};
    EffectInstance instance;
    std::shared_ptr<VisualEffect> effect;
};

void CoopSession::clientApplyVisual(const NetEvent &event) {
    auto rowDesc = _game._services.game.visualEffects.get(event.row);
    if (!rowDesc || _clientVisuals.size() > 512) {
        return;
    }
    std::shared_ptr<Object> target;
    if (event.a) {
        target = localObjectForHost(event.a);
    } else if (auto module = _game.module(); module && module->area()) {
        target = module->area();
    }
    if (!target) {
        return;
    }
    const bool miss = (event.mode & net::kVfxApplyMiss) != 0;
    // The vitals snapshot can beat an earlier stun to this client. Match
    // VisualEffect::present's kept predicate so hits and death bursts still play.
    if (target->type() == ObjectType::Creature && target->isDead() &&
        (event.mode & net::kVfxApplyDurationMask) && !miss && !rowDesc->get().fireAndForget) {
        return;
    }
    auto effect = std::make_shared<VisualEffect>(static_cast<int>(event.row), miss, _game._services);
    if (event.b) {
        // The beam's effector (or the creator); without it the row still shows on the target.
        if (auto source = localObjectForHost(event.b)) {
            effect->setSaveFacingCreator(source);
        }
    }
    EffectInstance instance = effect->saveFacingInstance();
    instance.effect = effect;
    static constexpr DurationType kTypes[] {DurationType::Instant, DurationType::Temporary, DurationType::Permanent};
    instance.setDuration(kTypes[event.mode & net::kVfxApplyDurationMask], event.duration);
    instance.setIntegerParameter(1, event.flags);
    std::optional<glm::vec3> missPoint;
    if (miss) {
        missPoint = glm::vec3(event.location.x, event.location.y, event.location.z);
    }
    std::vector<int> keptRows;
    for (uint32_t row : clientVisualRows(target->id())) {
        keptRows.push_back(static_cast<int>(row));
    }
    auto result = effect->presentReplica(*target, instance, missPoint, keptRows);
    _clientVisualHolders.insert(target->id());
    if (result == EffectApplicationResult::Retained) {
        // Kept until the host's VfxEnd; one shown once runs on the object.
        auto visual = std::make_shared<ClientVisual>();
        visual->localId = target->id();
        visual->instance = std::move(instance);
        visual->effect = std::move(effect);
        _clientVisuals[event.handle] = std::move(visual);
    }
}

void CoopSession::clientEndCorpseVisuals(Object &object) {
    // The replica never runs the host's death lifecycle. End attached loops
    // here even if the host has not sent VfxEnd. Keep one-shots and cessation.
    for (auto it = _clientVisuals.begin(); it != _clientVisuals.end();) {
        auto visual = it->second;
        if (visual->localId != object.id()) {
            ++it;
            continue;
        }
        it = _clientVisuals.erase(it);
        visual->effect->onRemove(object, visual->instance);
    }
    for (auto it = _clientVfx.begin(); it != _clientVfx.end();) {
        auto &request = *it->second;
        if (request.targetId == object.id() && request.desc->kind == VisualEffectDesc::Kind::Duration) {
            request.ended = true;
            it = _clientVfx.erase(it);
        } else {
            ++it;
        }
    }
}

void CoopSession::clientUpdateVisuals(float dt) {
    if (_game.isPaused()) {
        return; // the host's pause freezes its visuals too
    }
    if (auto module = _game.module(); module && module->area()) {
        for (const auto &object : module->area()->getObjectsByType(ObjectType::Creature)) {
            static_cast<Creature &>(*object).updateReplicaPresentation(dt);
        }
    }
    for (auto it = _clientVisuals.begin(); it != _clientVisuals.end();) {
        auto object = _game.getObjectById(it->second->localId);
        if (!object || !object->isRuntimeLive()) {
            it = _clientVisuals.erase(it);
            continue;
        }
        it->second->effect->onUpdate(*object, it->second->instance, dt);
        ++it;
    }
    for (auto it = _clientVisualHolders.begin(); it != _clientVisualHolders.end();) {
        auto object = _game.getObjectById(*it);
        bool showing = object && object->isRuntimeLive() && CoopReplication::updateShownVisuals(*object, dt);
        uint32_t id = *it;
        bool kept = std::any_of(_clientVisuals.begin(), _clientVisuals.end(), [id](const auto &entry) {
            return entry.second->localId == id;
        });
        if (!showing && !kept) {
            it = _clientVisualHolders.erase(it);
        } else {
            ++it;
        }
    }
}

void CoopSession::clientClearVisuals() {
    // The effects take their models and sounds with them.
    _clientVisuals.clear();
    _clientVisualHolders.clear();
}

std::vector<uint32_t> CoopSession::clientVisualRows(uint32_t localId) const {
    std::vector<uint32_t> rows;
    for (const auto &[handle, visual] : _clientVisuals) {
        if (visual->localId == localId) {
            rows.push_back(static_cast<uint32_t>(visual->instance.integerParameter(0)));
        }
    }
    return rows;
}

bool CoopSession::clientVisualPassedOver(uint32_t handle) const {
    auto it = _clientVisuals.find(handle);
    return it != _clientVisuals.end() && it->second->effect->passedOver();
}

void CoopSession::onProjectileFired(const Creature &attacker, const Object &target, bool offhand, bool miss) {
    if (!isHost() || _pendingEvents.size() >= kMaxEvents / 2) {
        return;
    }
    NetEvent event;
    event.kind = net::EventKind::Projectile;
    event.a = attacker.id();
    event.b = target.id();
    event.flags = static_cast<uint8_t>((offhand ? 1 : 0) | (miss ? 2 : 0));
    _pendingEvents.push_back(event);
}

void CoopSession::onSpellProjectileReleased(const Object &caster, const Object *target, const glm::vec3 &destination,
                                            int spell, int path, float seconds) {
    if (!isHost() || _pendingEvents.size() >= kMaxEvents / 2 || spell < 0 || path < 0 || path > net::kMaxProjectilePath) {
        return;
    }
    if (!std::isfinite(destination.x) || !std::isfinite(destination.y) || !std::isfinite(destination.z) ||
        !std::isfinite(seconds)) {
        return;
    }
    // v0.2.17 playtest: a guest's grenade blew up where it landed with
    // nothing thrown on the guest's screen; only weapon discharges went out.
    NetEvent event;
    event.kind = net::EventKind::SpellProjectile;
    event.row = static_cast<uint32_t>(spell);
    event.a = caster.id();
    event.b = target ? target->id() : 0;
    event.location = {destination.x, destination.y, destination.z};
    event.mode = static_cast<uint8_t>(path);
    event.duration = std::clamp(seconds, 0.0f, net::kMaxProjectileSeconds);
    _pendingEvents.push_back(event);
}

uint8_t CoopSession::hostCombatSide(uint32_t creatureId) const {
    if (!isHost() || creatureId == 0) {
        return 0;
    }
    // Without a paired guest connected, every party companion belongs to the host.
    if (pairedGuestMain() && isPairedGuestCompanion(creatureId)) {
        return net::kCombatTextGuestSide;
    }
    const auto players = playerCreatureIds();
    if (std::find(players.begin(), players.end(), creatureId) != players.end()) {
        return net::kCombatTextGuestSide;
    }
    auto object = _game.getObjectById(creatureId);
    return object && _game.party().isMember(*object) ? net::kCombatTextHostSide : 0;
}

bool CoopSession::isOtherPlayerSide(uint32_t creatureId) const {
    return hostCombatSide(creatureId) == net::kCombatTextGuestSide;
}

void CoopSession::onCombatText(const Object &target, uint32_t source, int amount, bool miss) {
    if (!isHost() || _pendingEvents.size() >= kMaxEvents / 2) {
        return;
    }
    // What nobody's side dealt (an enemy's hit, a trap) no guest floats: a
    // guest shows its own party's losses from the vitals it copies.
    const uint8_t side = hostCombatSide(source);
    if (!side) {
        return;
    }
    NetEvent event;
    event.kind = net::EventKind::CombatText;
    event.a = target.id();
    event.b = source;
    event.row = miss ? 0u : static_cast<uint32_t>(std::max(0, amount));
    event.flags = static_cast<uint8_t>(side | (miss ? net::kCombatTextMiss : 0));
    _pendingEvents.push_back(event);
}

void CoopSession::afterTick(bool moreTicksFollow) {
    if (!isHost()) {
        return;
    }
    _tickEnded = std::chrono::steady_clock::now();
    hostDetectModuleChange();
    hostUpdateSlots();
    if (usesGuestCharacters()) { // always, once the mode is known: Story Mode went with issue #245
        hostUpdateGuests();
        hostUpdateScenes();
        if (pairedMode()) {
            hostUpdatePartnerChoice();
        }
        hostSendRoster();
        hostUpdateTerminals();
        if (_config.dedicated) {
            hostUpdateDedicated();
        }
    }
    hostUpdateServiceLock();
    if (_miniGame.running() && _game.tickCount() % kMiniGameStateEveryTicks == 0) {
        hostBroadcastMiniGame();
    }
    hostCollectVfxEnds();
    hostUpdateContainers();
    hostCheckClientExits();
    hostUpdateReadyCheck();
    hostUpdatePause();
    hostUpdateScaling();
    hostSendInventories();
    hostSendSheets();
    hostSendReputation();
    hostSendMap();
    hostSendJournal();
    hostSendMessageLines();
    hostRefreshReturn();
    hostLogSendQueues();
    hostPruneFallenLingers();
    bool anyReady =hasHostModule() && std::any_of(_clients.begin(), _clients.end(), [this](const auto &entry) {
        return entry.second.welcomed && entry.second.moduleGeneration == _generation;
    });
    if (!anyReady) {
        _pendingEvents.clear();
        _snapshotPending = false;
        return;
    }
    EventBatch batch;
    batch.generation = _generation;
    batch.tick = static_cast<uint32_t>(_game.tickCount());
    batch.events = std::move(_pendingEvents);
    _pendingEvents.clear();
    std::vector<uint8_t> eventBytes;
    if (!batch.events.empty()) {
        if (batch.events.size() > kMaxEvents) {
            batch.events.resize(kMaxEvents);
        }
        eventBytes = encode(batch);
    }
    if (moreTicksFollow) {
        // The frame is catching up: this tick and the next are simulated
        // back to back, and their snapshots would leave back to back too.
        // The guest would get them in one instant, the first already stale
        // (a clump its jitter buffer reads as a late packet and a burst).
        // Only the newest state goes, once, after the frame's last tick, and
        // says which tick it is of; a delta is against the acknowledged
        // base, so leaving one out costs nothing. Events are one-shot and
        // carry their own tick: they go for every tick.
        _snapshotPending = true;
        ++_snapshotsSuperseded;
        for (auto &[connection, client] : _clients) {
            if (!eventBytes.empty() && client.welcomed && client.moduleGeneration == _generation) {
                send(connection, eventBytes);
            }
        }
        return;
    }
    hostSendTick(eventBytes);
}

void CoopSession::hostSendTick(const std::vector<uint8_t> &eventBytes) {
    _snapshotPending = false;
    auto started = std::chrono::steady_clock::now();
    auto entities = hostCaptureEntities();
    auto world = hostCaptureWorld();
    double captureMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    ++_captures;
    _captureMsTotal += captureMs;
    _captureMsMax = std::max(_captureMsMax, captureMs);
    for (auto &[connection, client] : _clients) {
        if (client.welcomed && client.moduleGeneration == _generation) {
            hostSendSnapshot(client, entities, world);
            if (!eventBytes.empty()) {
                // Events are one-shot (a VFX starting, a bolt flying): they
                // go reliably, and the client plays them at their tick.
                send(connection, eventBytes);
            }
        }
    }
}

void CoopSession::afterTicks(int ticks) {
    if (!isHost()) {
        return;
    }
    ++_frameTicks[static_cast<size_t>(std::clamp(ticks, 0, 3))];
    _maxFrameTicks = std::max(_maxFrameTicks, ticks);
    if (!_snapshotPending) {
        return;
    }
    // The tick that was to carry the frame's state did not run (a movie
    // began, a tick blocked on a load): the last one that did carries it.
    bool anyReady = hasHostModule() && std::any_of(_clients.begin(), _clients.end(), [this](const auto &entry) {
        return entry.second.welcomed && entry.second.moduleGeneration == _generation;
    });
    if (anyReady) {
        --_snapshotsSuperseded;
        hostSendTick({});
    }
    _snapshotPending = false;
}

namespace {

/**
 * Snapshots kept per client: the one it last acknowledged (the delta base,
 * never dropped) and the newest sent since. Each holds every entity, so the
 * count is bounded; past it the oldest unacknowledged one goes.
 */
constexpr size_t kMaxHistory = 90;
/** Without a newer tick, the latest snapshot goes again this often until acknowledged. */
constexpr auto kResendInterval = std::chrono::milliseconds(120);
/**
 * This many snapshots sent and none acknowledged (half a second of ticks;
 * a ping of 500 ms would do it) reads as a stalled link: fewer are sent
 * until an ack arrives.
 */
constexpr size_t kStallSnapshots = 15;
/**
 * Into a stalled link the gap between two snapshots doubles up to this many
 * ticks: deltas, and full ones. Both stay under the second of silence the
 * guest reports as a gap in the link (clientTrackReceiveGap): the host
 * pacing itself is not the link holding packets.
 */
constexpr uint32_t kStallDeltaTicks = 8;
constexpr uint32_t kStallFullTicks = 24;
/**
 * A loaded client without a delta base is sent a full snapshot at most this
 * often, in ticks, until it acknowledges one (under kResendInterval, so an
 * idle host's resend does not double it).
 */
constexpr uint32_t kKeyframeIntervalTicks = 3;
/** The idle host's resend into a stalled link (above kStallFullTicks, so it adds nothing while ticks run). */
constexpr auto kStalledResendInterval = std::chrono::milliseconds(1500);

/** The fields of an object that may wait for room in a snapshot: where it is and what it plays. */
constexpr uint16_t kMotionFields = kFieldPosition | kFieldFacing | kFieldAnim;
/** A record that says an object is gone: its id and the field mask. */
constexpr size_t kRemovedRecordBytes = 6;

/**
 * Whose view a client's snapshots are budgeted for: the character it plays
 * (the party's leader while it has none in the area). Its target, whoever
 * attacks it and everything near it are never left waiting.
 */
struct SnapshotFocus {
    bool valid {false};
    uint32_t id {0};
    uint32_t target {0};
    net::Vec3 position;

    float distanceSquared(const EntityState &state) const {
        float dx = state.position.x - position.x;
        float dy = state.position.y - position.y;
        float dz = state.position.z - position.z;
        return dx * dx + dy * dy + dz * dz;
    }

    bool isNear(const EntityState &state, float nearSquared) const {
        return state.id == id || state.id == target || state.attackTarget == id || distanceSquared(state) <= nearSquared;
    }
};

SnapshotFocus snapshotFocus(Game &game, uint32_t controlled, const std::map<uint32_t, EntityState> &entities) {
    SnapshotFocus focus;
    auto it = controlled ? entities.find(controlled) : entities.end();
    if (it == entities.end()) {
        auto leader = game.party().getLeader();
        it = leader ? entities.find(leader->id()) : entities.end();
    }
    if (it != entities.end()) {
        focus.valid = true;
        focus.id = it->first;
        focus.target = it->second.attackTarget;
        focus.position = it->second.position;
    }
    return focus;
}

} // namespace

bool CoopSession::hostClientLoaded(const HostClient &client) {
    return client.moduleGeneration != 0 && client.loadedGeneration == client.moduleGeneration;
}

size_t CoopSession::hostUnackedSnapshots(const HostClient &client) {
    // With a base, the front of the history is the base itself.
    return client.history.size() - (client.ackedTick && !client.history.empty() ? 1 : 0);
}

uint32_t CoopSession::hostStallIntervalTicks(const HostClient &client) {
    size_t unacked = hostUnackedSnapshots(client);
    if (unacked < kStallSnapshots) {
        return 1;
    }
    // 2, 4, 8, ... ticks: a link that only lags thins the stream a little,
    // a dead one is sent a few snapshots a second at most.
    uint32_t most = client.ackedTick ? kStallDeltaTicks : kStallFullTicks;
    size_t doublings = std::min<size_t>(unacked - kStallSnapshots + 1, 5);
    return std::min<uint32_t>(1u << doublings, most);
}

bool CoopSession::hostHoldsSnapshot(const HostClient &client) const {
    // The send rate is capped: a snapshot queued behind a backlog reaches the
    // client late and stale, and keeps the backlog (and every reliable message
    // after it) from draining. 500 KB built up after Dune Sea crossings and
    // swoop races, and the module's opening conversation waited on it.
    // Reliable messages waiting are no reason: snapshots go ahead of them.
    if (_transport && _transport->pendingUnreliableBytes(client.connection) > _config.snapshotBacklogBytes) {
        return true;
    }
    if (client.history.empty()) {
        return false;
    }
    if (!hostClientLoaded(client)) {
        // Still loading: full snapshots go reliably on lane 1, and whatever is
        // sent is dropped until the module is in. Do not stack another while
        // reliable bytes are still pending/unacked, and pace retries.
        if (_transport && _transport->pendingReliableBytes(client.connection) > 0) {
            return true;
        }
        std::chrono::duration<float> since = std::chrono::steady_clock::now() - client.lastSnapshotSent;
        return since.count() < _config.loadingSnapshotSeconds;
    }
    // Loaded. The loading pace is not for this client, whatever became of its
    // base (v0.2.14 playtest: after each 3 s stall of the link a guest in the
    // game was "loading" again, and got 4 full snapshots a second in place of
    // 30 deltas, for as long as its acks kept missing the history).
    uint32_t tick = static_cast<uint32_t>(_game.tickCount());
    if (client.ackedTick == 0 && tick >= client.lastFullTick && tick - client.lastFullTick < kKeyframeIntervalTicks) {
        return true; // a full snapshot is on its way: the next waits for its ack a moment
    }
    // Nothing acknowledged for a while: the link is stalled, and each delta
    // is against the same old base, so it only grows. Sending every tick
    // into it arrived as one 60-200 KB burst when the link came back. The
    // first ack that arrives ends this.
    uint32_t last = client.history.back().tick;
    return tick > last && tick - last < hostStallIntervalTicks(client);
}

void CoopSession::hostSendSnapshot(HostClient &client, const std::map<uint32_t, EntityState> &entities,
                                   const WorldState &world) {
    uint32_t tick = static_cast<uint32_t>(_game.tickCount());
    if (tick == 0 || (!client.history.empty() && client.history.back().tick >= tick)) {
        return; // this tick went out already
    }
    if (client.baseDoubt) {
        // See hostHandleAck. Only the latest state sent stays: an ack of it
        // (the client does hold that one) makes it the base, and the acks
        // still on their way for older ones name nothing we could use.
        client.baseDoubt = false;
        if (client.history.size() > 1) {
            client.history.erase(client.history.begin(), std::prev(client.history.end()));
        }
        client.ackedTick = 0;
    }
    if (hostHoldsSnapshot(client)) {
        ++client.snapshotsHeld;
        return;
    }
    auto started = std::chrono::steady_clock::now();
    const HostClient::Sent *latest = client.history.empty() ? nullptr : &client.history.back();

    // What the client will hold for this tick: the latest state sent, with
    // every field that changed past the replication tolerances replaced.
    // Fields within tolerance keep their last sent value, so the delta
    // against any base the client has is exact.
    HostClient::Sent next;
    next.tick = tick;
    next.own = hostOwnSteerAck(client);
    if (latest) {
        next.world = latest->world;
        uint16_t fields = 0;
        const auto &base = latest->world;
        if (base.screen != world.screen) {
            fields |= kWorldScreen;
        }
        if (!sameWorldFade(base, world)) {
            fields |= kWorldFade;
        }
        if (base.movie != world.movie || base.movieName != world.movieName) {
            fields |= kWorldMovie;
        }
        if (base.cameraType != world.cameraType || base.cameraId != world.cameraId) {
            fields |= kWorldCamera;
        }
        if (base.conversation != world.conversation) {
            fields |= kWorldConversation;
        }
        if (!(base.party == world.party) || base.leader != world.leader) {
            fields |= kWorldParty;
        }
        if (base.paused != world.paused || base.pausedBy != world.pausedBy) {
            fields |= kWorldPause;
        }
        if (base.battleMusic != world.battleMusic) {
            fields |= kWorldBattleMusic;
        }
        if (base.areaMusic != world.areaMusic) {
            fields |= kWorldAreaMusic;
        }
        if (base.traps != world.traps) {
            fields |= kWorldTraps;
        }
        if (base.returnOption != world.returnOption) {
            fields |= kWorldReturn;
        }
        if (base.credits != world.credits) {
            fields |= kWorldCredits;
        }
        mergeWorld(next.world, world, fields);
    } else {
        next.world = world;
    }
    float dt = _game.tickSeconds();
    // Until the client acknowledges a state of this module visit (it is still
    // loading, or has just joined) every send is a full one: each creature's
    // clip goes with the host's time into it now, so the state the client
    // finally decodes starts the animation where the host is (late load,
    // late join), not where it was when first sent.
    bool fullNext = client.ackedTick == 0;

    // The byte budget (CoopConfig::snapshotBudgetBytes). A delta is against
    // the acknowledged base, so it carries again whatever was sent since the
    // base: its size is counted against the base, not against the last state
    // sent. An object's movement that would take the snapshot over the
    // budget is left as the client holds it (the state sent before is kept,
    // whole fields at a time, so every delta stays exact) and goes in a
    // later one. Full snapshots have no budget: the client needs it all.
    const HostClient::Sent *base = hostSnapshotBase(client);
    SnapshotFocus focus;
    bool budgeted = _config.snapshotBudgetBytes > 0 && !fullNext && base && latest && hostClientLoaded(client);
    if (budgeted) {
        focus = snapshotFocus(_game, hostControlledId(client), entities);
        budgeted = focus.valid;
    }
    const float nearSquared = _config.snapshotNearMetres * _config.snapshotNearMetres;
    size_t used = 0;
    if (budgeted) {
        // The header, the world, the own steering acknowledgement, and a
        // record for each object gone since the base.
        used = SnapshotWriter(tick, client.moduleGeneration, base->tick, exactDiffWorld(base->world, next.world), next.world,
                              next.own)
                   .size();
        for (const auto &[id, state] : base->entities) {
            if (!entities.count(id)) {
                used += kRemovedRecordBytes;
            }
        }
    }
    // What a state costs in the delta against the base: nothing where it is the base's own.
    auto recordMaskAndBytes = [&](uint32_t id, const HostClient::Sent::State &state, uint16_t &outMask) -> size_t {
        const HostClient::Sent::State *was = base->shared(id);
        if (!was) {
            outMask = static_cast<uint16_t>(exactDiffEntity(EntityState {}, *state) | kFieldIdentity);
            return encodedEntityBytes(*state, outMask);
        }
        if (*was == state) {
            outMask = 0;
            return 0;
        }
        outMask = exactDiffEntity(**was, *state);
        return encodedEntityBytes(*state, outMask);
    };
    struct Waiting {
        size_t index {0};     // in next.entities
        uint16_t motion {0};  // the fields that wait
        uint32_t since {0};   // the tick they have waited since
        float distance {0.0f};
        size_t bytes {0};     // what the object costs without them
        const EntityState *current {nullptr};
    };
    std::vector<Waiting> waiting;
    std::vector<uint16_t> diffMasks;
    if (budgeted) {
        diffMasks.reserve(entities.size());
    }
    next.entities.reserve(entities.size());
    for (const auto &[id, current] : entities) {
        const HostClient::Sent::State *previous = latest ? latest->shared(id) : nullptr;
        if (!previous) {
            auto state = std::make_shared<EntityState>(current);
            if (!state->anim.empty()) {
                state->animSerial = ++client.animSerials[id];
            }
            state->animSentTick = tick;
            next.entities.emplace_back(id, std::move(state));
            if (budgeted) {
                uint16_t mask = 0;
                used += recordMaskAndBytes(id, next.entities.back().second, mask);
                diffMasks.push_back(mask);
            }
            continue;
        }
        uint16_t mask = diffEntity(**previous, current);
        if (!(mask & kFieldAnim) && CoopReplication::animationDue(**previous, current, tick, dt, fullNext)) {
            mask |= kFieldAnim;
        }
        // Movement of an object away from the guest may wait; everything
        // else about it, and everything near the guest, goes now.
        uint16_t motion = budgeted ? static_cast<uint16_t>(mask & kMotionFields) : 0;
        if (motion && focus.isNear(current, nearSquared)) {
            motion = 0;
        }
        if (motion) {
            // Nor once it is far from where the guest has it: the step that
            // ends the wait must stay one the guest draws as movement
            // (CoopConfig::snapshotMaxDeferMetres).
            const auto &held = (*previous)->position;
            float dx = current.position.x - held.x;
            float dy = current.position.y - held.y;
            float dz = current.position.z - held.z;
            if (dx * dx + dy * dy + dz * dz > _config.snapshotMaxDeferMetres * _config.snapshotMaxDeferMetres) {
                motion = 0;
            }
        }
        uint16_t now = static_cast<uint16_t>(mask & ~motion);
        HostClient::Sent::State state = *previous; // unchanged: the same state, shared
        if (now) {
            auto merged = std::make_shared<EntityState>(**previous);
            mergeEntity(*merged, current, now);
            if (now & kFieldAnim) {
                merged->animSerial = ++client.animSerials[id];
                merged->animSentTick = tick;
            }
            state = std::move(merged);
        }
        size_t bytes = 0;
        if (budgeted) {
            uint16_t diffMask = 0;
            bytes = recordMaskAndBytes(id, state, diffMask);
            diffMasks.push_back(diffMask);
        }
        used += bytes;
        next.entities.emplace_back(id, std::move(state));
        if (motion) {
            Waiting entry;
            entry.index = next.entities.size() - 1;
            entry.motion = motion;
            auto since = client.deferredSince.find(id);
            entry.since = since != client.deferredSince.end() ? since->second : tick;
            entry.distance = focus.distanceSquared(current);
            entry.bytes = bytes;
            entry.current = &current;
            waiting.push_back(entry);
        }
    }
    // Creature position/facing ahead of anim-only updates, then longest-waiting
    // first, then nearest. If an oversized entry does not fit, keep packing
    // smaller positive-cost entries that still fit, while preventing zero-cost
    // already-in-delta entries from jumping ahead and pinning themselves in the
    // delta indefinitely. Every overdue entry still goes at snapshotMaxDeferTicks.
    if (waiting.empty()) {
        client.deferredSince.clear();
    } else {
        auto priority = [](const Waiting &entry) -> uint8_t {
            if (entry.motion & (kFieldPosition | kFieldFacing)) {
                return entry.current->type == static_cast<uint8_t>(ObjectType::Creature) ? 0 : 1;
            }
            return 2;
        };
        std::sort(waiting.begin(), waiting.end(), [&](const Waiting &a, const Waiting &b) {
            const uint8_t pa = priority(a);
            const uint8_t pb = priority(b);
            if (pa != pb) {
                return pa < pb;
            }
            return a.since != b.since ? a.since < b.since : a.distance < b.distance;
        });
        std::map<uint32_t, uint32_t> stillWaiting;
        bool anySkipped = false;
        for (const auto &entry : waiting) {
            auto &slot = next.entities[entry.index];
            uint32_t id = slot.first;
            uint32_t waited = tick - entry.since;
            bool overdue = waited >= _config.snapshotMaxDeferTicks;
            auto merged = std::make_shared<EntityState>(*slot.second);
            mergeEntity(*merged, *entry.current, entry.motion);
            if (entry.motion & kFieldAnim) {
                merged->animSerial = static_cast<uint8_t>(client.animSerials[id] + 1);
                merged->animSentTick = tick;
            }
            HostClient::Sent::State moved = std::move(merged);
            uint16_t movedMask = 0;
            size_t bytes = recordMaskAndBytes(id, moved, movedMask);
            const bool zeroCostInDelta = entry.bytes > 0 && bytes == entry.bytes;
            const bool fits = used - entry.bytes + bytes <= _config.snapshotBudgetBytes;
            if ((!fits || (anySkipped && zeroCostInDelta)) && !overdue) {
                if (!fits) {
                    anySkipped = true;
                }
                stillWaiting.emplace(id, entry.since);
                ++client.movesDeferred;
                continue;
            }
            if (entry.motion & kFieldAnim) {
                ++client.animSerials[id];
            }
            if (!fits) {
                ++client.movesForced;
            }
            client.maxDeferTicks = std::max(client.maxDeferTicks, waited);
            used = used - entry.bytes + bytes;
            slot.second = std::move(moved);
            diffMasks[entry.index] = movedMask;
        }
        client.deferredSince = std::move(stillWaiting);
    }
    client.history.push_back(std::move(next));
    if (client.history.size() > kMaxHistory) {
        // Nothing acknowledged for a long time. The base stays (the client
        // holds it for as long as we send against it), so the stream goes on
        // as deltas whenever the link comes back; the oldest state sent
        // since goes. An ack for one that went is answered in hostHandleAck.
        bool hasBase = client.ackedTick && client.history.front().tick == client.ackedTick;
        client.history.erase(client.history.begin() + (hasBase ? 1 : 0));
    }

    auto bytes = hostEncodeSnapshot(client, client.history.back(), budgeted ? &diffMasks : nullptr);
    const SendMode mode = (client.ackedTick == 0 || bytes.size() > net::kMaxUnreliableMessageBytes)
                              ? SendMode::Reliable
                              : SendMode::Unreliable;
    hostSend(client, bytes, mode);
    auto sent = std::chrono::steady_clock::now();
    client.lastSnapshotSent = sent;
    ++client.snapshotsSent;
    client.snapshotBytes += bytes.size();
    client.maxSnapshotBytes = std::max<uint64_t>(client.maxSnapshotBytes, bytes.size());
    client.lastSnapshotBytes = bytes.size();
    uint64_t packets = net::packetsForMessage(bytes.size());
    client.snapshotPackets += packets;
    client.maxSnapshotPackets = std::max(client.maxSnapshotPackets, packets);
    if (packets > 1) {
        ++client.multiPacketSnapshots;
    }
    if (client.ackedTick == 0) {
        client.fullSnapshotBytes = bytes.size();
        client.lastFullTick = tick;
        if (hostClientLoaded(client)) {
            ++client.keyframes;
        }
    } else {
        ++client.deltaSnapshots;
        client.deltaSnapshotBytes += bytes.size();
        client.maxDeltaSnapshotBytes = std::max<uint64_t>(client.maxDeltaSnapshotBytes, bytes.size());
        if (_config.snapshotBudgetBytes > 0 && bytes.size() > _config.snapshotBudgetBytes) {
            ++client.overBudgetSnapshots;
        }
    }
    double buildMs = std::chrono::duration<double, std::milli>(sent - started).count();
    client.buildMsTotal += buildMs;
    client.buildMsMax = std::max(client.buildMsMax, buildMs);
    if (_tickEnded != std::chrono::steady_clock::time_point()) {
        // From the end of the tick's simulation to its state handed to the
        // transport, whose own thread puts it on the wire at once.
        client.simToSendMsLast = std::chrono::duration<double, std::milli>(sent - _tickEnded).count();
        client.simToSendMsTotal += client.simToSendMsLast;
        client.simToSendMsMax = std::max(client.simToSendMsMax, client.simToSendMsLast);
    }
}

const CoopSession::HostClient::Sent *CoopSession::hostSnapshotBase(const HostClient &client) {
    if (!client.ackedTick) {
        return nullptr;
    }
    for (const auto &sent : client.history) {
        if (sent.tick == client.ackedTick) {
            return &sent;
        }
    }
    return nullptr;
}

std::vector<uint8_t> CoopSession::hostEncodeSnapshot(const HostClient &client, const HostClient::Sent &target) const {
    return hostEncodeSnapshot(client, target, nullptr);
}

std::vector<uint8_t> CoopSession::hostEncodeSnapshot(const HostClient &client, const HostClient::Sent &target,
                                                     const std::vector<uint16_t> *precomputedMasks) const {
    const HostClient::Sent *base = hostSnapshotBase(client);
    if (base && base->tick >= target.tick) {
        base = nullptr;
    }
    const bool usePrecomputed = base != nullptr && precomputedMasks != nullptr &&
                                precomputedMasks->size() == target.entities.size();
    SnapshotWriter writer(target.tick, client.moduleGeneration, base ? base->tick : 0,
                          base ? exactDiffWorld(base->world, target.world) : static_cast<uint16_t>(kWorldAllMask), target.world,
                          target.own);
    for (size_t i = 0; i < target.entities.size(); ++i) {
        const auto &[id, state] = target.entities[i];
        uint16_t mask = 0;
        if (usePrecomputed) {
            mask = (*precomputedMasks)[i];
        } else {
            const HostClient::Sent::State *was = base ? base->shared(id) : nullptr;
            if (was && *was == state) {
                continue; // the very state the base holds
            }
            mask = was ? exactDiffEntity(**was, *state)
                       : static_cast<uint16_t>(exactDiffEntity(EntityState {}, *state) | kFieldIdentity);
        }
        if (mask) {
            writer.entity(*state, mask);
        }
    }
    if (base) {
        for (const auto &[id, state] : base->entities) {
            if (!target.shared(id)) {
                EntityState gone;
                gone.id = id;
                writer.entity(gone, kFieldRemoved);
            }
        }
    }
    return writer.take();
}

void CoopSession::hostResendSnapshots() {
    // An idle host (paused ticks, a tick-gated harness) sends no new
    // snapshot, so a lost last one would leave the client behind for good:
    // it goes again until the client acknowledges it.
    auto now = std::chrono::steady_clock::now();
    uint32_t tick = static_cast<uint32_t>(_game.tickCount());
    std::optional<std::pair<std::map<uint32_t, EntityState>, WorldState>> captured;
    for (auto &[connection, client] : _clients) {
        // A tick whose snapshot was held (a backlog, the loading pace) goes
        // as soon as it may: an idle host has no next tick to carry it, and
        // the client would stay behind (coop_n2: the second guest's ack came
        // just after its loading-pace hold, and the host stood still).
        // A guest welcomed with the host's movie playing has no state of this
        // visit at all (the welcome cleared its history), and the movie holds
        // the ticks: this is where it first hears of it.
        const bool fresh = client.history.empty() && _game._movie;
        const bool behind = fresh || (!client.history.empty() && client.history.back().tick < tick);
        if (client.welcomed && client.moduleGeneration == _generation && hasHostModule() && behind &&
            !hostHoldsSnapshot(client)) {
            if (!captured) {
                captured.emplace(hostCaptureEntities(), hostCaptureWorld());
            }
            hostSendSnapshot(client, captured->first, captured->second);
            continue;
        }
        // A loading client is sent one at the loading pace, a stalled link
        // one now and then; none goes into a backlog.
        auto interval = std::chrono::duration<float>(kResendInterval);
        if (!hostClientLoaded(client)) {
            interval = std::max(interval, std::chrono::duration<float>(_config.loadingSnapshotSeconds));
        } else if (hostUnackedSnapshots(client) >= kStallSnapshots) {
            interval = std::chrono::duration<float>(kStalledResendInterval);
        }
        if (!client.welcomed || client.moduleGeneration != _generation || client.history.empty() ||
            client.history.back().tick <= client.ackedTick || now - client.lastSnapshotSent < interval ||
            (_transport && _transport->pendingUnreliableBytes(connection) > _config.snapshotBacklogBytes) ||
            (!hostClientLoaded(client) && _transport && _transport->pendingReliableBytes(connection) > 0)) {
            continue;
        }
        auto bytes = hostEncodeSnapshot(client, client.history.back());
        const SendMode mode = (client.ackedTick == 0 || !hostSnapshotBase(client) || bytes.size() > net::kMaxUnreliableMessageBytes)
                                  ? SendMode::Reliable
                                  : SendMode::Unreliable;
        hostSend(client, bytes, mode);
        client.lastSnapshotSent = now;
        ++client.resends;
    }
}

// Both

void CoopSession::onModuleStructureLoaded() {
    auto module = _game.module();
    if (!module || !module->area()) {
        return;
    }
    std::vector<LoadEntry> entries;
    for (const auto &object : module->area()->objects()) {
        if (!object || !CoopReplication::isReplicated(*object)) {
            continue;
        }
        LoadEntry entry;
        entry.id = object->id();
        entry.type = static_cast<int>(object->type());
        entry.tag = object->tag();
        entry.resref = object->blueprintResRef();
        entry.x = object->position().x;
        entry.y = object->position().y;
        entries.push_back(std::move(entry));
    }
    auto keys = assignLoadKeys(entries);
    if (isHost()) {
        _hostKeys.clear();
        for (auto &[id, key] : keys) {
            _hostKeys[id] = key;
        }
        info("Co-op: host load keys for " + module->name() + ": " + std::to_string(keys.size()) + " objects");
    } else {
        _localKeys.clear();
        _localKeyById.clear();
        for (auto &[id, key] : keys) {
            _localKeys[key] = id;
            _localKeyById[id] = key;
        }
        info("Co-op: client load keys for " + module->name() + ": " + std::to_string(keys.size()) + " objects");
    }
}

// Client

void CoopSession::clientHandleMessage(const std::vector<uint8_t> &data) {
    auto type = peekType(data);
    if (!type || !isHostMessage(*type) || data.size() > kMaxHostMessageBytes) {
        ++_hostMessageViolations;
        warn("Co-op: the host sent an invalid message");
        return;
    }
    bool ok = true;
    switch (*type) {
    case MessageType::Welcome:
        ok = decode(data, _welcome);
        if (ok) {
            _clientState = ClientState::Joined;
            // A new connection: the host has none of the steers sent before it.
            _steerReliableSeq = 0;
            bool back = _reconnecting;
            _reconnecting = false;
            if (reconnectPromptUp()) {
                _game._confirmPopup->hide(); // back: the "Reconnecting..." box goes
            }
            _reconnectPromptShown = false;
            _everJoined = true;
            _rejoinToken = _welcome.rejoinToken;
            if (_logFeed) {
                _logFeed->restartNumbering(); // a new connection: the host counts its chunks from 0
            }
            saveRejoinToken(_config.rejoinStore, _config.sessionKey, _config.playerName, _rejoinToken, unixNow());
            if (_config.mode.empty()) {
                _config.mode = coopPlayerHostMode(_welcome.mode); // the host's mode
            }
            info("Co-op: " + std::string(back ? "rejoined" : "joined") + " as client " + std::to_string(_welcome.clientId) +
                 "; asking for a companion");
            SlotRequest request;
            if (back) {
                // The companion is ours again only when the host says so.
                _slot.status = SlotStatus::Waiting;
                _slot.creatureId = 0;
            }
            send(_hostConnection, encode(request));
            if (usesGuestCharacters()) {
                clientAfterWelcomeFree();
            }
            if (back) {
                showNotice(NoticeKind::Info, "Reconnected to the host");
            }
        }
        break;
    case MessageType::Reject:
        ok = decode(data, _reject);
        if (ok) {
            _clientState = ClientState::Rejected;
            _rejoinToken = 0;
            forgetRejoinToken(_config.rejoinStore, _config.sessionKey, _config.playerName);
            warn(std::string("Co-op: the host rejected the join: ") + rejectReasonName(_reject.reason) + " " + _reject.detail);
        }
        break;
    case MessageType::SlotAssign: {
        SlotAssign slot;
        ok = decode(data, slot);
        if (ok) {
            _slot = slot;
            info(std::string("Co-op: slot ") + slotStatusName(slot.status) +
                 (slot.status == SlotStatus::Assigned ? " -> " + slot.tag + " (host id " + std::to_string(slot.creatureId) + ")" : ""));
            if (slot.status == SlotStatus::Released && _lastSlotStatus == SlotStatus::Assigned) {
                // Keep watching the campaign until another real companion is available.
                showNotice(NoticeKind::Info, "Spectating: your companion is no longer available");
            } else if (slot.status == SlotStatus::Guest && _lastSlotStatus != SlotStatus::Guest) {
                showNotice(NoticeKind::Info, "You play " + _guest.name);
            } else if (slot.status == SlotStatus::Assigned && (_lastSlotStatus != SlotStatus::Assigned || slot.creatureId != _lastSlotCreature)) {
                showNotice(NoticeKind::Info, "You control " + slot.tag);
            }
            bool sameCreature = slot.creatureId == _lastSlotCreature;
            _lastSlotStatus = slot.status;
            _lastSlotCreature = slot.creatureId;
            if (pairedMode() && !sameCreature) {
                if (auto previous = localObjectForHost(_ownId); previous && _predictShown) {
                    CoopReplication::restoreTransform(*previous);
                }
                _predictShown = false;
                _steering = false;
                _steerHeld = 0.0f;
                if (_predictGeneration == _module.generation) {
                    clientPredictRelease(_predictOwner, "new_creature");
                } else {
                    _predictor.reset("new_creature");
                }
                _guestInputs.reset();
            }
            if (_clientViewing && (slot.status != SlotStatus::Assigned || !sameCreature)) {
                clientCloseContainerScreen(true);
            }
            clientMirrorParty();
        }
        break;
    }
    case MessageType::ModuleInfo: {
        net::ModuleInfo module;
        ok = decode(data, module);
        if (ok) {
            if (pairedMode()) {
                clientReceivePartnerChoice({});
            }
            _module = module;
            if (usesGuestCharacters() && !_guestSent) {
                // Free Mode: character generation first; the host's module
                // loads once this player's character exists.
                _moduleHeld = true;
            } else {
                // A minigame that just ended keeps its result up (miniGameResultBanner) but
                // does not hold the module: the host's next scene (Brejik and Bastila after
                // the swoop race) starts as soon as its guests have loaded, and a guest that
                // waited out the result first missed its opening lines.
                clientEnterModule();
            }
        }
        break;
    }
    case MessageType::Snapshot: {
        Snapshot snapshot;
        ok = decode(data, snapshot);
        if (ok) {
            clientReceiveSnapshot(snapshot);
        }
        break;
    }
    case MessageType::Events: {
        EventBatch batch;
        ok = decode(data, batch);
        if (ok && batch.generation == _module.generation) {
            if (_applied && batch.tick <= _appliedTick) {
                for (const auto &event : batch.events) {
                    clientApplyEvent(event);
                }
            } else {
                _eventQueue.push_back(std::move(batch));
                while (_eventQueue.size() > 512) {
                    _eventQueue.pop_front();
                }
            }
        }
        break;
    }
    case MessageType::CommandResult: {
        CommandResult result;
        ok = decode(data, result);
        if (ok) {
            _results.push_back(result);
            while (_results.size() > kMaxResults) {
                _results.pop_front();
            }
            // Taken as it arrives, ahead of the picture (the jitter buffer):
            // a refused order's pending queue entry goes now.
            auto outcome = _commandFeedback.result(result);
            if (outcome.known && (outcome.command.type == CommandType::Attack || outcome.command.type == CommandType::UseFeat)) {
                const auto &order = outcome.command;
                info(LogChannel::Combat, "Co-op order: seq=%u tick=%u actor=%u target=%u type=%s param=%d accepted=%d",
                     result.seq, result.hostTick, order.actor, order.target, commandTypeName(order.type), order.param, result.accepted);
            }
            if (!result.accepted) {
                warn(std::string("Co-op: command ") + std::to_string(result.seq) + " rejected: " + commandRejectName(result.reason) +
                     (outcome.known ? std::string(" (") + commandTypeName(outcome.command.type) + " target " +
                                          std::to_string(outcome.command.target) + ")"
                                    : std::string()));
                clientShowRejection(result);
            }
        }
        break;
    }
    case MessageType::Bye: {
        Bye bye;
        ok = decode(data, bye);
        if (ok) {
            _disconnectReason = bye.reason;
            _hostEnded = true;
            _rejoinToken = 0;
            forgetRejoinToken(_config.rejoinStore, _config.sessionKey, _config.playerName);
            info("Co-op: the host ended the session: " + bye.reason);
            // Done with the host now, not when its close arrives or the
            // connection times out: a host that quits may not get its close
            // out at all (playtest 2026-12-06: the guest stood frozen and
            // unaware). The Disconnected this queues ends the session here,
            // without a reconnect, and says the host ended the game.
            _pendingSnapshotAck.reset();
            if (_transport && _hostConnection) {
                _transport->close(_hostConnection, "the host ended the session");
            }
        }
        break;
    }
    case MessageType::Notice: {
        Notice notice;
        ok = decode(data, notice);
        if (ok) {
            clientHandleNotice(notice);
        }
        break;
    }
    case MessageType::JoinStatus: {
        JoinStatus status;
        ok = decode(data, status);
        if (ok) {
            _joinAnswer = status.answer;
            info(std::string("Co-op: the host ") +
                 (status.answer == JoinAnswer::Accepted ? "accepted the join request" : "has the join request; waiting for its answer") +
                 (clientInLobby() ? " (lobby: the host has not started or loaded the game yet)" : ""));
        }
        break;
    }
    case MessageType::ContainerView: {
        ContainerView view;
        ok = decode(data, view);
        if (ok) {
            clientHandleContainer(view);
        }
        break;
    }
    case MessageType::SharedInventory: {
        SharedInventory inventory;
        ok = decode(data, inventory);
        if (ok) {
            clientHandleInventory(inventory);
        }
        break;
    }
    case MessageType::CharacterSheet: {
        CharacterSheet sheet;
        ok = decode(data, sheet);
        if (ok) {
            clientHandleSheet(sheet);
        }
        break;
    }
    case MessageType::Bark: {
        Bark bark;
        ok = decode(data, bark);
        if (ok) {
            clientHandleBark(bark);
        }
        break;
    }
    case MessageType::ChatMessage: {
        ChatMessage chat;
        ok = decode(data, chat);
        if (ok) {
            chatReceived(chat);
        }
        break;
    }
    case MessageType::PingMarker: {
        PingMarker marker;
        ok = decode(data, marker);
        if (ok) {
            pingReceived(marker);
        }
        break;
    }
    case MessageType::MapState: {
        MapState state;
        ok = decode(data, state);
        if (ok) {
            _hostMap = std::move(state);
            clientApplyMap();
        }
        break;
    }
    case MessageType::ReputationTable: {
        ReputationTable table;
        ok = decode(data, table);
        if (ok) {
            _hostReputation = std::move(table);
            clientApplyReputation();
        }
        break;
    }
    case MessageType::JournalState: {
        JournalState journal;
        ok = decode(data, journal);
        if (ok) {
            _hostJournal = std::move(journal);
            ++_hostJournalRevision;
            clientApplyJournal();
        }
        break;
    }
    case MessageType::MessageLines: {
        MessageLines lines;
        ok = decode(data, lines);
        if (ok) {
            clientHandleMessageLines(lines);
        }
        break;
    }
    case MessageType::PartnerChoice: {
        PartnerChoice choice;
        ok = pairedMode() && decode(data, choice);
        if (ok) {
            clientReceivePartnerChoice(std::move(choice));
        }
        break;
    }
    case MessageType::GuestCharacter: {
        GuestCharacter guest;
        ok = decode(data, guest);
        if (ok) {
            clientHandleGuest(guest);
        }
        break;
    }
    case MessageType::StoreView: {
        StoreView view;
        ok = decode(data, view);
        if (ok) {
            clientHandleStore(view);
        }
        break;
    }
    case MessageType::BenchView: {
        BenchView view;
        ok = decode(data, view);
        if (ok) {
            clientHandleBench(view);
        }
        break;
    }
    case MessageType::MiniGameState: {
        MiniGameState state;
        ok = decode(data, state);
        if (ok) {
            clientHandleMiniGameState(state);
        }
        break;
    }
    case MessageType::GuestRoster: {
        GuestRoster roster;
        ok = decode(data, roster);
        if (ok) {
            _roster = std::move(roster.entries);
        }
        break;
    }
    case MessageType::Offer: {
        Offer offer;
        ok = decode(data, offer);
        if (ok) {
            clientHandleOffer(offer);
        }
        break;
    }
    case MessageType::ReadyCheck: {
        ReadyCheck check;
        ok = decode(data, check);
        if (ok) {
            clientHandleReady(check);
        }
        break;
    }
    default:
        ok = false;
        break;
    }
    if (!ok) {
        ++_hostMessageViolations;
        std::string detail;
        if (*type == MessageType::Snapshot && !net::lastSnapshotDecodeError().empty()) {
            detail = " (" + net::lastSnapshotDecodeError() + ")";
        }
        warn(std::string("Co-op: malformed ") + messageTypeName(*type) + " from the host" + detail);
    }
}

void CoopSession::clientEnterModule() {
    clientFlushSnapshotAck();
    if (_defeatShown) {
        _defeatShown = false;
        if (_game._confirmPopup && _game._confirmPopup->isVisible()) {
            _game._confirmPopup->hide();
        }
        showNotice(NoticeKind::Info, "The host loaded: back in the game");
    }
    // The host's snapshot history starts over with every ModuleInfo.
    _ownTick = 0;
    _ownSmooth.reset();
    _ownSmoothPresented = false;
    _predictor.reset("module");
    _predictAckTick = 0;
    _guestInputs.reset();
    _stallHold.reset();
    _stallSeenTick = 0;
    _recon.clear();
    _hostBaseTick = 0;
    _buffer.clear();
    // The playback clock reads the host's time from this visit's arrivals.
    _clock.reset();
    _lastArrivalTick = 0;
    // Events of this visit may have arrived already (Free Mode's character generation held the load).
    _eventQueue.erase(std::remove_if(_eventQueue.begin(), _eventQueue.end(),
                                     [this](const EventBatch &batch) { return batch.generation != _module.generation; }),
                      _eventQueue.end());
    if (_moduleLoaded && _loadedGeneration == _module.generation && _game.module() && _game.module()->name() == _module.module) {
        // Back after a drop, in the same module visit: keep the world. The
        // host's first snapshot is full and is applied as a delta against
        // what the world shows now, so nothing jumps.
        info("Co-op: back in " + _module.module + " (generation " + std::to_string(_module.generation) + "); resyncing");
        return;
    }
    _applied.reset();
    _firstStatePolled = false;
    _firstStateSettled = false;
    // A movie of the last visit is over: the host's ticks stopped for it and
    // then the module changed, so no state said so. This visit's first state
    // says whether one plays now.
    _world.movie = false;
    _world.movieName.clear();
    _clientMovieMissing.clear();
    _clientMovieShown.clear();
    _clientMovieHeldSince.reset();
    info("Co-op: the host is in " + _module.module + " (generation " + std::to_string(_module.generation) +
         "); loading it from the local install");
    // This party is presentation (clientMirrorParty), and every member of it
    // but the host's player character is a replica of the module it was
    // shown in: the host makes a guest's character anew in each module and
    // sends each companion again. A replica left in the party crossed the
    // load as a single-player companion does: saved to a roster record, made
    // again from it, its carried items handed to the party. The guest's own
    // character has no template, so it came back without a race, the load
    // refused it the human-only gear it wore, and that gear went into the
    // guest's copy of the party's bag: two short vibroblades more at every
    // module change (v0.2.17 playtest 2026-12-07). The replicas stay behind
    // with their module; the new module's states mirror the party again.
    {
        auto &party = _game.party();
        std::vector<std::shared_ptr<Creature>> replicas;
        for (const auto &member : party.members()) {
            if (member.creature && member.npc != kNpcPlayer) {
                replicas.push_back(member.creature);
            }
        }
        if (!replicas.empty() && _game.module()) {
            party.setPartyLeader(kNpcPlayer);
        }
        for (const auto &replica : replicas) {
            if (!party.clearRosterCreature(*replica)) {
                party.removeMemberEntries(*replica);
            }
        }
        // A place naming no one would be filled again from its roster record.
        party.removeVacantMembers();
    }
    _ids.clear();
    _replicas.clear();
    _clientViewing = 0;
    _clientItems.clear();
    if (_game._conversation && _game._conversation->isReplica()) {
        _game._conversation->endReplica();
    }
    _replicaDialog.clear();
    for (auto &[handle, request] : _clientVfx) {
        request->ended = true;
    }
    _clientVfx.clear();
    clientClearVisuals();
    clientClearTraps();
    clientClearProjectiles();
    _moduleLoaded = false;
    _idsEqual = 0;
    _idsBoundByKey = 0;
    _unmatchedSpawns = 0;
    _spawnFailures = 0;

    if (!_game.party().player()) {
        // First entry: build the host's player character from its look, as
        // character generation would. It stands in for the host; its state
        // comes from the snapshots.
        _game.retireRuntimeSession();
        std::vector<std::shared_ptr<Object>> noObsolete;
        std::shared_ptr<Creature> player;
        _game.replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                player = _game.newCreature();
                player->setTag(kObjectTagPlayer);
                player->setName(_module.player.name);
                player->setGender(static_cast<Gender>(_module.player.gender));
                player->setAppearance(_module.player.appearance);
                // The host's portrait (ModuleInfo has always carried it), so
                // the HUD shows the host's character: built without a template,
                // it had none (playtest 2026-12-06).
                if (int portrait = coopPortraitRow(_game.services().game.portraits.portraits(),
                                                   _module.player.portrait, _module.player.appearance);
                    portrait >= 0) {
                    player->setPortraitId(portrait);
                }
                // Neutral until the host's good/evil arrives: a creature
                // built without a template is 0, the very-evil head.
                player->setGoodEvil(kNeutralGoodEvil);
                player->loadAppearance();
                player->setFaction(Faction::Player);
                player->setIsPC(true);
            },
            []() noexcept {});
        auto &party = _game.party();
        party.reset();
        party.initializeNewGameState();
        party.addMember(kNpcPlayer, player);
        party.setPlayer(player);
        party.setActualPlayer(player);
    }
    _moduleLoaded = _game.loadModule(_module.module);
    _loadedGeneration = _module.generation;
    if (!_moduleLoaded) {
        warn("Co-op: could not load " + _module.module + " from the local install");
    }
}

namespace {

/**
 * The most decoded snapshots the client keeps as possible delta bases. It
 * keeps the host's base and all it decoded since, which is a handful while
 * acks arrive; this many only build up while they do not.
 */
constexpr size_t kMaxRecon = 96;
/** No snapshot for this many client ticks is a stalled link (or an idle host), not jitter. */
constexpr uint64_t kStallArrivalTicks = 15;
/**
 * The host still sends against a base this many ticks behind the newest
 * state held: the acks are not reaching it. The newest goes again every
 * other client tick while snapshots arrive, so the first one through ends
 * the host's stall pace.
 */
constexpr uint32_t kAckRepeatLagTicks = 15;
/** A clip that starts later than this many ticks after the host started it is not moved on: a state held through a stall. */
constexpr uint32_t kMaxAnimLateTicks = 60;

} // namespace

void CoopSession::clientSendSnapshotAck(uint32_t generation, uint32_t tick) {
    if (!_transport || !_hostConnection) {
        return;
    }
    SnapshotAck ack {generation, tick};
    _transport->send(_hostConnection, encode(ack), SendMode::Unreliable);
    ++_acksSent;
}

void CoopSession::clientQueueSnapshotAck(uint32_t generation, uint32_t tick) {
    if (!_coalescingAcks) {
        clientSendSnapshotAck(generation, tick);
        return;
    }
    if (!_pendingSnapshotAck || _pendingSnapshotAck->generation != generation) {
        if (_pendingSnapshotAck) {
            clientFlushSnapshotAck();
        }
        _pendingSnapshotAck = SnapshotAck {generation, tick};
    } else if (tick > _pendingSnapshotAck->tick) {
        _pendingSnapshotAck->tick = tick;
    }
}

void CoopSession::clientFlushSnapshotAck() {
    if (!_pendingSnapshotAck) {
        return;
    }
    SnapshotAck ack = *_pendingSnapshotAck;
    _pendingSnapshotAck.reset();
    clientSendSnapshotAck(ack.generation, ack.tick);
}

void CoopSession::clientReceiveSnapshot(const Snapshot &snapshot) {
    if (snapshot.generation != _module.generation || !_moduleLoaded || _loadedGeneration != _module.generation) {
        ++_snapshotsDropped; // another module visit, or ours failed to load
        return;
    }
    if (_recon.count(snapshot.tick)) {
        // A resend of one we hold: the ack was lost, so repeat it.
        clientQueueSnapshotAck(snapshot.generation, snapshot.tick);
        return;
    }
    auto recon = std::make_shared<Recon>();
    if (!snapshot.full()) {
        auto base = _recon.find(snapshot.baseTick);
        if (base == _recon.end()) {
            ++_snapshotsDropped;
            uint32_t newest = _recon.empty() ? 0 : _recon.rbegin()->first;
            if (snapshot.tick < newest) {
                // Out of order: sent before the states we hold, against a
                // base the host has since moved on from, as we have.
                return;
            }
            // News we cannot decode: the base is not here. Tell the host
            // the newest state that is, so it sends against that one (or,
            // where it no longer keeps it, a full snapshot: hostHandleAck).
            ++_baseMissing;
            if (newest) {
                clientQueueSnapshotAck(snapshot.generation, newest);
            }
            return;
        }
        // Shallow-copies shared_ptr<const EntityState> entries so unchanged
        // entities share their state with the delta base (copy-on-write).
        *recon = *base->second;
    }
    recon->tick = snapshot.tick;
    recon->own = snapshot.own;
    for (const auto &record : snapshot.entities) {
        uint32_t id = record.state.id;
        if (record.fields & kFieldRemoved) {
            recon->entities.erase(id);
            continue;
        }
        auto it = recon->entities.find(id);
        if (it == recon->entities.end()) {
            if (!(record.fields & kFieldIdentity) || recon->entities.size() >= kMaxEntities) {
                ++_hostMessageViolations; // a delta for an object the base does not have
                ++_snapshotsDropped;
                return;
            }
            auto state = std::make_shared<EntityState>();
            mergeEntity(*state, record.state, record.fields);
            state->animSentTick = snapshot.tick;
            recon->entities.emplace(id, std::move(state));
        } else {
            if (!record.fields) {
                continue;
            }
            auto state = std::make_shared<EntityState>(*it->second);
            mergeEntity(*state, record.state, record.fields);
            if (record.fields & kFieldAnim) {
                // The host tick its clip time is of: a state the playhead
                // passes over starts the clip that much further in.
                state->animSentTick = snapshot.tick;
            }
            it->second = std::move(state);
        }
    }
    mergeWorld(recon->world, snapshot.world, snapshot.worldFields);
    _recon.emplace(snapshot.tick, recon);
    // The host's base only moves forward (to the newest state we
    // acknowledged), so nothing older than the base of its latest delta is
    // needed again as a base: clientTick lets those go, once the tick has
    // read them (clientApplyOwnState takes every state received since the
    // last tick). Everything from the base on is kept, however long the
    // host goes on sending against the same one: after a stall of the link
    // the host's base is seconds old, and a guest that had let it go (it
    // kept the newest 96, about 3 s) dropped every delta until the host
    // gave up on the base too.
    _hostBaseTick = std::max(_hostBaseTick, snapshot.baseTick);
    while (_recon.size() > kMaxRecon) {
        // Acks lost for a long time. The base the host is known to use
        // stays; should it move to one dropped here, the next delta says so
        // (base missing, above).
        auto oldest = _recon.begin();
        if (oldest->first == _hostBaseTick) {
            ++oldest;
        }
        _recon.erase(oldest);
    }
    clientQueueSnapshotAck(snapshot.generation, snapshot.tick);

    // When it came against the tick it carries: the playback clock reads
    // the host's time and the link's lateness from that (coopplayback.h),
    // to the frame it arrived in.
    if (snapshot.tick > _lastArrivalTick) {
        _clock.arrival(snapshot.tick, _clientTime + static_cast<double>(_presentAlpha) + static_cast<double>(_pendingFrameTicks));
        _lastArrivalTick = snapshot.tick;
        _lastArrivalClientTick = _clientTicks;
    }
    if (!_applied || snapshot.tick > _appliedTick) {
        _buffer.emplace(snapshot.tick, recon);
    }
}

void CoopSession::clientRepeatAck() {
    // Snapshots arrive, and the host still sends them against a base far
    // behind what we hold and acknowledged: our acks are lost on the way.
    // The host thins its stream until one arrives (hostStallIntervalTicks),
    // and we send one per snapshot, so few go. Repeat the newest.
    if (!_moduleLoaded || !_transport || !_hostConnection || _recon.empty() || (_clientTicks & 1) ||
        _clientTicks - _lastArrivalClientTick >= kStallArrivalTicks) {
        return;
    }
    uint32_t newest = _recon.rbegin()->first;
    if (newest - _hostBaseTick < kAckRepeatLagTicks) {
        return;
    }
    clientSendSnapshotAck(_module.generation, newest);
}

void CoopSession::clientTick(float dt) {
    if (_miniGameResultHold > 0.0f) {
        _miniGameResultHold = std::max(0.0f, _miniGameResultHold - std::max(0.0f, dt));
    }
    // The keys go out per frame (clientSteerFrame), as they change; each
    // tick steps the input in force (protocol 28).
    if (!isClient()) {
        return;
    }
    clientPredictTick(dt);
    ++_clientTicks;
    // This client's own time, in ticks: a tick is a thirtieth of a second
    // in play, and a frame's length under a movie.
    const double dtTicks = dt > 0.0f ? static_cast<double>(dt) * static_cast<double>(_game.tickRate()) : 0.0;
    _clientTime += dtTicks;
    _presentAlpha = 0.0f;
    _pendingFrameTicks = 0.0f;
    if (_clientTicks % 30 == 0) {
        // A module load starts the local table over from the install's
        // repute.2da; the host's table is what counts.
        clientApplyReputation();
    }
    clientRepeatAck();
    if (_clientTicks % 15 == 0) {
        clientApplyMap();
        // A load on this client resets its journal and empties its message
        // lists; the host's go back.
        clientApplyJournal();
        clientRestoreMessageLines();
    }
    // Interpolation runs from where each object stood at the start of this
    // tick to where this tick's state puts it.
    for (auto &[id, replica] : _replicas) {
        replica.previousPosition = replica.state.position;
        replica.previousFacing = replica.state.facing;
        replica.interpolate = false;
    }
    bool clockSnapped = false;
    // The host holds its world under a pause or a movie: nothing is carried on then.
    const bool runOn = !_world.paused && !_world.movie;
    // The first state of this visit was applied and what came meanwhile is
    // in: the clock starts from the newest of it, the least delay behind,
    // and every creature stands where the state shown then has it.
    const bool settle = _moduleLoaded && _applied && _firstStatePolled && !_firstStateSettled;
    if (settle) {
        _firstStateSettled = true;
        _clock.restart(_buffer.empty() ? _appliedTick : _buffer.rbegin()->first, _clientTime, _appliedTick);
        clockSnapped = true;
        for (auto &[id, replica] : _replicas) {
            replica.track.reset();
        }
    }
    if (_moduleLoaded && _buffer.empty() && _applied) {
        // Nothing newer than what is shown: the clock runs on for a moment
        // (the creatures with it, clientUpdateTracks), then stands.
        if (!settle) {
            clockSnapped = _clock.advance(_clientTime, dtTicks, _appliedTick, runOn);
        }
        _playTick = static_cast<uint32_t>(std::max(0.0, std::floor(_clock.playhead())));
    }
    if (_moduleLoaded && !_buffer.empty()) {
        // The jitter buffer: play a little behind the host, so a late or
        // lost snapshot does not stall the picture. The playback clock
        // (coopplayback.h) holds a delay the link's lateness asks for by
        // running a little faster or slower, and jumps only over a large
        // gap; the state applied is the newest one it has reached, and
        // creatures are drawn between that one and the next.
        uint32_t newest = _buffer.rbegin()->first;
        const auto &newestWorld = _buffer.rbegin()->second->world;
        if (!_applied) {
            _clock.snapTo(newest); // the first state of a visit shows at once
            clockSnapped = true;
        } else if (newestWorld.movie && (!_world.movie || newestWorld.movieName != _world.movieName)) {
            // R: the host's movie holds its ticks, so no newer state comes
            // until the movie ends. Played a few ticks behind, the state that
            // starts it waited in the buffer for the whole movie, then started
            // and ended it in the same moment ("0 s shown here, 2 pictures").
            // The movie, at module start, in play or before a module change,
            // starts as soon as its state is here.
            _clock.snapTo(newest);
            clockSnapped = true;
        } else if (!settle) {
            clockSnapped = _clock.advance(_clientTime, dtTicks, newest, runOn);
        }
        _playTick = static_cast<uint32_t>(std::max(0.0, std::floor(_clock.playhead())));
        auto due = _buffer.upper_bound(_playTick);
        if (due != _buffer.begin()) {
            --due;
            auto recon = due->second;
            // The states the playhead passed over (it sped up or snapped).
            std::vector<std::shared_ptr<const Recon>> skipped;
            for (auto it = _buffer.begin(); it != due; ++it) {
                skipped.push_back(it->second);
            }
            _buffer.erase(_buffer.begin(), std::next(due));
            clientApplyRecon(recon, skipped);
        }
    }
    if (_moduleLoaded) {
        if (auto module = _game.module(); module && module->area()) {
            presentAreaForViewer(*module->area(), dt);
        }
    }
    if (_moduleLoaded) {
        clientApplyOwnState();
        clientUpdatePrediction(dt);
        clientPredictLookAhead(false, 0.0f);
        // The states older than the host's base are no base again
        // (clientReceiveSnapshot), and the prediction has reconciled from them.
        _recon.erase(_recon.begin(), _recon.lower_bound(_hostBaseTick));
    }
    for (auto &[id, replica] : _replicas) {
        replica.interpolate = replica.state.type == static_cast<uint8_t>(ObjectType::Creature) &&
                              (replica.previousPosition != replica.state.position || replica.previousFacing != replica.state.facing);
    }
    if (_moduleLoaded) {
        clientUpdateOwnSmoother(static_cast<float>(dtTicks));
        clientUpdateTracks(static_cast<float>(dtTicks), clockSnapped);
        clientPresentGaits(dt);
    }
    clientUpdateProjectiles(dt);
    clientUpdateVisuals(dt);
    clientPromptReady();
    if (pairedMode()) {
        clientPromptPartnerChoice();
    }
}

void CoopSession::clientApplyRecon(const std::shared_ptr<const Recon> &recon,
                                   const std::vector<std::shared_ptr<const Recon>> &skipped) {
    bool first = !_applied;
    // Apply what differs from what the world shows: a snapshot skipped by
    // the jitter buffer or lost on the way costs nothing but smoothness.
    _applyingTick = recon->tick;
    for (const auto &[id, curPtr] : recon->entities) {
        if (!curPtr) {
            continue;
        }
        const EntityState *was = nullptr;
        if (_applied) {
            auto prevIt = _applied->entities.find(id);
            if (prevIt != _applied->entities.end()) {
                if (prevIt->second == curPtr) {
                    continue; // shared EntityState: unchanged from what is already applied
                }
                was = prevIt->second.get();
            }
        }
        uint16_t mask = was ? exactDiffEntity(*was, *curPtr) : static_cast<uint16_t>(kFieldAllMask & ~kFieldRemoved);
        if (was && id == _ownId && _ownTick >= recon->tick) {
            // This player's own creature already shows a newer state.
            mask &= ~(kFieldPosition | kFieldFacing | kFieldAnim);
        }
        if (mask) {
            EntityRecord record;
            record.fields = mask;
            record.state = *curPtr;
            record.state.id = id;
            clientApplyEntity(record);
        }
    }
    if (_applied) {
        for (const auto &[id, statePtr] : _applied->entities) {
            if (!recon->entities.count(id)) {
                // A state passed over may show it fall before it went (the
                // host keeps a creature it destroyed as it fell until we
                // have it, onFallenCreatureDestroyed): that fall lands first,
                // so the copy dies, and cries, before it goes.
                for (auto it = skipped.rbegin(); it != skipped.rend(); ++it) {
                    auto last = (*it)->entities.find(id);
                    if (last == (*it)->entities.end() || !last->second) {
                        continue;
                    }
                    uint16_t mask = 0;
                    if (statePtr != last->second) {
                        mask = statePtr ? exactDiffEntity(*statePtr, *last->second)
                                        : static_cast<uint16_t>(kFieldAllMask & ~kFieldRemoved);
                    }
                    uint16_t carried = 0;
                    if (mask & kFieldVitals) {
                        carried = static_cast<uint16_t>(mask & (kFieldVitals | kFieldAnim));
                    }
                    // Or hidden before it went (onCreatureDestroyedWithoutFade):
                    // it leaves no body.
                    if ((mask & kFieldFlags) && !(last->second->flags & kFlagVisible)) {
                        carried = static_cast<uint16_t>(carried | kFieldFlags);
                    }
                    if (carried) {
                        EntityRecord fall;
                        fall.fields = carried;
                        fall.state = *last->second;
                        fall.state.id = id;
                        clientApplyEntity(fall);
                    }
                    break;
                }
                EntityRecord record;
                record.fields = kFieldRemoved;
                record.state.id = id;
                clientApplyEntity(record);
            }
        }
    }
    uint16_t worldFields = first ? static_cast<uint16_t>(kWorldAllMask) : exactDiffWorld(_applied->world, recon->world);
    if (worldFields) {
        clientApplyWorld(worldFields, recon->world);
    }
    clientStartMissedAnimations(recon->tick);
    _applied = recon;
    _appliedTick = recon->tick;
    ++_snapshotsApplied;
    clientApplyDueEvents();
    if (first) {
        clientRetireUnbound();
        clientMirrorParty();
        clientStartAreaMusic();
        info("Co-op: first state at host tick " + std::to_string(recon->tick) + ": " + std::to_string(_replicas.size()) +
             " objects, " + std::to_string(_idsBoundByKey) + " bound by load key (" + std::to_string(_idsEqual) +
             " with the same id), " + std::to_string(_unmatchedSpawns) + " spawned, " + std::to_string(_spawnFailures) + " unmatched");
    }
}

void CoopSession::clientApplyDueEvents() {
    while (!_eventQueue.empty() && _eventQueue.front().tick <= _appliedTick) {
        auto batch = std::move(_eventQueue.front());
        _eventQueue.pop_front();
        for (const auto &event : batch.events) {
            clientApplyEvent(event);
        }
    }
}

int CoopSession::clientPortraitRow(const std::string &tag, int appearance) const {
    const bool ownGuest = _welcome.clientId && tag == "coop_guest_" + std::to_string(_welcome.clientId);
    return coopPortraitRow(_game.services().game.portraits.portraits(), ownGuest ? _guest.portrait : -1, appearance);
}

std::shared_ptr<Object> CoopSession::clientBind(Replica &replica) {
    const auto &s = replica.state;
    auto module = _game.module();
    if (!module || !module->area()) {
        return nullptr;
    }
    std::shared_ptr<Object> object;
    bool byKey = false;
    if (s.key == kPlayerLoadKey) {
        object = _game.party().player();
    } else if (!s.key.empty()) {
        auto it = _localKeys.find(s.key);
        if (it != _localKeys.end()) {
            object = _game.getObjectById(it->second);
            byKey = object != nullptr;
        }
    }
    auto type = static_cast<ObjectType>(s.type);
    if (!object && type == ObjectType::Door && s.resref.empty()) {
        // A retail save drops the door template from its load key. Doors are
        // static: match tag AND location, never tag alone (many doors share it).
        // Ambiguous matches are left unbound rather than driving the wrong door.
        std::shared_ptr<Object> candidate;
        for (const auto &local : module->area()->objects()) {
            if (!local || !local->isRuntimeLive() || local->type() != type || local->tag() != s.tag || _ids.host(local->id())) {
                continue;
            }
            if (glm::distance(local->position(), glm::vec3(s.position.x, s.position.y, s.position.z)) > 0.1f) {
                continue;
            }
            if (candidate) {
                candidate.reset();
                break;
            }
            candidate = local;
        }
        object = candidate;
    }
    bool standIn = type == ObjectType::Creature && s.resref.rfind(kStandInPrefix, 0) == 0;
    if (!object && standIn && isRetiredCoopCameoResRef(s.resref)) {
        return nullptr; // an older host's John Shepard cameo: removed from this build, left unbound and unshown
    }
    if (!object && standIn) {
        // A player's stand-in (design item 12): the look the host announced.
        object = clientSpawnStandIn(replica);
        if (object) {
            ++_standInSpawns;
        }
    } else if (!object && type == ObjectType::Placeable && s.resref.rfind(kAppearancePrefix, 0) == 0) {
        // A placeable the host built in code (a body bag): build the same shell.
        int appearance = 0;
        try {
            appearance = std::stoi(s.resref.substr(std::strlen(kAppearancePrefix)));
        } catch (const std::exception &) {
            appearance = -1;
        }
        if (appearance >= 0 && appearance < 100000) {
            auto gff = resource::Gff::Builder()
                           .field(resource::Gff::Field::newCExoString("Tag", s.tag))
                           .field(resource::Gff::Field::newDword("Appearance", static_cast<uint32_t>(appearance)))
                           .field(resource::Gff::Field::newByte("Useable", 1))
                           .field(resource::Gff::Field::newByte("HasInventory", 1))
                           .field(resource::Gff::Field::newFloat("Bearing", s.facing))
                           .field(resource::Gff::Field::newFloat("X", s.position.x))
                           .field(resource::Gff::Field::newFloat("Y", s.position.y))
                           .field(resource::Gff::Field::newFloat("Z", s.position.z))
                           .build();
            if (auto placeable = _game.newPlaceableFromGff(*gff, "coopshell")) {
                module->area()->add(placeable);
                object = placeable;
                replica.spawned = true;
                ++_unmatchedSpawns;
            }
        }
    } else if (!object && !s.resref.empty() && s.resref[0] != '@' && (type == ObjectType::Creature || type == ObjectType::Placeable)) {
        // Created at runtime on the host: spawn our own copy from the same
        // template. Its spawn script does not run (a client runs no scripts).
        auto location = std::make_shared<Location>(glm::vec3(s.position.x, s.position.y, s.position.z), s.facing);
        try {
            object = module->area()->createObject(type, boost::to_lower_copy(s.resref), location);
        } catch (const std::exception &e) {
            warn("Co-op: cannot spawn " + s.resref + ": " + e.what());
            object.reset();
        }
        if (object) {
            replica.spawned = true;
            ++_unmatchedSpawns;
        }
    }
    if (!object && type == ObjectType::Creature && s.resref.empty() && s.appearance >= 0) {
        // Retail saves embed complete UTCs without TemplateResRef. Build a
        // presentation-only shell; snapshots supply its look, vitality and faction.
        try {
            auto creature = _game.newCreature();
            creature->setTag(s.tag);
            creature->setName(s.displayName);
            creature->setGender(static_cast<Gender>(s.gender));
            creature->setAppearance(s.appearance);
            if (s.look.headRow >= 0) {
                creature->setHeadOverride(s.look.headRow);
            }
            // Its portrait, resolved as the appearance loads: this player's
            // own character shows the one its record (made at creation)
            // names, any other the one its appearance shows. Without one the
            // HUD's portrait frame stayed empty (playtest 2026-12-06).
            if (int portrait = clientPortraitRow(s.tag, s.appearance); portrait >= 0) {
                creature->setPortraitId(portrait);
            }
            creature->setPuppet(true);
            creature->setGoodEvil(kNeutralGoodEvil); // until the host's arrives
            if (boost::starts_with(s.tag, "coop_guest_")) {
                // A guest's own character is of the race every new character
                // is (the host sets it at each spawn). Left at Unknown, this
                // client's menus refused it every human-only item: the HUD's
                // medpac slot stayed empty while the party held medpacs
                // (playtest 2026-12-06).
                creature->setRacialType(kNewCharacterRace);
            }
            creature->setPosition(glm::vec3(s.position.x, s.position.y, s.position.z));
            creature->setFacing(s.facing);
            creature->loadAppearance();
            module->area()->add(creature);
            object = creature;
            replica.spawned = true;
            ++_unmatchedSpawns;
        } catch (const std::exception &e) {
            warn("Co-op: cannot build saved creature " + s.tag + ": " + e.what());
        }
    }
    if (!object) {
        ++_spawnFailures;
        warn("Co-op: no local object for host " + std::to_string(s.id) + " (type " + std::to_string(s.type) +
             ", tag '" + s.tag + "', resref '" + s.resref + "')" + (standIn ? ": stand-in not spawned" : ""));
        return nullptr;
    }
    if (auto previous = _ids.host(object->id()); previous && *previous != s.id) {
        _replicas.erase(*previous);
    }
    replica.localId = object->id();
    _ids.bind(s.id, object->id());
    if (byKey) {
        ++_idsBoundByKey;
        if (object->id() == s.id) {
            ++_idsEqual;
        }
    }
    return object;
}

void CoopSession::clientApplyEntity(const EntityRecord &record) {
    uint32_t id = record.state.id;
    if (record.fields & kFieldRemoved) {
        auto it = _replicas.find(id);
        if (it == _replicas.end()) {
            return;
        }
        auto object = it->second.localId ? _game.getObjectById(it->second.localId) : nullptr;
        auto module = _game.module();
        if (object && object != _game.party().player() && module && module->area() &&
            object->type() != ObjectType::Door) {
            // A player's character the host rebuilt (a save, a rejoin) may
            // still be in this client's party: its entry goes with it.
            dropPresentationMember(_game.party(), std::dynamic_pointer_cast<Creature>(object));
            // Last shown hidden: the host destroyed it with no fade
            // (onCreatureDestroyedWithoutFade), and no body stays here
            // either. Left to fade, the Taris cantina's three victims of
            // Calo Nord (k_ptar_kill) stood beside the bodies the script
            // puts in their place (bp_dead1-3), then faded as ghosts.
            if (object->type() == ObjectType::Creature && !object->isDead() && it->second.hidden) {
                object->setKeepCorpse(false);
                object->setDeleteNoFade(true);
            }
            module->area()->destroyObject(*object);
        }
        _ids.unbindHost(id);
        _replicas.erase(it);
        return;
    }
    auto &replica = _replicas[id];
    if (record.fields & kFieldFlags) {
        replica.hidden = !(record.state.flags & kFlagVisible);
    }
    bool unbound = replica.localId == 0;
    if (unbound && !(record.fields & kFieldIdentity)) {
        // A delta for an object we could not bind: nothing to apply it to.
        mergeEntity(replica.state, record.state, record.fields);
        return;
    }
    // The vitals this client last showed for it, before the host's new ones.
    const int shownHp = replica.state.hp;
    const int shownMaxHp = replica.state.maxHp;
    mergeEntity(replica.state, record.state, record.fields);
    if (record.fields & kFieldAnim) {
        // A new clip or time: the model has to show it again, in place of
        // any walk or run of its own.
        // The tick its time is of: the state that brought it, which the
        // playhead may have passed over (this player's own creature takes
        // the newest state at once: clientApplyOwnState).
        const uint32_t sent = replica.state.animSentTick;
        replica.animTick = sent && sent <= _applyingTick ? sent : _applyingTick;
        replica.animShown = false;
        replica.gaitShown = false;
        replica.clipPace = 1.0f;
    }
    std::shared_ptr<Object> object = replica.localId ? _game.getObjectById(replica.localId) : nullptr;
    if (!object) {
        // A spawn loads its template, model and textures here: timed apart.
        frameperf::Scope bindScope(frameperf::Phase::CoopBind);
        replica.localId = 0;
        object = clientBind(replica);
        if (!object) {
            return;
        }
        replica.previousPosition = replica.state.position;
        replica.previousFacing = replica.state.facing;
        CoopReplication::apply(_game, *object, replica.state, static_cast<uint16_t>(kFieldAllMask & ~kFieldRemoved));
        if (object->type() == ObjectType::Creature && id != controlledHostId()) {
            clientCatchUpClip(replica, *object);
        }
        if (auto creature = std::dynamic_pointer_cast<Creature>(object)) {
            // The look a replica was bound with: a player's character, or a
            // creature this client built itself, in the log.
            std::string line = "Co-op: bound " + creature->tag() + " (host " + std::to_string(id) + "): appearance " +
                               std::to_string(creature->appearance()) + ", good/evil " +
                               std::to_string(creature->goodEvil()) + ", head texture '" +
                               creature->headAlignmentTexture() + "'";
            if (replica.spawned || creature == _game.party().player() || creature->reputationFaction() == Faction::Player) {
                info(line);
            } else {
                debug(line);
            }
        }
        if (id == controlledHostId()) {
            // The creature this player controls arrived after its slot (and
            // perhaps its sheet) did.
            clientMirrorParty();
            if (auto creature = std::dynamic_pointer_cast<Creature>(object); creature && _sheetValid && _sheet.creature == id) {
                applyCoopCharacterSheet(_game, *creature, _sheet);
            }
        } else if (pairedMode() && object == clientPairedOther()) {
            // The guest's other character arrived after the slot naming it.
            clientMirrorParty();
        }
        return;
    }
    auto *ownCreature = id == controlledHostId() ? dynamic_cast<Creature *>(object.get()) : nullptr;
    bool wasStealthed = ownCreature && ownCreature->isStealthed();
    auto *copy = object->type() == ObjectType::Creature ? static_cast<Creature *>(object.get()) : nullptr;
    const bool wasFallen = copy && copy->hasFallen();
    const bool wasDead = copy && copy->isDead();
    uint16_t applied = record.fields;
    if (ownCreature && _predictor.active()) {
        // The prediction moves it (cooppredict.h); the host's place is in
        // replica.state for the reconcile.
        applied &= static_cast<uint16_t>(~(kFieldPosition | kFieldFacing));
    }
    CoopReplication::apply(_game, *object, replica.state, applied);
    if (copy && !wasDead && copy->isDead()) {
        clientEndCorpseVisuals(*copy);
    }
    if (copy && (record.fields & kFieldVitals) && shownMaxHp > 0 && replica.state.maxHp == shownMaxHp &&
        replica.state.hp < shownHp) {
        // A member of this screen's party was hurt on the host: its damage
        // number, as the host's own screen floats it. The client runs no
        // damage of its own, and a guest could not tell that its character
        // or its companion was being hit (playtest 2026-12-07, v0.2.17).
        _game.floatingText().addReplicaDamage(*copy, shownHp - replica.state.hp);
    }
    if (copy && (record.fields & kFieldVitals) && !wasFallen && copy->hasFallen()) {
        // A creature this client saw standing died on the host: its death cry,
        // as the host's death lifecycle plays it (which a copy never runs). A
        // corpse first seen dead (the bind above) stays silent.
        copy->playDeathCry();
    }
    if (CoopReplication::equipmentRebuiltWithoutClip(*object, replica.state, record.fields)) {
        // A weapon or look change rebuilt the model, which drops its clip. The
        // host's clip starts again, at the time the host is into it, as a
        // missed one does: a guest's own creature showed nothing of its swap's
        // put-away, applied early, once the weapons arrived (2026-12-06).
        replica.animShown = false;
        replica.animTried = 0;
    }
    if (copy && !ownCreature && (record.fields & kFieldAnim)) {
        clientCatchUpClip(replica, *object);
    }
    if (ownCreature && ownCreature->isStealthed() != wasStealthed) {
        // The host turned this player's Stealth Mode on or off: its feedback line.
        _game.stealthFeedback(*ownCreature, ownCreature->isStealthed());
    }
    if ((applied & kFieldPosition) && object->type() == ObjectType::Creature) {
        if (auto module = _game.module(); module && module->area()) {
            module->area()->determineObjectRoom(*object);
        }
    }
}

void CoopSession::clientCatchUpClip(Replica &replica, Object &object) {
    if (replica.state.anim.empty() || _applyingTick <= replica.animTick || _applyingTick - replica.animTick > kMaxAnimLateTicks) {
        return;
    }
    // The host started this clip some ticks before the state shown now (the
    // playhead passed over the state that brought it): it goes on from
    // where the host is into it, not from where it began.
    EntityState late = replica.state;
    late.animTime = std::clamp(late.animTime + static_cast<float>(_applyingTick - replica.animTick) * _game.tickSeconds() * late.animSpeed,
                               0.0f, 3600.0f);
    CoopReplication::apply(_game, object, late, kFieldAnim);
    ++_animShifts;
}

void CoopSession::clientStartMissedAnimations(uint32_t tick) {
    // A creature bound before its model was ready (a late load or join) took no clip, and the
    // host resends one only when it changes: start it now at the time the host is into it.
    float dt = _game.tickSeconds();
    for (auto &[id, replica] : _replicas) {
        if (replica.animShown || !replica.localId || replica.state.anim.empty() || replica.animTried == replica.animTick + 1) {
            continue;
        }
        auto object = _game.getObjectById(replica.localId);
        if (!object || object->type() != ObjectType::Creature || !object->sceneNode()) {
            continue;
        }
        std::string playing;
        float time = 0.0f;
        // The model's own "default" (what an empty model falls back to: the
        // bind pose) is no clip of the host's.
        if (CoopReplication::playingAnimation(*object, playing, time) && playing != "default") {
            replica.animShown = true;
            continue;
        }
        replica.animTried = replica.animTick + 1; // once per clip the host sent
        EntityState state = replica.state;
        if (tick > replica.animTick) {
            state.animTime += static_cast<float>(tick - replica.animTick) * dt * state.animSpeed;
        }
        CoopReplication::apply(_game, *object, state, kFieldAnim);
        replica.animShown = CoopReplication::playingAnimation(*object, playing, time);
        if (replica.animShown) {
            ++_lateAnimations;
            debug("Co-op: " + replica.state.tag + " starts " + state.anim + " late, at " + std::to_string(state.animTime) + " s");
        }
    }
}

void CoopSession::clientPresentGaits(float dt) {
    if (dt <= 0.0f) {
        return;
    }
    // A step longer than this in one tick is a jump (JumpToLocation, a
    // snapped playhead), not a walk.
    constexpr float kJumpSpeed = 15.0f;
    // About a third of a second of smoothing: the playhead holds or doubles
    // up a tick now and then, and a walker's speed stays steady through it.
    constexpr float kSmoothingSeconds = 0.3f;
    // The host's walk or run clip is paced here in steps of this share, up
    // to this much faster than the host plays it.
    constexpr float kClipPaceStep = 0.03f;
    constexpr float kMaxClipPace = 1.3f;
    const float smoothing = std::min(1.0f, dt / kSmoothingSeconds);
    const uint32_t own = controlledHostId();
    const float tickSeconds = _game.tickSeconds();
    for (auto &[id, replica] : _replicas) {
        if (!replica.localId || replica.state.type != static_cast<uint8_t>(ObjectType::Creature)) {
            continue;
        }
        // Over the ground as it is drawn: between the host's states for
        // another's creature (clientUpdateTracks).
        const Vec3 &shown = replica.tracked ? replica.shownPosition : replica.state.position;
        // An unpredicted click-to-move or scripted approach on the guest
        // follows the smoother, not the snapshot-sized jumps under it.
        const bool smooth = id == own && _ownSmooth.valid && _ownSmooth.hostId == own;
        const float dx = smooth ? _ownSmooth.drawn.x - _ownSmooth.prevDrawn.x : shown.x - replica.previousPosition.x;
        const float dy = smooth ? _ownSmooth.drawn.y - _ownSmooth.prevDrawn.y : shown.y - replica.previousPosition.y;
        const float instant = std::sqrt(dx * dx + dy * dy) / dt;
        if (!std::isfinite(instant) || instant > kJumpSpeed) {
            replica.gaitSpeed = 0.0f;
        } else {
            replica.gaitSpeed += (instant - replica.gaitSpeed) * smoothing;
        }
        // This player's own creature: its clip by the keys while predicted,
        // the host's otherwise.
        if (id == own) {
            clientPresentOwnGait(replica);
            continue;
        }
        auto creature = _game.getObjectById<Creature>(replica.localId);
        if (!creature || !creature->sceneNode() || creature->isStuntMode()) {
            continue;
        }
        if (replica.tracked && !replica.gaitShown && CoopReplication::isLocomotionClip(replica.state.anim)) {
            // The host's own walk or run: its pace here follows how fast the
            // creature is drawn to move against how fast the host moves it.
            // The playback clock runs a little fast or slow, and slows to a
            // stop when the next state is late; the feet keep to the ground.
            const float hostSpeed = replica.track.hostStep() / tickSeconds;
            float pace = 1.0f;
            if (hostSpeed > CoopReplication::kGaitStartSpeed && std::isfinite(instant) && instant <= kJumpSpeed) {
                pace = std::clamp(instant / hostSpeed, 0.0f, kMaxClipPace);
            }
            if (std::fabs(pace - replica.clipPace) > kClipPaceStep || (pace == 1.0f && replica.clipPace != 1.0f)) {
                CoopReplication::paceClip(*creature, replica.state.anim, replica.state.animSpeed * pace);
                replica.clipPace = pace;
            }
        }
        if (!replica.gaitShown && replica.gaitSpeed <= CoopReplication::kGaitStartSpeed) {
            continue;
        }
        EntityState host = replica.state;
        if (_appliedTick > replica.animTick) {
            host.animTime += static_cast<float>(_appliedTick - replica.animTick) * tickSeconds * host.animSpeed;
        }
        replica.gaitShown = CoopReplication::presentGait(_game, *creature, host, replica.gaitSpeed, replica.gaitShown);
    }
}

void CoopSession::clientPresentOwnGait(Replica &replica) {
    auto creature = _game.getObjectById<Creature>(replica.localId);
    if (!creature || !creature->sceneNode() || creature->isStuntMode()) {
        return;
    }
    // The host's clip at the host's time now, as the other creatures get it
    // (clientPresentGaits): its time as sent, plus the ticks since.
    EntityState host = replica.state;
    if (_appliedTick > replica.animTick) {
        host.animTime += static_cast<float>(_appliedTick - replica.animTick) * _game.tickSeconds() * host.animSpeed;
    }
    if (!_predictor.drawing()) {
        // Click-to-move, following a conversation and moves issued by scripts
        // have no local steering keys. Animate their visible ground speed just
        // as for another player's creature, even when the host sent a stance.
        if (replica.gaitShown || replica.gaitSpeed > CoopReplication::kGaitStartSpeed) {
            replica.gaitShown = CoopReplication::presentGait(_game, *creature, host, replica.gaitSpeed, replica.gaitShown);
        }
        return;
    }
    // The step drawn in progress (tick N + 1): the keys a frame shows. A
    // creature that may not run (encumbered, an effect) walks: the host's
    // speeds say so.
    const auto next = _guestInputs.at(_inputTick + 1);
    const bool moving = next.moving && !_predictor.blocked() && clientPredictBlocker() == nullptr;
    const bool run = next.run && (!_predictor.haveSpeeds() || _predictor.runSpeed() > _predictor.walkSpeed());
    replica.gaitShown = CoopReplication::presentOwnGait(_game, *creature, host, moving, run, replica.gaitShown);
}

void CoopSession::clientRetireUnbound() {
    auto module = _game.module();
    if (!module || !module->area()) {
        return;
    }
    auto player = _game.party().player();
    std::vector<std::shared_ptr<Object>> retire;
    for (const auto &object : module->area()->objects()) {
        if (!object || object == player || !CoopReplication::isReplicated(*object) || object->type() == ObjectType::Door) {
            continue;
        }
        if (!_ids.host(object->id())) {
            retire.push_back(object);
        }
    }
    for (auto &object : retire) {
        // A creature standing here that the host no longer has (the
        // Endar Spire's Jedi, destroyed after their fight) leaves no body:
        // its released corpse model stood upright where the host's lies.
        if (object->type() == ObjectType::Creature && !object->isDead()) {
            object->setKeepCorpse(false);
            object->setDeleteNoFade(true);
        }
        module->area()->destroyObject(*object);
    }
    if (!retire.empty()) {
        info("Co-op: removed " + std::to_string(retire.size()) + " local objects the host no longer has");
    }
}

bool CoopSession::clientCameraOverride(CameraType &type, int &cameraId) const {
    if (!isClient() || !_applied) {
        return false;
    }
    const auto camera = static_cast<CameraType>(_world.cameraType);
    if (camera != CameraType::Animated && camera != CameraType::Static) {
        return false;
    }
    type = camera;
    cameraId = static_cast<int>(std::min<uint32_t>(_world.cameraId, 0x7fffffff));
    return true;
}

void CoopSession::clientApplyWorld(uint16_t fields, const WorldState &world) {
    if (fields & kWorldScreen) {
        _world.screen = world.screen;
    }
    if (fields & kWorldFade) {
        _world.fadeOpacity = world.fadeOpacity;
        _world.fadeColor = world.fadeColor;
        _game._globalFade.applyReplicated(world.fadeOpacity, glm::vec3(world.fadeColor.x, world.fadeColor.y, world.fadeColor.z));
    }
    if (fields & kWorldMovie) {
        _world.movie = world.movie;
        _world.movieName = world.movieName;
        clientShowMovie();
    }
    if (fields & kWorldCamera) {
        _world.cameraType = world.cameraType;
        _world.cameraId = world.cameraId;
    }
    if (fields & kWorldConversation) {
        _world.conversation = world.conversation;
        clientShowConversation(world.conversation);
    }
    if (fields & kWorldPause) {
        _world.paused = world.paused;
        _world.pausedBy = world.pausedBy;
        clientShowPause();
    }
    // The tracks first: a battle track change hands over the battle music
    // that plays, which the on/off below then follows.
    if (fields & kWorldAreaMusic) {
        _world.areaMusic = world.areaMusic;
        clientShowAreaMusic();
    }
    if (fields & kWorldBattleMusic) {
        _world.battleMusic = world.battleMusic;
        clientShowBattleMusic();
    }
    if (fields & kWorldTraps) {
        _world.traps = world.traps;
        clientShowTraps();
    }
    if (fields & kWorldReturn) {
        _world.returnOption = world.returnOption;
        _game.party().setReturn(world.returnOption.offered, world.returnOption.strRef, world.returnOption.queryStrRef);
    }
    if ((fields & kWorldCredits) && _world.credits != world.credits) {
        _world.credits = world.credits;
        _game.endCreditSequence();
        if (world.credits.sequence) {
            _game.startCreditSequence(world.credits.transparentBackground, world.credits.music);
        }
    }
    if (fields & kWorldParty) {
        _world.party = world.party;
        _world.leader = world.leader;
        clientMirrorParty();
    }
}

void CoopSession::clientApplyEvent(const NetEvent &event) {
    switch (event.kind) {
    case net::EventKind::CombatText: {
        // A hit or a miss by a player's side on the host. This screen floats
        // what its own leader dealt, as FloatingText::addDamage and addMiss
        // do in a game of one (red, and a white "Miss"), and what the other
        // player's side dealt in that side's colour. Its own companion's
        // hits float nothing, as a companion's never have (playtest
        // 2026-12-07, v0.2.17: "combat numbers dont show on guest").
        auto target = localObjectForHost(event.a);
        if (!target) {
            break;
        }
        info(LogChannel::Combat, "Co-op combat text: tick=%u source=%u target=%s#%u miss=%d damage=%u",
             _applyingTick, event.b, target->tag(), event.a, (event.flags & net::kCombatTextMiss) != 0, event.row);
        const bool own = event.b != 0 && event.b == controlledHostId();
        const bool other = !own && (event.flags & net::kCombatTextSideMask) == net::kCombatTextHostSide;
        if (!own && !other) {
            break;
        }
        if (event.flags & net::kCombatTextMiss) {
            _game.floatingText().addRemoteMiss(*target, other);
        } else if (!_game.party().isMember(*target)) {
            // A member of this screen's party floats its losses from the
            // vitals it copies (clientApplyEntity): not twice.
            _game.floatingText().addRemoteDamage(*target, static_cast<int>(std::min<uint32_t>(event.row, 99999u)), other);
        }
        break;
    }
    case net::EventKind::VfxBegin: {
        auto desc = _game._services.game.visualEffects.get(event.row);
        if (!desc || _clientVfx.size() > 512) {
            break;
        }
        auto request = std::make_shared<VisualEffectPresenter::Request>();
        request->desc = &desc->get();
        request->location = glm::vec3(event.location.x, event.location.y, event.location.z);
        request->facing = event.facing;
        if (event.a) {
            auto local = _ids.local(event.a);
            if (!local) {
                break;
            }
            if (desc->get().kind == VisualEffectDesc::Kind::Duration) {
                auto target = _game.getObjectById(*local);
                if (target && target->type() == ObjectType::Creature && target->isDead()) {
                    break;
                }
            }
            request->targetId = *local;
        }
        _game.visualEffectPresenter().begin(request);
        _clientVfx[event.handle] = request;
        break;
    }
    case net::EventKind::VfxApply:
        clientApplyVisual(event);
        break;
    case net::EventKind::VfxAt: {
        // A script's visual at a point (the Endar Spire's explosions): the
        // guest runs no scripts, so it plays the host's, as the host did.
        auto module = _game.module();
        if (module && module->area()) {
            module->area()->presentVisualAt(static_cast<int>(event.row),
                                            glm::vec3(event.location.x, event.location.y, event.location.z));
        }
        break;
    }
    case net::EventKind::VfxEnd: {
        if (auto kept = _clientVisuals.find(event.handle); kept != _clientVisuals.end()) {
            // The host removed it: its cessation, as upstream's onRemove runs it.
            auto visual = kept->second;
            _clientVisuals.erase(kept);
            if (auto object = _game.getObjectById(visual->localId)) {
                visual->effect->onRemove(*object, visual->instance);
            }
            break;
        }
        auto it = _clientVfx.find(event.handle);
        if (it != _clientVfx.end()) {
            it->second->ended = true;
            _clientVfx.erase(it);
        }
        break;
    }
    case net::EventKind::Projectile: {
        auto attacker = std::dynamic_pointer_cast<Creature>(localObjectForHost(event.a));
        auto target = localObjectForHost(event.b);
        if (!attacker || !target || _projectiles.size() >= kMaxClientProjectiles) {
            break;
        }
        const bool offhand = (event.flags & 1) != 0;
        auto weapon = attacker->getEquippedItem(offhand ? InventorySlots::leftWeapon : InventorySlots::rightWeapon);
        if (!weapon) {
            break;
        }
        SafeProjectileShot shot;
        shot.result = (event.flags & 2) ? AttackResultType::Miss : AttackResultType::HitSuccessful;
        shot.endpoint = target->position();
        shot.hand = offhand ? 1 : 0;
        _game._services.game.projectiles.launchSafeProjectile(*attacker, *target, *weapon, shot, _game, _game._services);
        _projectiles.push_back(ClientProjectile {});
        break;
    }
    case net::EventKind::SpellProjectile: {
        // The host's spell projectile (a thrown grenade): the same flight from
        // this guest's copy of its caster. Its impact is the host's, which
        // reaches the guest as the host's visuals and damage.
        auto caster = localObjectForHost(event.a);
        auto spell = _game._services.game.spells.get(static_cast<SpellType>(event.row));
        auto module = _game.module();
        if (!caster || !spell || !module || !module->area() || _projectiles.size() >= kMaxClientProjectiles) {
            break;
        }
        std::shared_ptr<Object> target = event.b ? localObjectForHost(event.b) : nullptr;
        std::optional<std::reference_wrapper<const Object>> aim;
        if (target) {
            aim = std::cref(*target);
        }
        auto &projectiles = _game._services.game.projectiles;
        const uint64_t id = projectiles.beginSpell(*caster, aim, glm::vec3(event.location.x, event.location.y, event.location.z),
                                                   *spell, static_cast<ProjectilePathType>(event.mode), _game, _game._services);
        if (id) {
            const float flight = std::isfinite(event.duration)
                                     ? std::clamp(event.duration, 0.0f, net::kMaxProjectileSeconds)
                                     : 0.0f;
            projectiles.releaseSpell(id, flight, _game, _game._services);
            ClientProjectile tracked;
            tracked.maxAge = flight + 1.0f;
            _projectiles.push_back(tracked);
        }
        break;
    }
    }
}

void CoopSession::clientShowConversation(const ConversationState &conversation) {
    auto *current = _game._conversation;
    bool replicaRunning = current && current->isReplica();
    if (!conversation.active || conversation.entry < 0) {
        if (replicaRunning) {
            current->endReplica();
        }
        _replicaDialog.clear();
        return;
    }
    // A conversation of the guest's own (an info-only terminal it reads)
    // gives way to the host's. Ended here, as its own end would: taking its
    // GUI over for the replica, or pointing the game at another, skipped its
    // finish, which alone lets the conversation under way go, and every
    // later world click of the guest's was refused.
    if (current && !replicaRunning && current->isRunning()) {
        info("Co-op: the host's conversation " + conversation.dialog + " replaces this player's own");
        current->giveWayToHost();
        current = _game._conversation;
        replicaRunning = current && current->isReplica();
    }
    // The host leads; the client watches the full conversation screen: text,
    // speaker camera, animations and the replies, which it cannot pick. The
    // lines come from the client's own install; only indices cross the wire.
    Conversation *gui = conversation.kind == 1 ? static_cast<Conversation *>(_game._computer.get())
                                               : static_cast<Conversation *>(_game._dialog.get());
    auto module = _game.module();
    if (!gui || !module || !module->area()) {
        return;
    }
    int entryBefore = replicaRunning && current == gui && _replicaDialog == conversation.dialog ? gui->currentEntryIndex() : -1;
    if (!replicaRunning || current != gui || _replicaDialog != conversation.dialog) {
        std::shared_ptr<resource::Dialog> dialog;
        try {
            dialog = _game._services.resource.dialogs.get(conversation.dialog);
        } catch (const std::exception &e) {
            warn("Co-op: cannot load conversation " + conversation.dialog + ": " + e.what());
        }
        if (!dialog || conversation.entry >= static_cast<int>(dialog->entries.size())) {
            warn("Co-op: the host's conversation " + conversation.dialog + " is not in the local install");
            return;
        }
        if (replicaRunning) {
            current->endReplica();
        }
        auto owner = localObjectForHost(conversation.owner);
        _game._conversation = gui;
        // The host's conversation opens here as there: a bark from before
        // does not stay over it.
        _game.clearBarkBubble();
        gui->startReplica(dialog, owner);
        _replicaDialog = conversation.dialog;
    }
    gui->showReplicaEntry(conversation.entry, conversation.replies, conversation.entryEnded,
                          conversation.placeableCamera >= 0 ? std::optional<int>(conversation.placeableCamera) : std::nullopt);
    if (gui->currentEntryIndex() != entryBefore) {
        // MERGE-NOTE(next/scenefix): the replica's new entry poses the speaker
        // pair by the dialog's rules (DialogGUI::onLoadEntry), after this
        // state's clips were applied. The host's clip is the truth: the host
        // can show another pose than those rules give (tar02_carth022 entry
        // 10: Carth's pause under the talk layer, where the replica posed him
        // talking), and it resends a clip only when the clip changes there,
        // so the local pose would stay. Show the host's again.
        float dt = _game.tickSeconds();
        for (auto &[id, replica] : _replicas) {
            if (!replica.localId || replica.state.anim.empty() || id == controlledHostId()) {
                continue;
            }
            auto object = _game.getObjectById(replica.localId);
            if (!object || object->type() != ObjectType::Creature || !object->sceneNode()) {
                continue;
            }
            std::string playing;
            float time = 0.0f;
            // A copy the host moves in a standing loop walks on (clientPresentGaits).
            if (replica.gaitShown ||
                (CoopReplication::playingAnimation(*object, playing, time) && playing == replica.state.anim)) {
                continue;
            }
            EntityState state = replica.state;
            if (_applyingTick > replica.animTick) {
                state.animTime += static_cast<float>(_applyingTick - replica.animTick) * dt * state.animSpeed;
            }
            CoopReplication::apply(_game, *object, state, kFieldAnim);
        }
    }
    if (_game._screen != Game::Screen::Conversation) {
        if (_game._container && _game._screen == Game::Screen::Container) {
            clientCloseContainerScreen(true);
        }
        _game.stopMovement();
        _game.setRelativeMouseMode(false);
        _game.setCursorType(resource::CursorType::Default);
        _game.changeScreen(Game::Screen::Conversation);
    }
}

void CoopSession::clientShowMovie() {
    // Everyone watches in sync; only the host can skip (design item 7).
    // Called with each change of the host's movie, and every frame while one
    // plays there: a module load here ends the local movie (issue #167), and
    // the host sends no state while its movie holds its ticks, so nothing
    // else would start it again.
    if (_world.movie && _game._movie && !_clientMovieShown.empty() && _clientMovieShown != _world.movieName) {
        // R: the host went straight on to its next movie (back-to-back
        // transition movies). This one is over here too: on to the next.
        auto stats = _game._movie->stats();
        info("Co-op: the host's movie " + _clientMovieShown + " gave way to " + _world.movieName + "; " +
             std::to_string(static_cast<int>(stats.time)) + " s shown here, " + std::to_string(stats.pictures) + " pictures");
        _game._movie.reset();
        _clientMovieShown.clear();
        _clientMovieHeldSince.reset();
    }
    if (_world.movie && !_game._movie && !_world.movieName.empty() && _clientMovieMissing != _world.movieName) {
        if (_game.startVideo(_world.movieName)) {
            _clientMovieShown = _world.movieName;
            _clientMovieHeldSince.reset(); // a fresh copy: the hold counts from its own end
            info("Co-op: showing the host's movie " + _world.movieName);
        } else {
            _clientMovieMissing = _world.movieName;
            warn("Co-op: the host's movie " + _world.movieName + " is not in the local install");
        }
    } else if (!_world.movie && _game._movie) {
        auto stats = _game._movie->stats();
        info("Co-op: the host's movie ended; " + std::to_string(static_cast<int>(stats.time)) + " s shown here, " +
             std::to_string(stats.pictures) + " pictures, " + std::to_string(stats.litPictures) + " not black");
        _game._movie.reset();
        _game._globalFade.setMovieOverride(false);
        _game._timingDiscontinuity = true;
    }
    if (!_world.movie) {
        _clientMovieMissing.clear();
        _clientMovieShown.clear();
        _clientMovieHeldSince.reset();
    }
}

bool CoopSession::hostMoviePlays() const {
    if (!isClient() || !_world.movie || _hostEnded ||
        (_clientState != ClientState::Joined && _clientState != ClientState::Reconnecting)) {
        return false;
    }
    // A copy that ended here is held while the host's plays, but only for a
    // while: the host may stop without ever ending its movie (a script's
    // EndGame leaves for the menu, with no Bye), and the one unreliable state
    // that would end it can be lost.
    if (_clientMovieHeldSince && std::chrono::steady_clock::now() - *_clientMovieHeldSince >= kMovieHoldWithoutHost) {
        return false;
    }
    return true;
}

bool CoopSession::holdFinishedGuestMovie() {
    if (!hostMoviePlays()) {
        return false;
    }
    // The host's movie plays on there: this guest's copy ended first. Its last
    // picture stays (the world under the fade the movie froze shows black)
    // until the host's state ends it.
    if (!_clientMovieHeldSince) {
        _clientMovieHeldSince = std::chrono::steady_clock::now();
        info("Co-op: this guest's copy of the host's movie " + _world.movieName + " ended first; holding its last picture");
    }
    return true;
}

bool CoopSession::guestMovieHeld() const {
    return _clientMovieHeldSince.has_value() && hostMoviePlays();
}

void CoopSession::clientReleaseHeldMovie() {
    if (!_clientMovieHeldSince || hostMoviePlays()) {
        return;
    }
    // The host said nothing for the whole hold: it is not there to end its
    // movie. Forget it here, so nothing starts it again, and leave the guest
    // free to go on (or to quit) instead of watching one last picture.
    info("Co-op: the host's movie " + _world.movieName + " was not ended by the host; letting it go");
    _clientMovieHeldSince.reset();
    _world.movie = false;
    _world.movieName.clear();
    _clientMovieShown.clear();
    _clientMovieMissing.clear();
}

void CoopSession::clientShowPause() {
    _game._paused = _world.paused;
    if (_world.paused) {
        showNotice(NoticeKind::Pause, "Paused by " + (_world.pausedBy.empty() ? std::string("the host") : _world.pausedBy));
    } else {
        showNotice(NoticeKind::Pause, std::string());
    }
}

void CoopSession::clientStartAreaMusic() {
    // The host starts the area's music on arrival (Game::settleFadeArrival,
    // in the simulation tick a guest does not run). A guest starts it with
    // the host's first state of the visit, battle music already set from it.
    auto &music = _game._areaMusic;
    if (music.loaded() && !music.started() && _game._musicResRef.empty()) {
        music.start();
    }
}

void CoopSession::clientShowBattleMusic() {
    if (auto module = _game.module(); module && module->area()) {
        module->area()->playBattleMusic(_world.battleMusic);
    }
}

// Each setter only where the guest's area differs: upstream restarts the
// background music on a day track set even when it is unchanged.
void CoopSession::clientShowAreaMusic() {
    auto module = _game.module();
    if (!module || !module->area()) {
        return;
    }
    auto &area = *module->area();
    const auto &host = _world.areaMusic;
    if (area.ambientAudio().musicDelay != host.musicDelay) {
        area.setMusicDelay(host.musicDelay);
    }
    bool trackSet = false;
    if (area.ambientAudio().musicDay != host.musicDay) {
        area.setMusicDayTrack(host.musicDay, false);
        trackSet = true;
    }
    if (area.ambientAudio().musicNight != host.musicNight) {
        area.setMusicNightTrack(host.musicNight, false);
        trackSet = true;
    }
    if (area.ambientAudio().musicBattle != host.musicBattle) {
        area.setBattleMusicTrack(host.musicBattle);
    }
    // A day or night track set restarts the background music (upstream's
    // player): the host's on/off follows the tracks.
    if (trackSet || area.ambientAudio().musicPlaying != host.musicPlaying) {
        area.playMusic(host.musicPlaying);
    }
    if (area.ambientAudio().ambientSoundDayVolume != host.ambientDayVolume) {
        area.setAmbientSoundDayVolume(host.ambientDayVolume);
    }
    if (area.ambientAudio().ambientSoundDay != host.ambientDay) {
        area.setAmbientSoundDayTrack(host.ambientDay);
    }
    if (area.ambientAudio().ambientSoundNight != host.ambientNight) {
        area.setAmbientSoundNightTrack(host.ambientNight);
    }
    if (area.ambientAudio().ambientSoundPlaying != host.ambientPlaying) {
        area.playAmbientSound(host.ambientPlaying);
    }
}

void CoopSession::clientShowTraps() {
    auto module = _game.module();
    if (!module || !module->area()) {
        return;
    }
    auto &area = *module->area();
    // Triggers aren't EntityState replicas. Their host IDs come and go
    // with the marker list, including after a disarm or a full resync.
    for (auto it = _clientTraps.begin(); it != _clientTraps.end();) {
        auto trigger = std::dynamic_pointer_cast<Trigger>(localObjectForHost(it->first));
        if (trigger && trigger->isRuntimeLive() &&
            std::find(_world.traps.begin(), _world.traps.end(), it->second.marker) != _world.traps.end()) {
            ++it;
            continue;
        }
        if (trigger && trigger->isRuntimeLive()) {
            if (area.selectedObject() == trigger) {
                area.selectObject(nullptr);
            }
            trigger->showReplicaTrap(false);
            if (trigger->isReplicaOnlyMine()) {
                area.destroyObject(*trigger);
            }
        }
        _ids.unbindHost(it->first);
        it = _clientTraps.erase(it);
    }
    for (const auto &marker : _world.traps) {
        if (!marker.id || _ids.local(marker.id)) {
            continue;
        }
        // Authored mines already exist in the guest's area, hidden. Match
        // their actual model origins (including depth), never their tags:
        // whole minefields can share one tag. Preserve the authored geometry.
        const glm::vec3 position(marker.position.x, marker.position.y, marker.position.z);
        std::shared_ptr<Trigger> mine;
        float nearest = 0.05f;
        for (const auto &object : area.getObjectsByType(ObjectType::Trigger)) {
            auto trigger = std::static_pointer_cast<Trigger>(object);
            if (!trigger->isTrap() || !trigger->isRuntimeLive() || trigger->trapBaseType() != marker.trapType ||
                area.isObjectPendingDestruction(*trigger) || _ids.host(trigger->id())) {
                continue;
            }
            const float distance = glm::distance(trigger->trapModelPosition(), position);
            if (distance < nearest) {
                nearest = distance;
                mine = trigger;
            }
        }
        const bool spawned = !mine;
        try {
            if (!mine) {
                // Placed during play or only present in the host's save.
                // The host still resolves every disarm, recovery and blast.
                mine = area.spawnMine(marker.trapType, position, nullptr, Faction::Hostile1, 0, 0, 0);
            }
            mine->showReplicaTrap(true, spawned);
        } catch (const resource::ResourceNotFoundException &error) {
            warn("Co-op: cannot display mine " + std::to_string(marker.id) + ": " + error.what());
            continue;
        }
        _ids.bind(marker.id, mine->id());
        _clientTraps.emplace(marker.id, ClientTrap {marker, mine->trapModel()});
    }
}

// On leaving the module the scene goes with it: the models are only dropped.
void CoopSession::clientClearTraps() {
    _clientTraps.clear();
}

void CoopSession::showNotice(NoticeKind kind, const std::string &text) {
    _lastNotice = text;
    _lastNoticeAt = std::chrono::steady_clock::now();
    if (kind == NoticeKind::Defeat) {
        // Party wipe: the host is choosing. The message stays until the
        // host's load arrives (clientEnterModule takes it down).
        _defeatShown = !text.empty();
        if (_defeatShown && showsPrompts()) {
            if (!_game._confirmPopup) {
                _game._confirmPopup = _game.tryLoadGUI<ConfirmPopup>();
            }
            if (_game._confirmPopup) {
                _game._confirmPopup->showChoices(text, {});
            }
        }
    }
    if (kind == NoticeKind::Pause) {
        if (!pairedMode()) {
            // Held while the pause lasts; cleared on resume.
            bark(text, text.empty() ? 0.0f : 1.0e6f);
        }
    } else if (!text.empty()) {
        bark(text, 4.0f);
    }
    if (!text.empty()) {
        _notices.push_back(text);
        while (_notices.size() > 16) {
            _notices.pop_front();
        }
        info("Co-op notice: " + text);
    }
}

void CoopSession::onMovieStarted(const std::string &name) {
    if (isHost()) {
        _hostMovieName = name.substr(0, kMaxStringBytes);
    }
}

void CoopSession::flushDestroyedObjects(Area &area) {
    area.doDestroyObjects();
}

void CoopSession::presentAreaForViewer(Area &area, float dt) {
    flushDestroyedObjects(area);
    // A creature the host destroyed alive leaves its body here as there
    // (Area::releaseDestroyedBody), and only this fades it. Not run, the
    // body stood where the creature was for the rest of the visit: the
    // Endar Spire's Carth on the bridge after end_door08's script destroyed
    // him (playtest 2026-12-06).
    area.updateReleasedPresentation(dt);
    area.updateRoomVisibility();
    area.updateObjectSelection();
    // The area's placed sounds play only from their own update, which a
    // client never runs: without this a guest heard the area's music and
    // ambient loop (AreaMusicPlayer) but none of its sound objects, such as
    // the bar music in the Hidden Bek base (playtest 2026-12-07, v0.2.17).
    area.updateSoundPlayback(dt);
}

void CoopSession::clientUpdateProjectiles(float dt) {
    if (_projectiles.empty()) {
        return;
    }
    _game._services.game.projectiles.update(dt, _game, _game._services);
    for (auto it = _projectiles.begin(); it != _projectiles.end();) {
        it->age += dt;
        it = it->age > it->maxAge ? _projectiles.erase(it) : std::next(it);
    }
}

void CoopSession::clientClearProjectiles() {
    if (!_projectiles.empty()) {
        _game._services.game.projectiles.clear();
        _projectiles.clear();
    }
}

std::vector<std::shared_ptr<Creature>> CoopSession::pairedRemoteTeam() const {
    std::vector<std::shared_ptr<Creature>> team;
    if (auto guest = pairedGuestMain()) {
        team.push_back(guest);
        for (const auto &member : _game.party().members()) {
            if (member.creature && member.creature->isRuntimeLive() && isPairedGuestCompanion(member.creature->id())) {
                team.push_back(member.creature);
            }
        }
    } else if (pairedMode() && isClient() && controlledHostId()) {
        // Use host roster numbers, never the guest's temporary NPC slots.
        for (const auto &entry : _world.party) {
            if (_slot.npc >= 0 && entry.npc == _slot.npc) {
                continue;
            }
            auto actor = std::dynamic_pointer_cast<Creature>(localObjectForHost(entry.id));
            if (actor && actor->isRuntimeLive() && entry.id != controlledHostId()) {
                team.push_back(actor);
            }
        }
    }
    return team;
}

void CoopSession::clientMirrorParty() {
    if (!isClient() || !_moduleLoaded) {
        return;
    }
    // The client's own party is presentation: its leader is the creature this
    // player controls, so the camera and HUD follow it.
    auto &party = _game.party();
    auto controlled = std::dynamic_pointer_cast<Creature>(localObjectForHost(controlledHostId()));
    auto watched = !controlled && !freeMode()
                       ? std::dynamic_pointer_cast<Creature>(localObjectForHost(_world.leader)) : nullptr;
    auto viewed = controlled ? controlled : watched;
    // Paired Mode: the guest's other character, the one it does not play now,
    // stays in this party beside the one it does, so the HUD shows its health
    // too. Left out, nothing on the guest's screen said its companion (or its
    // own character, while it played the companion) was being hurt
    // (playtest 2026-12-07, v0.2.17).
    auto other = controlled ? clientPairedOther() : nullptr;
    if (other == controlled) {
        other = nullptr;
    }
    try {
        std::vector<std::pair<int, std::shared_ptr<Creature>>> stale;
        for (const auto &member : party.members()) {
            if (member.npc != kNpcPlayer && (!viewed || member.creature != viewed) && (!other || member.creature != other)) {
                stale.emplace_back(member.npc, member.creature);
            }
        }
        if (!stale.empty()) {
            party.setPartyLeader(kNpcPlayer);
            for (const auto &[npc, creature] : stale) {
                party.removeMember(npc);
                if (creature && !party.isMember(*creature)) {
                    party.releaseRosterSlot(*creature);
                }
            }
        }
        const int npcCount = static_cast<int>(_game.isTSL() ? Party::kK2NpcCount : Party::kK1NpcCount);
        auto slotFree = [&party, npcCount](int slot) {
            return slot >= 0 && slot < npcCount && !party.isMember(slot) && !party.isFollower(slot);
        };
        auto freeNpc = [&](int preferred, const Creature &creature) {
            if (slotFree(preferred)) {
                return preferred;
            }
            if (auto existing = party.rosterIdentity(creature);
                existing && existing->kind == RosterKind::Npc && slotFree(existing->slot)) {
                return existing->slot;
            }
            for (int candidate = npcCount - 1; candidate >= 0; --candidate) {
                if (slotFree(candidate)) {
                    return candidate;
                }
            }
            return -1;
        };
        auto present = [&](int preferred, const std::shared_ptr<Creature> &creature) {
            if (!creature || party.isMember(*creature)) {
                return;
            }
            const int npc = freeNpc(preferred, *creature);
            if (npc < 0) {
                return;
            }
            if (auto existing = party.rosterIdentity(*creature);
                existing && (existing->kind != RosterKind::Npc || existing->slot != npc)) {
                party.releaseRosterSlot(*creature);
            }
            if (!party.isMemberAvailable(npc)) {
                party.addAvailableMember(npc, creature);
            }
            party.addMember(npc, creature);
        };
        auto leadCreature = [&party](const std::shared_ptr<Creature> &creature) {
            for (const auto &member : party.members()) {
                if (member.creature == creature) {
                    party.setPartyLeader(member.npc);
                    break;
                }
            }
        };
        if (watched) {
            // Presentation only: follow the host's current leader without
            // assigning that actor to this connection or enabling local input.
            for (const auto &entry : _world.party) {
                if (entry.id != _world.leader) continue;
                if (entry.npc == kNpcPlayer) {
                    party.setPartyLeader(kNpcPlayer);
                } else {
                    present(entry.npc, watched);
                    leadCreature(watched);
                }
                break;
            }
        }
        if (other && controlled && _slot.status == SlotStatus::Guest) {
            // The partner first: it keeps its own roster number, which the
            // guest's character would otherwise take.
            present(_slot.npc, other);
        }
        if (controlled && _slot.status == SlotStatus::Guest) {
            // A guest's own character is outside the host's party; in this presentation
            // party it takes a free roster number so it can lead.
            present(-1, controlled);
            leadCreature(controlled);
        } else if (controlled && _slot.npc >= 0) {
            present(_slot.npc, controlled);
            leadCreature(controlled);
            if (other) {
                // The guest's own character, while it plays its partner.
                present(-1, other);
            }
        }
    } catch (const std::exception &e) {
        warn(std::string("Co-op: could not mirror the party: ") + e.what());
    }
}

std::shared_ptr<Creature> CoopSession::clientPairedOther() const {
    if (!isClient() || !pairedMode()) {
        return nullptr;
    }
    if (_slot.status == SlotStatus::Guest) {
        // Playing its own character: the partner the slot names.
        if (_slot.npc < 0) {
            return nullptr;
        }
        for (const auto &entry : _world.party) {
            if (entry.npc == _slot.npc) {
                auto partner = std::dynamic_pointer_cast<Creature>(localObjectForHost(entry.id));
                return partner && partner->isRuntimeLive() ? partner : nullptr;
            }
        }
        return nullptr;
    }
    if (_slot.status != SlotStatus::Assigned || !_welcome.clientId) {
        return nullptr;
    }
    // Playing its partner: its own character, by the tag it always has (the
    // newest one, should an old one still be on its way out).
    const std::string tag = "coop_guest_" + std::to_string(_welcome.clientId);
    uint32_t found = 0;
    for (const auto &[id, replica] : _replicas) {
        if (replica.localId && replica.state.tag == tag && id > found && _game.getObjectById(replica.localId)) {
            found = id;
        }
    }
    auto own = found ? std::dynamic_pointer_cast<Creature>(localObjectForHost(found)) : nullptr;
    return own && own->isRuntimeLive() ? own : nullptr;
}

void CoopSession::present(float alpha) {
    if (!isClient()) {
        return;
    }
    _pendingFrameTicks = 0.0f;
    if (!_moduleLoaded) {
        return;
    }
    const bool drawing = _predictor.drawing();
    const bool smoothing = _predictor.smoothing();
    for (auto &[id, replica] : _replicas) {
        bool own = id == _ownId && id != 0;
        if (own && (drawing || smoothing || _predictShown)) {
            auto object = replica.localId ? _game.getObjectById(replica.localId) : nullptr;
            if (!object) {
                continue;
            }
            if (drawing) {
                // Keyboard steering (cooppredict.h): the step in progress,
                // one tick ahead of the last, plus a correction still fading.
                // The camera follows it (presentInterpolation).
                const auto pose = _predictor.drawn(alpha);
                CoopReplication::presentTransform(*object, Vec3 {pose.position.x, pose.position.y, pose.position.z}, pose.facing);
                _predictShown = true;
                _predictFramePosition = pose.position;
                _ownSmoothPresented = false;
                continue;
            }
            if (smoothing) {
                // Handed back to the host's states: the correction left fades out on them.
                const auto &from = replica.previousPosition;
                const auto &to = replica.state.position;
                const glm::vec3 offset = _predictor.offset(alpha);
                Vec3 position {from.x + (to.x - from.x) * alpha + offset.x, from.y + (to.y - from.y) * alpha + offset.y,
                               from.z + (to.z - from.z) * alpha + offset.z};
                float facing = replica.interpolate ? lerpAngle(replica.previousFacing, replica.state.facing, alpha) : replica.state.facing;
                CoopReplication::presentTransform(*object, position, facing);
                _predictShown = true;
                _predictFramePosition = glm::vec3(position.x, position.y, position.z);
                _ownSmoothPresented = false;
                continue;
            }
            // Handed back: drawn from the newest state again.
            _predictShown = false;
            if (!replica.interpolate && !(_ownSmooth.active && _ownSmooth.hostId == id)) {
                CoopReplication::restoreTransform(*object);
                continue;
            }
        }
        if (own && (_ownSmooth.active && _ownSmooth.hostId == id)) {
            auto object = replica.localId ? _game.getObjectById(replica.localId) : nullptr;
            if (!object) {
                continue;
            }
            Vec3 position {
                _ownSmooth.prevDrawn.x + (_ownSmooth.drawn.x - _ownSmooth.prevDrawn.x) * alpha,
                _ownSmooth.prevDrawn.y + (_ownSmooth.drawn.y - _ownSmooth.prevDrawn.y) * alpha,
                _ownSmooth.prevDrawn.z + (_ownSmooth.drawn.z - _ownSmooth.prevDrawn.z) * alpha
            };
            float facing = lerpAngle(_ownSmooth.prevFacing, _ownSmooth.facing, alpha);
            _ownSmooth.framePosition = glm::vec3(position.x, position.y, position.z);
            _ownSmoothPresented = true;
            CoopReplication::presentTransform(*object, position, facing);
            continue;
        }
        if (own && _ownSmoothPresented) {
            _ownSmoothPresented = false;
            if (!replica.interpolate) {
                if (auto object = replica.localId ? _game.getObjectById(replica.localId) : nullptr) {
                    CoopReplication::restoreTransform(*object);
                }
                continue;
            }
        }
        if (!replica.localId || !replica.interpolate) {
            continue;
        }
        auto object = _game.getObjectById(replica.localId);
        if (!object) {
            continue;
        }
        const auto &from = replica.previousPosition;
        const auto &to = replica.state.position;
        Vec3 position {from.x + (to.x - from.x) * alpha, from.y + (to.y - from.y) * alpha, from.z + (to.z - from.z) * alpha};
        float facing = lerpAngle(replica.previousFacing, replica.state.facing, alpha);
        CoopReplication::presentTransform(*object, position, facing);
    }
    presentTracks(alpha);
}

void CoopSession::clientUpdateOwnSmoother(float dtTicks) {
    auto clearSmooth = [&]() {
        if (_ownSmoothPresented && _ownSmooth.hostId) {
            if (auto prev = _replicas.find(_ownSmooth.hostId); prev != _replicas.end() && prev->second.localId) {
                if (auto object = _game.getObjectById(prev->second.localId)) {
                    CoopReplication::restoreTransform(*object);
                }
            }
            _ownSmoothPresented = false;
        }
        _ownSmooth.reset();
    };
    const uint32_t own = controlledHostId();
    if (!own || !_moduleLoaded || !_applied || _steering || _predictor.drawing() || _predictor.smoothing() ||
        _world.paused || _world.movie || dtTicks <= 0.0f) {
        clearSmooth();
        return;
    }
    auto it = _replicas.find(own);
    if (it == _replicas.end() || !it->second.localId ||
        it->second.state.type != static_cast<uint8_t>(ObjectType::Creature)) {
        clearSmooth();
        return;
    }
    const auto &replica = it->second;
    const uint32_t hostTick = std::max(_ownTick, _appliedTick);
    const glm::vec3 target(replica.state.position.x, replica.state.position.y, replica.state.position.z);
    const float targetFacing = replica.state.facing;
    if (!_ownSmooth.valid || _ownSmooth.hostId != own || hostTick < _ownSmooth.lastHostTick) {
        clearSmooth();
        _ownSmooth.valid = true;
        _ownSmooth.hostId = own;
        _ownSmooth.lastHostTick = hostTick;
        _ownSmooth.hostPos = target;
        _ownSmooth.prevDrawn = target;
        _ownSmooth.drawn = target;
        _ownSmooth.prevFacing = targetFacing;
        _ownSmooth.facing = targetFacing;
        return;
    }
    _ownSmooth.prevDrawn = _ownSmooth.drawn;
    _ownSmooth.prevFacing = _ownSmooth.facing;
    if (hostTick > _ownSmooth.lastHostTick) {
        const float span = static_cast<float>(hostTick - _ownSmooth.lastHostTick);
        const glm::vec3 step = target - _ownSmooth.hostPos;
        if (glm::length(step) > coopplayback::kTeleportMetresPerTick * span) {
            _ownSmooth.velocity = glm::vec3(0.0f);
            _ownSmooth.offset = glm::vec3(0.0f);
            _ownSmooth.prevDrawn = target;
            _ownSmooth.drawn = target;
            _ownSmooth.prevFacing = targetFacing;
            _ownSmooth.facing = targetFacing;
            _ownSmooth.active = false;
        } else {
            _ownSmooth.velocity = step / span;
            const glm::vec3 expected = _ownSmooth.prevDrawn + _ownSmooth.velocity * dtTicks;
            const glm::vec3 error = expected - target;
            if (glm::length(error) > coopplayback::kCorrectionSnapDistance) {
                _ownSmooth.offset = glm::vec3(0.0f);
            } else {
                const float decay = std::exp(-dtTicks / coopplayback::kCorrectionTicks);
                _ownSmooth.offset = error * decay;
                if (glm::length(_ownSmooth.offset) < 0.002f) {
                    _ownSmooth.offset = glm::vec3(0.0f);
                }
            }
            _ownSmooth.drawn = target + _ownSmooth.offset;
            _ownSmooth.facing = targetFacing;
            const glm::vec3 prevReplica(replica.previousPosition.x, replica.previousPosition.y, replica.previousPosition.z);
            _ownSmooth.active = _ownSmooth.offset != glm::vec3(0.0f) ||
                                glm::length(_ownSmooth.prevDrawn - prevReplica) >= 0.002f;
        }
        _ownSmooth.hostPos = target;
        _ownSmooth.lastHostTick = hostTick;
        _ownSmooth.missedTicks = 0;
    } else {
        ++_ownSmooth.missedTicks;
        if (_ownSmooth.missedTicks <= 2 && glm::length(_ownSmooth.velocity) > 0.005f) {
            const float carry = _ownSmooth.missedTicks == 1 ? 0.75f : 0.45f;
            _ownSmooth.drawn = _ownSmooth.prevDrawn + _ownSmooth.velocity * (carry * dtTicks);
            _ownSmooth.offset = _ownSmooth.drawn - target;
            _ownSmooth.active = true;
        } else if (_ownSmooth.offset != glm::vec3(0.0f)) {
            if (_ownSmooth.missedTicks > 2) {
                _ownSmooth.drawn = _ownSmooth.prevDrawn;
                _ownSmooth.active = true;
            } else {
                const float decay = std::exp(-dtTicks / coopplayback::kCorrectionTicks);
                _ownSmooth.offset *= decay;
                if (glm::length(_ownSmooth.offset) < 0.002f) {
                    _ownSmooth.offset = glm::vec3(0.0f);
                }
                _ownSmooth.drawn = target + _ownSmooth.offset;
                const glm::vec3 prevReplica(replica.previousPosition.x, replica.previousPosition.y, replica.previousPosition.z);
                _ownSmooth.active = _ownSmooth.offset != glm::vec3(0.0f) ||
                                    glm::length(_ownSmooth.prevDrawn - prevReplica) >= 0.002f;
            }
        } else {
            _ownSmooth.drawn = target;
            _ownSmooth.active = false;
        }
    }
}

void CoopSession::clientUpdateTracks(float dtTicks, bool clockSnapped) {
    if (!_applied) {
        return;
    }
    // The first state after the playhead: what is left in the buffer.
    const Recon *next = _buffer.empty() ? nullptr : _buffer.begin()->second.get();
    const double playhead = _clock.playhead();
    const uint32_t own = controlledHostId();
    for (auto &[id, replica] : _replicas) {
        const bool creature = replica.localId && replica.state.type == static_cast<uint8_t>(ObjectType::Creature);
        if (!creature || id == own || id == _ownId) {
            // This player's own creature shows the newest state at once
            // (clientApplyOwnState); anything else stands where its state says.
            replica.track.reset();
            replica.tracked = false;
            replica.trackMoving = false;
            if (replica.presented) {
                // No longer drawn from a track (this player took it over): its own transform again.
                replica.presented = false;
                if (auto object = _game.getObjectById(replica.localId)) {
                    CoopReplication::restoreTransform(*object);
                }
            }
            replica.shownPosition = replica.state.position;
            replica.shownFacing = replica.state.facing;
            continue;
        }
        coopplayback::Pose applied;
        applied.position = glm::vec3(replica.state.position.x, replica.state.position.y, replica.state.position.z);
        applied.facing = replica.state.facing;
        coopplayback::Pose ahead;
        const coopplayback::Pose *nextPose = nullptr;
        if (next) {
            if (auto it = next->entities.find(id); it != next->entities.end() && it->second) {
                ahead.position = glm::vec3(it->second->position.x, it->second->position.y, it->second->position.z);
                ahead.facing = it->second->facing;
                nextPose = &ahead;
            }
        }
        const bool known = replica.track.valid();
        replica.track.advance(playhead, _appliedTick, applied, next ? next->tick : 0, nextPose, dtTicks, clockSnapped);
        if (known && replica.track.jumped()) {
            ++_trackJumps;
        }
        const auto &from = replica.track.previous();
        const auto &to = replica.track.shown();
        replica.previousPosition = Vec3 {from.position.x, from.position.y, from.position.z};
        replica.previousFacing = from.facing;
        replica.shownPosition = Vec3 {to.position.x, to.position.y, to.position.z};
        replica.shownFacing = to.facing;
        replica.tracked = true;
        replica.trackMoving = replica.track.moving();
        // Drawn by presentTracks alone.
        replica.interpolate = false;
    }
}

void CoopSession::presentTracks(float alpha) {
    _presentAlpha = std::clamp(alpha, 0.0f, 1.0f);
    const uint32_t own = controlledHostId();
    for (auto &[id, replica] : _replicas) {
        if (!replica.localId || !replica.tracked) {
            continue;
        }
        if (id == own || id == _ownId) {
            // Taken over since the last tick: drawn as this player's own
            // (present, above), and off its track at the next tick.
            continue;
        }
        auto object = _game.getObjectById(replica.localId);
        if (!object) {
            continue;
        }
        // Between the host's states, or carried on past the newest: not
        // where the object itself stands (the last state applied).
        const bool apart = replica.shownPosition != replica.state.position || replica.shownFacing != replica.state.facing;
        if (replica.trackMoving || apart) {
            const auto pose = replica.track.at(alpha);
            replica.framePosition = pose.position;
            replica.presented = true;
            CoopReplication::presentTransform(*object, Vec3 {pose.position.x, pose.position.y, pose.position.z}, pose.facing);
        } else if (replica.presented) {
            // Come to rest where the object stands: its own transform again.
            replica.presented = false;
            CoopReplication::restoreTransform(*object);
        }
    }
}

std::optional<glm::vec3> CoopSession::presentedPosition(const Object &object) const {
    if (!isClient() || !_moduleLoaded) {
        return std::nullopt;
    }
    auto host = _ids.host(object.id());
    if (!host) {
        return std::nullopt;
    }
    if (*host == _ownId && _predictShown && (_predictor.drawing() || _predictor.smoothing())) {
        // This player's own creature, steered: drawn by the prediction
        // (present), never from a track.
        return _predictFramePosition;
    }
    if (*host == _ownId && _ownSmoothPresented && _ownSmooth.active && _ownSmooth.hostId == _ownId) {
        return _ownSmooth.framePosition;
    }
    auto replica = _replicas.find(*host);
    if (replica == _replicas.end() || !replica->second.tracked || !replica->second.presented) {
        return std::nullopt;
    }
    return replica->second.framePosition;
}

bool CoopSession::isOtherPlayersCharacter(const Object &object) const {
    if (!isClient() || object.type() != ObjectType::Creature) {
        return false;
    }
    auto host = _ids.host(object.id());
    if (host && *host == controlledHostId()) {
        return false; // this player's own
    }
    if (_game.party().getLeader().get() == &object) {
        return false; // the creature this player controls, or watches
    }
    // A player's character is the creature the host names a player over
    // (EntityLook::playerName): the host's own, which the presentation party
    // keeps, and every guest's. This player's own is left above.
    if (host) {
        auto replica = _replicas.find(*host);
        if (replica != _replicas.end() && !replica->second.state.look.playerName.empty()) {
            return true;
        }
    }
    // The host's player may carry no name over it (a dedicated host has none):
    // the party's player character is still another's. Any other member of the
    // party is nobody's character — the guest's own companion stands in the
    // presentation party too (#302) — and a click on it is the host's to
    // answer. Before, every non-leader party member was another's.
    auto player = _game.party().player();
    return player && player.get() == &object;
}

bool CoopSession::interceptClick(const std::shared_ptr<Object> &object, bool sound) {
    if (!isClient()) {
        return false;
    }
    _inputTaken = false;
    if (!object) {
        return true;
    }
    if (isOtherPlayersCharacter(*object)) {
        // Playtest v0.2.17: a guest's clicks at loot and foes beside the
        // host's character went to that character as "use_object", which the
        // host can only refuse (not_supported, 17 times in one session).
        // Nothing is sent for another player's character.
        return true;
    }
    auto hostId = _ids.host(object->id());
    clientResolveControlled();
    uint32_t controlled = controlledHostId();
    if (hostId && !controlled) {
        // Row 13: a click with nothing to send it for says so.
        showNotice(NoticeKind::Info, coopNoControlNotice(0, false));
        ++_inputDropped;
        _inputDroppedWhy = "no_slot";
    }
    if (!hostId || !controlled) {
        return true;
    }
    Command command;
    command.actor = controlled;
    command.target = *hostId;
    switch (object->type()) {
    case ObjectType::Creature: {
        auto creature = std::static_pointer_cast<Creature>(object);
        auto actor = std::dynamic_pointer_cast<Creature>(localObjectForHost(controlled));
        bool hostile = actor && !creature->isDead() && _game._services.game.reputes.getIsEnemy(*actor, *creature);
        command.type = hostile ? CommandType::Attack : CommandType::UseObject;
        break;
    }
    case ObjectType::Trigger:
        // As on the host, clicking selects a mine. Only the explicit
        // Demolitions menu choice should move the actor into its reach.
        if (std::static_pointer_cast<Trigger>(object)->isTrap()) {
            return true;
        }
        command.type = CommandType::UseObject;
        break;
    case ObjectType::Door:
        command.type = CommandType::OpenDoor;
        break;
    default:
        command.type = CommandType::UseObject;
        break;
    }
    submitCommand(command);
    if (sound) {
        // The click is heard in its own frame, as the host's own is; what it
        // does is seen when the host's state shows it. An attack sounds as
        // the host's default action on a foe does; a dropped click as a
        // refused menu entry.
        auto &sounds = _game._services.game.guiSounds;
        sounds.play(!_inputTaken ? sounds.getActionUnavailable()
                                 : command.type == CommandType::Attack ? sounds.getActionAccepted() : sounds.getOnClick());
    }
    return true;
}

uint32_t CoopSession::submitCommand(Command command, std::optional<QueueEntry> shownAs) {
    _inputTaken = false;
    if (!isClient()) {
        return 0;
    }
    if (_clientState != ClientState::Joined || !_hostConnection) {
        if (_clientState == ClientState::Reconnecting) {
            // The link is down and nothing can be sent: say so, once in a while.
            ++_inputDropped;
            _inputDroppedWhy = "reconnecting";
            clientCommandNotice("Not connected to the host: that was not sent");
        }
        return 0;
    }
    command.generation = _module.generation;
    if (!command.actor) {
        command.actor = controlledHostId();
    }
    // A press already on its way is not sent twice, and orders stay under
    // the rate the host allows (coopcommandfeedback.h). Everything else goes
    // out now, in the frame it was given: the transport sends without delay.
    _commandFeedback.setEpoch(_module.generation, static_cast<uint32_t>(_reconnects));
    auto admission = _commandFeedback.admit(command);
    if (admission.verdict == CoopCommandFeedback::Verdict::Coalesced) {
        _inputTaken = true;
        return admission.seq;
    }
    if (admission.verdict == CoopCommandFeedback::Verdict::Throttled) {
        ++_inputDropped;
        _inputDroppedWhy = "throttled";
        clientCommandNotice(coopRejectionNotice(CommandReject::RateLimited));
        return 0;
    }
    command.seq = _nextSeq++;
    _commandFeedback.sent(command, shownAs);
    if (!_transport || !_transport->send(_hostConnection, encode(command), SendMode::Reliable)) {
        // The send buffer is full (a stalled link): the command is not
        // queued behind it to arrive seconds late.
        _commandFeedback.unsent(command.seq);
        ++_inputDropped;
        _inputDroppedWhy = "send_refused";
        clientCommandNotice("The connection to the host is backed up: that was not sent");
        return 0;
    }
    _inputTaken = true;
    return command.seq;
}

void CoopSession::clientCommandNotice(const std::string &text) {
    if (_commandFeedback.noticeDue(text)) {
        showNotice(NoticeKind::Refusal, text);
    }
}

void CoopSession::clientCommandFrame(float frameSeconds) {
    if (!isClient()) {
        return;
    }
    _commandFeedback.setEpoch(_module.generation, static_cast<uint32_t>(_reconnects));
    _commandFeedback.update(frameSeconds, _appliedTick);
    if (_clientState != ClientState::Joined) {
        // The link dropped: the host answers nothing that was on its way, so
        // nothing stays pending through the reconnect or shows stale after
        // it. The reconnect prompt says what is wrong.
        _commandFeedback.reset();
        return;
    }
    if (_commandFeedback.takeSlow()) {
        clientCommandNotice("Waiting for the host to answer...");
    }
    if (int lost = _commandFeedback.takeLost(); lost > 0) {
        warn("Co-op: " + std::to_string(lost) + " command(s) went unanswered and were given up");
        clientCommandNotice("The host did not answer: give that order again");
    }
}

const CommandResult *CoopSession::commandResult(uint32_t seq) const {
    for (auto it = _results.rbegin(); it != _results.rend(); ++it) {
        if (it->seq == seq) {
            return &*it;
        }
    }
    return nullptr;
}

std::shared_ptr<Object> CoopSession::localObjectForHost(uint32_t hostId) const {
    if (!hostId) {
        return nullptr;
    }
    auto local = _ids.local(hostId);
    return local ? _game.getObjectById(*local) : nullptr;
}

uint32_t CoopSession::resolveHostId(const std::string &idOrTag) const {
    if (idOrTag.empty()) {
        return 0;
    }
    bool numeric = std::all_of(idOrTag.begin(), idOrTag.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
    if (numeric) {
        uint32_t id = static_cast<uint32_t>(std::stoul(idOrTag));
        return _replicas.count(id) || std::any_of(_world.traps.begin(), _world.traps.end(),
            [id](const TrapMarker &mine) { return mine.id == id; }) ? id : 0;
    }
    for (const auto &marker : _world.traps) {
        if (auto mine = localObjectForHost(marker.id); mine && boost::iequals(mine->tag(), idOrTag)) {
            return marker.id;
        }
    }
    for (const auto &[id, replica] : _replicas) {
        if (boost::iequals(replica.state.tag, idOrTag)) {
            return id;
        }
    }
    return 0;
}

// Harness

json::object CoopSession::statusJson(bool includeRoute) const {
    json::object root;
    root["role"] = coopRoleName(_config.role);
    root["mode"] = _config.mode;
    root["transport"] = _transport ? _transport->describe() : std::string("none");
    root["build"] = _config.build;
    root["k1"] = describeFingerprint(_config.k1);
    root["k2"] = describeFingerprint(_config.k2);
    root["tick"] = _game.tickCount();
    root["partyDefeated"] = partyDefeated();
    // Once per journal sample, compare the authored gate run with the
    // position and animation actually received on the guest.
    if (_game.module() && _game.module()->area() && _game.module()->area()->name() == "m04aa") {
        json::object gate;
        if (_game.isConversationActive() && _game._conversation) {
            gate["entry"] = _game._conversation->currentEntryIndex();
        }
        for (const char *tag : {"outcastman046", "hendarsfate"}) {
            auto actor = std::dynamic_pointer_cast<Creature>(_game.module()->area()->getObjectByTag(tag));
            if (!actor) continue;
            json::object state;
            const auto &p = actor->position();
            state["position"] = json::array{p.x, p.y, p.z};
            state["visible"] = actor->visible();
            state["queued"] = actor->hasOrdinaryActionsPending();
            state["commandable"] = actor->isCommandable();
            state["nodeEnabled"] = actor->sceneNode() && actor->sceneNode()->isEnabled();
            state["moving"] = static_cast<int>(actor->movementType());
            state["hp"] = actor->currentHitPoints();
            state["combat"] = actor->isInCombat();
            if (isHost()) {
                state["plot"] = actor->plotFlag();
            } else if (auto id = _ids.host(actor->id())) {
                auto it = _replicas.find(*id);
                if (it != _replicas.end()) {
                    const auto &s = it->second.state;
                    state["hostPosition"] = json::array{s.position.x, s.position.y, s.position.z};
                    state["hostAnim"] = s.anim;
                }
            }
            gate[tag] = std::move(state);
        }
        root["undercityGate"] = std::move(gate);
    }
    if (_transport) {
        auto online = _transport->onlineStatus();
        if (online.online) {
            json::object code;
            code["state"] = online.state;
            code["code"] = online.code;
            code["display"] = online.code.empty() ? std::string() : displayJoinCode(online.code);
            code["error"] = online.error;
            code["detail"] = online.detail;
            code["service"] = online.service;
            root["online"] = std::move(code);
        }
        auto stats = _transport->stats();
        json::object transport;
        transport["bytesSent"] = stats.bytesSent;
        transport["bytesReceived"] = stats.bytesReceived;
        transport["messagesSent"] = stats.messagesSent;
        transport["messagesReceived"] = stats.messagesReceived;
        root["traffic"] = std::move(transport);
    }
    if (isHost()) {
        root["generation"] = _generation;
        auto module = _game.module();
        root["module"] = module ? json::value(module->name()) : json::value(nullptr);
        root["loadKeys"] = _hostKeys.size();
        json::array clients;
        for (const auto &[connection, client] : _clients) {
            json::object entry;
            entry["id"] = client.clientId;
            entry["name"] = client.name;
            entry["address"] = client.address;
            entry["welcomed"] = client.welcomed;
            json::object slot;
            auto effective = hostEffectiveSlot(client);
            slot["status"] = client.slotRequested ? slotStatusName(effective.status) : "not_requested";
            slot["npc"] = effective.npc;
            slot["id"] = effective.creatureId;
            slot["tag"] = effective.tag;
            entry["slot"] = std::move(slot);
            entry["generation"] = client.moduleGeneration;
            entry["loadedGeneration"] = client.loadedGeneration;
            entry["commandsAccepted"] = client.commandsAccepted;
            entry["commandsRejected"] = client.commandsRejected;
            json::object rejects;
            for (const auto &[reason, count] : client.rejectCounts) {
                rejects[commandRejectName(static_cast<CommandReject>(reason))] = count;
            }
            entry["rejects"] = std::move(rejects);
            entry["violations"] = client.violations;
            entry["snapshots"] = client.snapshotsSent;
            entry["snapshotBytes"] = client.snapshotBytes;
            entry["avgSnapshotBytes"] = client.snapshotsSent ? static_cast<double>(client.snapshotBytes) / client.snapshotsSent : 0.0;
            entry["maxSnapshotBytes"] = client.maxSnapshotBytes;
            entry["fullSnapshotBytes"] = client.fullSnapshotBytes;
            entry["history"] = client.history.size();
            entry["ackedTick"] = client.ackedTick;
            entry["acks"] = client.acks;
            entry["resends"] = client.resends;
            entry["keyframes"] = client.keyframes;
            {
                json::object queue;
                queue["pendingBytes"] = client.pendingBytes;
                queue["pendingSnapshotBytes"] = _transport ? _transport->pendingUnreliableBytes(connection) : 0;
                queue["maxPendingBytes"] = client.maxPendingBytes;
                queue["refused"] = client.sendsRefused;
                queue["snapshotsHeld"] = client.snapshotsHeld;
                json::object byType;
                for (const auto &[type, tally] : client.sentByType) {
                    auto known = net::peekType(std::vector<uint8_t> {type});
                    json::object row;
                    row["bytes"] = tally.bytes;
                    row["messages"] = tally.messages;
                    byType[known ? net::messageTypeName(*known) : std::to_string(type).c_str()] = std::move(row);
                }
                queue["sentByType"] = std::move(byType);
                entry["sendQueue"] = std::move(queue);
            }
            {
                // How this guest's snapshots fit the packet and how soon after
                // the tick they leave (the next playtest reads these).
                json::object pacing;
                pacing["budgetBytes"] = _config.snapshotBudgetBytes;
                pacing["deferMetres"] = _config.snapshotMaxDeferMetres;
                pacing["packetBytes"] = net::kUnfragmentedMessageBytes; // a message this size or under is one packet
                pacing["lastSnapshotBytes"] = client.lastSnapshotBytes;
                pacing["deltaSnapshots"] = client.deltaSnapshots;
                pacing["avgDeltaBytes"] = client.deltaSnapshots ? static_cast<double>(client.deltaSnapshotBytes) / client.deltaSnapshots : 0.0;
                pacing["maxDeltaBytes"] = client.maxDeltaSnapshotBytes;
                pacing["avgPacketsPerSnapshot"] = client.snapshotsSent ? static_cast<double>(client.snapshotPackets) / client.snapshotsSent : 0.0;
                pacing["maxPacketsPerSnapshot"] = client.maxSnapshotPackets;
                pacing["multiPacketSnapshots"] = client.multiPacketSnapshots;
                pacing["overBudgetSnapshots"] = client.overBudgetSnapshots;
                pacing["movesDeferred"] = client.movesDeferred;
                pacing["movesForced"] = client.movesForced;
                pacing["movesWaiting"] = client.deferredSince.size();
                pacing["maxDeferTicks"] = client.maxDeferTicks;
                pacing["simToSendMsLast"] = client.simToSendMsLast;
                pacing["simToSendMsAvg"] = client.snapshotsSent ? client.simToSendMsTotal / client.snapshotsSent : 0.0;
                pacing["simToSendMsMax"] = client.simToSendMsMax;
                pacing["buildMsAvg"] = client.snapshotsSent ? client.buildMsTotal / client.snapshotsSent : 0.0;
                pacing["buildMsMax"] = client.buildMsMax;
                entry["pacing"] = std::move(pacing);
            }
            // One real-time status query for both the ping and the link.
            if (_transport) {
                auto link = _transport->linkQuality(connection);
                entry["pingMs"] = link.pingMs;
                entry["link"] = linkJson(link);
            } else {
                entry["pingMs"] = -1;
            }
            static const char *kApproval[] {"none", "pending", "accepted", "declined"};
            entry["approval"] = kApproval[static_cast<int>(client.approval)];
            entry["trusted"] = client.trusted;
            entry["guestReceived"] = client.guestReceived; // Free Mode: its character reached the host (the request follows)
            entry["stage"] = coopGuestStageName(hostGuestStage(client)); // where the join stands (issue #168)
            if (includeRoute && _transport) {
                auto route = _transport->routeDescription(connection);
                if (!route.empty()) {
                    entry["route"] = route.substr(0, 1500);
                }
            }
            entry["viewing"] = client.viewing;
            // What the player drives now: a companion, a stand-in or a guest (row 14).
            uint32_t drives = hostControlledId(client);
            entry["spectator"] = !freeMode() && !drives;
            entry["creature"] = drives;
            entry["controlled"] = isPlayerControlled(drives);
            {
                json::object steer;
                steer["received"] = client.steersReceived;
                steer["dropped"] = client.steersDropped;
                steer["ticks"] = client.steerTicks;
                steer["turned"] = client.steerTurned;
                steer["stayed"] = client.steerStayed;
                steer["unstuck"] = client.steerUnstuck;
                steer["moving"] = client.steer.moving;
                steer["stale"] = client.steersStale;
                steer["rateLimited"] = client.steersRateLimited;
                steer["foreign"] = client.steersForeign;
                steer["early"] = client.steersEarly;
                // Protocol 28: steps taken back for a late input, ticks of catching up, and what the client hears.
                steer["rewound"] = client.steerRewound;
                steer["catchUps"] = client.steerCatchUps;
                steer["rewindsKept"] = client.steerRewindsKept;
                steer["rewindsRefused"] = client.steerRewindsRefused;
                steer["skipped"] = client.steerSkipped;
                steer["pending"] = static_cast<uint64_t>(client.steerTimeline.pending());
                {
                    const auto own = hostOwnSteerAck(client);
                    steer["ackTick"] = own.tick;
                    steer["ackState"] = cooppredict::ackStateName(static_cast<cooppredict::AckState>(own.state));
                }
                json::object refused;
                for (const auto &[why, count] : client.steerRefused) {
                    refused[why] = count;
                }
                steer["refused"] = std::move(refused);
                entry["steer"] = std::move(steer);
            }
            {
                json::array handed;
                for (uint32_t id : client.handedOver) {
                    handed.push_back(id);
                }
                entry["handedOver"] = std::move(handed);
            }
            if (client.guestReceived) {
                json::object guest;
                auto record = _guests.find(client.name);
                guest["id"] = client.guestId;
                guest["store"] = client.storeOpen;
                guest["bench"] = client.benchOpen;
                if (record != _guests.end()) {
                    guest["name"] = record->second.name;
                    guest["xp"] = record->second.xp;
                    guest["credits"] = record->second.credits;
                    guest["components"] = record->second.components;
                    guest["chemicals"] = record->second.chemicals;
                    guest["items"] = record->second.items.size();
                }
                if (auto creature = client.guestId ? _game.getObjectById<Creature>(client.guestId) : nullptr) {
                    guest["position"] = json::array {creature->position().x, creature->position().y, creature->position().z};
                    guest["hp"] = creature->currentHitPoints();
                    guest["maxHp"] = creature->maxHitPoints();
                    guest["baseHp"] = creature->hitPoints();
                    guest["con"] = creature->attributes().getAbilityScore(Ability::Constitution);
                    guest["level"] = creature->attributes().getAggregateLevel();
                    guest["inParty"] = _game.party().isMember(*creature);
                    guest["puppet"] = creature->isPuppet();
                    // Items carrying upgrades (template@bits), from the bag and the equipment.
                    json::array upgraded;
                    auto addUpgraded = [&upgraded](const std::shared_ptr<Item> &item) {
                        if (item && item->recordedUpgrades()) {
                            upgraded.push_back(json::value(item->blueprintResRef() + "@" + std::to_string(item->recordedUpgrades())));
                        }
                    };
                    for (const auto &item : creature->items()) {
                        addUpgraded(item);
                    }
                    for (const auto &[slot, item] : creature->equipment()) {
                        addUpgraded(item);
                    }
                    guest["upgraded"] = std::move(upgraded);
                    guest["carried"] = creature->items().size();
                }
                entry["guest"] = std::move(guest);
            }
            {
                // Which character this player plays, and why.
                json::object cast;
                if (client.slot.status == SlotStatus::Assigned) {
                    cast["kind"] = "companion";
                    cast["name"] = client.slot.tag;
                    cast["reason"] = "a companion of the party nobody else controls";
                } else if (usesGuestCharacters()) {
                    cast["kind"] = "guest";
                    cast["reason"] = "the guest's own character";
                } else {
                    cast["kind"] = "none";
                    cast["reason"] = "no companion is free: the player spectates";
                }
                entry["cast"] = std::move(cast);
            }
            clients.push_back(std::move(entry));
        }
        root["clients"] = std::move(clients);
        {
            // How the host's frames drive its ticks, and what a tick's
            // snapshots cost it. A frame of two ticks or more sends one
            // snapshot, of the newest; "superseded" counts the others.
            json::object pacing;
            json::object frames;
            frames["0"] = _frameTicks[0];
            frames["1"] = _frameTicks[1];
            frames["2"] = _frameTicks[2];
            frames["3+"] = _frameTicks[3];
            pacing["ticksPerFrame"] = std::move(frames);
            pacing["maxTicksPerFrame"] = _maxFrameTicks;
            pacing["snapshotsSuperseded"] = _snapshotsSuperseded;
            pacing["captures"] = _captures;
            pacing["captureMsAvg"] = _captures ? _captureMsTotal / static_cast<double>(_captures) : 0.0;
            pacing["captureMsMax"] = _captureMsMax;
            root["pacing"] = std::move(pacing);
        }
        root["askToJoin"] = _config.askToJoin;
        root["joinPromptsLost"] = _joinQueue.lost();
        root["joinPrompt"] = _joinQueue.prompted();
        json::array joinQueue;
        for (uint32_t id : _joinQueue.clients()) {
            joinQueue.push_back(id);
        }
        root["joinQueue"] = std::move(joinQueue);
        root["guestRecords"] = _guests.size();
        // Characters of players who are away that still stand in the world for a rejoin.
        root["guestsWaiting"] = static_cast<int64_t>(std::count_if(_parkedGuests.begin(), _parkedGuests.end(), [](const auto &entry) {
            return entry.second.creatureId != 0;
        }));
        root["guestReplacementsIgnored"] = _guestReplacementsIgnored; // #175
        if (pairedMode()) {
            // What paired guests' separate bags and wallets put into the party's pool.
            root["pairedPooledItems"] = _pairedBagItemsPooled;
            root["pairedPooledCredits"] = _pairedCreditsPooled;
            root["pairedRepoolsRefused"] = _pairedRepoolsRefused; // #209: stale files not pooled again
            root["pairedPooledFiles"] = _pooledGuestFiles.size();
        }
        root["rejoinTokens"] = _rejoinTokens.size();
        json::object reservations;
        for (const auto &[name, tag] : _reservations) {
            reservations[name] = tag;
        }
        root["reservations"] = std::move(reservations);
        json::object controlled;
        for (const auto &[connection, client] : _clients) {
            auto effective = hostEffectiveSlot(client);
            if (isPlayerControlled(effective.creatureId)) {
                controlled[effective.tag] = client.name;
            }
        }
        root["controlled"] = std::move(controlled);
        root["players"] = hostPlayerCount();
        root["barksSent"] = _barksSent;
        {
            json::object chat;
            chat["relayed"] = _chatsRelayed;
            chat["refused"] = _chatsRefused;
            chat["pings"] = _pingsRelayed;
            json::array muted;
            for (const auto &name : _chatPolicy.muted()) {
                muted.push_back(json::value(name));
            }
            chat["muted"] = std::move(muted);
            root["chat"] = std::move(chat);
        }
        root["partyGold"] = _game.party().gold();
        root["pcSpeaker"] = _pcSpeaker;
        if (freeMode()) {
            json::array list;
            for (const auto &entry : guestList()) {
                list.push_back(json::object {{"name", entry.name}, {"hp", entry.hp}, {"maxHp", entry.maxHp}, {"level", entry.level},
                                             {"present", entry.present}});
            }
            root["guestList"] = std::move(list);
        }
        {
            json::object standIns;
            auto module = _game.module();
            standIns["pause"] = _standInPause;
            standIns["sceneJumps"] = _guestSceneJumps;
            standIns["pulledAlong"] = _guestsPulledAlong;
            standIns["returned"] = _guestsReturned;
            standIns["settled"] = _guestsSettled;
            standIns["heldConversation"] = _heldConversation.active ? boost::json::value(_heldConversation.resRef) : boost::json::value(nullptr);
            standIns["conversationsHeld"] = _conversationsHeld;
            standIns["openingsAllLoaded"] = _openingsAllLoaded;
            // Locks on the host's clicks or input that nothing owned any more (Game::updateDialogLocks).
            standIns["dialogLockReleases"] = _game.dialogLockReleases();
            standIns["sharedScene"] = hostSharedScene();
            standIns["rule"] = module ? coopStandInRuleName(coopStandInRule(module->name())) : "play";
            standIns["soloMode"] = _game.party().isSoloMode();
            standIns["partySize"] = _game.party().getSize();
            standIns["count"] = _standInSource.size();
            root["standIns"] = std::move(standIns);
        }
        json::object scale;
        scale["hp"] = _scale.hp;
        scale["damage"] = _scale.damage;
        scale["scaledCreatures"] = _scaled.size();
        root["enemyScale"] = std::move(scale);
        json::object options;
        options["hostOnlyTransitions"] = _config.hostOnlyTransitions;
        options["hostOnlyScenes"] = _config.hostOnlyScenes;
        options["noPause"] = _config.noPause;
        options["pauseCooldown"] = _config.pauseCooldown;
        options["enemyScaling"] = _config.enemyScaling;
        root["options"] = std::move(options);
        root["paused"] = _game.isPaused();
        root["pausedBy"] = _game.isPaused() ? _pausedBy : std::string();
        {
            auto message = _ready.message(hostNow());
            json::object ready;
            ready["id"] = message.id;
            ready["active"] = _ready.active();
            ready["state"] = static_cast<int>(message.state);
            ready["destination"] = message.destination;
            ready["initiator"] = message.initiator;
            ready["secondsLeft"] = message.secondsLeft;
            json::array players;
            for (const auto &player : message.players) {
                players.push_back(json::object {{"name", player.name}, {"answer", static_cast<int>(player.answer)}, {"busy", player.busy}});
            }
            ready["players"] = std::move(players);
            root["readyCheck"] = std::move(ready);
        }
    } else {
        static const char *kStates[] {"connecting", "handshaking", "joined", "rejected", "disconnected", "reconnecting"};
        root["state"] = kStates[static_cast<int>(_clientState)];
        static const char *kProgress[] {"connecting", "waiting", "joined", "reconnecting", "failed"};
        root["progress"] = kProgress[static_cast<int>(joinProgress())];
        if (joinProgress() == JoinProgress::Failed) {
            root["failure"] = failureMessage();
        }
        root["reconnects"] = _reconnects;
        root["reconnecting"] = _reconnecting;
        if (_clientState == ClientState::Rejected) {
            json::object reject;
            reject["reason"] = rejectReasonName(_reject.reason);
            reject["detail"] = _reject.detail;
            root["reject"] = std::move(reject);
        }
        if (!_disconnectReason.empty()) {
            root["disconnect"] = _disconnectReason;
        }
        root["clientId"] = _welcome.clientId;
        root["lobby"] = clientInLobby();
        if (_joinAnswer) {
            root["joinAnswer"] = *_joinAnswer == JoinAnswer::Accepted ? "accepted" : "asked";
        }
        root["standInSpawns"] = _standInSpawns;
        root["steering"] = _steering;
        root["steerCommands"] = _steerCommands;
        root["inputDropped"] = _inputDropped;
        root["inputDroppedWhy"] = _inputDroppedWhy;
        root["lastNotice"] = _lastNotice;
        {
            uint32_t newest = _recon.empty() ? _appliedTick : _recon.rbegin()->first;
            uint32_t shown = _ownId ? std::max(_ownTick, _appliedTick) : _appliedTick;
            root["ownLag"] = newest >= shown ? newest - shown : 0u;
            root["ownApplied"] = _ownEarly;
            // Client-side prediction (cooppredict.h): on or why not, and the
            // last whole second's reconciles.
            const auto &second = _predictSecond;
            json::object prediction;
            prediction["on"] = _predictor.active();
            prediction["why"] = _predictor.why();
            prediction["whyChanges"] = _predictWhyChangesSecond;
            prediction["unacked"] = static_cast<uint64_t>(_predictor.unacknowledged());
            prediction["reconciles"] = second.reconciles;
            prediction["kept"] = second.kept;
            prediction["corrections"] = second.corrections;
            prediction["correctionMax"] = std::round(second.correctionMax * 1000.0) / 1000.0;
            prediction["correctionMean"] =
                second.corrections ? std::round(second.correctionSum / static_cast<double>(second.corrections) * 1000.0) / 1000.0 : 0.0;
            prediction["snaps"] = second.snaps;
            prediction["replayed"] = second.replayed;
            prediction["waited"] = second.waited;
            prediction["blocked"] = second.blocked;
            prediction["starts"] = second.starts;
            prediction["ends"] = second.ends;
            const auto &all = _predictor.stats();
            prediction["total"] = json::object {{"corrections", all.corrections}, {"snaps", all.snaps}, {"replayed", all.replayed},
                                                {"blocked", all.blocked}, {"max", std::round(all.correctionMax * 1000.0) / 1000.0}};
            root["prediction"] = std::move(prediction);
            // Kept for the summary tools: the correction still shown, metres.
            root["predicted"] = glm::length(_predictor.offset(1.0f));
        }
        if (freeMode()) {
            json::object guest;
            guest["sent"] = _guestSent;
            guest["name"] = _guest.name;
            guest["xp"] = _guest.xp;
            guest["credits"] = _guest.credits;
            int level = 0;
            for (const auto &entry : _guest.classes) {
                level += entry.level;
            }
            guest["level"] = level;
            guest["items"] = _guest.items.size();
            guest["saves"] = _guestSaves;
            guest["file"] = guestPath().string();
            root["guest"] = std::move(guest);
            json::object offer;
            offer["kind"] = static_cast<int>(_offer.kind);
            offer["target"] = _offer.target;
            offer["name"] = _offer.name;
            offer["pazaak"] = _guestPazaak;
            offer["terminal"] = _clientTerminal;
            offer["terminalRead"] = _terminalRead;
            root["offer"] = std::move(offer);
        }
        {
            // Stores: Free Mode (a guest's own wallet) and Story Mode (the
            // shared party pool, "host-only trading" permitting) both open
            // through the same StoreView.
            json::object store;
            store["id"] = _storeView.store;
            store["open"] = _storeView.open;
            store["credits"] = _storeView.credits;
            json::array stock;
            for (const auto &entry : _storeView.stock) {
                if (stock.size() < 40) {
                    stock.push_back(json::value(entry.resref + "@" + std::to_string(entry.price)));
                }
            }
            store["stock"] = std::move(stock);
            store["sellable"] = _storeView.sellable.size();
            root["store"] = std::move(store);
        }
        {
            // Workbenches and labs: the same view for Free and Story Mode guests.
            json::object bench;
            bench["id"] = _benchView.bench;
            bench["open"] = _benchView.open;
            bench["kind"] = _benchView.kind == BenchKind::Lab ? "lab" : "workbench";
            bench["components"] = _benchView.components;
            bench["chemicals"] = _benchView.chemicals;
            bench["items"] = _benchView.items.size();
            bench["parts"] = _benchView.parts.size();
            bench["breakdown"] = _benchView.breakdown.size();
            bench["recipes"] = _benchView.recipes.size();
            root["bench"] = std::move(bench);
        }
        if (freeMode()) {
            json::array list;
            for (const auto &entry : guestList()) {
                list.push_back(json::object {{"name", entry.name}, {"hp", entry.hp}, {"maxHp", entry.maxHp}, {"level", entry.level},
                                             {"present", entry.present}});
            }
            root["guestList"] = std::move(list);
        }
        {
            json::object inventory;
            inventory["items"] = _invHost.size();
            inventory["updates"] = _inventoryUpdates;
            inventory["credits"] = _inventoryCredits;
            json::array usable;
            if (auto player = _game.party().player()) {
                for (const auto &item : player->items()) {
                    if (item && _invLocal.count(item->id()) && item->activateSpell() && usable.size() < 32) {
                        usable.push_back(json::value(item->blueprintResRef() + "x" + std::to_string(item->stackSize())));
                    }
                }
            }
            inventory["usable"] = std::move(usable);
            root["inventory"] = std::move(inventory);
            json::object sheet;
            sheet["valid"] = _sheetValid;
            sheet["updates"] = _sheetUpdates;
            if (_sheetValid) {
                sheet["creature"] = _sheet.creature;
                sheet["xp"] = _sheet.xp;
                sheet["levelUp"] = _sheet.levelUp;
                int level = 0;
                for (const auto &entry : _sheet.classes) {
                    level += entry.level;
                }
                sheet["level"] = level;
                sheet["feats"] = _sheet.feats.size();
                sheet["spells"] = _sheet.spells.size();
                json::object equipment;
                for (const auto &entry : _sheet.equipment) {
                    equipment[std::to_string(entry.slot)] = entry.resref;
                }
                sheet["equipment"] = std::move(equipment);
            }
            root["sheet"] = std::move(sheet);
            json::object barks;
            barks["received"] = _barksReceived;
            barks["last"] = _lastBark;
            root["barks"] = std::move(barks);
        }
        json::object slot;
        slot["status"] = slotStatusName(_slot.status);
        slot["npc"] = _slot.npc;
        slot["id"] = _slot.creatureId;
        slot["tag"] = _slot.tag;
        {
            // The host's combat queue for this character, as the HUD shows it.
            json::array queue;
            if (auto replica = _replicas.find(_slot.creatureId); replica != _replicas.end()) {
                for (const auto &entry : replica->second.state.queue) {
                    queue.push_back(json::value(std::to_string(entry.kind) + ":" + std::to_string(entry.param)));
                }
                slot["inCombat"] = (replica->second.state.flags & kFlagInCombat) != 0;
                slot["autoCombat"] = (replica->second.state.flags & kFlagAutoCombat) != 0;
            }
            slot["queue"] = std::move(queue);
        }
        root["slot"] = std::move(slot);
        root["module"] = _module.module;
        root["generation"] = _module.generation;
        root["loaded"] = _moduleLoaded;
        root["appliedTick"] = _appliedTick;
        root["reputationTables"] = _reputationTablesApplied;
        root["journals"] = _journalsApplied;
        root["journalQuests"] = _game.journal().quests().size();
        root["messageLines"] = _messageLinesApplied;
        root["queued"] = _buffer.size();
        root["playTick"] = _playTick;
        // The playback clock (coopplayback.h). delayTicks and jitter keep
        // their names for the summary tools: the delay aimed for, in whole
        // ticks, and the lateness it covers, in ticks.
        root["delayTicks"] = static_cast<int>(std::ceil(_clock.delay() - 0.001f));
        root["jitter"] = _clock.lateness();
        root["delay"] = std::round(_clock.delay() * 100.0f) / 100.0f;
        root["playhead"] = std::round(_clock.playhead() * 100.0) / 100.0;
        root["playRate"] = std::round(_clock.rate() * 1000.0f) / 1000.0f;
        root["hostRate"] = std::round(_clock.hostRate() * 1000.0) / 1000.0;
        root["playSnaps"] = _clock.snaps();
        root["linkStalls"] = _clock.stalls();
        root["starving"] = _clock.starving();
        root["starvedTicks"] = std::round(_clock.starvedTicks() * 10.0) / 10.0;
        {
            int64_t extrapolated = 0;
            int64_t correcting = 0;
            for (const auto &[id, replica] : _replicas) {
                if (replica.tracked) {
                    extrapolated += replica.track.extrapolated() ? 1 : 0;
                    correcting += replica.track.correction() > 0.0f ? 1 : 0;
                }
            }
            root["extrapolated"] = extrapolated;
            root["correcting"] = correcting;
        }
        root["trackJumps"] = _trackJumps;
        root["animShifts"] = _animShifts;
        root["baseMissing"] = _baseMissing;
        root["bases"] = _recon.size();
        root["hostBaseTick"] = _hostBaseTick;
        root["acksSent"] = _acksSent;
        root["eventsQueued"] = _eventQueue.size();
        if (_transport) {
            if (includeRoute) {
                auto route = _transport->routeDescription(_hostConnection);
                if (!route.empty() && _hostConnection) {
                    root["route"] = route.substr(0, 1500);
                }
            }
            // One real-time status query for both the ping and the link.
            if (_hostConnection) {
                auto link = _transport->linkQuality(_hostConnection);
                root["pingMs"] = link.pingMs;
                root["link"] = linkJson(link);
            } else {
                root["pingMs"] = -1;
            }
            root["receiveGaps"] = _hostGap.gaps();
            root["longestReceiveGapMs"] = static_cast<int64_t>(_hostGap.longestSeconds() * 1000.0);
            root["silentMs"] = static_cast<int64_t>(_hostGap.silentFor(steadySeconds()) * 1000.0);
        }
        root["snapshotsApplied"] = _snapshotsApplied;
        root["snapshotsDropped"] = _snapshotsDropped;
        root["lateAnimations"] = _lateAnimations;
        // The guest's local party can omit the host's companion. Sample the
        // host roster and the controlled actor so a slide can be diagnosed
        // from a normal join log without tracing every creature every tick.
        json::array gaits;
        const auto own = controlledHostId();
        auto addGait = [&](uint32_t id) {
            auto it = _replicas.find(id);
            if (it == _replicas.end()) {
                return;
            }
            const auto &replica = it->second;
            auto actor = _game.getObjectById<Creature>(replica.localId);
            if (!actor) {
                return;
            }
            std::string local;
            float time = 0.0f;
            CoopReplication::playingAnimation(*actor, local, time);
            gaits.push_back(json::object {{"tag", replica.state.tag}, {"own", id == own},
                                          {"host", replica.state.anim}, {"rate", replica.state.animSpeed},
                                          {"local", local}, {"time", time}, {"pace", replica.clipPace},
                                          {"speed", replica.gaitSpeed}, {"override", replica.gaitShown}});
        };
        if (own) {
            addGait(own);
        }
        for (const auto &entry : _world.party) {
            if (entry.id != own) {
                addGait(entry.id);
            }
        }
        root["gaits"] = std::move(gaits);
        root["bytesReceived"] = _bytesReceived;
        root["replicas"] = _replicas.size();
        root["bound"] = _ids.size();
        root["boundByKey"] = _idsBoundByKey;
        root["idsEqual"] = _idsEqual;
        root["spawned"] = _unmatchedSpawns;
        root["unmatched"] = _spawnFailures;
        root["violations"] = _hostMessageViolations;
        root["scriptsSuppressed"] = _game.scriptRunner().isSuppressed();
        root["paused"] = _world.paused;
        root["pausedBy"] = _world.pausedBy;
        root["screen"] = static_cast<int>(_game._screen);
        root["conversationReplica"] = _game._conversation && _game._conversation->isReplica() ? json::value(_replicaDialog) : json::value(nullptr);
        if (_game._conversation && _game._conversation->isReplica()) {
            root["conversationEntry"] = _game._conversation->currentEntryIndex();
        }
        root["movie"] = static_cast<bool>(_game._movie);
        if (_game._movie) {
            // Whether the movie's pictures come, and whether they are black (issue #167).
            auto stats = _game._movie->stats();
            root["movieName"] = _world.movieName;
            root["movieTime"] = stats.time;
            root["moviePictures"] = stats.pictures;
            root["movieLitPictures"] = stats.litPictures;
            root["movieFinished"] = _game._movie->isFinished();
        }
        root["viewing"] = _clientViewing;
        if (_clientViewing) {
            json::array items;
            if (auto local = localObjectForHost(_clientViewing)) {
                for (const auto &item : local->items()) {
                    items.push_back(json::object {{"local", item->id()}, {"host", hostItemId(item->id())}, {"tag", item->tag()},
                                                  {"stack", item->stackSize()}});
                }
            }
            root["containerItems"] = std::move(items);
        }
        {
            json::object ready;
            ready["id"] = _clientReady.id;
            ready["state"] = static_cast<int>(_clientReady.state);
            ready["destination"] = _clientReady.destination;
            ready["initiator"] = _clientReady.initiator;
            ready["secondsLeft"] = _clientReady.secondsLeft;
            ready["answered"] = _clientReadyAnswered;
            root["readyCheck"] = std::move(ready);
        }
        json::array notices;
        for (const auto &notice : _notices) {
            notices.push_back(json::value(notice));
        }
        root["notices"] = std::move(notices);
        if (auto leader = _game.party().getLeader()) {
            root["localLeader"] = leader->tag();
        }
        if (!_results.empty()) {
            const auto &last = _results.back();
            json::object result;
            result["seq"] = last.seq;
            result["accepted"] = last.accepted;
            result["reason"] = commandRejectName(last.reason);
            result["hostTick"] = last.hostTick;
            root["lastResult"] = std::move(result);
        }
        // Commands on their way: how long the host takes to answer, and what was not sent.
        json::object commands;
        commands["unanswered"] = _commandFeedback.unanswered();
        commands["pendingQueue"] = _commandFeedback.pendingEntries();
        commands["oldestWaitMs"] = static_cast<int>(_commandFeedback.oldestWait() * 1000.0f);
        commands["lastAnswerMs"] = static_cast<int>(_commandFeedback.lastAnswerSeconds() * 1000.0f);
        commands["coalesced"] = _commandFeedback.coalesced();
        commands["throttled"] = _commandFeedback.throttled();
        commands["lost"] = _commandFeedback.lost();
        root["commands"] = std::move(commands);
    }
    return root;
}

json::object CoopSession::dumpJson() const {
    json::object root;
    root["role"] = coopRoleName(_config.role);
    if (!isClient()) {
        return root;
    }
    root["tick"] = _appliedTick;
    root["generation"] = _loadedGeneration;
    root["controlled"] = controlledHostId();
    root["spectator"] = !freeMode() && !controlledHostId();
    json::array objects;
    for (const auto &[id, replica] : _replicas) {
        const auto &s = replica.state;
        json::object entry;
        entry["id"] = id;
        entry["local"] = replica.localId;
        entry["type"] = s.type;
        entry["tag"] = s.tag;
        if (!s.key.empty()) {
            entry["key"] = s.key;
        }
        entry["pos"] = vec3Json(s.position);
        entry["facing"] = s.facing;
        if (!s.anim.empty()) {
            entry["anim"] = s.anim;
        }
        entry["hp"] = s.hp;
        entry["maxhp"] = s.maxHp;
        entry["dead"] = s.dead;
        if (s.type == static_cast<uint8_t>(ObjectType::Door) || s.type == static_cast<uint8_t>(ObjectType::Placeable)) {
            entry["open"] = s.open;
            entry["locked"] = s.locked;
        }
        if (s.attackTarget) {
            entry["attackTarget"] = s.attackTarget;
        }
        if (!s.rightWeapon.empty()) {
            entry["weapon"] = s.rightWeapon;
        }
        if (!s.armor.empty()) {
            entry["armor"] = s.armor;
        }
        if (!s.headgear.empty()) {
            entry["headgear"] = s.headgear;
        }
        if (s.lit) {
            entry["lit"] = s.lit;
        }
        if (s.type == static_cast<uint8_t>(ObjectType::Creature)) {
            entry["goodEvil"] = s.goodEvil;
        }
        if (replica.spawned) {
            entry["spawned"] = true;
        }
        // Where the client's own copy stands: must equal the host state.
        if (auto object = localObjectForHost(id)) {
            entry["localPos"] = json::array {object->position().x, object->position().y, object->position().z};
            if (auto creature = std::dynamic_pointer_cast<Creature>(object)) {
                entry["localHp"] = creature->currentHitPoints();
                entry["localDead"] = creature->isDead();
                auto equipped = [&](int slot) {
                    auto item = creature->getEquippedItem(slot);
                    return item ? item->blueprintResRef() : std::string();
                };
                entry["localArmor"] = equipped(InventorySlots::body);
                entry["localWeapon"] = equipped(InventorySlots::rightWeapon);
                entry["localAppearance"] = creature->appearance();
                entry["localGoodEvil"] = creature->goodEvil();
                entry["localHeadTexture"] = creature->headAlignmentTexture();
                entry["localLit"] = (creature->isHandLightsaberLit(InventorySlots::rightWeapon) ? 1 : 0) |
                                    (creature->isHandLightsaberLit(InventorySlots::leftWeapon) ? 2 : 0);
                entry["localLiesDead"] = creature->liesDead();
                std::string clip;
                float clipTime = 0.0f;
                if (CoopReplication::playingAnimation(*creature, clip, clipTime)) {
                    entry["localAnim"] = clip;
                    entry["localAnimTime"] = clipTime;
                }
                // The client's hostility view: what colours the target and
                // turns a click into an attack (interceptClick), against the
                // creature this player controls and the local party leader.
                entry["localFaction"] = static_cast<int>(creature->reputationFaction());
                auto actor = std::dynamic_pointer_cast<Creature>(localObjectForHost(controlledHostId()));
                if (actor && actor != creature) {
                    bool hostile = !creature->isDead() && _game._services.game.reputes.getIsEnemy(*actor, *creature);
                    entry["hostile"] = hostile;
                    entry["click"] = hostile ? "attack" : "use";
                }
                auto leader = _game.party().getLeader();
                if (auto module = _game.module(); module && leader && creature != leader) {
                    entry["hostileToLeader"] = module->isHostileToPartyLeader(*creature);
                }
            }
            if (auto door = std::dynamic_pointer_cast<Door>(object)) {
                entry["localOpen"] = door->isOpen();
            }
        } else {
            entry["unbound"] = true;
        }
        objects.push_back(std::move(entry));
    }
    root["objects"] = std::move(objects);
    json::object world;
    world["screen"] = _world.screen;
    world["fade"] = _world.fadeOpacity;
    world["movie"] = _world.movie;
    world["camera"] = _world.cameraType;
    json::array party;
    for (const auto &entry : _world.party) {
        party.push_back(json::object {{"npc", entry.npc}, {"id", entry.id}});
    }
    world["party"] = std::move(party);
    world["leader"] = _world.leader;
    const auto &conversation = _world.conversation;
    if (conversation.active) {
        json::object dialog;
        dialog["dialog"] = conversation.dialog;
        dialog["entry"] = conversation.entry;
        dialog["owner"] = conversation.owner;
        dialog["speaker"] = conversation.speaker;
        json::array replies;
        for (auto reply : conversation.replies) {
            replies.push_back(reply);
        }
        dialog["replies"] = std::move(replies);
        dialog["entryEnded"] = conversation.entryEnded;
        if (conversation.placeableCamera >= 0) {
            dialog["placeableCamera"] = conversation.placeableCamera;
        }
        world["conversation"] = std::move(dialog);
    } else {
        world["conversation"] = nullptr;
    }
    root["world"] = std::move(world);
    return root;
}

} // namespace game

} // namespace reone
