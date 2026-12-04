/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/portmapping.h"
#include <miniupnpc/miniupnpc.h>
#include <miniupnpc/upnpcommands.h>

#include <atomic>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

using namespace std::chrono_literals;
using reone::net::PortMapping;
using reone::net::PortMappingRoutes;
using reone::net::RouterGateway;

// UPnP only: the PCP/NAT-PMP fallback finds no gateway, so no real router is asked.
// A lease second lasts 100 ms here, so the fake router's 20 second lease is renewed
// after 1 s of real time instead of 10 s. The lease arithmetic is the same.
PortMappingRoutes upnpOnly() {
    PortMappingRoutes routes;
    routes.gateway = []() { return std::optional<RouterGateway>(); };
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

enum class Router { Finite, Permanent, Foreign, Private, Pending };
Router mode;
std::atomic_int adds {0};
std::atomic_int renewals {0};
std::atomic_int deletes {0};
std::atomic_bool releaseAdd {false};
std::string owner;
UPNPDev fakeDevice {};
char controlUrl[] = "mock";
constexpr char service[] = "urn:schemas-upnp-org:service:WANIPConnection:2";

UPNPDev *upnpDiscoverDevices(const char *const[], int, const char *, const char *, int, int,
                            unsigned char, int *, int) {
    return &fakeDevice;
}
void freeUPNPDevlist(UPNPDev *) {}
void FreeUPNPUrls(UPNPUrls *) {}
int UPNP_GetValidIGD(UPNPDev *, UPNPUrls *urls, IGDdatas *data,
                     char *local, int
#if MINIUPNPC_API_VERSION >= 18
                     , char *external, int
#endif
                     ) {
    urls->controlURL = controlUrl;
    std::strcpy(data->first.servicetype, service);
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
    owner = description;
    ++adds;
    while (mode == Router::Pending && !releaseAdd) {
        std::this_thread::sleep_for(5ms);
    }
    std::strcpy(reservedPort, "49155");
    return 0;
}
int UPNP_GetSpecificPortMappingEntry(const char *, const char *, const char *externalPort,
                                    const char *protocol, const char *, char *client, char *internalPort,
                                    char *description, char *enabled, char *duration) {
    CHECK(std::strcmp(externalPort, "49155") == 0);
    CHECK(std::strcmp(protocol, "UDP") == 0);
    std::strcpy(client, "192.168.1.10");
    std::strcpy(internalPort, "27015");
    std::strcpy(description, mode == Router::Foreign ? "Another application" : owner.c_str());
    std::strcpy(enabled, "1");
    std::strcpy(duration, mode == Router::Permanent ? "0" : "20");
    return 0;
}
int UPNP_AddPortMapping(const char *, const char *, const char *externalPort, const char *internalPort,
                       const char *local, const char *description, const char *protocol,
                       const char *, const char *duration) {
    CHECK(std::strcmp(externalPort, "49155") == 0);
    CHECK(std::strcmp(internalPort, "27015") == 0);
    CHECK(std::strcmp(local, "192.168.1.10") == 0);
    CHECK(owner == description);
    CHECK(std::strcmp(protocol, "UDP") == 0);
    CHECK(std::strcmp(duration, "600") == 0);
    ++renewals;
    return 0;
}
int UPNP_DeletePortMapping(const char *, const char *, const char *externalPort,
                          const char *protocol, const char *) {
    CHECK(std::strcmp(externalPort, "49155") == 0);
    CHECK(std::strcmp(protocol, "UDP") == 0);
    ++deletes;
    return 0;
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
    mode = scenario;
    adds = renewals = deletes = 0;
    releaseAdd = false;
}

int main() {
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
    std::cout << "PASS: assigned external port, finite renewal, permanent/private/foreign rejection, asynchronous stop, and owned cleanup\n";
}
