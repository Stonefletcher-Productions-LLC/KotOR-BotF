/* Copyright (c) 2026 The reone project contributors */

// PCP and NAT-PMP port mapping against a fake gateway on loopback. Nothing
// here discovers or touches a real router.

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <optional>
#include <thread>
#include <vector>

#include "reone/net/portmapping.h"
#include "reone/net/routermapping.h"

#include "fakerouter.h"

using namespace std::chrono_literals;
using namespace reone::net;
using reone::net::test::FakeRouter;

namespace {

constexpr uint16_t kInternal = 27015;
constexpr uint32_t kLoopback = 0x7f000001;

// Only for tests that time a gateway that never answers.
RouterPortClient::Waits fastWaits() {
    return {50ms, 100ms, 150ms};
}

// For a gateway that answers. An answer ends the wait at once, so these are
// generous: a loaded machine must not turn a slow reply into "no answer".
RouterPortClient::Waits patientWaits() {
    return {1s, 2s, 4s};
}

RouterPortClient client(const FakeRouter &router, std::function<bool()> cancelled = {}) {
    return RouterPortClient({kLoopback, router.port()}, kInternal, std::move(cancelled), patientWaits());
}

// Polls with a deadline instead of trusting a fixed sleep.
template <typename Predicate>
bool eventually(Predicate predicate, std::chrono::milliseconds timeout = 15s) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!predicate()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        std::this_thread::sleep_for(10ms);
    }
    return true;
}

pcp::Nonce testNonce() {
    pcp::Nonce nonce;
    for (size_t i = 0; i < nonce.size(); ++i) {
        nonce[i] = uint8_t(i + 1);
    }
    return nonce;
}

std::array<uint8_t, pcp::kMapSize> validPcpReply(const pcp::Nonce &nonce) {
    auto reply = pcp::encodeMap(nonce, 0xc0a8010a, kInternal, 49155, 0x08080404, 600);
    reply[1] = 0x81;
    return reply;
}

} // namespace

TEST(RouterPortMappingCodec, EncodesPcpMapRequest) {
    const auto nonce = testNonce();
    const auto request = pcp::encodeMap(nonce, 0xc0a8010a, kInternal, 0, 0, 600);
    EXPECT_EQ(2, request[0]);
    EXPECT_EQ(1, request[1]);
    EXPECT_EQ(0x58, request[7]); // 600 = 0x258
    EXPECT_EQ(0x02, request[6]);
    EXPECT_EQ(0xff, request[18]);
    EXPECT_EQ(0xff, request[19]);
    EXPECT_EQ(192, request[20]);
    EXPECT_EQ(10, request[23]);
    EXPECT_EQ(1, request[24]);
    EXPECT_EQ(12, request[35]);
    EXPECT_EQ(17, request[36]);
    EXPECT_EQ(kInternal >> 8, request[40]);
    EXPECT_EQ(kInternal & 0xff, request[41]);
    EXPECT_EQ(0xff, request[54]); // ::ffff:0.0.0.0 means no preference
    EXPECT_EQ(0, request[56]);
}

TEST(RouterPortMappingCodec, RejectsMalformedPcpReplies) {
    const auto nonce = testNonce();
    const auto valid = validPcpReply(nonce);
    const auto parsed = pcp::parseMap(valid.data(), valid.size(), nonce, kInternal);
    ASSERT_TRUE(parsed);
    EXPECT_EQ(0, parsed->result);
    EXPECT_EQ(600u, parsed->lifetime);
    EXPECT_EQ(49155, parsed->externalPort);
    EXPECT_EQ(0x08080404u, parsed->externalAddress);

    EXPECT_FALSE(pcp::parseMap(valid.data(), 0, nonce, kInternal));
    EXPECT_FALSE(pcp::parseMap(valid.data(), 24, nonce, kInternal));
    EXPECT_FALSE(pcp::parseMap(valid.data(), 56, nonce, kInternal));
    EXPECT_FALSE(pcp::parseMap(valid.data(), valid.size(), nonce, kInternal + 1));
    auto otherNonce = nonce;
    otherNonce[0] ^= 1;
    EXPECT_FALSE(pcp::parseMap(valid.data(), valid.size(), otherNonce, kInternal));
    for (size_t byte : {0, 1, 36}) {
        auto bad = valid;
        bad[byte] ^= 0x40;
        EXPECT_FALSE(pcp::parseMap(bad.data(), bad.size(), nonce, kInternal)) << byte;
    }
    std::vector<uint8_t> padded(valid.begin(), valid.end());
    padded.push_back(0);
    EXPECT_FALSE(pcp::parseMap(padded.data(), padded.size(), nonce, kInternal));
    std::vector<uint8_t> huge(1104, 0);
    std::copy(valid.begin(), valid.end(), huge.begin());
    EXPECT_FALSE(pcp::parseMap(huge.data(), huge.size(), nonce, kInternal));

    auto ipv6 = valid;
    ipv6[44] = 0x20;
    const auto notIpv4 = pcp::parseMap(ipv6.data(), ipv6.size(), nonce, kInternal);
    ASSERT_TRUE(notIpv4);
    EXPECT_EQ(0u, notIpv4->externalAddress);
}

