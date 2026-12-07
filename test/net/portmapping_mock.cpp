/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/portmapping.h"
#include <miniupnpc/miniupnpc.h>
#include <miniupnpc/upnpcommands.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using reone::net::PortMapping;
using reone::net::PortMappingRoutes;
using reone::net::RouterGateway;
using reone::net::UpnpSlotState;
using reone::net::chooseFreeExternalPort;
using reone::net::isSupportedUpnpService;

// UPnP only: the PCP/NAT-PMP fallback finds no gateway, so no real router is asked.
// A lease second lasts 100 ms here, so the fake router's 20 second lease is renewed
// after 1 s of real time instead of 10 s. The lease arithmetic is the same.
PortMappingRoutes upnpOnly() {
    PortMappingRoutes routes;
    routes.gateway = []() { return std::optional<RouterGateway>(); };
    routes.gateway6 = []() { return std::optional<RouterGateway>(); };
    routes.leaseSecond = 100ms;
    return routes;
}

// Keep checks active in release CI. Every MiniUPnPc call below is a fake.
#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "Port mapping check failed: " << #condition << '\n'; \
        std::abort(); \
    } \
} while (false)

enum class Router {
    Finite,
    Permanent,
    Foreign,
    Private,
    Pending,
    V1Fallback,
    V1PppFallback,
    V1AllOccupied,
    V1Permanent,
    V1AuthError,
    V2AddAnyFailsFallback,
    Ipv6Pinhole,
    Ipv6PinholeIpv4SsdpFallback,
    UpnpDisabled
};

Router mode;
std::mutex mockMutex;
std::atomic_int discoverCalls {0};
std::atomic_int adds {0};
std::atomic_int v1Creates {0};
std::atomic_int renewals {0};
std::atomic_int deletes {0};
std::atomic_int pinholeAdds {0};
std::atomic_int pinholeUpdates {0};
std::atomic_int pinholeDeletes {0};
std::atomic_int pinholeV6Attempts {0};
std::atomic_int pinholeV4Attempts {0};
std::atomic_bool releaseAdd {false};
std::string owner;
std::string mappedPort;
int probeIndex {0};
int v1AddAttempts {0};
std::set<std::string> occupiedPorts;
std::set<std::string> errorPorts;
std::set<std::string> probedFreePorts;
UPNPDev fakeDevice {};
UPNPDev fakeV1Device {};
UPNPDev fakePinholeDevice {};
char controlUrl[] = "mock";
char controlUrl6fc[] = "mock6fc";
constexpr char kIgdV1Device[] = "urn:schemas-upnp-org:device:InternetGatewayDevice:1";
constexpr char kWanIpV2[] = "urn:schemas-upnp-org:service:WANIPConnection:2";
constexpr char kWanIpV1[] = "urn:schemas-upnp-org:service:WANIPConnection:1";
constexpr char kWanPppV1[] = "urn:schemas-upnp-org:service:WANPPPConnection:1";
constexpr char kWanIpv6FcV1[] = "urn:schemas-upnp-org:service:WANIPv6FirewallControl:1";
constexpr char kPinholeId[] = "42";

bool hasDeviceType(const char *const deviceTypes[], const char *target) {
    for (int i = 0; deviceTypes && deviceTypes[i]; ++i) {
        if (std::strcmp(deviceTypes[i], target) == 0) {
            return true;
        }
    }
    return false;
}

