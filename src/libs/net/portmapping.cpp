/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/portmapping.h"

#ifdef REONE_HAVE_MINIUPNPC
#include <charconv>
#include <cstring>
#include <memory>
#include <random>
#include <system_error>
#include <string_view>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

#include <miniupnpc/miniupnpc.h>
#include <miniupnpc/upnpcommands.h>
#endif

namespace reone::net {

PortMapping::~PortMapping() {
    {
        std::lock_guard lock(_mutex);
        _closing = true;
        ++_request;
    }
    _changed.notify_one();
    if (_worker.joinable()) {
        _worker.join();
    }
}

void PortMapping::start(uint16_t port) {
    std::lock_guard lock(_mutex);
    if (!port) {
        _status = "Start a direct co-op host before requesting an internet invite.";
        return;
    }
#ifdef REONE_HAVE_MINIUPNPC
    if (_port == port) {
        return;
    }
    try {
        if (!_worker.joinable()) {
            _worker = std::thread(&PortMapping::run, this);
        }
    } catch (const std::system_error &) {
        _status = "Could not start router discovery. Try a Tailscale invite.";
        return;
    }
    _port = port;
    ++_request;
    _invite.clear();
    _status = "Looking for a compatible UPnP router...";
    _changed.notify_one();
#else
    _status = "Automatic port forwarding is unavailable in this build. Try a Tailscale invite.";
#endif
}

void PortMapping::stop() {
    {
        std::lock_guard lock(_mutex);
        _port = 0;
        ++_request;
        _invite.clear();
        _status.clear();
    }
    _changed.notify_one();
}

bool PortMapping::discovering() const {
    std::lock_guard lock(_mutex);
    return _port && _invite.empty();
}

std::string PortMapping::invite() const {
    std::lock_guard lock(_mutex);
    return std::chrono::steady_clock::now() < _expires ? _invite : std::string();
}

std::string PortMapping::status() const {
    std::lock_guard lock(_mutex);
    if (!_invite.empty() && std::chrono::steady_clock::now() >= _expires) {
        return "The router mapping expired. Try a Tailscale invite.";
    }
    return _status;
}

#ifdef REONE_HAVE_MINIUPNPC
namespace {

using Clock = std::chrono::steady_clock;
constexpr unsigned int kLeaseSeconds = 600;
constexpr unsigned int kMinLeaseSeconds = 20;
constexpr char kWanIpV2[] = "urn:schemas-upnp-org:service:WANIPConnection:2";

unsigned int parseUnsigned(std::string_view value) {
    unsigned int parsed = 0;
    auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    return result.ec == std::errc() && result.ptr == value.data() + value.size() ? parsed : 0;
}

bool isPublicIPv4(const char *address) {
    in_addr bytes {};
    if (inet_pton(AF_INET, address, &bytes) != 1) {
        return false;
    }
    const auto ip = ntohl(bytes.s_addr);
    const auto a = ip >> 24;
    const auto b = (ip >> 16) & 0xff;
    const auto c = (ip >> 8) & 0xff;
    return a != 0 && a != 10 && a != 127 && a < 224 &&
           !(a == 100 && b >= 64 && b <= 127) &&
           !(a == 169 && b == 254) && !(a == 172 && b >= 16 && b <= 31) &&
           !(a == 192 && (b == 168 || (b == 0 && (c == 0 || c == 2)) || (b == 88 && c == 99))) &&
           !(a == 198 && (b == 18 || b == 19 || (b == 51 && c == 100))) &&
           !(a == 203 && b == 0 && c == 113);
}

#ifdef _WIN32
struct WinsockSession {
    WSADATA data {};
    bool ready {WSAStartup(MAKEWORD(2, 2), &data) == 0};

    ~WinsockSession() {
        if (ready) {
            WSACleanup();
        }
    }
};
#endif

struct Gateway {
    UPNPUrls urls {};
    IGDdatas data {};

    ~Gateway() { FreeUPNPUrls(&urls); }

    int discover(char *local, int localSize, char *external, int externalSize) {
        const char *const deviceTypes[] = {
            "urn:schemas-upnp-org:device:InternetGatewayDevice:2", kWanIpV2, nullptr};
        int error = 0;
        std::unique_ptr<UPNPDev, decltype(&freeUPNPDevlist)> devices(
            upnpDiscoverDevices(deviceTypes, 800, nullptr, nullptr, UPNP_LOCAL_PORT_ANY, 0, 2, &error, 0), freeUPNPDevlist);
        if (!devices) {
            return 0;
        }
#if MINIUPNPC_API_VERSION >= 18
        return UPNP_GetValidIGD(devices.get(), &urls, &data, local, localSize, external, externalSize);
#else
        (void)externalSize;
        const int result = UPNP_GetValidIGD(devices.get(), &urls, &data, local, localSize);
        if (result == 1 && urls.controlURL) {
            UPNP_GetExternalIPAddress(urls.controlURL, data.first.servicetype, external);
        }
        return result;
#endif
    }
};

struct MappingLease {
    const char *url;
    const char *service;
    std::string local;
    std::string internalPort;
    std::string description;
    char publicPort[6] {};

    ~MappingLease() {
        if (publicPort[0] && inspect(nullptr)) {
            UPNP_DeletePortMapping(url, service, publicPort, "UDP", "");
        }
    }