TEST(RouterPortMappingCodec, RejectsMalformedNatPmpReplies) {
    const uint8_t address[] {0, 128, 0, 0, 0, 0, 0, 7, 8, 8, 4, 4};
    const auto parsedAddress = natpmp::parseAddress(address, sizeof(address));
    ASSERT_TRUE(parsedAddress);
    EXPECT_EQ(0x08080404u, parsedAddress->address);
    EXPECT_FALSE(natpmp::parseAddress(address, 10)); // success needs the address
    EXPECT_FALSE(natpmp::parseAddress(address, 4));
    const uint8_t addressError[] {0, 128, 0, 3, 0, 0, 0, 7};
    ASSERT_TRUE(natpmp::parseAddress(addressError, sizeof(addressError)));
    EXPECT_EQ(3, natpmp::parseAddress(addressError, sizeof(addressError))->result);

    const uint8_t map[] {0, 129, 0, 0, 0, 0, 0, 7, kInternal >> 8, kInternal & 0xff, 0xc0, 0x03, 0, 0, 2, 0x58};
    const auto parsedMap = natpmp::parseMapUdp(map, sizeof(map), kInternal);
    ASSERT_TRUE(parsedMap);
    EXPECT_EQ(49155, parsedMap->externalPort);
    EXPECT_EQ(600u, parsedMap->lifetime);
    EXPECT_FALSE(natpmp::parseMapUdp(map, 12, kInternal));
    EXPECT_FALSE(natpmp::parseMapUdp(map, sizeof(map), kInternal + 1));
    auto tcp = std::vector<uint8_t>(map, map + sizeof(map));
    tcp[1] = 130;
    EXPECT_FALSE(natpmp::parseMapUdp(tcp.data(), tcp.size(), kInternal));
    auto version = std::vector<uint8_t>(map, map + sizeof(map));
    version[0] = 2;
    EXPECT_FALSE(natpmp::parseMapUdp(version.data(), version.size(), kInternal));
    std::vector<uint8_t> oversized(map, map + sizeof(map));
    oversized.resize(60);
    EXPECT_FALSE(natpmp::parseMapUdp(oversized.data(), oversized.size(), kInternal));

    const uint8_t unsupported[] {0, 0x81, 0, 1, 0, 0, 0, 7};
    EXPECT_TRUE(natpmp::isUnsupportedVersion(unsupported, sizeof(unsupported)));
    EXPECT_FALSE(natpmp::isUnsupportedVersion(unsupported, 3));
    EXPECT_FALSE(natpmp::isUnsupportedVersion(map, sizeof(map)));
}

TEST(RouterPortMapping, MapsWithPcpRenewsSamePortAndReleases) {
    FakeRouter router;
    {
        auto c = client(router);
        ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
        EXPECT_EQ(RouterMethod::Pcp, c.lease().method);
        EXPECT_EQ(0x08080404u, c.lease().externalAddress);
        EXPECT_EQ(49155, c.lease().externalPort);
        EXPECT_EQ(600u, c.lease().lifetime);
        EXPECT_EQ(0, router.natPmpMapRequests.load());

        ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.renew(600));
        EXPECT_EQ(49155, c.lease().externalPort);
        EXPECT_EQ(2, router.pcpRequests.load());
        const auto suggested = router.suggestedPorts();
        ASSERT_EQ(2u, suggested.size());
        EXPECT_EQ(0, suggested[0]);
        EXPECT_EQ(49155, suggested[1]); // renewal asks for the port players already have
        EXPECT_TRUE(router.has(kInternal));
    }
    // The delete may still be in the fake's queue when release() returns.
    EXPECT_TRUE(eventually([&]() { return router.deletes == 1 && !router.has(kInternal); }));
}

TEST(RouterPortMapping, FallsBackToNatPmpWhenPcpIsUnsupported) {
    FakeRouter router;
    router.speaks = FakeRouter::Speaks::NatPmpOnly;
    {
        auto c = client(router);
        ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
        EXPECT_EQ(RouterMethod::NatPmp, c.lease().method);
        EXPECT_EQ(0x08080404u, c.lease().externalAddress);
        EXPECT_EQ(49155, c.lease().externalPort);
        EXPECT_EQ(1, router.pcpRequests.load()); // one "unsupported version" is enough
        ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.renew(600));
        EXPECT_EQ(2, router.natPmpMapRequests.load());
        EXPECT_EQ(49155, router.suggestedPorts().back());
    }
    EXPECT_TRUE(eventually([&]() { return router.deletes == 1 && router.size() == 0; }));
}

TEST(RouterPortMapping, ReportsErrorResultCodesWithoutMapping) {
    {
        FakeRouter router;
        router.pcpError = 8; // NO_RESOURCES
        auto c = client(router);
        EXPECT_EQ(RouterPortClient::Outcome::Refused, c.map(600));
        EXPECT_EQ(8u, c.lastResult());
        EXPECT_EQ(0, router.natPmpAddressRequests.load()); // a PCP answer is final
        EXPECT_EQ(0u, router.size());
    }
    {
        FakeRouter router;
        router.speaks = FakeRouter::Speaks::NatPmpOnly;
        router.natPmpError = 2; // not authorized
        auto c = client(router);
        EXPECT_EQ(RouterPortClient::Outcome::Refused, c.map(600));
        EXPECT_EQ(2u, c.lastResult());
        EXPECT_EQ(0u, router.size());
    }
}

TEST(RouterPortMapping, SilentGatewayFallsBackQuickly) {
    RouterPortClient::Waits total = RouterPortClient::defaultWaits();
    std::chrono::milliseconds budget {0};
    for (auto wait : total) {
        budget += wait;
    }
    EXPECT_LE(budget, 2s); // PCP; NAT-PMP after silence gets the first two waits

    FakeRouter router;
    router.speaks = FakeRouter::Speaks::Silent;
    RouterPortClient c({kLoopback, router.port()}, kInternal, {}, fastWaits());
    const auto before = std::chrono::steady_clock::now();
    EXPECT_EQ(RouterPortClient::Outcome::NoAnswer, c.map(600));
    const auto took = std::chrono::steady_clock::now() - before;
    EXPECT_GE(took, 400ms); // 300 ms of PCP and 150 ms of NAT-PMP
    EXPECT_LT(took, 4s);    // generous for a loaded machine; the full schedule is far longer
}

TEST(RouterPortMapping, NoListenerFallsBack) {
    uint16_t port;
    {
        FakeRouter closed;
        port = closed.port();
    }
    RouterPortClient c({kLoopback, port}, kInternal, {}, {1s, 2s, 4s});
    const auto before = std::chrono::steady_clock::now();
    EXPECT_EQ(RouterPortClient::Outcome::NoAnswer, c.map(600));
    // ICMP unreachable ends it long before the 7 s of waits.
    EXPECT_LT(std::chrono::steady_clock::now() - before, 4s);
}