UPNPDev *upnpDiscoverDevices(const char *const deviceTypes[], int, const char *, const char *, int, int ipv6,
                            unsigned char, int *, int) {
    ++discoverCalls;
    if (hasDeviceType(deviceTypes, kWanIpv6FcV1)) {
        if (mode == Router::Ipv6Pinhole) {
            if (ipv6 == 1) {
                ++pinholeV6Attempts;
                return &fakePinholeDevice;
            }
            return nullptr;
        }
        if (mode == Router::Ipv6PinholeIpv4SsdpFallback) {
            if (ipv6 == 1) {
                ++pinholeV6Attempts;
                return nullptr;
            }
            ++pinholeV4Attempts;
            return &fakePinholeDevice;
        }
        return nullptr;
    }

    if (mode == Router::Ipv6Pinhole || mode == Router::Ipv6PinholeIpv4SsdpFallback || mode == Router::UpnpDisabled) {
        return nullptr;
    }
    const bool v1Query = hasDeviceType(deviceTypes, kIgdV1Device);
    if (mode == Router::V1Fallback || mode == Router::V1PppFallback || mode == Router::V1AllOccupied ||
        mode == Router::V1Permanent || mode == Router::V1AuthError) {
        return v1Query ? &fakeV1Device : nullptr;
    }
    if (mode == Router::V2AddAnyFailsFallback) {
        return v1Query ? nullptr : &fakeDevice;
    }
    return v1Query ? nullptr : &fakeDevice;
}

void freeUPNPDevlist(UPNPDev *) {}
void FreeUPNPUrls(UPNPUrls *) {}

int UPNP_GetValidIGD(UPNPDev *devlist, UPNPUrls *urls, IGDdatas *data,
                     char *local, int
#if MINIUPNPC_API_VERSION >= 18
                     , char *external, int
#endif
                     ) {
    if (devlist == &fakePinholeDevice) {
        urls->controlURL = nullptr;
        urls->controlURL_6FC = controlUrl6fc;
        std::strcpy(data->IPv6FC.servicetype, kWanIpv6FcV1);
        std::strcpy(local, "192.168.1.10");
#if MINIUPNPC_API_VERSION >= 18
        std::strcpy(external, mode == Router::Ipv6PinholeIpv4SsdpFallback ? "100.70.1.1" : "8.8.4.4");
        return mode == Router::Ipv6PinholeIpv4SsdpFallback ? 2 : 1;
#else
        return 1;
#endif
    }
    if (devlist == &fakeV1Device) {
        urls->controlURL = controlUrl;
        std::strcpy(data->first.servicetype, mode == Router::V1PppFallback ? kWanPppV1 : kWanIpV1);
        std::strcpy(local, "192.168.1.10");
#if MINIUPNPC_API_VERSION >= 18
        std::strcpy(external, "8.8.4.4");
#endif
        return 1;
    }
    urls->controlURL = controlUrl;
    std::strcpy(data->first.servicetype, kWanIpV2);
    std::strcpy(local, "192.168.1.10");
#if MINIUPNPC_API_VERSION >= 18
    std::strcpy(external, mode == Router::Private ? "100.70.1.1" : "8.8.4.4");
#endif
    return 1;
}

int UPNP_GetExternalIPAddress(const char *, const char *, char *external) {
    std::strcpy(external, mode == Router::Private ? "100.70.1.1" : "8.8.4.4");
    return 0;
}

int UPNP_AddAnyPortMapping(const char *, const char *, const char *externalPort, const char *internalPort,
                           const char *local, const char *description, const char *protocol,
                           const char *, const char *duration, char *reservedPort) {
    CHECK(std::strcmp(externalPort, "0") == 0);
    CHECK(std::strcmp(internalPort, "27015") == 0);
    CHECK(std::strcmp(local, "192.168.1.10") == 0);
    CHECK(std::strcmp(protocol, "UDP") == 0);
    CHECK(std::strcmp(duration, "600") == 0);
    ++adds;
    if (mode == Router::V2AddAnyFailsFallback) {
        return 401;
    }
    {
        std::lock_guard lock(mockMutex);
        owner = description;
        mappedPort = "49155";
    }
    while (mode == Router::Pending && !releaseAdd) {
        std::this_thread::sleep_for(5ms);
    }
    std::strcpy(reservedPort, "49155");
    return 0;
}

