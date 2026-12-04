/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/portmapping.h"

#include <charconv>
#include <cstring>
#include <exception>
#include <system_error>
#include <string_view>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

#ifdef REONE_HAVE_MINIUPNPC
#include <memory>
#include <random>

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
    _status = "Asking the router for a temporary UDP port...";
    _changed.notify_one();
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

namespace {

using Clock = std::chrono::steady_clock;
constexpr unsigned int kLeaseSeconds = 600;
constexpr unsigned int kMinLeaseSeconds = 20;
constexpr char kNoPublicIpv4[] = "The router has no public IPv4 address. Try a Tailscale invite.";
constexpr char kUnconfirmed[] = "The router did not confirm the temporary mapping. Try a Tailscale invite.";
constexpr char kChanged[] = "The router mapping changed or expired. Try a Tailscale invite.";

// Host byte order.
bool isPublicIPv4(uint32_t ip) {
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

std::string formatIPv4(uint32_t ip) {
    return std::to_string(ip >> 24) + "." + std::to_string((ip >> 16) & 0xff) + "." +
           std::to_string((ip >> 8) & 0xff) + "." + std::to_string(ip & 0xff);
}

bool acceptableLifetime(uint32_t seconds) {
    return seconds >= kMinLeaseSeconds && seconds <= kLeaseSeconds;
}

#ifdef REONE_HAVE_MINIUPNPC
constexpr char kWanIpV2[] = "urn:schemas-upnp-org:service:WANIPConnection:2";

unsigned int parseUnsigned(std::string_view value) {
    unsigned int parsed = 0;
    auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    return result.ec == std::errc() && result.ptr == value.data() + value.size() ? parsed : 0;
}

bool isPublicIPv4(const char *address) {
    in_addr bytes {};
    return inet_pton(AF_INET, address, &bytes) == 1 && isPublicIPv4(ntohl(bytes.s_addr));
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
            if (!acceptableLifetime(*remaining) || std::string_view(enabled) != "1") {
                return false;
            }
        }
        return true;
    }
};
#endif

} // namespace

bool PortMapping::isCurrent(uint64_t request) const {
    std::lock_guard lock(_mutex);
    return !_closing && _request == request;
}

void PortMapping::finish(uint64_t request, const std::string &statusText) {
    std::lock_guard lock(_mutex);
    if (_request == request) {
        _port = 0;
        _invite.clear();
        _status = statusText;
    }
}

bool PortMapping::publish(uint64_t request, const std::string &invite, const char *method, Clock::time_point expires) {
    std::lock_guard lock(_mutex);
    if (_closing || _request != request) {
        return false;
    }
    _invite = invite;
    _status = std::string("Internet invite ready. The router opened a temporary UDP port with ") + method + ".";
    _expires = expires;
    return true;
}

bool PortMapping::waitUntil(uint64_t request, Clock::time_point when) {
    std::unique_lock lock(_mutex);
    return !_changed.wait_until(lock, when, [this, request]() { return _closing || _request != request; });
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
    // The most specific reason any route gave; a later route that got an
    // answer from the router replaces an earlier one.
    std::string failure;
    if (mapWithUpnp(port, request, failure) == Attempt::Done ||
        mapWithRouter(port, request, failure) == Attempt::Done) {
        return;
    }
    finish(request, failure.empty() ? "No router answered a UPnP, PCP or NAT-PMP request. Try a Tailscale invite." : failure);
}

PortMapping::Attempt PortMapping::mapWithRouter(uint16_t port, uint64_t request, std::string &failure) {
    if (!isCurrent(request)) {
        return Attempt::Done;
    }
    const std::optional<RouterGateway> gateway = _routes.gateway ? _routes.gateway() : std::nullopt;
    if (!gateway) {
        return Attempt::Fallback;
    }
    RouterPortClient client(*gateway, port, [this, request]() { return !isCurrent(request); }, _routes.waits);
    auto requestedAt = Clock::now();
    auto outcome = client.map(kLeaseSeconds);
    if (outcome == RouterPortClient::Outcome::Cancelled) {
        return Attempt::Done;
    }
    if (outcome == RouterPortClient::Outcome::NoAnswer) {
        return Attempt::Fallback;
    }
    const auto &lease = client.lease();
    if (outcome == RouterPortClient::Outcome::Refused) {
        // The client releases anything it created on the way out.
        failure = "The router declined a temporary UDP port. Try a Tailscale invite.";
        return Attempt::Fallback;
    }
    if (!isPublicIPv4(lease.externalAddress)) {
        failure = kNoPublicIpv4;
        return Attempt::Fallback;
    }
    if (!acceptableLifetime(lease.lifetime)) {
        // Never keep a mapping that could outlive a crashed game by hours.
        failure = kUnconfirmed;
        return Attempt::Fallback;
    }
    const auto invite = "BOTF-" + formatIPv4(lease.externalAddress) + ":" + std::to_string(lease.externalPort);
    const char *method = routerMethodName(lease.method);
    for (;;) {
        const auto lifetime = std::chrono::seconds(lease.lifetime);
        if (!publish(request, invite, method, requestedAt + lifetime) ||
            !waitUntil(request, requestedAt + lifetime / 2)) {
            return Attempt::Done;
        }
        requestedAt = Clock::now();
        outcome = client.renew(kLeaseSeconds);
        if (outcome == RouterPortClient::Outcome::Cancelled) {
            return Attempt::Done;
        }
        if (outcome != RouterPortClient::Outcome::Mapped || !acceptableLifetime(lease.lifetime)) {
            finish(request, kChanged);
            return Attempt::Done;
        }
    }
}

