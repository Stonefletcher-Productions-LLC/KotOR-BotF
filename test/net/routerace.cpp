/* Copyright (c) 2026 The reone project contributors */

// Multi-route invites (issue #49): invite round trips, route ordering, and the
// parallel route race against a fake dialer. Nothing here opens a socket.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <string>
#include <vector>

#include "reone/net/joincode.h"
#include "reone/net/routerace.h"
#include "reone/net/transport.h"

using namespace std::chrono_literals;
using namespace reone::net;

namespace {

/** Records dials and hang-ups; a listed address refuses to start. */
class FakeDialer : public IRouteDialer {
public:
    std::vector<std::string> dialed;
    std::vector<Attempt> hungUp;
    std::vector<std::string> unstartable;
    std::map<std::string, Attempt> attempts;

    Attempt dial(const std::string &address) override {
        dialed.push_back(address);
        if (std::find(unstartable.begin(), unstartable.end(), address) != unstartable.end()) {
            return kNoAttempt;
        }
        auto attempt = ++_next;
        attempts[address] = attempt;
        return attempt;
    }

    void hangUp(Attempt attempt, const char *) override {
        hungUp.push_back(attempt);
    }

private:
    Attempt _next {100};
};

std::vector<std::string> addressesOf(const std::vector<InviteRoute> &routes) {
    std::vector<std::string> out;
    for (const auto &route : routes) {
        out.push_back(route.address);
    }
    return out;
}

// An internet invite as a v0.2.12+ host writes it: IPv6, mapped IPv4, LAN.
const char kFourRouteInvite[] = "BOTF-[2001:db8::12]:27015,8.8.4.4:49155,192.168.1.10:27015,[fd12:3456::10]:27015";

} // namespace

TEST(NetRouteRace, invites_round_trip_in_old_and_new_forms) {
    // New: the host combines its routes; the guest reads the same endpoints back.
    const auto invite = combinePeerInvites("BOTF-[2001:db8::12]:27015", "BOTF-8.8.4.4:49155",
                                           {"BOTF-192.168.1.10:27015", "BOTF-[fd12:3456::10]:27015"});
    EXPECT_EQ(kFourRouteInvite, invite);
    const std::vector<std::string> endpoints {"[2001:db8::12]:27015", "8.8.4.4:49155", "192.168.1.10:27015",
                                              "[fd12:3456::10]:27015"};
    EXPECT_EQ(endpoints, peerInviteAddresses(invite));

    // Old single- and dual-route invites decode unchanged.
    EXPECT_EQ(std::vector<std::string>({"192.168.1.8:27015"}), peerInviteAddresses("BOTF-192.168.1.8:27015"));
    EXPECT_EQ(std::vector<std::string>({"[2001:db8::12]:27015", "8.8.4.4:49155"}),
              peerInviteAddresses("botf-[2001:DB8::12]:27015,8.8.4.4:49155"));

    // A plain host:port (no BOTF- prefix) is one route of its own.
    const auto plain = orderInviteRoutes({"203.0.113.5:27015"});
    ASSERT_EQ(1u, plain.size());
    EXPECT_EQ(InviteRouteKind::Ipv4, plain.front().kind);
    EXPECT_EQ(0ms, plain.front().delay);
    const auto named = orderInviteRoutes({"host.example:27015"});
    ASSERT_EQ(1u, named.size());
    EXPECT_EQ(InviteRouteKind::Host, named.front().kind);
    EXPECT_EQ(0ms, named.front().delay);
}