int UPNP_GetSpecificPortMappingEntry(const char *, const char *, const char *externalPort,
                                    const char *protocol, const char *, char *client, char *internalPort,
                                    char *description, char *enabled, char *duration) {
    CHECK(std::strcmp(protocol, "UDP") == 0);
    std::lock_guard lock(mockMutex);
    if (!mappedPort.empty() && mappedPort == externalPort) {
        std::strcpy(client, "192.168.1.10");
        std::strcpy(internalPort, "27015");
        std::strcpy(description, mode == Router::Foreign ? "Another application" : owner.c_str());
        std::strcpy(enabled, "1");
        std::strcpy(duration, (mode == Router::Permanent || mode == Router::V1Permanent) ? "0" : "20");
        return UPNPCOMMAND_SUCCESS;
    }
    if (mode == Router::V1AllOccupied) {
        occupiedPorts.insert(externalPort);
        std::strcpy(client, "192.168.1.99");
        std::strcpy(internalPort, "5000");
        std::strcpy(description, "Other app");
        std::strcpy(enabled, "1");
        std::strcpy(duration, "3600");
        return UPNPCOMMAND_SUCCESS;
    }
    if (mode == Router::V1Fallback) {
        const int idx = probeIndex++;
        if (idx < 2) {
            occupiedPorts.insert(externalPort);
            std::strcpy(client, "192.168.1.99");
            std::strcpy(internalPort, "5000");
            std::strcpy(description, "Other app");
            std::strcpy(enabled, "1");
            std::strcpy(duration, "3600");
            return UPNPCOMMAND_SUCCESS;
        }
        if (idx == 2) {
            errorPorts.insert(externalPort);
            return UPNPCOMMAND_HTTP_ERROR;
        }
        probedFreePorts.insert(externalPort);
        return 714;
    }
    if (mode == Router::V1PppFallback || mode == Router::V1Permanent || mode == Router::V1AuthError ||
        mode == Router::V2AddAnyFailsFallback) {
        probedFreePorts.insert(externalPort);
        return 714;
    }
    CHECK(false);
    return 714;
}

int UPNP_AddPortMapping(const char *, const char *, const char *externalPort, const char *internalPort,
                       const char *local, const char *description, const char *protocol,
                       const char *, const char *duration) {
    CHECK(std::strcmp(internalPort, "27015") == 0);
    CHECK(std::strcmp(local, "192.168.1.10") == 0);
    CHECK(std::strcmp(protocol, "UDP") == 0);
    CHECK(std::strcmp(duration, "600") == 0);
    std::lock_guard lock(mockMutex);
    if (!mappedPort.empty() && mappedPort == externalPort) {
        CHECK(owner == description);
        ++renewals;
        return UPNPCOMMAND_SUCCESS;
    }
    // Safe IGD v1 invariant: never add on a port that was occupied, errored, or not probed free!
    CHECK(occupiedPorts.count(externalPort) == 0);
    CHECK(errorPorts.count(externalPort) == 0);
    CHECK(probedFreePorts.count(externalPort) == 1);
    const int extNum = std::atoi(externalPort);
    CHECK(extNum >= 49152 && extNum <= 65000);
    if (mode == Router::V1AuthError) {
        ++v1AddAttempts;
        return 606; // Action not authorized
    }
    if (mode == Router::V1Fallback && v1AddAttempts == 0) {
        ++v1AddAttempts;
        return 718; // ConflictInMappingEntry
    }
    ++v1AddAttempts;
    owner = description;
    mappedPort = externalPort;
    ++v1Creates;
    return UPNPCOMMAND_SUCCESS;
}

int UPNP_DeletePortMapping(const char *, const char *, const char *externalPort,
                          const char *protocol, const char *) {
    CHECK(std::strcmp(protocol, "UDP") == 0);
    std::lock_guard lock(mockMutex);
    CHECK(!mappedPort.empty() && mappedPort == externalPort);
    mappedPort.clear();
    ++deletes;
    return 0;
}

