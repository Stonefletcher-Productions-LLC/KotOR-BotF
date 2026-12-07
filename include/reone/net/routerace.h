/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace reone {

namespace net {

/**
 * Multi-route invites (issue #49, doc/coop.md "Invite routes"): a guest
 * starts every route in an invite, a short stagger apart, and keeps the first
 * one whose connection completes. Nothing here touches the network; the
 * transport supplies an IRouteDialer, and tests supply a fake one.
 */

/** What kind of path an invite endpoint is, by its address. */
enum class InviteRouteKind {
    Lan,       // RFC 1918 IPv4, IPv6 unique-local or link-local, loopback
    Ipv6,      // a global IPv6 address
    Ipv4,      // a public (usually router-mapped) IPv4 address
    Tailscale, // 100.64.0.0/10 or fd7a:115c:a1e0::/48
    Host       // a host name or anything else that is not a numeric address
};

InviteRouteKind classifyInviteRoute(std::string_view endpoint);
/** "LAN", "IPv6", "IPv4", "Tailscale" or "address", for status text. */
const char *inviteRouteLabel(InviteRouteKind kind);

struct InviteRoute {
    std::string address;
    InviteRouteKind kind {InviteRouteKind::Host};
    std::chrono::milliseconds delay {0}; // after the race starts
};

/** The stagger between route tiers. */
constexpr std::chrono::milliseconds kInviteRouteStagger {250};

/**
 * The order and start times for an invite's endpoints: LAN routes first (a
 * guest on the host's network needs no router hairpin), then IPv6, then IPv4
 * (the router mapping), Tailscale and host names. Within a tier the invite's
 * order is kept and routes start together; each tier starts one stagger after
 * the previous one, so the last of three tiers starts 500 ms in.
 */
std::vector<InviteRoute> orderInviteRoutes(const std::vector<std::string> &addresses,
                                           std::chrono::milliseconds stagger = kInviteRouteStagger);

/** Starts and stops connection attempts for a RouteRace. */
class IRouteDialer {
public:
    using Attempt = uint32_t;
    static constexpr Attempt kNoAttempt = 0;

    virtual ~IRouteDialer() = default;

    /** A new attempt to the address, or kNoAttempt when it cannot start. */
    virtual Attempt dial(const std::string &address) = 0;
    /** Closes an attempt that is still connecting (it lost the race). */
    virtual void hangUp(Attempt attempt, const char *reason) = 0;
};

class RouteRace {
public:
    using Clock = std::chrono::steady_clock;
    using Attempt = IRouteDialer::Attempt;

    enum class State {
        Waiting,   // not started yet
        Trying,    // connecting
        Failed,    // could not start, or closed before it connected
        Connected, // the winner
        Abandoned  // still connecting when another route won; hung up
    };

    struct Route {
        InviteRoute route;
        State state {State::Waiting};
        Attempt attempt {IRouteDialer::kNoAttempt};
        std::string detail; // why it failed
    };

    RouteRace(IRouteDialer &dialer, std::vector<InviteRoute> routes);

    /** Starts the routes due at once. False when no route could start at all. */
    bool start(Clock::time_point now);
    /** Starts the routes whose time has come; called every poll. */
    void update(Clock::time_point now);

    /** True for an attempt this race is still running or has kept. */
    bool owns(Attempt attempt) const;
    /**
     * The attempt connected. The first one wins and every other running
     * attempt is hung up; true when this attempt is the winner.
     */
    bool connected(Attempt attempt);
    /**
     * The attempt closed before it connected (the caller closes it). When
     * nothing else is running, a waiting route starts now instead of at its
     * time. True when the race is lost: no route is left running or waiting.
     */
    bool failed(Attempt attempt, Clock::time_point now, const std::string &detail = std::string());
    /** Hangs up every running attempt (shutdown). */
    void cancel(const char *reason);

    bool lost() const;
    const Route *winner() const;
    const std::vector<Route> &routes() const { return _routes; }

    /**
     * For the Connecting screen: which routes are being tried and which are
     * next, which one connected, or every route that failed.
     */
    std::string status() const;

private:
    IRouteDialer &_dialer;
    std::vector<Route> _routes;
    Clock::time_point _started {};
    bool _running {false};

    void startRoute(Route &route);
    bool anyTrying() const;
    Route *find(Attempt attempt);
    const Route *find(Attempt attempt) const;
};

} // namespace net

} // namespace reone
