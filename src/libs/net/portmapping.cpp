/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/portmapping.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

#include "reone/system/logutil.h"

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
    _changed.notify_all();
    if (_worker.joinable()) {
        _worker.join();
    }
    if (_pinholeWorker.joinable()) {
        _pinholeWorker.join();
    }
}

void PortMapping::start(uint16_t port, const std::string &ipv6) {
    std::optional<Ipv6Address> address;
    in6_addr parsed {};
    if (!ipv6.empty() && inet_pton(AF_INET6, ipv6.c_str(), &parsed) == 1) {
        address.emplace();
        std::memcpy(address->data(), &parsed, 16);
    }
    std::lock_guard lock(_mutex);
    if (!port) {
        _status = "Start a direct co-op host before requesting an internet invite.";
        return;
    }
    if (_port == port && _ipv6 == address) {
        return;
    }
    try {
        if (!_worker.joinable()) {
            _worker = std::thread(&PortMapping::run, this);
        }
        if (address && !_pinholeWorker.joinable()) {
            _pinholeWorker = std::thread(&PortMapping::runPinhole, this);
        }
    } catch (const std::system_error &) {
        _status = "Could not start router discovery. Try a Tailscale invite.";
        return;
    }
    _port = port;
    _pinholePort = address ? port : 0;
    _ipv6 = address;
    ++_request;
    _invite.clear();
    _status = "Asking the router for a temporary UDP port...";
    _changed.notify_all();
}

void PortMapping::stop() {
    {
        std::lock_guard lock(_mutex);
        _port = 0;
        _pinholePort = 0;
        _ipv6.reset();
        ++_request;
        _invite.clear();
        _status.clear();
    }
    _changed.notify_all();
}

bool PortMapping::ipv6Pinhole() const {
    std::lock_guard lock(_mutex);
    return _pinholeRequest == _request && std::chrono::steady_clock::now() < _pinholeExpires;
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
constexpr char kRestarted[] = "The router restarted and gave the game a new port. Share the new internet invite.";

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

constexpr char kWanIpV2[] = "urn:schemas-upnp-org:service:WANIPConnection:2";
constexpr char kWanIpV1[] = "urn:schemas-upnp-org:service:WANIPConnection:1";
constexpr char kWanPppV1[] = "urn:schemas-upnp-org:service:WANPPPConnection:1";

#ifdef REONE_HAVE_MINIUPNPC
constexpr char kIgdV2Device[] = "urn:schemas-upnp-org:device:InternetGatewayDevice:2";
constexpr char kIgdV1Device[] = "urn:schemas-upnp-org:device:InternetGatewayDevice:1";
constexpr char kWanIpv6FcV1[] = "urn:schemas-upnp-org:service:WANIPv6FirewallControl:1";
constexpr int kUpnpNoSuchEntry = 714;
constexpr int kUpnpConflictInMappingEntry = 718;
constexpr int kUpnpOnlyPermanentLeases = 725;
constexpr int kUpnpV2DiscoveryMs = 1000;
constexpr int kUpnpV1DiscoveryMs = 1000;
constexpr int kUpnpPinholeDiscoveryMs = 1000;
constexpr int kMaxV1PortAttempts = 8;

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

    ~Gateway() { reset(); }

    void reset() {
        FreeUPNPUrls(&urls);
        urls = {};
        data = {};
    }

    int discover(const char *const deviceTypes[], int delayMs, int ipv6,
                 char *local, int localSize, char *external, int externalSize) {
        reset();
        if (local && localSize > 0) {
            local[0] = '\0';
        }
        if (external && externalSize > 0) {
            external[0] = '\0';
        }
        int error = 0;
        std::unique_ptr<UPNPDev, decltype(&freeUPNPDevlist)> devices(
            upnpDiscoverDevices(deviceTypes, delayMs, nullptr, nullptr, UPNP_LOCAL_PORT_ANY, ipv6, 2, &error, 0),
            freeUPNPDevlist);
        if (!devices) {
            return 0;
        }
#if MINIUPNPC_API_VERSION >= 18
        return UPNP_GetValidIGD(devices.get(), &urls, &data, local, localSize, external, externalSize);
#else
        (void)externalSize;
        const int result = UPNP_GetValidIGD(devices.get(), &urls, &data, local, localSize);
        if (result == 1 && urls.controlURL && urls.controlURL[0] && external) {
            UPNP_GetExternalIPAddress(urls.controlURL, data.first.servicetype, external);
        }
        return result;
#endif
    }
};

