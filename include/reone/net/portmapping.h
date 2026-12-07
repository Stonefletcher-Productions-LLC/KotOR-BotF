/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "reone/net/routermapping.h"

namespace reone::net {

enum class UpnpSlotState {
    Free,
    Occupied,
    Error
};

// Returns true when `serviceType` is a supported UPnP WAN connection service:
// WANIPConnection:2 always; WANIPConnection:1 and WANPPPConnection:1 when `allowV1` is true.
bool isSupportedUpnpService(std::string_view serviceType, bool allowV1);

// Selects an unoccupied external UDP port in [49152, 65000] by probing up to
// `maxTries` distinct candidate ports derived from `seed`. Only returns a port
// whose probe explicitly reports UpnpSlotState::Free; returns 0 if none is
// confirmed free.
uint16_t chooseFreeExternalPort(const std::function<UpnpSlotState(uint16_t)> &probe, uint16_t seed, int maxTries = 8);

// Which router protocols to try, and where. Tests point these at a fake
// gateway; CI must never discover or modify a real one.
struct PortMappingRoutes {
    bool upnp {true};
    std::function<std::optional<RouterGateway>()> gateway {findDefaultGateway};
    // The IPv6 PCP server for a firewall pinhole.
    std::function<std::optional<RouterGateway>()> gateway6 {findDefaultGatewayV6};
    RouterPortClient::Waits waits {RouterPortClient::defaultWaits()};
    // How often to ask a PCP or NAT-PMP gateway for its epoch between
    // renewals, so a restarted router gets our mapping back quickly.
    std::chrono::milliseconds epochCheck {std::chrono::seconds(30)};
    // How long one second of a router lease lasts on this machine's clock.
    // Tests shorten it so that a renewal at half the lease comes round quickly.
    std::chrono::steady_clock::duration leaseSecond {std::chrono::seconds(1)};
};

// Owned by the game across host sessions. Router requests run on a worker:
// UPnP IGD v2 first when built in, then safe UPnP IGD v1 fallback, then PCP,
// then NAT-PMP. When start() gets the host's global IPv6 address, a second
// worker asks the IPv6 gateway for a PCP firewall pinhole for the same port,
// falling back to UPnP WANIPv6FirewallControl:1 when enabled.
// stop() clears the invite immediately and schedules lease cleanup.
class PortMapping {
public:
    PortMapping() = default;
    explicit PortMapping(PortMappingRoutes routes) :
        _routes(std::move(routes)) {
    }
    ~PortMapping();
    PortMapping(const PortMapping &) = delete;
    PortMapping &operator=(const PortMapping &) = delete;

    // `ipv6` is the global address an IPv6 invite names, or empty.
    void start(uint16_t port, const std::string &ipv6 = {});
    void stop();
    bool discovering() const;
    std::string invite() const;
    std::string status() const;
    // Whether the IPv6 firewall currently holds a pinhole for the port.
    bool ipv6Pinhole() const;

private:
    void run();
    void runPinhole();
    // Fallback: no invite was published, so the next route may try.
    enum class Attempt {
        Fallback,
        Done
    };

    void mapPort(uint16_t port, uint64_t request);
    Attempt mapWithUpnp(uint16_t port, uint64_t request, std::string &failure);
    Attempt mapWithRouter(uint16_t port, uint64_t request, std::string &failure);
    void keepPinhole(uint16_t port, const Ipv6Address &address, uint64_t request);
    void keepPinholeWithUpnp(uint16_t port, const Ipv6Address &address, uint64_t request);
    // Renews the client's lease at half its lifetime and checks the epoch in
    // between. `update` sees each renewal or restart outcome with the time
    // the request went out, and returns false to give the lease up.
    void keepLease(RouterPortClient &client, uint64_t request, std::chrono::steady_clock::time_point requestedAt,
                   const std::function<bool(RouterPortClient::Outcome, std::chrono::steady_clock::time_point)> &update);
    bool publish(uint64_t request, const std::string &invite, const char *method,
                 std::chrono::steady_clock::time_point expires, const char *statusText = nullptr);
    bool setPinhole(uint64_t request, std::chrono::steady_clock::time_point expires);
    bool waitUntil(uint64_t request, std::chrono::steady_clock::time_point when);
    bool isCurrent(uint64_t request) const;
    void finish(uint64_t request, const std::string &status);

    PortMappingRoutes _routes;

    mutable std::mutex _mutex;
    std::condition_variable _changed;
    std::thread _worker;
    std::thread _pinholeWorker;
    uint64_t _request {0};
    uint16_t _port {0};
    // The pinhole request, which finish() on the IPv4 side leaves alone.
    uint16_t _pinholePort {0};
    std::optional<Ipv6Address> _ipv6;
    uint64_t _pinholeRequest {0};
    std::chrono::steady_clock::time_point _pinholeExpires {};
    bool _closing {false};
    std::string _invite;
    std::string _status;
    std::chrono::steady_clock::time_point _expires {};
};

} // namespace reone::net