TEST(NetRouteRace, routes_are_classified_by_address) {
    EXPECT_EQ(InviteRouteKind::Lan, classifyInviteRoute("192.168.1.10:27015"));
    EXPECT_EQ(InviteRouteKind::Lan, classifyInviteRoute("10.0.0.2:27015"));
    EXPECT_EQ(InviteRouteKind::Lan, classifyInviteRoute("172.16.0.2:27015"));
    EXPECT_EQ(InviteRouteKind::Lan, classifyInviteRoute("127.0.0.1:27015"));
    EXPECT_EQ(InviteRouteKind::Lan, classifyInviteRoute("[fd12:3456::10]:27015"));
    EXPECT_EQ(InviteRouteKind::Lan, classifyInviteRoute("[fe80::1]:27015"));
    EXPECT_EQ(InviteRouteKind::Lan, classifyInviteRoute("[::1]:27015"));
    EXPECT_EQ(InviteRouteKind::Ipv6, classifyInviteRoute("[2001:db8::12]:27015"));
    EXPECT_EQ(InviteRouteKind::Ipv4, classifyInviteRoute("8.8.4.4:49155"));
    EXPECT_EQ(InviteRouteKind::Ipv4, classifyInviteRoute("172.32.0.1:27015")); // just past 172.16.0.0/12
    EXPECT_EQ(InviteRouteKind::Tailscale, classifyInviteRoute("100.77.158.113:27015"));
    EXPECT_EQ(InviteRouteKind::Tailscale, classifyInviteRoute("[fd7a:115c:a1e0::1]:27015"));
    EXPECT_EQ(InviteRouteKind::Host, classifyInviteRoute("host.example:27015"));
    EXPECT_STREQ("LAN", inviteRouteLabel(InviteRouteKind::Lan));
    EXPECT_STREQ("IPv6", inviteRouteLabel(InviteRouteKind::Ipv6));
    EXPECT_STREQ("IPv4", inviteRouteLabel(InviteRouteKind::Ipv4));
}

TEST(NetRouteRace, candidates_order_lan_then_ipv6_then_ipv4_a_stagger_apart) {
    const auto routes = orderInviteRoutes(peerInviteAddresses(kFourRouteInvite));
    EXPECT_EQ(std::vector<std::string>(
                  {"192.168.1.10:27015", "[fd12:3456::10]:27015", "[2001:db8::12]:27015", "8.8.4.4:49155"}),
              addressesOf(routes));
    ASSERT_EQ(4u, routes.size());
    // Both LAN routes start at once; each later tier one stagger after the last.
    EXPECT_EQ(0ms, routes[0].delay);
    EXPECT_EQ(0ms, routes[1].delay);
    EXPECT_EQ(250ms, routes[2].delay);
    EXPECT_EQ(500ms, routes[3].delay);

    // A missing tier closes the gap: IPv6 and IPv4 only start 250 ms apart.
    const auto dual = orderInviteRoutes({"[2001:db8::12]:27015", "8.8.4.4:49155"});
    ASSERT_EQ(2u, dual.size());
    EXPECT_EQ(0ms, dual[0].delay);
    EXPECT_EQ(250ms, dual[1].delay);

    // The invite's order is kept within a tier.
    const auto lan = orderInviteRoutes({"8.8.4.4:1", "10.0.0.2:1", "192.168.1.2:1"});
    EXPECT_EQ(std::vector<std::string>({"10.0.0.2:1", "192.168.1.2:1", "8.8.4.4:1"}), addressesOf(lan));
}

TEST(NetRouteRace, routes_start_on_their_stagger_and_the_first_connected_wins) {
    FakeDialer dialer;
    RouteRace race(dialer, orderInviteRoutes(peerInviteAddresses(kFourRouteInvite)));
    const auto t0 = RouteRace::Clock::time_point() + 1h;

    ASSERT_TRUE(race.start(t0));
    EXPECT_EQ(std::vector<std::string>({"192.168.1.10:27015", "[fd12:3456::10]:27015"}), dialer.dialed);
    EXPECT_EQ("Trying LAN 192.168.1.10:27015, LAN [fd12:3456::10]:27015. "
              "Next: IPv6 [2001:db8::12]:27015, IPv4 8.8.4.4:49155.",
              race.status());

    race.update(t0 + 249ms);
    EXPECT_EQ(2u, dialer.dialed.size());
    race.update(t0 + 250ms);
    EXPECT_EQ(3u, dialer.dialed.size());
    race.update(t0 + 500ms);
    ASSERT_EQ(4u, dialer.dialed.size());
    EXPECT_EQ("8.8.4.4:49155", dialer.dialed.back());

    // The IPv6 route answers first even though it started later.
    const auto ipv6 = dialer.attempts.at("[2001:db8::12]:27015");
    EXPECT_TRUE(race.owns(ipv6));
    EXPECT_TRUE(race.connected(ipv6));
    ASSERT_NE(nullptr, race.winner());
    EXPECT_EQ("[2001:db8::12]:27015", race.winner()->route.address);
    EXPECT_EQ("Connected over IPv6 ([2001:db8::12]:27015).", race.status());

    // Every other running attempt is hung up and no longer belongs to the race.
    std::vector<IRouteDialer::Attempt> others {dialer.attempts.at("192.168.1.10:27015"),
                                               dialer.attempts.at("[fd12:3456::10]:27015"),
                                               dialer.attempts.at("8.8.4.4:49155")};
    EXPECT_EQ(others, dialer.hungUp);
    for (auto attempt : others) {
        EXPECT_FALSE(race.owns(attempt));
        EXPECT_FALSE(race.connected(attempt)); // a late connect never replaces the winner
    }
    EXPECT_TRUE(race.owns(ipv6));
    EXPECT_FALSE(race.lost());

    // Nothing more starts after the win.
    race.update(t0 + 10s);
    EXPECT_EQ(4u, dialer.dialed.size());
}