enum class GatewayCheck {
    Ok,
    StopFallback,
    TryNext
};

GatewayCheck validateIpv4Gateway(int state, const Gateway &gateway, const char *local, const char *external,
                                 bool allowV1, std::string &failure) {
#if MINIUPNPC_API_VERSION >= 18
    if (state == 2) {
        failure = kNoPublicIpv4;
        return GatewayCheck::StopFallback;
    }
#endif
    if (state != 1 || !gateway.urls.controlURL || !gateway.urls.controlURL[0] ||
        !isSupportedUpnpService(gateway.data.first.servicetype, allowV1)) {
        return GatewayCheck::TryNext;
    }
    if (!isPublicIPv4(external)) {
        failure = kNoPublicIpv4;
        return GatewayCheck::StopFallback;
    }
    in_addr localAddress {};
    if (inet_pton(AF_INET, local, &localAddress) != 1 || localAddress.s_addr == 0) {
        failure = "The router did not report a local IPv4 address. Try a Tailscale invite.";
        return GatewayCheck::StopFallback;
    }
    return GatewayCheck::Ok;
}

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

struct PinholeLease {
    const char *url;
    const char *service;
    char uniqueId[16] {};

    ~PinholeLease() {
        if (uniqueId[0]) {
            UPNP_DeletePinhole(url, service, uniqueId);
        }
    }
};
#endif

} // namespace

bool isSupportedUpnpService(std::string_view serviceType, bool allowV1) {
    if (serviceType == kWanIpV2) {
        return true;
    }
    return allowV1 && (serviceType == kWanIpV1 || serviceType == kWanPppV1);
}

uint16_t chooseFreeExternalPort(const std::function<UpnpSlotState(uint16_t)> &probe, uint16_t seed, int maxTries) {
    constexpr uint32_t kMinPort = 49152;
    constexpr uint32_t kMaxPort = 65000;
    constexpr uint32_t kRange = kMaxPort - kMinPort + 1; // 15849 = 27 * 587
    constexpr uint32_t kStep = 997;                      // gcd(997, 15849) == 1
    if (!probe || maxTries <= 0) {
        return 0;
    }
    const int attempts = (std::min)(maxTries, static_cast<int>(kRange));
    for (int i = 0; i < attempts; ++i) {
        const uint32_t offset = (static_cast<uint32_t>(seed) + static_cast<uint32_t>(i) * kStep) % kRange;
        const auto candidate = static_cast<uint16_t>(kMinPort + offset);
        if (probe(candidate) == UpnpSlotState::Free) {
            return candidate;
        }
    }
    return 0;
}

bool PortMapping::isCurrent(uint64_t request) const {
    std::lock_guard lock(_mutex);
    return !_closing && _request == request;
}

void PortMapping::finish(uint64_t request, const std::string &statusText) {
    std::lock_guard lock(_mutex);
    if (_request == request) {
        info("Co-op invite: no internet invite: " + statusText);
        _port = 0;
        _invite.clear();
        _status = statusText;
    }
}

bool PortMapping::publish(uint64_t request, const std::string &invite, const char *method, Clock::time_point expires,
                          const char *statusText) {
    std::lock_guard lock(_mutex);
    if (_closing || _request != request) {
        return false;
    }
    if (_invite != invite) {
        info(std::string("Co-op invite: the router mapped ") + invite + " with " + method);
    }
    _invite = invite;
    _status = statusText ? std::string(statusText)
                         : std::string("Internet invite ready. The router opened a temporary UDP port with ") + method + ".";
    _expires = expires;
    return true;
}