int UPNP_AddPinhole(const char *controlURL, const char *servicetype,
                    const char *remoteHost, const char *remotePort,
                    const char *intClient, const char *intPort,
                    const char *proto, const char *leaseTime,
                    char *uniqueID) {
    CHECK(std::strcmp(controlURL, controlUrl6fc) == 0);
    CHECK(std::strcmp(servicetype, kWanIpv6FcV1) == 0);
    CHECK(std::strcmp(remoteHost, "") == 0);
    CHECK(std::strcmp(remotePort, "0") == 0);
    CHECK(std::strcmp(intClient, "2001:db8::42") == 0);
    CHECK(std::strcmp(intPort, "27015") == 0);
    CHECK(std::strcmp(proto, "17") == 0);
    CHECK(std::strcmp(leaseTime, "600") == 0);
    std::strcpy(uniqueID, kPinholeId);
    ++pinholeAdds;
    return UPNPCOMMAND_SUCCESS;
}

int UPNP_UpdatePinhole(const char *controlURL, const char *servicetype,
                       const char *uniqueID, const char *leaseTime) {
    CHECK(std::strcmp(controlURL, controlUrl6fc) == 0);
    CHECK(std::strcmp(servicetype, kWanIpv6FcV1) == 0);
    CHECK(std::strcmp(uniqueID, kPinholeId) == 0);
    CHECK(std::strcmp(leaseTime, "600") == 0);
    ++pinholeUpdates;
    return UPNPCOMMAND_SUCCESS;
}

int UPNP_DeletePinhole(const char *controlURL, const char *servicetype,
                       const char *uniqueID) {
    CHECK(std::strcmp(controlURL, controlUrl6fc) == 0);
    CHECK(std::strcmp(servicetype, kWanIpv6FcV1) == 0);
    CHECK(std::strcmp(uniqueID, kPinholeId) == 0);
    ++pinholeDeletes;
    return UPNPCOMMAND_SUCCESS;
}

template <typename Predicate>
void until(Predicate predicate, std::chrono::seconds timeout = 5s) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!predicate() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(10ms);
    }
    CHECK(predicate());
}

void begin(Router scenario) {
    std::lock_guard lock(mockMutex);
    mode = scenario;
    discoverCalls = 0;
    adds = v1Creates = renewals = deletes = 0;
    pinholeAdds = pinholeUpdates = pinholeDeletes = 0;
    pinholeV6Attempts = pinholeV4Attempts = 0;
    releaseAdd = false;
    owner.clear();
    mappedPort.clear();
    probeIndex = 0;
    v1AddAttempts = 0;
    occupiedPorts.clear();
    errorPorts.clear();
    probedFreePorts.clear();
}

void testUpnpHelpers() {
    // IGD v2 is always accepted; IGD v1 services only when allowV1 is true.
    CHECK(isSupportedUpnpService(kWanIpV2, false));
    CHECK(isSupportedUpnpService(kWanIpV2, true));
    CHECK(!isSupportedUpnpService(kWanIpV1, false));
    CHECK(isSupportedUpnpService(kWanIpV1, true));
    CHECK(!isSupportedUpnpService(kWanPppV1, false));
    CHECK(isSupportedUpnpService(kWanPppV1, true));

    // Bogus and unrelated service types are always rejected.
    for (const char *bogus : {"", "WANIPConnection:1", "WANIPConnection:2",
                              "urn:schemas-upnp-org:service:WANCommonInterfaceConfig:1",
                              "urn:schemas-upnp-org:service:WANIPv6FirewallControl:1",
                              "urn:schemas-upnp-org:service:WANIPConnection:3",
                              "urn:schemas-upnp-org:service:WANPPPConnection:2"}) {
        CHECK(!isSupportedUpnpService(bogus, false));
        CHECK(!isSupportedUpnpService(bogus, true));
    }

    // chooseFreeExternalPort skips Occupied and Error slots, picks only confirmed Free in [49152, 65000].
    {
        std::vector<uint16_t> probed;
        std::set<uint16_t> unique;
        const uint16_t chosen = chooseFreeExternalPort(
            [&](uint16_t port) {
                CHECK(port >= 49152 && port <= 65000);
                CHECK(unique.insert(port).second);
                probed.push_back(port);
                if (probed.size() <= 2) {
                    return UpnpSlotState::Occupied;
                }
                if (probed.size() <= 4) {
                    return UpnpSlotState::Error;
                }
                return UpnpSlotState::Free;
            },
            1234, 8);
        CHECK(chosen != 0);
        CHECK(chosen == probed.back());
        CHECK(probed.size() == 5);
    }

    // Never clobbers when every candidate is Occupied.
    for (uint16_t seed : {uint16_t(0), uint16_t(1), uint16_t(15848), uint16_t(65535)}) {
        std::set<uint16_t> unique;
        const uint16_t chosen = chooseFreeExternalPort(
            [&](uint16_t port) {
                CHECK(port >= 49152 && port <= 65000);
                CHECK(unique.insert(port).second);
                return UpnpSlotState::Occupied;
            },
            seed, 8);
        CHECK(chosen == 0);
        CHECK(unique.size() == 8);
    }

    // Never assumes a port is free when every probe errors.
    {
        int calls = 0;
        const uint16_t chosen = chooseFreeExternalPort(
            [&](uint16_t port) {
                CHECK(port >= 49152 && port <= 65000);
                ++calls;
                return UpnpSlotState::Error;
            },
            42, 6);
        CHECK(chosen == 0);
        CHECK(calls == 6);
    }

    // Invalid maxTries or empty probe callback safely returns 0.
    CHECK(chooseFreeExternalPort({}, 10, 8) == 0);
    CHECK(chooseFreeExternalPort([](uint16_t) { return UpnpSlotState::Free; }, 10, 0) == 0);
    CHECK(chooseFreeExternalPort([](uint16_t) { return UpnpSlotState::Free; }, 10, -3) == 0);
}

