/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/routermapping.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <random>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef __linux__
#include <fstream>
#include <sstream>
#include <string>
#endif
#endif

namespace reone::net {

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr uint8_t kUdp = 17;
constexpr size_t kMaxReply = 1100; // RFC 6887 section 7

void put16(uint8_t *out, uint16_t value) {
    out[0] = static_cast<uint8_t>(value >> 8);
    out[1] = static_cast<uint8_t>(value);
}

void put32(uint8_t *out, uint32_t value) {
    out[0] = static_cast<uint8_t>(value >> 24);
    out[1] = static_cast<uint8_t>(value >> 16);
    out[2] = static_cast<uint8_t>(value >> 8);
    out[3] = static_cast<uint8_t>(value);
}

uint16_t get16(const uint8_t *in) {
    return static_cast<uint16_t>((in[0] << 8) | in[1]);
}

uint32_t get32(const uint8_t *in) {
    return (uint32_t(in[0]) << 24) | (uint32_t(in[1]) << 16) | (uint32_t(in[2]) << 8) | in[3];
}

// RFC 6887 section 5: an IPv4 address travels as ::ffff:a.b.c.d.
void putMapped(uint8_t *out, uint32_t address) {
    std::memset(out, 0, 10);
    out[10] = out[11] = 0xff;
    put32(out + 12, address);
}

std::optional<uint32_t> getMapped(const uint8_t *in) {
    static constexpr uint8_t prefix[12] {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (std::memcmp(in, prefix, sizeof(prefix)) != 0) {
        return std::nullopt;
    }
    return get32(in + 12);
}

} // namespace

const char *routerMethodName(RouterMethod method) {
    switch (method) {
    case RouterMethod::Pcp:
        return "PCP";
    case RouterMethod::NatPmp:
        return "NAT-PMP";
    default:
        return "";
    }
}

namespace pcp {

std::array<uint8_t, kMapSize> encodeMap(const Nonce &nonce, uint32_t client, uint16_t internalPort,
                                        uint16_t suggestedPort, uint32_t suggestedAddress, uint32_t lifetime) {
    std::array<uint8_t, kMapSize> out {};
    out[0] = kVersion;
    out[1] = kOpMap;
    put32(&out[4], lifetime);
    putMapped(&out[8], client);
    std::copy(nonce.begin(), nonce.end(), out.begin() + 24);
    out[36] = kUdp;
    put16(&out[40], internalPort);
    put16(&out[42], suggestedPort);
    putMapped(&out[44], suggestedAddress);
    return out;
}

std::optional<MapReply> parseMap(const uint8_t *data, size_t size, const Nonce &nonce, uint16_t internalPort) {
    if (size < kMapSize || size > kMaxReply || size % 4 != 0 || data[0] != kVersion ||
        data[1] != (0x80 | kOpMap) || data[36] != kUdp || get16(data + 40) != internalPort ||
        !std::equal(nonce.begin(), nonce.end(), data + 24)) {
        return std::nullopt;
    }
    MapReply reply;
    reply.result = data[3];
    reply.lifetime = get32(data + 4);
    reply.externalPort = get16(data + 42);
    reply.externalAddress = getMapped(data + 44).value_or(0);
    return reply;
}

} // namespace pcp

namespace natpmp {

std::array<uint8_t, 2> encodeAddress() {
    return {0, kOpAddress};
}

std::array<uint8_t, 12> encodeMapUdp(uint16_t internalPort, uint16_t suggestedPort, uint32_t lifetime) {
    std::array<uint8_t, 12> out {};
    out[1] = kOpMapUdp;
    put16(&out[4], internalPort);
    put16(&out[6], suggestedPort);
    put32(&out[8], lifetime);
    return out;
}

// RFC 6886 section 3.5: an error reply may stop after the epoch.
std::optional<AddressReply> parseAddress(const uint8_t *data, size_t size) {
    if (size < 8 || size > 16 || data[0] != 0 || data[1] != 0x80 + kOpAddress) {
        return std::nullopt;
    }
    AddressReply reply;
    reply.result = get16(data + 2);
    if (reply.result == 0) {
        if (size < 12) {
            return std::nullopt;
        }
        reply.address = get32(data + 8);
    }
    return reply;
}

std::optional<MapReply> parseMapUdp(const uint8_t *data, size_t size, uint16_t internalPort) {
    if (size < 8 || size > 16 || data[0] != 0 || data[1] != 0x80 + kOpMapUdp) {
        return std::nullopt;
    }
    MapReply reply;
    reply.result = get16(data + 2);
    if (reply.result == 0) {
        if (size < 16 || get16(data + 8) != internalPort) {
            return std::nullopt;
        }
        reply.externalPort = get16(data + 10);
        reply.lifetime = get32(data + 12);
    }
    return reply;
}

bool isUnsupportedVersion(const uint8_t *data, size_t size) {
    return size >= 4 && size <= 16 && data[0] == 0 && (data[1] & 0x80) && get16(data + 2) == kResultUnsupportedVersion;
}

} // namespace natpmp

std::optional<RouterGateway> findDefaultGateway() {
#ifdef _WIN32
    // Only a route lookup: nothing is sent to this address.
    MIB_IPFORWARDROW row {};
    if (GetBestRoute(htonl(0x08080808), 0, &row) != NO_ERROR || row.dwForwardNextHop == 0) {
        return std::nullopt;
    }
    return RouterGateway {ntohl(row.dwForwardNextHop)};
#elif defined(__linux__)
    std::ifstream routes("/proc/net/route");
    std::string line;
    std::getline(routes, line); // header
    while (std::getline(routes, line)) {
        std::istringstream fields(line);
        std::string iface;
        std::string destination;
        std::string gateway;
        std::string flags;
        if (!(fields >> iface >> destination >> gateway >> flags)) {
            continue;
        }
        // Columns are the in_addr bytes in memory order, printed as hex.
        const auto hex = [](const std::string &text) { return std::strtoul(text.c_str(), nullptr, 16); };
        const auto hop = static_cast<uint32_t>(hex(gateway));
        if (destination == "00000000" && (hex(flags) & 0x2) && hop) {
            return RouterGateway {ntohl(hop)};
        }
    }
    return std::nullopt;
#else
    // macOS and the BSDs need a routing socket dump; not implemented yet.
    return std::nullopt;
#endif
}

#ifdef _WIN32
using NativeSocket = SOCKET;
constexpr NativeSocket kNoSocket = INVALID_SOCKET;
#else
using NativeSocket = int;
constexpr NativeSocket kNoSocket = -1;
#endif

struct RouterPortClient::Socket {
#ifdef _WIN32
    WSADATA wsa {};
    bool winsock {WSAStartup(MAKEWORD(2, 2), &wsa) == 0};
#endif
    NativeSocket handle {kNoSocket};