TEST(RouterPortMapping, IgnoresMalformedRepliesBeforeTheRealOne) {
    for (auto speaks : {FakeRouter::Speaks::Pcp, FakeRouter::Speaks::NatPmpOnly}) {
        FakeRouter router;
        router.speaks = speaks;
        router.junkBeforeReply = true;
        auto c = client(router);
        ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
        EXPECT_EQ(49155, c.lease().externalPort);
        EXPECT_EQ(0x08080404u, c.lease().externalAddress);
    }
}

TEST(RouterPortMapping, MalformedRepliesAloneLeaveNothingBehind) {
    FakeRouter router;
    router.junkOnly = true;
    {
        // Nothing valid ever comes, so the waits only set how long this takes.
        RouterPortClient c({kLoopback, router.port()}, kInternal, {}, fastWaits());
        EXPECT_EQ(RouterPortClient::Outcome::NoAnswer, c.map(600));
    }
    // The fake made a mapping it never confirmed. The client sent a create,
    // so it deletes whatever that create may have made.
    EXPECT_TRUE(eventually([&]() { return router.deletes == 1 && router.size() == 0; }));
    EXPECT_EQ(0, router.refusedDeletes.load());
}

TEST(RouterPortMapping, CancelAfterACreateWentOutStillDeletesIt) {
    for (auto speaks : {FakeRouter::Speaks::Pcp, FakeRouter::Speaks::NatPmpOnly}) {
        FakeRouter router;
        router.speaks = speaks;
        router.replyDelayMs = 300; // the reply arrives after the cancel
        std::atomic_bool cancelled {false};
        const auto created = [&]() {
            return speaks == FakeRouter::Speaks::Pcp ? router.pcpRequests > 0 : router.natPmpMapRequests > 0;
        };
        {
            RouterPortClient c({kLoopback, router.port()}, kInternal, [&]() { return cancelled.load(); }, {5s});
            std::thread canceller([&]() {
                eventually(created);
                cancelled = true;
            });
            const auto before = std::chrono::steady_clock::now();
            EXPECT_EQ(RouterPortClient::Outcome::Cancelled, c.map(600));
            canceller.join();
            EXPECT_TRUE(eventually([&]() { return router.has(kInternal); })); // the gateway made it anyway
            c.release();
            EXPECT_LT(std::chrono::steady_clock::now() - before, 4s) << int(speaks); // not the 5 s wait
        }
        EXPECT_TRUE(eventually([&]() { return !router.has(kInternal); })) << int(speaks);
        EXPECT_EQ(1, router.deletes.load()) << int(speaks);
    }
}

TEST(RouterPortMapping, ReleasesOnlyItsOwnMapping) {
    FakeRouter router;
    router.addForeign(kInternal + 1, 50000);
    {
        auto c = client(router);
        ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
        c.release();
        c.release(); // idempotent
    }
    EXPECT_TRUE(eventually([&]() { return router.deletes == 1 && !router.has(kInternal); }));
    EXPECT_EQ(0, router.refusedDeletes.load());
    EXPECT_TRUE(router.has(kInternal + 1));

    // Someone else holds our internal port: PCP refuses, and we never delete.
    FakeRouter taken;
    taken.addForeign(kInternal, 50000);
    {
        auto c = client(taken);
        EXPECT_EQ(RouterPortClient::Outcome::Refused, c.map(600));
        EXPECT_EQ(2u, c.lastResult());
    }
    EXPECT_TRUE(taken.has(kInternal));
    EXPECT_EQ(0, taken.deletes.load() + taken.refusedDeletes.load());
}

TEST(RouterPortMapping, RenewalRefusedWhenTheRouterMovesThePort) {
    FakeRouter router;
    router.moveOnRenew = true;
    {
        auto c = client(router);
        ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
        EXPECT_EQ(RouterPortClient::Outcome::Refused, c.renew(600));
    }
    EXPECT_TRUE(eventually([&]() { return router.deletes == 1; })); // still ours, still removed
}

TEST(RouterPortMapping, CancelStopsAnExchange) {
    FakeRouter router;
    router.speaks = FakeRouter::Speaks::Silent;
    std::atomic_bool cancelled {false};
    RouterPortClient c({kLoopback, router.port()}, kInternal, [&]() { return cancelled.load(); }, {5s});
    std::thread canceller([&]() {
        std::this_thread::sleep_for(50ms);
        cancelled = true;
    });
    const auto before = std::chrono::steady_clock::now();
    EXPECT_EQ(RouterPortClient::Outcome::Cancelled, c.map(600));
    EXPECT_LT(std::chrono::steady_clock::now() - before, 3s); // not the 5 s wait
    canceller.join();
}

namespace {

PortMappingRoutes fakeRoutes(const FakeRouter &router) {
    PortMappingRoutes routes;
    routes.upnp = false;
    const auto port = router.port();
    routes.gateway = [port]() { return std::optional<RouterGateway>(RouterGateway {kLoopback, port}); };
    routes.gateway6 = []() { return std::optional<RouterGateway>(); };
    routes.waits = patientWaits();
    routes.epochCheck = 100ms;
    return routes;
}

} // namespace

TEST(PortMappingFallback, PublishesPcpInviteAndRemovesItOnStop) {
    FakeRouter router;
    PortMapping mapping(fakeRoutes(router));
    mapping.start(kInternal);
    ASSERT_TRUE(eventually([&]() { return mapping.invite() == "BOTF-8.8.4.4:49155"; }));
    EXPECT_FALSE(mapping.discovering());
    EXPECT_NE(std::string::npos, mapping.status().find("with PCP"));
    mapping.stop();
    EXPECT_TRUE(mapping.invite().empty());
    EXPECT_TRUE(mapping.status().empty());
    EXPECT_TRUE(eventually([&]() { return router.deletes == 1; }));
    EXPECT_EQ(0u, router.size());
}