#ifdef REONE_HAVE_MINIUPNPC
PortMapping::Attempt PortMapping::mapWithUpnp(uint16_t port, uint64_t request, std::string &failure) {
    if (!_routes.upnp) {
        return Attempt::Fallback;
    }
#ifdef _WIN32
    const WinsockSession sockets;
    if (!sockets.ready) {
        return Attempt::Fallback;
    }
#endif
    Gateway gateway;
    char local[64] {};
    char external[64] {};
    const int state = gateway.discover(local, static_cast<int>(sizeof(local)), external, static_cast<int>(sizeof(external)));
    if (!isCurrent(request)) {
        return Attempt::Done;
    }
#if MINIUPNPC_API_VERSION >= 18
    if (state == 2) {
        failure = kNoPublicIpv4;
        return Attempt::Fallback;
    }
#endif
    if (state != 1 || !gateway.urls.controlURL || std::strcmp(gateway.data.first.servicetype, kWanIpV2) != 0) {
        return Attempt::Fallback;
    }
    if (!isPublicIPv4(external)) {
        failure = kNoPublicIpv4;
        return Attempt::Fallback;
    }
    in_addr localAddress {};
    if (inet_pton(AF_INET, local, &localAddress) != 1 || localAddress.s_addr == 0) {
        failure = "The router did not report a local IPv4 address. Try a Tailscale invite.";
        return Attempt::Fallback;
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
        failure = "The router could not allocate a temporary UDP port. Try a Tailscale invite.";
        return Attempt::Fallback;
    }

    const auto invite = "BOTF-" + std::string(external) + ":" + lease.publicPort;
    bool published = false;
    for (;;) {
        unsigned int remaining = 0;
        if (!lease.inspect(&remaining)) {
            if (!published) {
                failure = kUnconfirmed;
                return Attempt::Fallback;
            }
            finish(request, kUnconfirmed);
            return Attempt::Done;
        }
        const auto leaseDuration = std::chrono::seconds(remaining);
        const auto expiration = requestedAt + leaseDuration;
        if (Clock::now() >= expiration) {
            finish(request, "The router mapping expired. Try a Tailscale invite.");
            return Attempt::Done;
        }
        if (!publish(request, invite, "UPnP", expiration) || !waitUntil(request, requestedAt + leaseDuration / 2)) {
            return Attempt::Done;
        }
        published = true;

        char currentExternal[64] {};
        if (!lease.inspect(nullptr) ||
            UPNP_GetExternalIPAddress(lease.url, lease.service, currentExternal) != UPNPCOMMAND_SUCCESS ||
            std::strcmp(external, currentExternal) != 0 || !isCurrent(request)) {
            finish(request, kChanged);
            return Attempt::Done;
        }
        requestedAt = Clock::now();
        // On an already owned mapping, renew the same external port so that
        // previously shared invites remain valid.
        if (UPNP_AddPortMapping(lease.url, lease.service, lease.publicPort, lease.internalPort.c_str(),
                                lease.local.c_str(), lease.description.c_str(), "UDP", "",
                                leaseSeconds.c_str()) != UPNPCOMMAND_SUCCESS) {
            finish(request, "Could not renew the router mapping. Try a Tailscale invite.");
            return Attempt::Done;
        }
    }
}
#else
PortMapping::Attempt PortMapping::mapWithUpnp(uint16_t, uint64_t, std::string &) {
    return Attempt::Fallback;
}
#endif

} // namespace reone::net