bool PortMapping::setPinhole(uint64_t request, Clock::time_point expires) {
    std::lock_guard lock(_mutex);
    if (_closing || _request != request) {
        return false;
    }
    _pinholeRequest = request;
    _pinholeExpires = expires;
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

void PortMapping::runPinhole() {
    uint64_t handled = 0;
    for (;;) {
        uint16_t port;
        uint64_t request;
        Ipv6Address address;
        {
            std::unique_lock lock(_mutex);
            _changed.wait(lock, [&]() { return _closing || (_pinholePort && _ipv6 && _request != handled); });
            if (_closing) {
                return;
            }
            port = _pinholePort;
            request = handled = _request;
            address = *_ipv6;
        }
        try {
            keepPinhole(port, address, request);
        } catch (const std::exception &) {
        }
        setPinhole(request, {});
    }
}

void PortMapping::keepLease(RouterPortClient &client, uint64_t request, Clock::time_point requestedAt,
                            const std::function<bool(RouterPortClient::Outcome, Clock::time_point)> &update) {
    using Outcome = RouterPortClient::Outcome;
    for (;;) {
        const auto renewAt = requestedAt + _routes.leaseSecond * client.lease().lifetime / 2;
        Outcome outcome;
        for (;;) {
            const auto check = _routes.epochCheck.count() > 0 ? Clock::now() + _routes.epochCheck : renewAt;
            if (!waitUntil(request, (std::min)(renewAt, check))) {
                return;
            }
            requestedAt = Clock::now();
            if (requestedAt >= renewAt) {
                outcome = client.renew(kLeaseSeconds);
                break;
            }
            outcome = client.checkEpoch(kLeaseSeconds);
            // No answer to a probe proves nothing; the renewal will tell.
            if (outcome != Outcome::Mapped && outcome != Outcome::NoAnswer) {
                break;
            }
        }
        if (outcome == Outcome::Cancelled || !update(outcome, requestedAt)) {
            return;
        }
    }
}

void PortMapping::keepPinhole(uint16_t port, const Ipv6Address &address, uint64_t request) {
    if (!isCurrent(request)) {
        return;
    }
    bool pcpMapped = false;
    if (_routes.gateway6) {
        auto gateway = _routes.gateway6();
        if (gateway && gateway->ipv6) {
            RouterPortClient client(*gateway, port, [this, request]() { return !isCurrent(request); }, _routes.waits, address);
            const auto &lease = client.lease();
            // The invite names this address and port, so a firewall that would move
            // either is no help; the client releases what it made on the way out.
            const auto usable = [&]() {
                return lease.method == RouterMethod::Pcp && lease.externalAddress6 == address && lease.externalPort == port &&
                       acceptableLifetime(lease.lifetime);
            };
            const auto requestedAt = Clock::now();
            if (client.map(kLeaseSeconds) == RouterPortClient::Outcome::Mapped && usable() &&
                setPinhole(request, requestedAt + _routes.leaseSecond * lease.lifetime)) {
                pcpMapped = true;
                keepLease(client, request, requestedAt, [&](RouterPortClient::Outcome outcome, Clock::time_point at) {
                    if ((outcome != RouterPortClient::Outcome::Mapped && outcome != RouterPortClient::Outcome::Rebooted) || !usable()) {
                        setPinhole(request, {});
                        return false;
                    }
                    return setPinhole(request, at + _routes.leaseSecond * lease.lifetime);
                });
            }
        }
    }
    info(std::string("Co-op invite: IPv6 firewall pinhole by PCP: ") + (pcpMapped ? "made" : "not made") +
         (!pcpMapped && _routes.upnp ? "; trying UPnP" : ""));
    if (!pcpMapped && _routes.upnp && isCurrent(request)) {
        keepPinholeWithUpnp(port, address, request);
    }
}

void PortMapping::mapPort(uint16_t port, uint64_t request) {
    // The most specific reason any route gave; a later route that got an
    // answer from the router replaces an earlier one.
    std::string failure;
    // Each route's outcome goes to the log: an invite that failed on a
    // player's router said nothing a bug report could show (playtests
    // 2026-12-06 and 2026-12-07).
    info("Co-op invite: asking the router for UDP port " + std::to_string(port) + " (UPnP first)");
    if (mapWithUpnp(port, request, failure) == Attempt::Done) {
        return;
    }
    info("Co-op invite: UPnP gave no mapping" + (failure.empty() ? std::string(" (no answer)") : ": " + failure) +
         "; trying PCP and NAT-PMP");
    if (mapWithRouter(port, request, failure) == Attempt::Done) {
        return;
    }
    finish(request, failure.empty() ? "No router answered a UPnP, PCP or NAT-PMP request. Try a Tailscale invite, or see Port forwarding in Connection help." : failure);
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
    const auto inviteFor = [](const RouterLease &current) {
        return "BOTF-" + formatIPv4(current.externalAddress) + ":" + std::to_string(current.externalPort);
    };
    auto invite = inviteFor(lease);
    const char *method = routerMethodName(lease.method);
    if (!publish(request, invite, method, requestedAt + _routes.leaseSecond * lease.lifetime)) {
        return Attempt::Done;
    }
    keepLease(client, request, requestedAt, [&](RouterPortClient::Outcome result, Clock::time_point at) {
        if ((result != RouterPortClient::Outcome::Mapped && result != RouterPortClient::Outcome::Rebooted) ||
            !acceptableLifetime(lease.lifetime) || !isPublicIPv4(lease.externalAddress)) {
            finish(request, kChanged);
            return false;
        }
        // After a restart the router may hand out another port: the old
        // invite cannot work any more, so show the new one.
        const auto current = inviteFor(lease);
        const bool moved = current != invite;
        invite = current;
        return publish(request, invite, method, at + _routes.leaseSecond * lease.lifetime, moved ? kRestarted : nullptr);
    });
    return Attempt::Done;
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
    const auto maintainLease = [&](MappingLease &lease, const char *external, const std::string &leaseSeconds,
                                   Clock::time_point requestedAt) -> Attempt {
        if (!isCurrent(request)) {
            return Attempt::Done;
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
            const auto leaseDuration = _routes.leaseSecond * remaining;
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
    };

    std::random_device random;
    const auto leaseSeconds = std::to_string(kLeaseSeconds);
    const auto makeDescription = [&]() {
        const auto nonce = (uint64_t(random()) << 32) | random();
        return "BoTF-" + std::to_string(nonce);
    };

    // 1. Try UPnP IGD v2 first so IGD v2 routers allocate a free port atomically.
    Gateway v2Gateway;
    char v2Local[64] {};
    char v2External[64] {};
    bool v2Usable = false;
    {
        const char *const v2DeviceTypes[] = {kIgdV2Device, kWanIpV2, nullptr};
        const int v2State = v2Gateway.discover(v2DeviceTypes, kUpnpV2DiscoveryMs, 0,
                                               v2Local, static_cast<int>(sizeof(v2Local)),
                                               v2External, static_cast<int>(sizeof(v2External)));
        if (!isCurrent(request)) {
            return Attempt::Done;
        }
        const auto check = validateIpv4Gateway(v2State, v2Gateway, v2Local, v2External, false, failure);
        if (check == GatewayCheck::StopFallback) {
            return Attempt::Fallback;
        }
        if (check == GatewayCheck::Ok) {
            v2Usable = true;
            MappingLease lease {v2Gateway.urls.controlURL, v2Gateway.data.first.servicetype, v2Local,
                                std::to_string(port), makeDescription()};
            // IGD v2 allocates a free port, so creating the lease cannot replace a
            // mapping made by another app, including one on this same computer.
            const auto requestedAt = Clock::now();
            if (UPNP_AddAnyPortMapping(lease.url, lease.service, "0", lease.internalPort.c_str(),
                                       lease.local.c_str(), lease.description.c_str(), "UDP", "",
                                       leaseSeconds.c_str(), lease.publicPort) == UPNPCOMMAND_SUCCESS &&
                parseUnsigned(lease.publicPort) > 0 && parseUnsigned(lease.publicPort) <= UINT16_MAX) {
                return maintainLease(lease, v2External, leaseSeconds, requestedAt);
            }
            lease.publicPort[0] = '\0';
            if (!isCurrent(request)) {
                return Attempt::Done;
            }
            failure = "The router could not allocate a temporary UDP port. Try a Tailscale invite.";
        }
    }

    // 2. Fallback to UPnP IGD v1 (WANIPConnection:1 / WANPPPConnection:1) or
    // probe + AddPortMapping when IGD v2 discovery or AddAnyPortMapping failed.
    Gateway v1Gateway;
    char v1Local[64] {};
    char v1External[64] {};
    const Gateway *activeGateway = nullptr;
    const char *activeLocal = nullptr;
    const char *activeExternal = nullptr;
    {
        const char *const v1DeviceTypes[] = {kIgdV1Device, kWanIpV1, kWanPppV1, nullptr};
        const int v1State = v1Gateway.discover(v1DeviceTypes, kUpnpV1DiscoveryMs, 0,
                                               v1Local, static_cast<int>(sizeof(v1Local)),
                                               v1External, static_cast<int>(sizeof(v1External)));
        if (!isCurrent(request)) {
            return Attempt::Done;
        }
        const auto check = validateIpv4Gateway(v1State, v1Gateway, v1Local, v1External, true, failure);
        if (check == GatewayCheck::StopFallback) {
            return Attempt::Fallback;
        }
        if (check == GatewayCheck::Ok) {
            activeGateway = &v1Gateway;
            activeLocal = v1Local;
            activeExternal = v1External;
        } else if (v2Usable) {
            activeGateway = &v2Gateway;
            activeLocal = v2Local;
            activeExternal = v2External;
        } else {
            return Attempt::Fallback;
        }
    }

    // Never clobber an existing mapping on IGD v1: probe each candidate port
    // with GetSpecificPortMappingEntry and only call AddPortMapping when the
    // router explicitly reports 714 (NoSuchEntryInArray).
    MappingLease lease {activeGateway->urls.controlURL, activeGateway->data.first.servicetype, activeLocal,
                        std::to_string(port), makeDescription()};
    const auto seed = static_cast<uint16_t>(random());
    bool stopProbing = false;
    bool permanentOnly = false;
    auto requestedAt = Clock::now();
    const uint16_t chosenPort = chooseFreeExternalPort(
        [&](uint16_t candidate) -> UpnpSlotState {
            if (stopProbing || !isCurrent(request)) {
                stopProbing = true;
                return UpnpSlotState::Error;
            }
            const auto candidateText = std::to_string(candidate);
            char client[17] {};
            char intPort[7] {};
            char owner[81] {};
            char enabled[5] {};
            char duration[17] {};
            const int probeResult = UPNP_GetSpecificPortMappingEntry(
                lease.url, lease.service, candidateText.c_str(), "UDP", "",
                client, intPort, owner, enabled, duration);
            if (probeResult == UPNPCOMMAND_SUCCESS) {
                return UpnpSlotState::Occupied;
            }
            if (probeResult != kUpnpNoSuchEntry) {
                return UpnpSlotState::Error;
            }
            if (!isCurrent(request)) {
                stopProbing = true;
                return UpnpSlotState::Error;
            }
            requestedAt = Clock::now();
            const int addResult = UPNP_AddPortMapping(
                lease.url, lease.service, candidateText.c_str(),
                lease.internalPort.c_str(), lease.local.c_str(),
                lease.description.c_str(), "UDP", "", leaseSeconds.c_str());
            if (addResult == UPNPCOMMAND_SUCCESS) {
                return UpnpSlotState::Free;
            }
            if (addResult == kUpnpConflictInMappingEntry) {
                return UpnpSlotState::Occupied;
            }
            if (addResult == kUpnpOnlyPermanentLeases) {
                permanentOnly = true;
            }
            stopProbing = true;
            return UpnpSlotState::Error;
        },
        seed, kMaxV1PortAttempts);
    if (chosenPort == 0) {
        if (!isCurrent(request)) {
            return Attempt::Done;
        }
        failure = permanentOnly ? kUnconfirmed
                                : "The router could not allocate a temporary UDP port. Try a Tailscale invite.";
        return Attempt::Fallback;
    }
    std::snprintf(lease.publicPort, sizeof(lease.publicPort), "%u", static_cast<unsigned int>(chosenPort));
    return maintainLease(lease, activeExternal, leaseSeconds, requestedAt);
}

void PortMapping::keepPinholeWithUpnp(uint16_t port, const Ipv6Address &address, uint64_t request) {
    if (!_routes.upnp || !isCurrent(request)) {
        return;
    }
#ifdef _WIN32
    const WinsockSession sockets;
    if (!sockets.ready) {
        return;
    }
#endif
    in6_addr rawAddress {};
    std::memcpy(&rawAddress, address.data(), 16);
    char ipv6Text[INET6_ADDRSTRLEN] {};
    if (!inet_ntop(AF_INET6, &rawAddress, ipv6Text, sizeof(ipv6Text))) {
        return;
    }
    const auto portText = std::to_string(port);
    const auto leaseSeconds = std::to_string(kLeaseSeconds);

    Gateway gateway;
    char local[64] {};
    char external[64] {};
    const char *const pinholeDeviceTypes[] = {kIgdV2Device, kWanIpv6FcV1, nullptr};
    bool found = false;
    for (int ipv6 : {1, 0}) {
        if (!isCurrent(request)) {
            return;
        }
        const int state = gateway.discover(pinholeDeviceTypes, kUpnpPinholeDiscoveryMs, ipv6,
                                           local, static_cast<int>(sizeof(local)),
                                           external, static_cast<int>(sizeof(external)));
        if (!isCurrent(request)) {
            return;
        }
        if (state > 0 && gateway.urls.controlURL_6FC && gateway.urls.controlURL_6FC[0] &&
            gateway.data.IPv6FC.servicetype[0]) {
            found = true;
            break;
        }
    }
    if (!found) {
        return;
    }

    PinholeLease pinhole {gateway.urls.controlURL_6FC, gateway.data.IPv6FC.servicetype};
    auto requestedAt = Clock::now();
    if (UPNP_AddPinhole(pinhole.url, pinhole.service, "", "0", ipv6Text, portText.c_str(), "17",
                        leaseSeconds.c_str(), pinhole.uniqueId) != UPNPCOMMAND_SUCCESS ||
        !pinhole.uniqueId[0]) {
        pinhole.uniqueId[0] = '\0';
        return;
    }

    const auto leaseDuration = _routes.leaseSecond * kLeaseSeconds;
    for (;;) {
        const auto expiration = requestedAt + leaseDuration;
        if (Clock::now() >= expiration) {
            setPinhole(request, {});
            return;
        }
        if (!setPinhole(request, expiration) || !waitUntil(request, requestedAt + leaseDuration / 2)) {
            return;
        }
        requestedAt = Clock::now();
        if (UPNP_UpdatePinhole(pinhole.url, pinhole.service, pinhole.uniqueId, leaseSeconds.c_str()) !=
            UPNPCOMMAND_SUCCESS) {
            setPinhole(request, {});
            return;
        }
    }
}
#else
PortMapping::Attempt PortMapping::mapWithUpnp(uint16_t, uint64_t, std::string &) {
    return Attempt::Fallback;
}

void PortMapping::keepPinholeWithUpnp(uint16_t, const Ipv6Address &, uint64_t) {
}
#endif

} // namespace reone::net