TEST(PortMappingFallback, PublishesNatPmpInvite) {
    FakeRouter router;
    router.speaks = FakeRouter::Speaks::NatPmpOnly;
    router.assignPort = 40000;
    {
        PortMapping mapping(fakeRoutes(router));
        mapping.start(kInternal);
        ASSERT_TRUE(eventually([&]() { return mapping.invite() == "BOTF-8.8.4.4:40000"; }));
        EXPECT_NE(std::string::npos, mapping.status().find("with NAT-PMP"));
    }
    // Destruction joins the worker after cleanup; the fake may still be
    // working through the delete.
    EXPECT_TRUE(eventually([&]() { return router.deletes == 1; }));
}

TEST(PortMappingFallback, SilentGatewaySuggestsTailscale) {
    FakeRouter router;
    router.speaks = FakeRouter::Speaks::Silent;
    auto routes = fakeRoutes(router);
    routes.waits = fastWaits();
    PortMapping mapping(std::move(routes));
    mapping.start(kInternal);
    EXPECT_TRUE(mapping.discovering());
    ASSERT_TRUE(eventually([&]() { return !mapping.discovering(); }));
    EXPECT_TRUE(mapping.invite().empty());
    EXPECT_NE(std::string::npos, mapping.status().find("Tailscale"));
}

TEST(PortMappingFallback, NoGatewaySuggestsTailscale) {
    PortMappingRoutes routes;
    routes.upnp = false;
    routes.gateway = []() { return std::optional<RouterGateway>(); };
    PortMapping mapping(std::move(routes));
    mapping.start(kInternal);
    ASSERT_TRUE(eventually([&]() { return !mapping.discovering(); }));
    EXPECT_NE(std::string::npos, mapping.status().find("Tailscale"));
}

TEST(PortMappingFallback, RejectsPrivateAddressAndLongLeases) {
    {
        FakeRouter router;
        router.external = 0x64460101; // 100.70.1.1, carrier-grade NAT
        PortMapping mapping(fakeRoutes(router));
        mapping.start(kInternal);
        ASSERT_TRUE(eventually([&]() { return !mapping.discovering(); }));
        EXPECT_NE(std::string::npos, mapping.status().find("no public IPv4"));
        EXPECT_TRUE(mapping.invite().empty());
        EXPECT_TRUE(eventually([&]() { return router.deletes == 1; }));
    }
    {
        FakeRouter router;
        router.grant = 7200; // would outlive a crashed game by two hours
        PortMapping mapping(fakeRoutes(router));
        mapping.start(kInternal);
        ASSERT_TRUE(eventually([&]() { return !mapping.discovering(); }));
        EXPECT_TRUE(mapping.invite().empty());
        EXPECT_TRUE(eventually([&]() { return router.deletes == 1; }));
        EXPECT_EQ(0u, router.size());
    }
}

TEST(PortMappingFallback, StopDuringRequestDoesNotWait) {
    FakeRouter router;
    router.speaks = FakeRouter::Speaks::Silent;
    auto routes = fakeRoutes(router);
    routes.waits = {5s};
    const auto before = std::chrono::steady_clock::now();
    {
        PortMapping mapping(std::move(routes));
        mapping.start(kInternal);
        std::this_thread::sleep_for(50ms);
        mapping.stop();
        EXPECT_TRUE(mapping.status().empty());
        EXPECT_FALSE(mapping.discovering());
    }
    EXPECT_LT(std::chrono::steady_clock::now() - before, 3s); // not the 5 s wait
}

// Epochs (RFC 6887 section 8.5, RFC 6886 section 3.6)

TEST(RouterPortMappingEpoch, PcpRules) {
    EXPECT_TRUE(epochContinuous(RouterMethod::Pcp, 1000, 1000, 0ms));
    EXPECT_TRUE(epochContinuous(RouterMethod::Pcp, 1000, 1300, 300s));
    EXPECT_TRUE(epochContinuous(RouterMethod::Pcp, 1000, 999, 0ms)); // one second of skew
    EXPECT_FALSE(epochContinuous(RouterMethod::Pcp, 1000, 998, 0ms));
    EXPECT_FALSE(epochContinuous(RouterMethod::Pcp, 1000, 3, 300s)); // went backwards: restarted
    // The server's clock ran far slower than ours: it restarted meanwhile.
    EXPECT_FALSE(epochContinuous(RouterMethod::Pcp, 1000, 1100, 300s));
    // Or far faster.
    EXPECT_FALSE(epochContinuous(RouterMethod::Pcp, 1000, 2000, 300s));
    // A sixteenth plus two seconds of drift either way is fine.
    EXPECT_TRUE(epochContinuous(RouterMethod::Pcp, 1000, 1300 - 19, 300s));
    EXPECT_TRUE(epochContinuous(RouterMethod::Pcp, 1000, 1300 + 19, 300s));
}

TEST(RouterPortMappingEpoch, NatPmpRules) {
    EXPECT_TRUE(epochContinuous(RouterMethod::NatPmp, 1000, 1300, 300s));
    // At least 7/8 of our 320 s (280 s), less two seconds.
    EXPECT_TRUE(epochContinuous(RouterMethod::NatPmp, 1000, 1278, 320s));
    EXPECT_FALSE(epochContinuous(RouterMethod::NatPmp, 1000, 1277, 320s));
    EXPECT_FALSE(epochContinuous(RouterMethod::NatPmp, 1000, 5, 1s));
    EXPECT_TRUE(epochContinuous(RouterMethod::NatPmp, 1000, 5000, 1s)); // NAT-PMP has no upper bound
}

