/* Copyright (c) 2026 The reone project contributors */

// PCP and NAT-PMP port mapping against a fake gateway on loopback. Nothing
// here discovers or touches a real router.

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "reone/net/portmapping.h"
#include "reone/net/routermapping.h"

#include "fakerouter.h"

using namespace std::chrono_literals;
using namespace reone::net;
using reone::net::test::FakeRouter;

namespace {

constexpr uint16_t kInternal = 27015;
constexpr uint32_t kLoopback = 0x7f000001;

RouterPortClient::Waits fastWaits() {
    return {50ms, 100ms, 150ms};
}

RouterPortClient client(const FakeRouter &router, std::function<bool()> cancelled = {}) {
    return RouterPortClient({kLoopback, router.port()}, kInternal, std::move(cancelled), fastWaits());
}

template <typename Predicate>
bool eventually(Predicate predicate, std::chrono::milliseconds timeout = 3s) {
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
    EXPECT_EQ(1, router.deletes.load());
    EXPECT_FALSE(router.has(kInternal));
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
    EXPECT_EQ(1, router.deletes.load());
    EXPECT_EQ(0u, router.size());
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
    auto c = client(router);
    const auto before = std::chrono::steady_clock::now();
    EXPECT_EQ(RouterPortClient::Outcome::NoAnswer, c.map(600));
    const auto took = std::chrono::steady_clock::now() - before;
    EXPECT_GE(took, 400ms); // 300 ms of PCP and 150 ms of NAT-PMP
    EXPECT_LT(took, 1500ms);
}

TEST(RouterPortMapping, NoListenerFallsBack) {
    uint16_t port;
    {
        FakeRouter closed;
        port = closed.port();
    }
    RouterPortClient c({kLoopback, port}, kInternal, {}, fastWaits());
    const auto before = std::chrono::steady_clock::now();
    EXPECT_EQ(RouterPortClient::Outcome::NoAnswer, c.map(600));
    EXPECT_LT(std::chrono::steady_clock::now() - before, 1500ms);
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

TEST(RouterPortMapping, MalformedRepliesAloneCreateNothing) {
    FakeRouter router;
    router.junkOnly = true;
    {
        auto c = client(router);
        EXPECT_EQ(RouterPortClient::Outcome::NoAnswer, c.map(600));
    }
    // The fake made a mapping it never confirmed. The client did not own it,
    // so it sent no delete.
    EXPECT_EQ(0, router.deletes.load() + router.refusedDeletes.load());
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
    EXPECT_EQ(1, router.deletes.load());
    EXPECT_EQ(0, router.refusedDeletes.load());
    EXPECT_TRUE(router.has(kInternal + 1));
    EXPECT_FALSE(router.has(kInternal));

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
    EXPECT_EQ(1, router.deletes.load()); // still ours, still removed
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
    EXPECT_LT(std::chrono::steady_clock::now() - before, 1s);
    canceller.join();
}

namespace {

PortMappingRoutes fakeRoutes(const FakeRouter &router) {
    PortMappingRoutes routes;
    routes.upnp = false;
    const auto port = router.port();
    routes.gateway = [port]() { return std::optional<RouterGateway>(RouterGateway {kLoopback, port}); };
    routes.waits = fastWaits();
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
    EXPECT_EQ(1, router.deletes.load()); // destruction joins the worker after cleanup
}

TEST(PortMappingFallback, SilentGatewaySuggestsTailscale) {
    FakeRouter router;
    router.speaks = FakeRouter::Speaks::Silent;
    PortMapping mapping(fakeRoutes(router));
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
    EXPECT_LT(std::chrono::steady_clock::now() - before, 1s);
}