    bool inspect(unsigned int *remaining) const {
        char client[17] {};
        char port[7] {};
        char owner[81] {};
        char enabled[5] {};
        char duration[17] {};
        if (UPNP_GetSpecificPortMappingEntry(url, service, publicPort, "UDP", "", client,
                                             port, owner, enabled, duration) != UPNPCOMMAND_SUCCESS ||
            local != client || internalPort != port || description != owner) {
            return false;
        }
        if (remaining) {
            *remaining = parseUnsigned(duration);
            if (*remaining < kMinLeaseSeconds || *remaining > kLeaseSeconds || std::string_view(enabled) != "1") {
                return false;
            }
        }
        return true;
    }
};

} // namespace

bool PortMapping::isCurrent(uint64_t request) const {
    std::lock_guard lock(_mutex);
    return !_closing && _request == request;
}

void PortMapping::finish(uint64_t request, const char *statusText) {
    std::lock_guard lock(_mutex);
    if (_request == request) {
        _port = 0;
        _invite.clear();
        _status = statusText;
    }
}

void PortMapping::run() {
    for (;;) {
        uint16_t port;
        uint64_t request;
        {
            std::unique_lock lock(_mutex);
            _changed.wait(lock, [this]() { return _closing || _port; });
            if (_closing) {
                return;
            }
            port = _port;
            request = _request;
        }
        try {
            mapPort(port, request);
        } catch (const std::exception &) {
            finish(request, "Could not create an internet invite. Try a Tailscale invite.");
        }
    }
}

void PortMapping::mapPort(uint16_t port, uint64_t request) {
#ifdef _WIN32
    const WinsockSession sockets;
    if (!sockets.ready) {
        finish(request, "Could not start router discovery. Try a Tailscale invite.");
        return;
    }
#endif
    Gateway gateway;
    char local[64] {};
    char external[64] {};
    const int state = gateway.discover(local, static_cast<int>(sizeof(local)), external, static_cast<int>(sizeof(external)));
    if (!isCurrent(request)) {
        return;
    }
#if MINIUPNPC_API_VERSION >= 18
    if (state == 2) {
        finish(request, "The router has no public IPv4 address. Try a Tailscale invite.");
        return;
    }
#endif
    if (state != 1 || !gateway.urls.controlURL || std::strcmp(gateway.data.first.servicetype, kWanIpV2) != 0) {
        finish(request, "No compatible UPnP router found. Try a Tailscale invite.");
        return;
    }
    if (!isPublicIPv4(external)) {
        finish(request, "The router has no public IPv4 address. Try a Tailscale invite.");
        return;
    }
    in_addr localAddress {};
    if (inet_pton(AF_INET, local, &localAddress) != 1 || localAddress.s_addr == 0) {
        finish(request, "The router did not report a local IPv4 address. Try a Tailscale invite.");
        return;
    }

    std::random_device random;
    const auto leaseSeconds = std::to_string(kLeaseSeconds);
    const auto nonce = (uint64_t(random()) << 32) | random();
    MappingLease lease {gateway.urls.controlURL, gateway.data.first.servicetype, local, std::to_string(port),
                        "BoTF-" + std::to_string(nonce)};
    // IGD v2 allocates a free port, so creating the lease cannot replace a
    // mapping made by another app, including one on this same computer.
    auto requestedAt = Clock::now();
    if (UPNP_AddAnyPortMapping(lease.url, lease.service, "0", lease.internalPort.c_str(),
                               lease.local.c_str(), lease.description.c_str(), "UDP", "",
                               leaseSeconds.c_str(), lease.publicPort) != UPNPCOMMAND_SUCCESS ||
        parseUnsigned(lease.publicPort) == 0 || parseUnsigned(lease.publicPort) > UINT16_MAX) {
        finish(request, "The router could not allocate a temporary UDP port. Try a Tailscale invite.");
        return;
    }

    for (;;) {
        unsigned int remaining = 0;
        if (!lease.inspect(&remaining)) {
            finish(request, "The router did not confirm the temporary mapping. Try a Tailscale invite.");
            return;
        }
        const auto leaseDuration = std::chrono::seconds(remaining);
        const auto expiration = requestedAt + leaseDuration;
        if (Clock::now() >= expiration) {
            finish(request, "The router mapping expired. Try a Tailscale invite.");
            return;
        }
        std::unique_lock lock(_mutex);
        auto cancelled = [this, request]() { return _closing || _request != request; };
        if (cancelled()) {
            return;
        }
        _invite = "BOTF-" + std::string(external) + ":" + lease.publicPort;
        _status = "Internet invite ready. The router opened a temporary UDP port.";
        _expires = expiration;
        const auto renewAt = requestedAt + leaseDuration / 2;
        if (_changed.wait_until(lock, renewAt, cancelled)) {
            return;
        }
        lock.unlock();

        char currentExternal[64] {};
        if (!lease.inspect(nullptr) ||
            UPNP_GetExternalIPAddress(lease.url, lease.service, currentExternal) != UPNPCOMMAND_SUCCESS ||
            std::strcmp(external, currentExternal) != 0 || !isCurrent(request)) {
            finish(request, "The router mapping changed or expired. Try a Tailscale invite.");
            return;
        }
        requestedAt = Clock::now();
        // On an already owned mapping, renew the same external port so that
        // previously shared invites remain valid.
        if (UPNP_AddPortMapping(lease.url, lease.service, lease.publicPort, lease.internalPort.c_str(),
                                lease.local.c_str(), lease.description.c_str(), "UDP", "",
                                leaseSeconds.c_str()) != UPNPCOMMAND_SUCCESS) {
            finish(request, "Could not renew the router mapping. Try a Tailscale invite.");
            return;
        }
    }
}
#endif

} // namespace reone::net