TEST(RouterPortMappingCodec, CarriesEpochsAndAnnounce) {
    const auto nonce = testNonce();
    auto map = validPcpReply(nonce);
    map[8] = 0;
    map[9] = 0;
    map[10] = 0x03;
    map[11] = 0xe8;
    ASSERT_TRUE(pcp::parseMap(map.data(), map.size(), nonce, kInternal));
    EXPECT_EQ(1000u, pcp::parseMap(map.data(), map.size(), nonce, kInternal)->epoch);

    const auto client = pcp::mapIpv4(0xc0a8010a);
    EXPECT_EQ(0xc0a8010au, pcp::unmapIpv4(client).value_or(0));
    Ipv6Address global {0x20, 0x01, 0x0d, 0xb8};
    EXPECT_FALSE(pcp::unmapIpv4(global));

    auto announce = pcp::encodeAnnounce(client);
    EXPECT_EQ(2, announce[0]);
    EXPECT_EQ(0, announce[1]);
    EXPECT_EQ(0xff, announce[18]);
    EXPECT_EQ(10, announce[23]);
    EXPECT_FALSE(pcp::parseAnnounce(announce.data(), announce.size())); // a request, not a reply
    announce[1] = 0x80;
    announce[11] = 42;
    const auto reply = pcp::parseAnnounce(announce.data(), announce.size());
    ASSERT_TRUE(reply);
    EXPECT_EQ(42u, reply->epoch);
    EXPECT_FALSE(pcp::parseAnnounce(announce.data(), 20));
    EXPECT_FALSE(pcp::parseAnnounce(map.data(), map.size())); // a MAP reply

    const uint8_t address[] {0, 128, 0, 0, 0, 0, 0x01, 0x02, 8, 8, 4, 4};
    EXPECT_EQ(0x102u, natpmp::parseAddress(address, sizeof(address))->epoch);
    const uint8_t mapUdp[] {0, 129, 0, 0, 0, 0, 0, 9, kInternal >> 8, kInternal & 0xff, 0xc0, 0x03, 0, 0, 2, 0x58};
    EXPECT_EQ(9u, natpmp::parseMapUdp(mapUdp, sizeof(mapUdp), kInternal)->epoch);

    // An IPv6 MAP carries the address as is.
    const auto v6 = pcp::encodeMap(nonce, global, kInternal, kInternal, global, 600);
    EXPECT_EQ(0x20, v6[8]);
    EXPECT_EQ(0x0d, v6[10]);
    EXPECT_EQ(0x20, v6[44]);
    EXPECT_EQ(kInternal & 0xff, v6[43]);
    auto v6Reply = v6;
    v6Reply[1] = 0x81;
    const auto parsed = pcp::parseMap(v6Reply.data(), v6Reply.size(), nonce, kInternal);
    ASSERT_TRUE(parsed);
    EXPECT_EQ(0u, parsed->externalAddress);
    EXPECT_EQ(global, parsed->externalAddress6);
}

TEST(RouterPortMapping, EpochCheckFindsNothingOnAHealthyGateway) {
    FakeRouter router;
    auto c = client(router);
    ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
    EXPECT_EQ(RouterPortClient::Outcome::Mapped, c.checkEpoch(600));
    EXPECT_EQ(1, router.announceRequests.load());
    EXPECT_EQ(1, router.pcpRequests.load()); // nothing re-created

    router.answerAnnounce = false; // proves nothing either way
    EXPECT_EQ(RouterPortClient::Outcome::NoAnswer, c.checkEpoch(600));
    EXPECT_TRUE(router.has(kInternal));
}

TEST(RouterPortMapping, PcpRestartIsNoticedAndTheMappingMadeAgain) {
    FakeRouter router;
    {
        auto c = client(router);
        ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
        router.reboot();
        EXPECT_FALSE(router.has(kInternal));
        EXPECT_EQ(RouterPortClient::Outcome::Rebooted, c.checkEpoch(600));
        EXPECT_TRUE(router.has(kInternal));
        EXPECT_EQ(49155, c.lease().externalPort);
        EXPECT_EQ(49155, router.suggestedPorts().back()); // asked for the port players have
        EXPECT_EQ(RouterPortClient::Outcome::Mapped, c.checkEpoch(600));
    }
    EXPECT_TRUE(eventually([&]() { return !router.has(kInternal); }));
    EXPECT_EQ(0, router.refusedDeletes.load());
}

TEST(RouterPortMapping, RestartSeenOnRenewalAllowsANewPort) {
    FakeRouter router;
    auto c = client(router);
    ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
    router.reboot();
    router.assignPort = 50001;
    EXPECT_EQ(RouterPortClient::Outcome::Rebooted, c.renew(600));
    EXPECT_EQ(50001, c.lease().externalPort);
    EXPECT_EQ(RouterPortClient::Outcome::Mapped, c.checkEpoch(600));
    // Without a restart, a moved port is still a refusal.
    router.moveOnRenew = true;
    EXPECT_EQ(RouterPortClient::Outcome::Refused, c.renew(600));
}

TEST(RouterPortMapping, NatPmpRestartIsNoticed) {
    FakeRouter router;
    router.speaks = FakeRouter::Speaks::NatPmpOnly;
    {
        auto c = client(router);
        ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
        ASSERT_EQ(RouterMethod::NatPmp, c.lease().method);
        EXPECT_EQ(RouterPortClient::Outcome::Mapped, c.checkEpoch(600));
        router.reboot();
        EXPECT_EQ(RouterPortClient::Outcome::Rebooted, c.checkEpoch(600));
        EXPECT_TRUE(router.has(kInternal));
    }
    EXPECT_TRUE(eventually([&]() { return !router.has(kInternal); }));
}

TEST(RouterPortMapping, RestartThenRefusalIsALoss) {
    FakeRouter router;
    auto c = client(router);
    ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
    router.reboot();
    router.pcpError = 8; // NO_RESOURCES after the restart
    EXPECT_EQ(RouterPortClient::Outcome::Refused, c.checkEpoch(600));
}

TEST(PortMappingFallback, RouterRestartRestoresTheMappingWithoutWaitingForRenewal) {
    FakeRouter router;
    PortMapping mapping(fakeRoutes(router));
    mapping.start(kInternal);
    ASSERT_TRUE(eventually([&]() { return mapping.invite() == "BOTF-8.8.4.4:49155"; }));
    router.reboot(500);
    // Renewal is five minutes away; the epoch check runs every 100 ms.
    EXPECT_TRUE(eventually([&]() { return router.has(kInternal); }));
    EXPECT_EQ("BOTF-8.8.4.4:49155", mapping.invite());
    EXPECT_NE(std::string::npos, mapping.status().find("with PCP"));

    router.assignPort = 50002;
    router.reboot();
    ASSERT_TRUE(eventually([&]() { return mapping.invite() == "BOTF-8.8.4.4:50002"; }));
    EXPECT_NE(std::string::npos, mapping.status().find("restarted"));
    mapping.stop();
    EXPECT_TRUE(eventually([&]() { return !router.has(kInternal); }));
}