    ~Socket() {
        if (handle != kNoSocket) {
#ifdef _WIN32
            closesocket(handle);
#else
            close(handle);
#endif
        }
#ifdef _WIN32
        if (winsock) {
            WSACleanup();
        }
#endif
    }

    // Connected, so the stack drops datagrams from anyone but the gateway.
    bool open(const RouterGateway &gateway, uint32_t &client) {
#ifdef _WIN32
        if (!winsock) {
            return false;
        }
#endif
        handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (handle == kNoSocket) {
            return false;
        }
        sockaddr_in to {};
        to.sin_family = AF_INET;
        to.sin_addr.s_addr = htonl(gateway.address);
        to.sin_port = htons(gateway.port);
        if (connect(handle, reinterpret_cast<sockaddr *>(&to), sizeof(to)) != 0) {
            return false;
        }
        sockaddr_in local {};
        socklen_t length = sizeof(local);
        if (getsockname(handle, reinterpret_cast<sockaddr *>(&local), &length) != 0) {
            return false;
        }
        client = ntohl(local.sin_addr.s_addr);
        return client != 0;
    }

    enum class Read {
        Datagram,
        Nothing,
        Unreachable
    };

    Read receive(std::chrono::milliseconds wait, uint8_t *buffer, size_t capacity, size_t &size) {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(handle, &readable);
        timeval timeout {};
        timeout.tv_sec = static_cast<long>(wait.count() / 1000);
        timeout.tv_usec = static_cast<long>((wait.count() % 1000) * 1000);
        if (select(static_cast<int>(handle + 1), &readable, nullptr, nullptr, &timeout) <= 0) {
            return Read::Nothing;
        }
        const auto received = recv(handle, reinterpret_cast<char *>(buffer), static_cast<int>(capacity), 0);
        if (received < 0) {
#ifdef _WIN32
            const bool unreachable = WSAGetLastError() == WSAECONNRESET;
#else
            const bool unreachable = errno == ECONNREFUSED;
#endif
            return unreachable ? Read::Unreachable : Read::Nothing;
        }
        size = static_cast<size_t>(received);
        return Read::Datagram;
    }

