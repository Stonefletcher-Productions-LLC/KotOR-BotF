/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/routerace.h"

#include <algorithm>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace reone {

namespace net {

namespace {

// "1.2.3.4:27015" -> "1.2.3.4", "[2001:db8::1]:27015" -> "2001:db8::1"; a bare
// address is returned as it is.
std::string endpointHost(std::string_view endpoint) {
    if (!endpoint.empty() && endpoint.front() == '[') {
        const auto close = endpoint.find(']');
        return std::string(close == std::string_view::npos ? endpoint.substr(1) : endpoint.substr(1, close - 1));
    }
    const auto colon = endpoint.find(':');
    if (colon != std::string_view::npos && endpoint.find(':', colon + 1) == std::string_view::npos) {
        return std::string(endpoint.substr(0, colon));
    }
    return std::string(endpoint);
}

int tierOf(InviteRouteKind kind) {
    switch (kind) {
    case InviteRouteKind::Lan:
        return 0;
    case InviteRouteKind::Ipv6:
        return 1;
    default:
        return 2;
    }
}

std::string describe(const InviteRoute &route) {
    if (route.kind == InviteRouteKind::Host) {
        return route.address;
    }
    return std::string(inviteRouteLabel(route.kind)) + " " + route.address;
}

} // namespace

InviteRouteKind classifyInviteRoute(std::string_view endpoint) {
    const auto host = endpointHost(endpoint);
    in_addr ipv4 {};
    if (inet_pton(AF_INET, host.c_str(), &ipv4) == 1) {
        const auto value = ntohl(ipv4.s_addr);
        if ((value >> 24) == 10 || (value & 0xfff00000) == 0xac100000 || (value >> 16) == 0xc0a8 ||
            (value >> 16) == 0xa9fe || (value >> 24) == 127) {
            return InviteRouteKind::Lan;
        }
        if ((value & 0xffc00000) == 0x64400000) {
            return InviteRouteKind::Tailscale;
        }
        return InviteRouteKind::Ipv4;
    }
    in6_addr ipv6 {};
    if (inet_pton(AF_INET6, host.c_str(), &ipv6) == 1) {
        const auto *b = ipv6.s6_addr;
        if (b[0] == 0xfd && b[1] == 0x7a && b[2] == 0x11 && b[3] == 0x5c && b[4] == 0xa1 && b[5] == 0xe0) {
            return InviteRouteKind::Tailscale;
        }
        const bool loopback = std::all_of(b, b + 15, [](uint8_t v) { return v == 0; }) && b[15] == 1;
        const bool uniqueLocal = (b[0] & 0xfe) == 0xfc;
        const bool linkLocal = b[0] == 0xfe && (b[1] & 0xc0) == 0x80;
        if (loopback || uniqueLocal || linkLocal) {
            return InviteRouteKind::Lan;
        }
        // An IPv4-mapped address (::ffff:a.b.c.d) is IPv4.
        const bool mapped = std::all_of(b, b + 10, [](uint8_t v) { return v == 0; }) && b[10] == 0xff && b[11] == 0xff;
        return mapped ? InviteRouteKind::Ipv4 : InviteRouteKind::Ipv6;
    }
    return InviteRouteKind::Host;
}

const char *inviteRouteLabel(InviteRouteKind kind) {
    switch (kind) {
    case InviteRouteKind::Lan:
        return "LAN";
    case InviteRouteKind::Ipv6:
        return "IPv6";
    case InviteRouteKind::Ipv4:
        return "IPv4";
    case InviteRouteKind::Tailscale:
        return "Tailscale";
    default:
        return "address";
    }
}

std::vector<InviteRoute> orderInviteRoutes(const std::vector<std::string> &addresses, std::chrono::milliseconds stagger) {
    std::vector<InviteRoute> routes;
    routes.reserve(addresses.size());
    for (const auto &address : addresses) {
        routes.push_back(InviteRoute {address, classifyInviteRoute(address)});
    }
    std::stable_sort(routes.begin(), routes.end(),
                     [](const InviteRoute &a, const InviteRoute &b) { return tierOf(a.kind) < tierOf(b.kind); });
    // Each tier present starts one stagger after the previous tier present.
    int rank = -1;
    int lastTier = -1;
    for (auto &route : routes) {
        if (tierOf(route.kind) != lastTier) {
            lastTier = tierOf(route.kind);
            ++rank;
        }
        route.delay = stagger * rank;
    }
    return routes;
}

RouteRace::RouteRace(IRouteDialer &dialer, std::vector<InviteRoute> routes) :
    _dialer(dialer) {
    _routes.reserve(routes.size());
    for (auto &route : routes) {
        _routes.push_back(Route {std::move(route)});
    }
}

bool RouteRace::start(Clock::time_point now) {
    _started = now;
    _running = true;
    update(now);
    return anyTrying();
}

void RouteRace::update(Clock::time_point now) {
    if (!_running || winner()) {
        return;
    }
    for (auto &route : _routes) {
        if (route.state == State::Waiting && now >= _started + route.route.delay) {
            startRoute(route);
        }
    }
    // Nothing is connecting (each route so far failed or could not start):
    // the next waiting tier starts now rather than at its time.
    while (!anyTrying()) {
        auto next = std::find_if(_routes.begin(), _routes.end(), [](const Route &r) { return r.state == State::Waiting; });
        if (next == _routes.end()) {
            break;
        }
        const auto delay = next->route.delay;
        for (auto &route : _routes) {
            if (route.state == State::Waiting && route.route.delay == delay) {
                startRoute(route);
            }
        }
    }
}

bool RouteRace::owns(Attempt attempt) const {
    const auto *route = find(attempt);
    return route && (route->state == State::Trying || route->state == State::Connected);
}

bool RouteRace::connected(Attempt attempt) {
    auto *route = find(attempt);
    if (!route) {
        return false;
    }
    if (route->state == State::Connected) {
        return true;
    }
    if (route->state != State::Trying || winner()) {
        return false;
    }
    route->state = State::Connected;
    for (auto &other : _routes) {
        if (other.state == State::Trying) {
            other.state = State::Abandoned;
            _dialer.hangUp(other.attempt, "another route connected");
            other.attempt = IRouteDialer::kNoAttempt; // the transport may reuse the handle
        } else if (other.state == State::Waiting) {
            other.state = State::Abandoned;
        }
    }
    return true;
}

bool RouteRace::failed(Attempt attempt, Clock::time_point now, const std::string &detail) {
    auto *route = find(attempt);
    if (route && route->state == State::Trying) {
        route->state = State::Failed;
        route->detail = detail;
        route->attempt = IRouteDialer::kNoAttempt; // the transport may reuse the handle
        update(now);
    }
    return lost();
}

void RouteRace::cancel(const char *reason) {
    for (auto &route : _routes) {
        if (route.state == State::Trying) {
            route.state = State::Abandoned;
            _dialer.hangUp(route.attempt, reason);
            route.attempt = IRouteDialer::kNoAttempt;
        } else if (route.state == State::Waiting) {
            route.state = State::Abandoned;
        }
    }
    _running = false;
}

bool RouteRace::lost() const {
    return !winner() && std::none_of(_routes.begin(), _routes.end(), [](const Route &r) {
        return r.state == State::Trying || r.state == State::Waiting;
    });
}

const RouteRace::Route *RouteRace::winner() const {
    auto it = std::find_if(_routes.begin(), _routes.end(), [](const Route &r) { return r.state == State::Connected; });
    return it == _routes.end() ? nullptr : &*it;
}

std::string RouteRace::status() const {
    if (const auto *route = winner()) {
        if (route->route.kind == InviteRouteKind::Host) {
            return "Connected to " + route->route.address + ".";
        }
        return "Connected over " + std::string(inviteRouteLabel(route->route.kind)) + " (" + route->route.address + ").";
    }
    auto list = [this](State state) {
        std::string out;
        for (const auto &route : _routes) {
            if (route.state == state) {
                out += (out.empty() ? "" : ", ") + describe(route.route);
            }
        }
        return out;
    };
    if (lost()) {
        const auto failed = list(State::Failed);
        return failed.empty() ? std::string() : "No route answered: " + failed + ".";
    }
    std::string out;
    if (const auto trying = list(State::Trying); !trying.empty()) {
        out = "Trying " + trying + ".";
    }
    if (const auto waiting = list(State::Waiting); !waiting.empty()) {
        out += (out.empty() ? "" : " ") + std::string("Next: ") + waiting + ".";
    }
    if (const auto failed = list(State::Failed); !failed.empty()) {
        out += (out.empty() ? "" : " ") + std::string("No answer: ") + failed + ".";
    }
    return out;
}

void RouteRace::startRoute(Route &route) {
    route.attempt = _dialer.dial(route.route.address);
    if (route.attempt == IRouteDialer::kNoAttempt) {
        route.state = State::Failed;
        route.detail = "could not start";
    } else {
        route.state = State::Trying;
    }
}

bool RouteRace::anyTrying() const {
    return std::any_of(_routes.begin(), _routes.end(), [](const Route &r) { return r.state == State::Trying; });
}

RouteRace::Route *RouteRace::find(Attempt attempt) {
    if (attempt == IRouteDialer::kNoAttempt) {
        return nullptr;
    }
    auto it = std::find_if(_routes.begin(), _routes.end(), [attempt](const Route &r) { return r.attempt == attempt; });
    return it == _routes.end() ? nullptr : &*it;
}

const RouteRace::Route *RouteRace::find(Attempt attempt) const {
    return const_cast<RouteRace *>(this)->find(attempt);
}

} // namespace net

} // namespace reone