TEST(PortMappingFallback, RouterRestartThatRefusesWithdrawsTheInvite) {
    FakeRouter router;
    router.speaks = FakeRouter::Speaks::NatPmpOnly;
    PortMapping mapping(fakeRoutes(router));
    mapping.start(kInternal);
    ASSERT_TRUE(eventually([&]() { return !mapping.invite().empty(); }));
    router.natPmpError = 3; // network failure after the restart
    router.reboot();
    ASSERT_TRUE(eventually([&]() { return mapping.invite().empty(); }));
    EXPECT_NE(std::string::npos, mapping.status().find("changed or expired"));
}

// IPv6 firewall pinholes

namespace {

const Ipv6Address kLoopback6 {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};

RouterGateway gateway6(const FakeRouter &router) {
    RouterGateway gateway;
    gateway.ipv6 = true;
    gateway.address6 = kLoopback6;
    gateway.port = router.port();
    return gateway;
}

} // namespace

TEST(RouterPortMapping, OpensAnIpv6PinholeForItsOwnAddress) {
    FakeRouter router(true);
    if (!router.ready()) {
        GTEST_SKIP() << "no IPv6 loopback";
    }
    {
        RouterPortClient c(gateway6(router), kInternal, {}, patientWaits(), kLoopback6);
        ASSERT_EQ(RouterPortClient::Outcome::Mapped, c.map(600));
        EXPECT_EQ(RouterMethod::Pcp, c.lease().method);
        EXPECT_EQ(kLoopback6, c.lease().externalAddress6);
        EXPECT_EQ(0u, c.lease().externalAddress);
        EXPECT_EQ(kInternal, c.lease().externalPort);
        EXPECT_EQ(kInternal, router.suggestedPorts().front());
        EXPECT_EQ(0, router.addressMismatches.load());
        EXPECT_EQ(RouterPortClient::Outcome::Mapped, c.renew(600));
        EXPECT_EQ(RouterPortClient::Outcome::Mapped, c.checkEpoch(600));
        router.reboot();
        EXPECT_EQ(RouterPortClient::Outcome::Rebooted, c.checkEpoch(600));
        EXPECT_TRUE(router.has(kInternal));
    }
    EXPECT_TRUE(eventually([&]() { return !router.has(kInternal); }));
    EXPECT_EQ(0, router.refusedDeletes.load());
}

TEST(RouterPortMapping, Ipv6GatewayNeverFallsBackToNatPmp) {
    FakeRouter router(true);
    if (!router.ready()) {
        GTEST_SKIP() << "no IPv6 loopback";
    }
    router.speaks = FakeRouter::Speaks::NatPmpOnly;
    RouterPortClient c(gateway6(router), kInternal, {}, patientWaits(), kLoopback6);
    EXPECT_EQ(RouterPortClient::Outcome::Refused, c.map(600));
    EXPECT_EQ(0, router.natPmpAddressRequests.load() + router.natPmpMapRequests.load());
}

TEST(PortMappingFallback, KeepsAnIpv6PinholeAndRemovesItOnStop) {
    FakeRouter router(true);
    if (!router.ready()) {
        GTEST_SKIP() << "no IPv6 loopback";
    }
    auto routes = fakeRoutes(router);
    routes.gateway = []() { return std::optional<RouterGateway>(); }; // no IPv4 route at all
    routes.gateway6 = [gateway = gateway6(router)]() { return std::optional<RouterGateway>(gateway); };
    PortMapping mapping(std::move(routes));
    mapping.start(kInternal, "::1");
    ASSERT_TRUE(eventually([&]() { return mapping.ipv6Pinhole(); }));
    EXPECT_TRUE(router.has(kInternal));
    EXPECT_TRUE(mapping.invite().empty()); // the IPv4 side found no gateway
    router.reboot();
    EXPECT_TRUE(eventually([&]() { return router.has(kInternal); }));
    EXPECT_TRUE(mapping.ipv6Pinhole());
    mapping.stop();
    EXPECT_FALSE(mapping.ipv6Pinhole());
    EXPECT_TRUE(eventually([&]() { return !router.has(kInternal) && router.deletes == 1; }));
}

TEST(PortMappingFallback, DropsAnIpv6PinholeOnAnotherPort) {
    FakeRouter router(true);
    if (!router.ready()) {
        GTEST_SKIP() << "no IPv6 loopback";
    }
    router.pinholePort = 40000; // the invite names the game port: useless
    auto routes = fakeRoutes(router);
    routes.gateway = []() { return std::optional<RouterGateway>(); };
    routes.gateway6 = [gateway = gateway6(router)]() { return std::optional<RouterGateway>(gateway); };
    PortMapping mapping(std::move(routes));
    mapping.start(kInternal, "::1");
    ASSERT_TRUE(eventually([&]() { return router.deletes == 1; }));
    EXPECT_FALSE(mapping.ipv6Pinhole());
    EXPECT_EQ(0u, router.size());
}

TEST(PortMappingFallback, NoIpv6AddressMeansNoPinholeRequest) {
    FakeRouter router(true);
    if (!router.ready()) {
        GTEST_SKIP() << "no IPv6 loopback";
    }
    auto routes = fakeRoutes(router);
    routes.gateway = []() { return std::optional<RouterGateway>(); };
    routes.gateway6 = [gateway = gateway6(router)]() { return std::optional<RouterGateway>(gateway); };
    PortMapping mapping(std::move(routes));
    mapping.start(kInternal);
    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(0, router.pcpRequests.load());
}

// Route tables

