/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace reone::net {

// Owned by the game across host sessions. Router requests run on a worker.
// stop() clears the invite immediately and schedules lease cleanup.
class PortMapping {
public:
    PortMapping() = default;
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
    void mapPort(uint16_t port, uint64_t request);
    bool isCurrent(uint64_t request) const;
    void finish(uint64_t request, const char *status);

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
