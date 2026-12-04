/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "reone/net/routermapping.h"

namespace reone::net {

// Which router protocols to try, and where. Tests point these at a fake
// gateway; CI must never discover or modify a real one.
struct PortMappingRoutes {
    bool upnp {true};
    std::function<std::optional<RouterGateway>()> gateway {findDefaultGateway};
    RouterPortClient::Waits waits {RouterPortClient::defaultWaits()};
    // How long one second of a router lease lasts on this machine's clock.
    // Tests shorten it so that a renewal at half the lease comes round quickly.
    std::chrono::steady_clock::duration leaseSecond {std::chrono::seconds(1)};
};

// Owned by the game across host sessions. Router requests run on a worker:
// UPnP IGD v2 first when built in, then PCP, then NAT-PMP.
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

    void start(uint16_t port);
    void stop();
    bool discovering() const;
    std::string invite() const;
    std::string status() const;

private:
    void run();
    // Fallback: no invite was published, so the next route may try.
    enum class Attempt {
        Fallback,
        Done
    };

    void mapPort(uint16_t port, uint64_t request);
    Attempt mapWithUpnp(uint16_t port, uint64_t request, std::string &failure);
    Attempt mapWithRouter(uint16_t port, uint64_t request, std::string &failure);
    bool publish(uint64_t request, const std::string &invite, const char *method,
                 std::chrono::steady_clock::time_point expires);
    bool waitUntil(uint64_t request, std::chrono::steady_clock::time_point when);
    bool isCurrent(uint64_t request) const;
    void finish(uint64_t request, const std::string &status);

    PortMappingRoutes _routes;

    mutable std::mutex _mutex;
    std::condition_variable _changed;
    std::thread _worker;
    uint64_t _request {0};
    uint16_t _port {0};
    bool _closing {false};
    std::string _invite;
    std::string _status;
    std::chrono::steady_clock::time_point _expires {};
};

} // namespace reone::net