TEST(RouterGatewayDiscovery, ParsesLinuxIpv4Routes) {
    const char *table =
        "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"
        "wlan0\t00000000\t0102A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
        "eth0\t00000000\t0101A8C0\t0003\t0\t0\t100\t00000000\t0\t0\t0\n"
        "eth0\t0001A8C0\t00000000\t0001\t0\t0\t100\t00FFFFFF\t0\t0\t0\n"
        "tun0\t00000000\t0900000A\t0001\t0\t0\t0\t00000000\t0\t0\t0\n";
    // Little-endian columns: 0101A8C0 is 192.168.1.1. The lowest metric wins;
    // a default route without RTF_GATEWAY is on-link and has no router.
    EXPECT_EQ(0xc0a80101u, route::parseLinuxIpv4(table).value_or(0));
    EXPECT_FALSE(route::parseLinuxIpv4("Iface\tDestination\n"));
    EXPECT_FALSE(route::parseLinuxIpv4(""));
}

TEST(RouterGatewayDiscovery, ParsesLinuxIpv6Routes) {
    const char *table =
        "fe800000000000000000000000000000 40 00000000000000000000000000000000 00 00000000000000000000000000000000 00000100 00000001 00000000 00000001     eth0\n"
        "00000000000000000000000000000000 00 00000000000000000000000000000000 00 fe800000000000000000000000000002 00000400 00000001 00000000 00450003    wlan0\n"
        "00000000000000000000000000000000 00 00000000000000000000000000000000 00 fe800000000000000000000000000001 00000400 00000001 00000000 00000003     eth0\n"
        "00000000000000000000000000000000 00 00000000000000000000000000000000 00 fe800000000000000000000000000003 00000064 00000001 00000000 00000201     eth1\n"
        "00000000000000000000000000000000 00 00000000000000000000000000000000 00 00000000000000000000000000000000 ffffffff 00000001 00000000 00200200       lo\n"
        "20010db8000000000000000000000000 20 00000000000000000000000000000000 00 fe800000000000000000000000000009 00000001 00000001 00000000 00000003     eth2\n";
    const auto gateway = route::parseLinuxIpv6(table);
    ASSERT_TRUE(gateway);
    // eth1 has a lower metric but is a reject route; wlan0 comes first at
    // the same metric as eth0.
    const Ipv6Address expected {0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2};
    EXPECT_EQ(expected, gateway->address);
    EXPECT_EQ("wlan0", gateway->interfaceName);
    EXPECT_FALSE(route::parseLinuxIpv6("00000000000000000000000000000000 00 garbage\n"));
}

namespace {

// The macOS struct rt_msghdr: u_short msglen, u_char version, u_char type,
// u_short index, (pad), int flags at 8, int addrs at 12, ... 92 bytes, with
// sockaddrs padded to four bytes.
route::BsdLayout macLayout() {
    route::BsdLayout layout;
    layout.headerSize = 92;
    layout.indexOffset = 4;
    layout.flagsOffset = 8;
    layout.addrsOffset = 12;
    layout.align = 4;
    layout.version = 5;
    layout.upFlag = 0x1;
    layout.gatewayFlag = 0x2;
    layout.hostFlag = 0x4;
    layout.scopedFlag = 0x1000000;
    layout.familyInet = 2;
    layout.familyInet6 = 30;
    return layout;
}

// FreeBSD on 64 bits: u_short spare after index, sockaddrs padded to long.
route::BsdLayout freeBsdLayout() {
    route::BsdLayout layout = macLayout();
    layout.headerSize = 152;
    layout.align = 8;
    layout.scopedFlag = 0;
    layout.familyInet6 = 28;
    return layout;
}

using Bytes = std::vector<uint8_t>;

Bytes sockaddrIn(uint32_t address) {
    Bytes sa(16, 0);
    sa[0] = 16;
    sa[1] = 2;
    sa[4] = uint8_t(address >> 24);
    sa[5] = uint8_t(address >> 16);
    sa[6] = uint8_t(address >> 8);
    sa[7] = uint8_t(address);
    return sa;
}

Bytes sockaddrIn6(uint8_t family, const Ipv6Address &address, uint32_t scope = 0) {
    Bytes sa(28, 0);
    sa[0] = 28;
    sa[1] = family;
    std::memcpy(&sa[8], address.data(), 16);
    std::memcpy(&sa[24], &scope, 4);
    return sa;
}

Bytes sockaddrLink() {
    Bytes sa(20, 0);
    sa[0] = 20;
    sa[1] = 18; // AF_LINK
    return sa;
}

// A routing message with DST, GATEWAY and NETMASK (an empty `mask` is a
// zero-length sockaddr; nullopt leaves it out).
Bytes routeMessage(const route::BsdLayout &layout, int flags, uint16_t index, const Bytes &dst, const Bytes &gateway,
                   const std::optional<Bytes> &mask, uint8_t version = 5) {
    Bytes message(layout.headerSize, 0);
    message[2] = version;
    std::memcpy(&message[layout.indexOffset], &index, 2);
    std::memcpy(&message[layout.flagsOffset], &flags, 4);
    const int addrs = mask ? 0x7 : 0x3;
    std::memcpy(&message[layout.addrsOffset], &addrs, 4);
    const auto append = [&](const Bytes &sa) {
        Bytes padded = sa.empty() ? Bytes(1, 0) : sa;
        padded.resize(sa.empty() ? layout.align : (sa.size() + layout.align - 1) / layout.align * layout.align, 0);
        message.insert(message.end(), padded.begin(), padded.end());
    };
    append(dst);
    append(gateway);
    if (mask) {
        append(*mask);
    }
    const auto length = uint16_t(message.size());
    std::memcpy(&message[0], &length, 2);
    return message;
}

Bytes concat(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const auto &part : parts) {
        out.insert(out.end(), part.begin(), part.end());
    }
    return out;
}

} // namespace

