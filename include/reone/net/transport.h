/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace reone {

namespace net {

using ConnectionId = uint32_t;

enum class TransportEventType {
    Connected,
    Disconnected,
    Message
};

struct TransportEvent {
    TransportEventType type {TransportEventType::Message};
    ConnectionId connection {0};
    std::vector<uint8_t> data;
    std::string reason;
    size_t oversizedBytes {0}; // a message refused for its size before it was copied (data stays empty)
};

/**
 * What one poll may take off the network (review R3). Whatever is left
 * stays queued in the network library for the next poll, so a peer that
 * sends faster than the host drains cannot hold the frame.
 */
struct ReceiveBudget {
    size_t maxMessages {512};
    size_t maxBytes {1024 * 1024};
    size_t maxMessageBytes {1024 * 1024}; // the largest message that is copied rather than refused
};

/** A message as the network library holds it, before anything is copied. */
struct InboundMessage {
    ConnectionId connection {0};
    const uint8_t *data {nullptr};
    size_t size {0};
};

struct DrainStats {
    size_t messages {0};
    size_t bytes {0};
    bool budgetSpent {false}; // stopped on the budget: more may be waiting
};

/**
 * Take one poll's worth of messages. receive(max, batch) moves at most max
 * messages off the network into batch; handle(message) deals with each and
 * returns the bytes it copied (0 for a refused one); release() follows each
 * batch. A batch is never larger than the bytes left in the budget divided by
 * maxMessageBytes, so the byte budget holds without taking a message back
 * (only a budget smaller than one message is exceeded, by that message).
 */
template <class Receive, class Handle, class Release>
DrainStats drainInbound(const ReceiveBudget &budget, Receive &&receive, Handle &&handle, Release &&release) {
    constexpr size_t kBatch = 64;
    DrainStats stats;
    std::vector<InboundMessage> batch;
    size_t largest = std::max<size_t>(1, budget.maxMessageBytes);
    while (stats.messages < budget.maxMessages && stats.bytes < budget.maxBytes) {
        size_t want = std::min({kBatch, budget.maxMessages - stats.messages, (budget.maxBytes - stats.bytes) / largest});
        if (want == 0) {
            if (stats.messages > 0) {
                break; // the next message might not fit the bytes left
            }
            want = 1; // a budget below one message still takes one
        }
        batch.clear();
        receive(static_cast<int>(want), batch);
        for (const auto &message : batch) {
            stats.bytes += handle(message);
            ++stats.messages;
        }
        release();
        if (batch.size() < want) {
            return stats; // the queue is empty
        }
    }
    stats.budgetSpent = true;
    return stats;
}

enum class SendMode {
    Reliable,  // ordered, retransmitted
    Unreliable // may drop; for state that the next message supersedes
};

// What the socket transport is set to (gnstransport.cpp), for whoever sizes
// messages to it. The numbers follow GameNetworkingSockets 1.6.1.

/**
 * The largest UDP payload the transport sends. The library's default is 1300,
 * an IP packet of 1328 bytes (IPv4) or 1348 (IPv6): over a tunnel whose MTU
 * is 1280 (Tailscale, WireGuard, the IPv6 minimum) each full packet went out
 * as two IP fragments, and losing either lost the packet. 1200 + 8 (UDP) + 40
 * (IPv6) = 1248 leaves room for a relay's own framing as well.
 */
constexpr int kTransportPacketBytes = 1200;
/**
 * A message of at most this many bytes always travels in one packet: the
 * packet size less the library's framing (52), the AES-GCM tag (16) and what
 * it reserves for its own headers and acks (100). (Its MTU_DataSize option
 * reports 100 under the packet size, which leaves the first two out.)
 */
constexpr size_t kUnfragmentedMessageBytes = kTransportPacketBytes - 52 - 16 - 100;
/** What one packet carries of a message split over several (the plaintext payload less a segment header). */
constexpr size_t kMessageSegmentBytes = kTransportPacketBytes - 52 - 16 - 16;
/**
 * An unreliable message over this size is sent reliably by the library (15
 * segments); the receiver gives up on one of more than 20. Each segment is a
 * packet, and losing one loses the message: at 2% packet loss a message of 10
 * packets is lost one time in five.
 */
constexpr size_t kMaxUnreliableMessageBytes = 15 * 1100;

/** How many packets a message of this size takes on the socket transport (two where one is not certain). */
inline size_t packetsForMessage(size_t bytes) {
    return bytes <= kUnfragmentedMessageBytes ? 1 : std::max<size_t>(2, (bytes + kMessageSegmentBytes - 1) / kMessageSegmentBytes);
}

/**
 * The join-code side of a transport (eval/spec/coop_online.md): the host's
 * current code, or where a client is in resolving one. Empty for direct
 * ip:port sessions.
 */
struct OnlineStatus {
    bool online {false};
    // host: registering, hosted, expired, offline (the service link dropped; retrying)
    // client: resolving, connecting, connected, failed
    std::string state;
    std::string code;   // host: the current code (canonical, no dash)
    std::string error;  // bad_code, host_full, rate_limited, version, unreachable, server_full, ...
    std::string detail;
    std::string service; // host:port of the join-code service
};

/** What a join-code session needs besides the code. */
struct OnlineConfig {
    std::string service;     // --coop-server, "host[:port]"
    bool relayOnly {false};  // ICE: share and use relay candidates only (TURN-forced tests)
};

/**
 * Simulated network trouble for tests (GameNetworkingSockets fake lag and
 * loss on everything this process sends). All zero: off.
 */
struct NetworkSimulation {
    int lagMs {0};
    float lossPercent {0.0f};
    int jitterMs {0};
};

/** Applies to every GameNetworkingSockets transport in this process, now and later. */
void setNetworkSimulation(const NetworkSimulation &simulation);

struct TransportStats {
    uint64_t bytesSent {0};
    uint64_t bytesReceived {0};
    uint64_t messagesSent {0};
    uint64_t messagesReceived {0};
    uint64_t sendsRefused {0}; // sends the transport would not queue (its send buffer was full)
    int pingMs {-1};
};

/**
 * One connection's link as the transport sees it now, for diagnostics: it
 * tells a link that loses packets (quality under 1) from one that delays
 * them (ping up, quality whole), and a sender held by its own rate cap
 * (queue time, pending bytes) from a quiet one. valid is false where the
 * transport cannot say (loopback, a closed connection).
 */
struct LinkQuality {
    bool valid {false};
    int pingMs {-1};
    float qualityLocal {-1.0f};  // fraction of packets delivered to us, 0..1
    float qualityRemote {-1.0f}; // fraction of ours the peer reports delivered
    float inPacketsPerSec {0.0f};
    float outPacketsPerSec {0.0f};
    float inBytesPerSec {0.0f};
    float outBytesPerSec {0.0f};
    int sendRateBytesPerSec {0}; // the send rate the transport allows itself
    int pendingReliable {0};
    int pendingUnreliable {0};
    int sentUnackedReliable {0};
    int64_t queueTimeUsec {0}; // how long a message sent now would wait to go
    // The two lanes the socket transport sends on (gnstransport.cpp): what
    // waits in each, and how long a message queued now would. Unreliable
    // snapshots get an 80% weighted share so they do not stall behind a large
    // reliable burst, while reliable messages keep a 20% floor so they never
    // starve behind continuous snapshots.
    bool lanes {false};
    int64_t unreliableQueueUsec {0};
    int64_t reliableQueueUsec {0};
    int packetBytes {0};       // the largest UDP payload it sends
    int unfragmentedBytes {0}; // the largest message that goes in one packet
};

/**
 * Notices when nothing comes from a peer for a while: fed the transport's
 * running receive totals once a frame, it reports each silence of at least
 * thresholdSeconds when it ends, with what then arrived at once (a silence
 * ended by a frame of our own as long is ours, and is not reported). A link that
 * holds packets and releases them in a batch shows as a long silence ended
 * by many messages; a peer that stopped sending, by few.
 */
class ReceiveGapTracker {
public:
    struct Gap {
        double seconds {0.0};
        uint64_t messages {0}; // arrived in the poll that ended the silence
        uint64_t bytes {0};
    };

    explicit ReceiveGapTracker(double thresholdSeconds = 1.0) :
        _threshold(thresholdSeconds) {
    }

    std::optional<Gap> update(double now, uint64_t messagesReceived, uint64_t bytesReceived) {
        // A frame of our own that took the threshold (a module load, a
        // hitch) is no silence of the peer's: what queued meanwhile arrives
        // together, and the next silence counts from here.
        bool ownStall = _started && now - _lastCall >= _threshold;
        _lastCall = now;
        if (!_started || messagesReceived < _messages || bytesReceived < _bytes) {
            // First call, or a new transport (a reconnect) restarted the totals.
            _started = true;
            _lastArrival = now;
            _messages = messagesReceived;
            _bytes = bytesReceived;
            return std::nullopt;
        }
        if (messagesReceived == _messages) {
            if (ownStall) {
                _lastArrival = now; // the silence so far was ours
            }
            return std::nullopt;
        }
        std::optional<Gap> gap;
        double silent = now - _lastArrival;
        if (silent >= _threshold && !ownStall) {
            gap = Gap {silent, messagesReceived - _messages, bytesReceived - _bytes};
            ++_gaps;
            _longest = std::max(_longest, silent);
        }
        _lastArrival = now;
        _messages = messagesReceived;
        _bytes = bytesReceived;
        return gap;
    }

    void reset() { *this = ReceiveGapTracker(_threshold); }

    /** Seconds since anything arrived (0 before the first update). */
    double silentFor(double now) const { return _started ? now - _lastArrival : 0.0; }
    uint64_t gaps() const { return _gaps; }
    double longestSeconds() const { return _longest; }

private:
    double _threshold;
    bool _started {false};
    double _lastArrival {0.0};
    double _lastCall {0.0};
    uint64_t _messages {0};
    uint64_t _bytes {0};
    uint64_t _gaps {0};
    double _longest {0.0};
};

/**
 * Message transport under the co-op session.
 *
 * A host transport listens and reports each client as a connection; a client
 * transport has exactly one connection, to the host. poll() is called once a
 * frame and never blocks.
 */
class ITransport {
public:
    virtual ~ITransport() = default;

    virtual bool isHost() const = 0;
    virtual void poll(std::vector<TransportEvent> &events) = 0;
    virtual bool send(ConnectionId connection, const std::vector<uint8_t> &data, SendMode mode) = 0;
    virtual void close(ConnectionId connection, const std::string &reason) = 0;
    virtual TransportStats stats() const = 0;
    virtual int pingMs(ConnectionId connection) const { return -1; }
    /**
     * Bytes queued to this connection and not yet put on the wire (reliable
     * and unreliable). The send rate is capped, so this is how far the
     * sender is ahead of the link: a sender of superseded state (snapshots)
     * holds back while it is high.
     */
    virtual size_t pendingBytes(ConnectionId connection) const { return 0; }
    /**
     * The unreliable part of pendingBytes. Unreliable messages ride their own
     * weighted lane (4:1 over reliable, or their own queue on loopback) so a
     * large reliable burst does not block snapshots; this is what a snapshot
     * sent now waits behind.
     */
    virtual size_t pendingUnreliableBytes(ConnectionId connection) const { return pendingBytes(connection); }
    /**
     * Reliable bytes queued to this connection or sent and not yet
     * acknowledged by the peer. Used to avoid stacking full reliable
     * snapshots while an earlier one is still in flight.
     */
    virtual size_t pendingReliableBytes(ConnectionId connection) const {
        size_t total = pendingBytes(connection);
        size_t unreliable = pendingUnreliableBytes(connection);
        return total > unreliable ? total - unreliable : 0;
    }
    virtual LinkQuality linkQuality(ConnectionId connection) const { return LinkQuality(); }
    virtual std::string describe() const = 0;

    // Join codes (online transports only)

    virtual OnlineStatus onlineStatus() const { return OnlineStatus(); }
    /** Host: a new code; the old one stops working at once. */
    virtual void reissueCode() {}
    /** Host: a full session refuses joins at the service, before any connection. */
    virtual void setJoinLocked(bool locked) {}
    /** How a connection is carried (direct, relayed), for diagnostics. */
    virtual std::string routeDescription(ConnectionId connection) const { return std::string(); }
    /**
     * Client of a multi-route invite: which routes are being tried, which one
     * connected, or that none answered (issue #49). Empty otherwise.
     */
    virtual std::string connectionRoutes() const { return std::string(); }
};

/** True when the engine was built with GameNetworkingSockets. */
bool socketTransportAvailable();

/**
 * Listen for co-op clients on every interface at this UDP port.
 * Returns null and sets error when the transport is unavailable or the port
 * cannot be bound. maxClients bounds accepted connections.
 */
std::unique_ptr<ITransport> createHostTransport(uint16_t port, int maxClients, std::string &error);

/**
 * Host a join-code session: register with the service for a code and accept
 * P2P connections signalled through it (ICE, with a TURN relay fallback).
 * A port above 0 also listens for direct ip:port joins.
 */
std::unique_ptr<ITransport> createOnlineHostTransport(uint16_t port, int maxClients, const OnlineConfig &online,
                                                      std::string &error);

/**
 * Resolve a "host:port", "ipv4:port", or "[ipv6]:port" endpoint into a
 * numeric "ip:port" or "[ipv6]:port" string suitable for direct socket
 * connection. Numeric IPv4/IPv6 endpoints with a valid port (1..65535) pass
 * through unchanged without any DNS lookup. Returns std::nullopt if the
 * endpoint is malformed or DNS resolution fails.
 */
std::optional<std::string> resolveEndpointAddress(std::string_view endpoint);

/** Connect to a host at "ip:port" or "host:port". */
std::unique_ptr<ITransport> createClientTransport(const std::string &address, std::string &error);

/**
 * Join by code: resolve it at the service, then connect P2P. Failures to
 * resolve (bad code, host full, service unreachable) arrive as a
 * Disconnected event whose reason starts with "service:".
 */
std::unique_ptr<ITransport> createCodeClientTransport(const std::string &code, const OnlineConfig &online,
                                                      std::string &error);

/**
 * What a test does to a loopback link, each way on its own. Set and cleared
 * while the pair is in use.
 *
 * Stalled: what is sent that way waits in the link (it left the sender, so
 * it is no backlog of the sender's) and arrives together, in order, on the
 * first poll after the stall is cleared. Nothing is lost, only late.
 *
 * Lossy: unreliable messages sent that way are lost. Reliable ones still
 * arrive, as a real link sends them again until they do.
 */
struct LoopbackFaults {
    bool stallToHost {false};
    bool stallToClient {false};
    bool loseToHost {false};
    bool loseToClient {false};
    // A link with a send rate, as the socket transport has: each poll of the
    // receiver takes at most this many bytes that way (0: all of it), the
    // unreliable messages first and then the reliable ones, each kind in the
    // order sent. What is left counts as the sender's pending bytes.
    size_t bytesPerPollToHost {0};
    size_t bytesPerPollToClient {0};
};

/**
 * Two in-memory transports wired to each other: first is the host, second a
 * client. Messages are delivered on the receiver's next poll, in order. For
 * tests, and for a same-process co-op harness. With faults, the link does
 * what they say at the time of each send and poll.
 */
std::pair<std::unique_ptr<ITransport>, std::unique_ptr<ITransport>> createLoopbackPair(std::shared_ptr<const LoopbackFaults> faults = nullptr);

} // namespace net

} // namespace reone