TEST(NetRouteRace, a_failed_route_starts_the_next_tier_early) {
    FakeDialer dialer;
    RouteRace race(dialer, orderInviteRoutes({"[2001:db8::12]:27015", "8.8.4.4:49155", "192.168.1.10:27015"}));
    const auto t0 = RouteRace::Clock::time_point() + 1h;
    ASSERT_TRUE(race.start(t0));
    ASSERT_EQ(std::vector<std::string>({"192.168.1.10:27015"}), dialer.dialed);

    // The LAN route fails at once (a guest on another network): IPv6 starts
    // now instead of waiting for its stagger.
    EXPECT_FALSE(race.failed(dialer.attempts.at("192.168.1.10:27015"), t0 + 10ms, "refused"));
    EXPECT_EQ(std::vector<std::string>({"192.168.1.10:27015", "[2001:db8::12]:27015"}), dialer.dialed);
    EXPECT_EQ("Trying IPv6 [2001:db8::12]:27015. Next: IPv4 8.8.4.4:49155. No answer: LAN 192.168.1.10:27015.",
              race.status());

    // The mapped IPv4 route still starts on its own time and can win.
    race.update(t0 + 500ms);
    ASSERT_EQ(3u, dialer.dialed.size());
    EXPECT_TRUE(race.connected(dialer.attempts.at("8.8.4.4:49155")));
    EXPECT_EQ(std::vector<IRouteDialer::Attempt>({dialer.attempts.at("[2001:db8::12]:27015")}), dialer.hungUp);
    EXPECT_EQ("Connected over IPv4 (8.8.4.4:49155).", race.status());
}

TEST(NetRouteRace, the_race_is_lost_only_when_every_route_failed) {
    FakeDialer dialer;
    dialer.unstartable = {"192.168.1.10:27015"};
    RouteRace race(dialer, orderInviteRoutes({"[2001:db8::12]:27015", "8.8.4.4:49155", "192.168.1.10:27015"}));
    const auto t0 = RouteRace::Clock::time_point() + 1h;

    // The LAN route cannot even start, so IPv6 starts in its place.
    ASSERT_TRUE(race.start(t0));
    EXPECT_EQ(std::vector<std::string>({"192.168.1.10:27015", "[2001:db8::12]:27015"}), dialer.dialed);
    race.update(t0 + 500ms);
    ASSERT_EQ(3u, dialer.dialed.size());

    EXPECT_FALSE(race.failed(dialer.attempts.at("[2001:db8::12]:27015"), t0 + 20s, "timed out"));
    EXPECT_FALSE(race.lost());
    EXPECT_TRUE(race.failed(dialer.attempts.at("8.8.4.4:49155"), t0 + 21s, "timed out"));
    EXPECT_TRUE(race.lost());
    EXPECT_EQ(nullptr, race.winner());
    EXPECT_TRUE(dialer.hungUp.empty()); // the transport closes failed attempts itself
    EXPECT_EQ("No route answered: LAN 192.168.1.10:27015, IPv6 [2001:db8::12]:27015, IPv4 8.8.4.4:49155.",
              race.status());
}