    bool send(const uint8_t *data, size_t size) {
        return ::send(handle, reinterpret_cast<const char *>(data), static_cast<int>(size), 0) == static_cast<int>(size);
    }

    void drain() {
        uint8_t buffer[kMaxReply + 4];
        size_t size = 0;
        while (receive(0ms, buffer, sizeof(buffer), size) == Read::Datagram) {
        }
    }
};

RouterPortClient::Waits RouterPortClient::defaultWaits() {
    return {250ms, 500ms, 1000ms};
}

RouterPortClient::RouterPortClient(RouterGateway gateway, uint16_t internalPort, std::function<bool()> cancelled, Waits waits) :
    _gateway(gateway),
    _internalPort(internalPort),
    _cancelled(std::move(cancelled)),
    _waits(std::move(waits)) {
    if (_waits.empty()) {
        _waits = defaultWaits();
    }
    std::random_device random;
    for (auto &byte : _nonce) {
        byte = static_cast<uint8_t>(random());
    }
}

RouterPortClient::~RouterPortClient() {
    try {
        release();
    } catch (...) {
    }
}

template <typename Request, typename Accept>
RouterPortClient::Outcome RouterPortClient::exchange(const Request &request, const Waits &waits, bool cancellable, Accept accept) {
    Socket socket;
    if (!socket.open(_gateway, _client)) {
        return Outcome::NoAnswer;
    }
    uint8_t buffer[kMaxReply + 4];
    for (const auto wait : waits) {
        if (cancellable && _cancelled && _cancelled()) {
            return Outcome::Cancelled;
        }
        socket.drain();
        if (!socket.send(request.data(), request.size())) {
            return Outcome::NoAnswer;
        }
        const auto deadline = Clock::now() + wait;
        for (auto now = Clock::now(); now < deadline; now = Clock::now()) {
            const auto slice = std::min<std::chrono::milliseconds>(
                50ms, std::chrono::ceil<std::chrono::milliseconds>(deadline - now));
            size_t size = 0;
            const auto read = socket.receive(slice, buffer, sizeof(buffer), size);
            if (read == Socket::Read::Unreachable) {
                return Outcome::NoAnswer; // ICMP port unreachable: no server there
            }
            if (read == Socket::Read::Datagram && accept(buffer, size)) {
                return Outcome::Mapped;
            }
            if (cancellable && _cancelled && _cancelled()) {
                return Outcome::Cancelled;
            }
        }
    }
    return Outcome::NoAnswer;
}

RouterPortClient::Outcome RouterPortClient::mapPcp(uint32_t lifetime, uint16_t suggestedPort, uint32_t suggestedAddress, bool &tryNatPmp) {
    // The request carries our own address, which only the socket knows.
    {
        Socket socket;
        if (!socket.open(_gateway, _client)) {
            return Outcome::NoAnswer;
        }
    }
    const auto request = pcp::encodeMap(_nonce, _client, _internalPort, suggestedPort, suggestedAddress, lifetime);
    std::optional<pcp::MapReply> reply;
    bool unsupported = false;
    const auto outcome = exchange(request, _waits, true, [&](const uint8_t *data, size_t size) {
        reply = pcp::parseMap(data, size, _nonce, _internalPort);
        // A NAT-PMP gateway, or one that speaks only PCP version 1.
        unsupported = !reply && (natpmp::isUnsupportedVersion(data, size) ||
                                 (size >= 24 && data[0] == 1 && data[1] == (0x80 | pcp::kOpMap) &&
                                  data[3] == pcp::kResultUnsupportedVersion));
        return reply || unsupported;
    });
    if (outcome != Outcome::Mapped) {
        return outcome;
    }
    if (unsupported) {
        tryNatPmp = true;
        return Outcome::Refused;
    }
    if (reply->result != 0) {
        _lastResult = reply->result;
        return Outcome::Refused;
    }
    if (!reply->lifetime || !reply->externalPort) {
        return Outcome::Refused;
    }
    _lease = {RouterMethod::Pcp, reply->externalAddress, reply->externalPort, reply->lifetime};
    _owned = true;
    if (!reply->externalAddress) {
        return Outcome::Refused; // not IPv4: the caller releases it
    }
    return Outcome::Mapped;
}

RouterPortClient::Outcome RouterPortClient::mapNatPmp(uint32_t lifetime, uint16_t suggestedPort, const Waits &waits) {
    std::optional<natpmp::AddressReply> address;
    auto outcome = exchange(natpmp::encodeAddress(), waits, true, [&](const uint8_t *data, size_t size) {
        address = natpmp::parseAddress(data, size);
        return address.has_value();
    });
    if (outcome != Outcome::Mapped) {
        return outcome;
    }
    if (address->result != 0) {
        _lastResult = address->result;
        return Outcome::Refused;
    }
    std::optional<natpmp::MapReply> reply;
    outcome = exchange(natpmp::encodeMapUdp(_internalPort, suggestedPort, lifetime), waits, true,
                       [&](const uint8_t *data, size_t size) {
                           reply = natpmp::parseMapUdp(data, size, _internalPort);
                           return reply.has_value();
                       });
    if (outcome != Outcome::Mapped) {
        return outcome;
    }
    if (reply->result != 0) {
        _lastResult = reply->result;
        return Outcome::Refused;
    }
    if (!reply->lifetime || !reply->externalPort) {
        return Outcome::Refused;
    }
    _lease = {RouterMethod::NatPmp, address->address, reply->externalPort, reply->lifetime};
    _owned = true;
    return Outcome::Mapped;
}

RouterPortClient::Outcome RouterPortClient::map(uint32_t lifetime) {
    release();
    bool tryNatPmp = false;
    const auto outcome = mapPcp(lifetime, 0, 0, tryNatPmp);
    if (outcome == Outcome::Mapped || outcome == Outcome::Cancelled || (outcome == Outcome::Refused && !tryNatPmp)) {
        return outcome;
    }
    // A gateway that ignored PCP gets a shorter NAT-PMP chance before the
    // player sees the fallback; one that rejected the version gets them all.
    Waits waits = _waits;
    if (!tryNatPmp && waits.size() > 2) {
        waits.resize(2);
    }
    return mapNatPmp(lifetime, _internalPort, waits);
}

RouterPortClient::Outcome RouterPortClient::renew(uint32_t lifetime) {
    if (!_owned) {
        return Outcome::Refused;
    }
    const auto previous = _lease;
    bool tryNatPmp = false;
    const auto outcome = previous.method == RouterMethod::Pcp
                             ? mapPcp(lifetime, previous.externalPort, previous.externalAddress, tryNatPmp)
                             : mapNatPmp(lifetime, previous.externalPort, _waits);
    if (outcome != Outcome::Mapped) {
        return outcome;
    }
    if (_lease.method != previous.method || _lease.externalPort != previous.externalPort ||
        _lease.externalAddress != previous.externalAddress) {
        return Outcome::Refused;
    }
    return Outcome::Mapped;
}

void RouterPortClient::release() {
    if (!_owned) {
        return;
    }
    _owned = false;
    const Waits waits(2, _waits.front());
    // Only ever the mapping this client created: PCP matches it by nonce, and
    // NAT-PMP by our internal port, which this process has bound.
    if (_lease.method == RouterMethod::Pcp) {
        const auto request = pcp::encodeMap(_nonce, _client, _internalPort, 0, 0, 0);
        exchange(request, waits, false, [&](const uint8_t *data, size_t size) {
            return pcp::parseMap(data, size, _nonce, _internalPort).has_value();
        });
    } else if (_lease.method == RouterMethod::NatPmp) {
        exchange(natpmp::encodeMapUdp(_internalPort, 0, 0), waits, false, [&](const uint8_t *data, size_t size) {
            return natpmp::parseMapUdp(data, size, _internalPort).has_value();
        });
    }
}

} // namespace reone::net