int main() {
    testUpnpHelpers();

    // Existing IGD v2 scenarios.
    begin(Router::Finite);
    {
        PortMapping m(upnpOnly());
        m.start(27015);
        until([&]() { return m.invite() == "BOTF-8.8.4.4:49155"; });
        m.start(27015);
        until([]() { return renewals == 1; }, 15s);
        CHECK(adds == 1);
        m.stop();
        CHECK(m.invite().empty());
        CHECK(m.status().empty());
    }
    CHECK(deletes == 1);
    for (auto scenario : {Router::Permanent, Router::Foreign, Router::Private}) {
        begin(scenario);
        {
            PortMapping m(upnpOnly());
            m.start(27015);
            until([&]() { return m.status().find("Tailscale") != std::string::npos; });
            CHECK(m.invite().empty());
        }
        CHECK(adds == (scenario == Router::Private ? 0 : 1));
        CHECK(deletes == (scenario == Router::Permanent ? 1 : 0));
    }
    begin(Router::Pending);
    {
        PortMapping m(upnpOnly());
        m.start(27015);
        until([]() { return adds == 1; });
        const auto before = std::chrono::steady_clock::now();
        m.stop();
        CHECK(std::chrono::steady_clock::now() - before < 2s);
        CHECK(m.status().empty() && m.invite().empty());
        releaseAdd = true;
    }
    CHECK(deletes == 1);

    // Safe UPnP IGD v1 fallback: skips occupied/erroring slots, retries conflict 718, renews, and cleans up.
    begin(Router::V1Fallback);
    {
        PortMapping m(upnpOnly());
        m.start(27015);
        until([&]() { return !m.invite().empty(); });
        std::string expectedInvite;
        {
            std::lock_guard lock(mockMutex);
            expectedInvite = "BOTF-8.8.4.4:" + mappedPort;
            CHECK(occupiedPorts.size() == 2);
            CHECK(errorPorts.size() == 1);
            CHECK(probedFreePorts.size() == 2);
        }
        CHECK(m.invite() == expectedInvite);
        CHECK(adds == 0);
        CHECK(v1Creates == 1);
        until([]() { return renewals == 1; }, 15s);
        m.stop();
        CHECK(m.invite().empty());
    }
    CHECK(deletes == 1);

    // Safe UPnP IGD v1 fallback over WANPPPConnection:1.
    begin(Router::V1PppFallback);
    {
        PortMapping m(upnpOnly());
        m.start(27015);
        until([&]() { return !m.invite().empty(); });
        CHECK(adds == 0);
        CHECK(v1Creates == 1);
        m.stop();
    }
    CHECK(deletes == 1);

    // IGD v1 with all candidate slots occupied: never calls AddPortMapping.
    begin(Router::V1AllOccupied);
    {
        PortMapping m(upnpOnly());
        m.start(27015);
        until([&]() { return m.status().find("Tailscale") != std::string::npos; });
        CHECK(m.invite().empty());
    }
    CHECK(v1Creates == 0);
    CHECK(deletes == 0);

    // IGD v1 router that ignores finite lease (returns 0): rejected and deleted.
    begin(Router::V1Permanent);
    {
        PortMapping m(upnpOnly());
        m.start(27015);
        until([&]() { return m.status().find("Tailscale") != std::string::npos; });
        CHECK(m.invite().empty());
    }
    CHECK(v1Creates == 1);
    CHECK(deletes == 1);

    // IGD v1 router that returns a non-conflict error (606): stops immediately instead of retrying 8 ports.
    begin(Router::V1AuthError);
    {
        PortMapping m(upnpOnly());
        m.start(27015);
        until([&]() { return m.status().find("Tailscale") != std::string::npos; });
        CHECK(m.invite().empty());
    }
    CHECK(v1AddAttempts == 1);
    CHECK(v1Creates == 0);
    CHECK(deletes == 0);

    // IGD v2 router where AddAnyPortMapping fails (e.g. 401): falls back safely to probe + AddPortMapping.
    begin(Router::V2AddAnyFailsFallback);
    {
        PortMapping m(upnpOnly());
        m.start(27015);
        until([&]() { return !m.invite().empty(); });
        CHECK(adds == 1);
        CHECK(v1Creates == 1);
        m.stop();
    }
    CHECK(deletes == 1);

    // IPv6 UPnP WANIPv6FirewallControl:1 pinhole fallback, renewal, and cleanup.
    begin(Router::Ipv6Pinhole);
    {
        auto routes = upnpOnly();
        routes.leaseSecond = 2ms; // 600 * 2 ms = 1200 ms lease, renews at 600 ms
        PortMapping m(std::move(routes));
        m.start(27015, "2001:db8::42");
        until([&]() { return m.ipv6Pinhole(); });
        CHECK(pinholeAdds == 1);
        CHECK(pinholeV6Attempts == 1);
        until([]() { return pinholeUpdates >= 1; }, 10s);
        m.stop();
        CHECK(!m.ipv6Pinhole());
    }
    CHECK(pinholeDeletes == 1);

    // IPv6 UPnP pinhole falls back from IPv6 SSDP to IPv4 SSDP and works under CGNAT IPv4.
    begin(Router::Ipv6PinholeIpv4SsdpFallback);
    {
        auto routes = upnpOnly();
        routes.leaseSecond = 2ms;
        PortMapping m(std::move(routes));
        m.start(27015, "2001:db8::42");
        until([&]() { return m.ipv6Pinhole(); });
        CHECK(pinholeV6Attempts == 1);
        CHECK(pinholeV4Attempts == 1);
        CHECK(pinholeAdds == 1);
        m.stop();
        CHECK(!m.ipv6Pinhole());
    }
    CHECK(pinholeDeletes == 1);

    // When _routes.upnp == false, NO UPnP discovery runs for either IPv4 or IPv6.
    begin(Router::UpnpDisabled);
    {
        auto routes = upnpOnly();
        routes.upnp = false;
        PortMapping m(std::move(routes));
        m.start(27015, "2001:db8::42");
        until([&]() { return !m.discovering(); });
        std::this_thread::sleep_for(100ms);
        CHECK(!m.ipv6Pinhole());
        CHECK(m.invite().empty());
        m.stop();
    }
    CHECK(discoverCalls == 0);

    std::cout << "PASS: UPnP helpers, IGD v2/v1 safe fallback, IPv6 firewall pinhole fallback, and disabled-UPnP guard\n";
}