TEST(NetRouteRace, nothing_startable_fails_to_start_and_unknown_attempts_are_ignored) {
    FakeDialer dialer;
    dialer.unstartable = {"8.8.4.4:49155"};
    RouteRace race(dialer, orderInviteRoutes({"8.8.4.4:49155"}));
    EXPECT_FALSE(race.start(RouteRace::Clock::time_point() + 1h));
    EXPECT_TRUE(race.lost());

    FakeDialer other;
    RouteRace single(other, orderInviteRoutes({"8.8.4.4:49155"}));
    const auto t0 = RouteRace::Clock::time_point() + 1h;
    ASSERT_TRUE(single.start(t0));
    EXPECT_FALSE(single.owns(IRouteDialer::kNoAttempt));
    EXPECT_FALSE(single.owns(9999));
    EXPECT_FALSE(single.connected(9999));
    EXPECT_FALSE(single.failed(9999, t0));
    EXPECT_EQ("Trying IPv4 8.8.4.4:49155.", single.status());

    // Shutdown hangs up what is still connecting.
    single.cancel("shutdown");
    EXPECT_EQ(std::vector<IRouteDialer::Attempt>({other.attempts.at("8.8.4.4:49155")}), other.hungUp);
    EXPECT_FALSE(single.owns(other.attempts.at("8.8.4.4:49155")));
}

TEST(NetRouteRace, resolve_endpoint_address_handles_numeric_dns_and_invalid_inputs) {
    // Numeric IPv4 passes through unchanged without DNS.
    EXPECT_EQ(std::optional<std::string>("127.0.0.1:27015"), resolveEndpointAddress("127.0.0.1:27015"));
    EXPECT_EQ(std::optional<std::string>("203.0.113.5:1"), resolveEndpointAddress("203.0.113.5:1"));
    EXPECT_EQ(std::optional<std::string>("192.168.1.10:65535"), resolveEndpointAddress("192.168.1.10:65535"));

    // Numeric bracketed IPv6 passes through unchanged without DNS.
    EXPECT_EQ(std::optional<std::string>("[::1]:27015"), resolveEndpointAddress("[::1]:27015"));
    EXPECT_EQ(std::optional<std::string>("[2001:db8::12]:27015"), resolveEndpointAddress("[2001:db8::12]:27015"));

    // DNS hostname resolves to a numeric loopback endpoint with the same port.
    const auto resolved = resolveEndpointAddress("localhost:27015");
    ASSERT_TRUE(resolved.has_value());
    EXPECT_TRUE(*resolved == "127.0.0.1:27015" || *resolved == "[::1]:27015") << *resolved;
    EXPECT_EQ(InviteRouteKind::Lan, classifyInviteRoute(*resolved));

    // Invalid ports, missing ports, empty hosts, and bad syntax are rejected.
    EXPECT_FALSE(resolveEndpointAddress("").has_value());
    EXPECT_FALSE(resolveEndpointAddress("localhost").has_value());
    EXPECT_FALSE(resolveEndpointAddress("localhost:0").has_value());
    EXPECT_FALSE(resolveEndpointAddress("localhost:65536").has_value());
    EXPECT_FALSE(resolveEndpointAddress("localhost:70000").has_value());
    EXPECT_FALSE(resolveEndpointAddress("localhost:abc").has_value());
    EXPECT_FALSE(resolveEndpointAddress(":27015").has_value());
    EXPECT_FALSE(resolveEndpointAddress("127.0.0.1:0").has_value());
    EXPECT_FALSE(resolveEndpointAddress("[::1]:0").has_value());
    EXPECT_FALSE(resolveEndpointAddress("[::1]").has_value());
    EXPECT_FALSE(resolveEndpointAddress("::1:27015").has_value());
    EXPECT_FALSE(resolveEndpointAddress("bad host:27015").has_value());
    EXPECT_FALSE(resolveEndpointAddress("http://localhost:27015").has_value());
    EXPECT_FALSE(resolveEndpointAddress("localhost/path:27015").has_value());
}
