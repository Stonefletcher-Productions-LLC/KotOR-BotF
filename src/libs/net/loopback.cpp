/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/transport.h"

namespace reone {

namespace net {

namespace {

/** A message or link event on its way, in the order sent. */
struct LoopbackQueued {
    TransportEvent event;
    bool unreliable {false};
};

struct LoopbackLink {
    std::deque<LoopbackQueued> toHost;
    std::deque<LoopbackQueued> toClient;
    bool open {true};
    std::shared_ptr<const LoopbackFaults> faults;
};

constexpr ConnectionId kLoopbackConnection = 1;

class LoopbackTransport : public ITransport {
public:
    LoopbackTransport(std::shared_ptr<LoopbackLink> link, bool host) :
        _link(std::move(link)),
        _host(host) {
        TransportEvent connected;
        connected.type = TransportEventType::Connected;
        connected.connection = kLoopbackConnection;
        inbox().push_back({connected, false});
    }

    ~LoopbackTransport() override {
        if (_link->open) {
            _link->open = false;
            TransportEvent gone;
            gone.type = TransportEventType::Disconnected;
            gone.connection = kLoopbackConnection;
            gone.reason = "peer destroyed";
            outbox().push_back({gone, false});
        }
    }

    bool isHost() const override { return _host; }

    void poll(std::vector<TransportEvent> &events) override {
        if (inboundStalled()) {
            return; // held by the link: all of it arrives once the stall clears
        }
        auto &in = inbox();
        size_t budget = inboundBytesPerPoll();
        size_t taken = 0;
        auto take = [&](LoopbackQueued &queued) {
            auto &event = queued.event;
            if (event.type == TransportEventType::Message) {
                _stats.bytesReceived += event.data.size();
                ++_stats.messagesReceived;
                taken += event.data.size();
            }
            events.push_back(std::move(event));
        };
        if (budget == 0) {
            // No rate: all of it, in the order sent.
            for (auto &queued : in) {
                take(queued);
            }
            in.clear();
            return;
        }
        // A link with a send rate, as the socket transport's two lanes carry
        // it (gnstransport.cpp): the unreliable messages first, then the
        // reliable ones, each kind in the order sent. A message goes whole:
        // the first unreliable one of a poll always goes, and a reliable one
        // goes while any of the budget is left, so a large one still arrives.
        std::deque<LoopbackQueued> left;
        bool unreliableWaits = false;
        for (auto &queued : in) {
            if (!queued.unreliable) {
                left.push_back(std::move(queued));
            } else if (!unreliableWaits && (taken == 0 || taken + queued.event.data.size() <= budget)) {
                take(queued);
            } else {
                unreliableWaits = true;
                left.push_back(std::move(queued));
            }
        }
        in.swap(left);
        left.clear();
        bool reliableWaits = unreliableWaits;
        for (auto &queued : in) {
            if (!queued.unreliable && !reliableWaits && (queued.event.type != TransportEventType::Message || taken < budget)) {
                take(queued);
            } else {
                reliableWaits = reliableWaits || !queued.unreliable;
                left.push_back(std::move(queued));
            }
        }
        in.swap(left);
    }

    bool send(ConnectionId connection, const std::vector<uint8_t> &data, SendMode mode) override {
        if (!_link->open || connection != kLoopbackConnection) {
            return false;
        }
        if (mode == SendMode::Unreliable && outboundLossy()) {
            // Sent, and lost on the way: the sender cannot tell.
            _stats.bytesSent += data.size();
            ++_stats.messagesSent;
            return true;
        }
        TransportEvent event;
        event.type = TransportEventType::Message;
        event.connection = kLoopbackConnection;
        event.data = data;
        outbox().push_back({std::move(event), mode == SendMode::Unreliable});
        _stats.bytesSent += data.size();
        ++_stats.messagesSent;
        return true;
    }

    void close(ConnectionId connection, const std::string &reason) override {
        if (!_link->open || connection != kLoopbackConnection) {
            return;
        }
        _link->open = false;
        TransportEvent gone;
        gone.type = TransportEventType::Disconnected;
        gone.connection = kLoopbackConnection;
        gone.reason = reason;
        outbox().push_back({gone, false});
        TransportEvent self = gone;
        inbox().push_back({self, false});
    }

    TransportStats stats() const override { return _stats; }

    std::string describe() const override { return _host ? "loopback host" : "loopback client"; }

    // What the peer has not taken yet stands for what a socket has not sent yet.
    size_t pendingBytes(ConnectionId connection) const override {
        if (connection != kLoopbackConnection || outboundStalled()) {
            return 0; // what a stalled link holds has left this end
        }
        size_t total = 0;
        for (const auto &queued : outbox()) {
            total += queued.event.data.size();
        }
        return total;
    }

    size_t pendingUnreliableBytes(ConnectionId connection) const override {
        if (connection != kLoopbackConnection || outboundStalled()) {
            return 0;
        }
        size_t total = 0;
        for (const auto &queued : outbox()) {
            if (queued.unreliable) {
                total += queued.event.data.size();
            }
        }
        return total;
    }

private:
    std::shared_ptr<LoopbackLink> _link;
    bool _host;
    TransportStats _stats;

    bool inboundStalled() const {
        const auto &faults = _link->faults;
        return faults && (_host ? faults->stallToHost : faults->stallToClient);
    }

    bool outboundStalled() const {
        const auto &faults = _link->faults;
        return faults && (_host ? faults->stallToClient : faults->stallToHost);
    }

    bool outboundLossy() const {
        const auto &faults = _link->faults;
        return faults && (_host ? faults->loseToClient : faults->loseToHost);
    }

    size_t inboundBytesPerPoll() const {
        const auto &faults = _link->faults;
        return faults ? (_host ? faults->bytesPerPollToHost : faults->bytesPerPollToClient) : 0;
    }

    std::deque<LoopbackQueued> &inbox() { return _host ? _link->toHost : _link->toClient; }
    std::deque<LoopbackQueued> &outbox() { return _host ? _link->toClient : _link->toHost; }
    const std::deque<LoopbackQueued> &outbox() const { return _host ? _link->toClient : _link->toHost; }
};

} // namespace

std::pair<std::unique_ptr<ITransport>, std::unique_ptr<ITransport>> createLoopbackPair(std::shared_ptr<const LoopbackFaults> faults) {
    auto link = std::make_shared<LoopbackLink>();
    link->faults = std::move(faults);
    std::unique_ptr<ITransport> host = std::make_unique<LoopbackTransport>(link, true);
    std::unique_ptr<ITransport> client = std::make_unique<LoopbackTransport>(link, false);
    return {std::move(host), std::move(client)};
}

} // namespace net

} // namespace reone