TEST(RouterGatewayDiscovery, ParsesBsdIpv4RouteDump) {
    for (const auto &layout : {macLayout(), freeBsdLayout()}) {
        const Bytes zeroMask {}; // sa_len 0: a /0 netmask
        Bytes shortMask {5, 0xff, 0, 0, 0}; // compressed netmask, "/0" up to its length
        shortMask[1] = 0;
        // FreeBSD has no scoped defaults: leave that message out there.
        const auto scopedDefault = layout.scopedFlag
                                       ? routeMessage(layout, 0x3 | layout.scopedFlag, 7, sockaddrIn(0), sockaddrIn(0xac100001), shortMask)
                                       : Bytes {};
        const auto dump = concat({
            // 10.0.0.0/8 via 192.168.1.254: not a default route.
            routeMessage(layout, 0x3, 4, sockaddrIn(0x0a000000), sockaddrIn(0xc0a801fe), Bytes {5, 0, 0, 0, 0xff}),
            // A host route through a gateway.
            routeMessage(layout, 0x7, 4, sockaddrIn(0), sockaddrIn(0xc0a801fd), std::nullopt),
            // An old message version.
            routeMessage(layout, 0x3, 4, sockaddrIn(0), sockaddrIn(0xc0a801fc), zeroMask, 4),
            // A default through an interface (AF_LINK), not a router.
            routeMessage(layout, 0x3, 4, sockaddrIn(0), sockaddrLink(), zeroMask),
            // macOS: a secondary interface's scoped default.
            scopedDefault,
            // The default route.
            routeMessage(layout, 0x3, 4, sockaddrIn(0), sockaddrIn(0xc0a80101), zeroMask),
        });
        const auto gateway = route::parseBsdDump(dump.data(), dump.size(), false, layout);
        ASSERT_TRUE(gateway) << layout.align;
        EXPECT_FALSE(gateway->ipv6);
        EXPECT_EQ(0xc0a80101u, gateway->address);
        EXPECT_EQ(5351, gateway->port);

        // Only the scoped one: better than nothing (on FreeBSD the flag is 0,
        // so it is simply the default).
        const auto scopedOnly = routeMessage(layout, 0x3 | layout.scopedFlag, 7, sockaddrIn(0), sockaddrIn(0xac100001), zeroMask);
        EXPECT_EQ(0xac100001u, route::parseBsdDump(scopedOnly.data(), scopedOnly.size(), false, layout)->address);
        // An IPv6 lookup ignores IPv4 routes.
        EXPECT_FALSE(route::parseBsdDump(dump.data(), dump.size(), true, layout));
    }
}

TEST(RouterGatewayDiscovery, ParsesBsdIpv6RouteDumpWithEmbeddedScope) {
    const auto layout = macLayout();
    const Ipv6Address any {};
    // KAME: fe80:4::1 means fe80::1 on interface 4.
    const Ipv6Address embedded {0xfe, 0x80, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    const auto dump = routeMessage(layout, 0x3, 9, sockaddrIn6(30, any), sockaddrIn6(30, embedded), Bytes {});
    const auto gateway = route::parseBsdDump(dump.data(), dump.size(), true, layout);
    ASSERT_TRUE(gateway);
    EXPECT_TRUE(gateway->ipv6);
    const Ipv6Address clean {0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    EXPECT_EQ(clean, gateway->address6);
    EXPECT_EQ(4u, gateway->scope);

    // An explicit sin6_scope_id wins; with neither, the route's interface.
    const auto explicitScope = routeMessage(layout, 0x3, 9, sockaddrIn6(30, any), sockaddrIn6(30, clean, 6), Bytes {});
    EXPECT_EQ(6u, route::parseBsdDump(explicitScope.data(), explicitScope.size(), true, layout)->scope);
    const auto fromIndex = routeMessage(layout, 0x3, 9, sockaddrIn6(30, any), sockaddrIn6(30, clean), Bytes {});
    EXPECT_EQ(9u, route::parseBsdDump(fromIndex.data(), fromIndex.size(), true, layout)->scope);
    // A global next hop has no scope.
    const Ipv6Address global {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    const auto globalHop = routeMessage(layout, 0x3, 9, sockaddrIn6(30, any), sockaddrIn6(30, global), Bytes {});
    EXPECT_EQ(0u, route::parseBsdDump(globalHop.data(), globalHop.size(), true, layout)->scope);
    // The wrong family value (FreeBSD's AF_INET6 on macOS) is not IPv6 here.
    const auto otherFamily = routeMessage(layout, 0x3, 9, sockaddrIn6(28, any), sockaddrIn6(28, clean), Bytes {});
    EXPECT_FALSE(route::parseBsdDump(otherFamily.data(), otherFamily.size(), true, layout));
}

TEST(RouterGatewayDiscovery, RejectsTruncatedBsdDumps) {
    const auto layout = macLayout();
    const auto good = routeMessage(layout, 0x3, 4, sockaddrIn(0), sockaddrIn(0xc0a80101), Bytes {});
    for (size_t size : {size_t(0), size_t(3), size_t(50), good.size() - 1}) {
        EXPECT_FALSE(route::parseBsdDump(good.data(), size, false, layout)) << size;
    }
    // A message that claims more sockaddrs than it holds.
    auto lying = good;
    const int addrs = 0xff;
    std::memcpy(&lying[layout.addrsOffset], &addrs, 4);
    EXPECT_FALSE(route::parseBsdDump(lying.data(), lying.size(), false, layout));
    // A header smaller than the layout's fields.
    auto broken = layout;
    broken.headerSize = 8;
    EXPECT_FALSE(route::parseBsdDump(good.data(), good.size(), false, broken));
}

TEST(PortMappingFallback, StopRightAfterTheCreateLeavesNoMapping) {
    FakeRouter router;
    router.replyDelayMs = 300;
    auto routes = fakeRoutes(router);
    routes.waits = {5s};
    {
        PortMapping mapping(std::move(routes));
        mapping.start(kInternal);
        ASSERT_TRUE(eventually([&]() { return router.pcpRequests > 0; }));
        mapping.stop();
        EXPECT_TRUE(mapping.invite().empty());
    }
    EXPECT_TRUE(eventually([&]() { return !router.has(kInternal) && router.deletes == 1; }));
}
