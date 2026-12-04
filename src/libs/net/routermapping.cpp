/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/routermapping.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <random>
#include <sstream>
#include <utility>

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
#include <sys/types.h>
#include <unistd.h>
#if defined(__linux__)
#include <fstream>
#include <iterator>
#include <net/if.h>
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#define REONE_BSD_ROUTES 1
#include <cstddef>
#include <net/if.h>
#include <net/route.h>
#include <sys/sysctl.h>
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

Ipv6Address getAddress(const uint8_t *in) {
    Ipv6Address address;
    std::memcpy(address.data(), in, address.size());
    return address;
}

bool isZero(const uint8_t *data, size_t size) {
    return std::all_of(data, data + size, [](uint8_t byte) { return byte == 0; });
}

std::optional<uint32_t> parseHex32(const std::string &text) {
    if (text.empty() || text.size() > 8) {
        return std::nullopt;
    }
    char *end = nullptr;
    const auto value = std::strtoul(text.c_str(), &end, 16);
    if (end != text.c_str() + text.size()) {
        return std::nullopt;
    }
    return static_cast<uint32_t>(value);
}

constexpr uint32_t kRouteUp = 0x1;      // RTF_UP on Linux
constexpr uint32_t kRouteGateway = 0x2; // RTF_GATEWAY on Linux
constexpr uint32_t kRouteReject = 0x200;

} // namespace

namespace pcp {

Ipv6Address mapIpv4(uint32_t address) {
    Ipv6Address out {};
    out[10] = out[11] = 0xff;
    put32(&out[12], address);
    return out;
}

std::optional<uint32_t> unmapIpv4(const Ipv6Address &address) {
    static constexpr uint8_t prefix[12] {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (std::memcmp(address.data(), prefix, sizeof(prefix)) != 0) {
        return std::nullopt;
    }
    return get32(&address[12]);
}

} // namespace pcp

bool epochContinuous(RouterMethod method, uint32_t previous, uint32_t current, std::chrono::milliseconds elapsed) {
    const double clientDelta = (std::max<double>)(0.0, elapsed.count() / 1000.0);
    if (method == RouterMethod::NatPmp) {
        // At least 7/8 of our elapsed time, less two seconds of slack.
        return double(current) + 2.0 >= double(previous) + clientDelta * 7.0 / 8.0;
    }
    if (uint64_t(current) + 1 < previous) {
        return false;
    }
    const double serverDelta = double(current) - double(previous);
    return !(clientDelta + 2.0 < serverDelta - serverDelta / 16.0) &&
           !(serverDelta + 2.0 < clientDelta - clientDelta / 16.0);
}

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
    return encodeMap(nonce, mapIpv4(client), internalPort, suggestedPort, mapIpv4(suggestedAddress), lifetime);
}

std::array<uint8_t, kMapSize> encodeMap(const Nonce &nonce, const Ipv6Address &client, uint16_t internalPort,
                                        uint16_t suggestedPort, const Ipv6Address &suggestedAddress, uint32_t lifetime) {
    std::array<uint8_t, kMapSize> out {};
    out[0] = kVersion;
    out[1] = kOpMap;
    put32(&out[4], lifetime);
    std::copy(client.begin(), client.end(), out.begin() + 8);
    std::copy(nonce.begin(), nonce.end(), out.begin() + 24);
    out[36] = kUdp;
    put16(&out[40], internalPort);
    put16(&out[42], suggestedPort);
    std::copy(suggestedAddress.begin(), suggestedAddress.end(), out.begin() + 44);
    return out;
}

std::array<uint8_t, kHeaderSize> encodeAnnounce(const Ipv6Address &client) {
    std::array<uint8_t, kHeaderSize> out {};
    out[0] = kVersion;
    out[1] = kOpAnnounce;
    std::copy(client.begin(), client.end(), out.begin() + 8);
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
    reply.epoch = get32(data + 8);
    reply.externalPort = get16(data + 42);
    reply.externalAddress6 = getAddress(data + 44);
    reply.externalAddress = unmapIpv4(reply.externalAddress6).value_or(0);
    return reply;
}

std::optional<AnnounceReply> parseAnnounce(const uint8_t *data, size_t size) {
    if (size < kHeaderSize || size > kMaxReply || size % 4 != 0 || data[0] != kVersion ||
        data[1] != (0x80 | kOpAnnounce)) {
        return std::nullopt;
    }
    return AnnounceReply {data[3], get32(data + 8)};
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
    reply.epoch = get32(data + 4);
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
    reply.epoch = get32(data + 4);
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

namespace route {

std::optional<uint32_t> parseLinuxIpv4(std::string_view table) {
    std::istringstream lines {std::string(table)};
    std::string line;
    std::getline(lines, line); // header
    std::optional<uint32_t> best;
    uint32_t bestMetric = (std::numeric_limits<uint32_t>::max)();
    while (std::getline(lines, line)) {
        std::istringstream fields(line);
        std::string iface, destination, gateway, flags, references, use, metric, mask;
        if (!(fields >> iface >> destination >> gateway >> flags >> references >> use >> metric >> mask)) {
            continue;
        }
        const auto hop = parseHex32(gateway);
        const auto bits = parseHex32(flags);
        const auto cost = std::strtoul(metric.c_str(), nullptr, 10);
        // Columns are the in_addr bytes in memory order, printed as hex.
        if (destination != "00000000" || mask != "00000000" || !hop || !*hop || !bits ||
            (*bits & (kRouteUp | kRouteGateway)) != (kRouteUp | kRouteGateway) || (*bits & kRouteReject)) {
            continue;
        }
        if (!best || cost < bestMetric) {
            best = ntohl(*hop);
            bestMetric = static_cast<uint32_t>(cost);
        }
    }
    return best;
}

std::optional<LinuxIpv6Gateway> parseLinuxIpv6(std::string_view table) {
    // destination prefix source prefix next-hop metric references use flags device
    const auto address = [](const std::string &text) -> std::optional<Ipv6Address> {
        if (text.size() != 32) {
            return std::nullopt;
        }
        Ipv6Address out {};
        for (size_t i = 0; i < out.size(); ++i) {
            const auto byte = parseHex32(text.substr(i * 2, 2));
            if (!byte) {
                return std::nullopt;
            }
            out[i] = static_cast<uint8_t>(*byte);
        }
        return out;
    };
    std::istringstream lines {std::string(table)};
    std::string line;
    std::optional<LinuxIpv6Gateway> best;
    uint32_t bestMetric = 0;
    while (std::getline(lines, line)) {
        std::istringstream fields(line);
        std::string destination, prefix, source, sourcePrefix, nextHop, metric, references, use, flags, device;
        if (!(fields >> destination >> prefix >> source >> sourcePrefix >> nextHop >> metric >> references >> use >> flags >> device)) {
            continue;
        }
        const auto to = address(destination);
        const auto hop = address(nextHop);
        const auto cost = parseHex32(metric);
        const auto bits = parseHex32(flags);
        if (!to || !hop || !cost || !bits || prefix != "00" || !isZero(to->data(), to->size()) ||
            isZero(hop->data(), hop->size()) ||
            (*bits & (kRouteUp | kRouteGateway)) != (kRouteUp | kRouteGateway) || (*bits & kRouteReject)) {
            continue;
        }
        if (!best || *cost < bestMetric) {
            best = LinuxIpv6Gateway {*hop, device};
            bestMetric = *cost;
        }
    }
    return best;
}

std::optional<RouterGateway> parseBsdDump(const uint8_t *data, size_t size, bool ipv6, const BsdLayout &layout) {
    // RTA_DST, RTA_GATEWAY and RTA_NETMASK are bits 0, 1 and 2 on every BSD;
    // sockaddrs follow the header in bit order, each padded to `align`.
    constexpr int kDst = 0;
    constexpr int kGateway = 1;
    constexpr int kNetmask = 2;
    constexpr int kAddressSlots = 8;
    const uint8_t family = ipv6 ? layout.familyInet6 : layout.familyInet;
    const size_t addressOffset = ipv6 ? 8 : 4; // sin6_addr, sin_addr
    const size_t addressSize = ipv6 ? 16 : 4;
    const auto readInt = [](const uint8_t *at) {
        int value;
        std::memcpy(&value, at, sizeof(value));
        return value;
    };
    const auto readShort = [](const uint8_t *at) {
        uint16_t value;
        std::memcpy(&value, at, sizeof(value));
        return value;
    };
    const auto padded = [&](size_t length) {
        const size_t align = (std::max<size_t>)(layout.align, 1);
        return length ? 1 + ((length - 1) | (align - 1)) : align;
    };
    if (!family || layout.headerSize < 4 ||
        (std::max)({layout.indexOffset + 2, layout.flagsOffset + sizeof(int), layout.addrsOffset + sizeof(int)}) > layout.headerSize) {
        return std::nullopt;
    }
    std::optional<RouterGateway> scoped;
    for (size_t offset = 0; offset + 4 <= size;) {
        const uint8_t *message = data + offset;
        const size_t length = readShort(message);
        if (length < layout.headerSize || length > size - offset) {
            break; // truncated or corrupt: nothing after it can be trusted
        }
        offset += length;
        const int flags = readInt(message + layout.flagsOffset);
        const int addrs = readInt(message + layout.addrsOffset);
        if (message[2] != layout.version || (flags & (layout.upFlag | layout.gatewayFlag)) != (layout.upFlag | layout.gatewayFlag) ||
            (flags & layout.hostFlag) || !(addrs & (1 << kDst)) || !(addrs & (1 << kGateway))) {
            continue;
        }
        const uint8_t *slots[kAddressSlots] {};
        size_t slotLengths[kAddressSlots] {};
        bool fits = true;
        for (size_t slot = 0, at = layout.headerSize; slot < kAddressSlots; ++slot) {
            if (!(addrs & (1 << slot))) {
                continue;
            }
            if (at + 1 > length) {
                fits = false;
                break;
            }
            const size_t saLength = message[at];
            if (at + saLength > length) {
                fits = false;
                break;
            }
            slots[slot] = message + at;
            slotLengths[slot] = saLength;
            at += padded(saLength);
        }
        if (!fits) {
            continue;
        }
        const uint8_t *dst = slots[kDst];
        const uint8_t *gateway = slots[kGateway];
        const uint8_t *mask = slots[kNetmask];
        // The default route: an all-zero destination and an all-zero (or
        // absent, or zero-length) netmask. Netmasks may be cut short.
        const auto zeroFrom = [&](const uint8_t *sa, size_t saLength) {
            return saLength <= addressOffset || isZero(sa + addressOffset, saLength - addressOffset);
        };
        if (slotLengths[kDst] < 2 || dst[1] != family || !zeroFrom(dst, slotLengths[kDst]) ||
            (mask && !zeroFrom(mask, slotLengths[kNetmask])) || slotLengths[kGateway] < addressOffset + addressSize ||
            gateway[1] != family || isZero(gateway + addressOffset, addressSize)) {
            continue;
        }
        RouterGateway found;
        if (ipv6) {
            found.ipv6 = true;
            std::memcpy(found.address6.data(), gateway + addressOffset, 16);
            if (slotLengths[kGateway] >= 28) {
                std::memcpy(&found.scope, gateway + 24, sizeof(found.scope));
            }
            auto &bytes = found.address6;
            if (bytes[0] == 0xfe && (bytes[1] & 0xc0) == 0x80) {
                // KAME stacks embed a link-local address's scope in bytes 2-3.
                const uint32_t embedded = (uint32_t(bytes[2]) << 8) | bytes[3];
                bytes[2] = bytes[3] = 0;
                if (!found.scope) {
                    found.scope = embedded ? embedded : readShort(message + layout.indexOffset);
                }
            } else {
                found.scope = 0;
            }
        } else {
            found.address = get32(gateway + addressOffset);
        }
        if (!(flags & layout.scopedFlag)) {
            return found;
        }
        if (!scoped) {
            scoped = found;
        }
    }
    return scoped;
}

} // namespace route

#ifdef REONE_BSD_ROUTES
namespace {

std::optional<RouterGateway> bsdDefaultGateway(bool ipv6) {
    route::BsdLayout layout;
    layout.headerSize = sizeof(struct rt_msghdr);
    layout.indexOffset = offsetof(struct rt_msghdr, rtm_index);
    layout.flagsOffset = offsetof(struct rt_msghdr, rtm_flags);
    layout.addrsOffset = offsetof(struct rt_msghdr, rtm_addrs);
#if defined(__APPLE__)
    layout.align = sizeof(uint32_t);
#elif defined(__NetBSD__)
    layout.align = sizeof(uint64_t);
#else
    layout.align = sizeof(long);
#endif
    layout.version = RTM_VERSION;
    layout.upFlag = RTF_UP;
    layout.gatewayFlag = RTF_GATEWAY;
    layout.hostFlag = RTF_HOST;
#ifdef RTF_IFSCOPE
    layout.scopedFlag = RTF_IFSCOPE;
#endif
    layout.familyInet = AF_INET;
    layout.familyInet6 = AF_INET6;
    int mib[6] {CTL_NET, PF_ROUTE, 0, ipv6 ? AF_INET6 : AF_INET, NET_RT_FLAGS, RTF_GATEWAY};
    std::vector<uint8_t> buffer;
    // The table can grow between the size query and the dump.
    for (int attempt = 0; attempt < 3; ++attempt) {
        size_t needed = 0;
        if (sysctl(mib, 6, nullptr, &needed, nullptr, 0) != 0) {
            return std::nullopt;
        }
        if (needed == 0) {
            return std::nullopt;
        }
        buffer.resize(needed + needed / 2);
        needed = buffer.size();
        if (sysctl(mib, 6, buffer.data(), &needed, nullptr, 0) == 0) {
            return route::parseBsdDump(buffer.data(), needed, ipv6, layout);
        }
        if (errno != ENOMEM) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

} // namespace
#endif

std::optional<RouterGateway> findDefaultGateway() {
#ifdef _WIN32
    // Only a route lookup: nothing is sent to this address.
    MIB_IPFORWARDROW row {};
    if (GetBestRoute(htonl(0x08080808), 0, &row) != NO_ERROR || row.dwForwardNextHop == 0) {
        return std::nullopt;
    }
    return RouterGateway {ntohl(row.dwForwardNextHop)};
#elif defined(__linux__)
    std::ifstream file("/proc/net/route");
    const std::string table((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const auto gateway = route::parseLinuxIpv4(table);
    if (!gateway) {
        return std::nullopt;
    }
    return RouterGateway {*gateway};
#elif defined(REONE_BSD_ROUTES)
    return bsdDefaultGateway(false);
#else
    return std::nullopt;
#endif
}

std::optional<RouterGateway> findDefaultGatewayV6() {
#if defined(REONE_BSD_ROUTES)
    return bsdDefaultGateway(true);
#elif defined(_WIN32) || defined(__linux__)
    RouterGateway gateway;
    gateway.ipv6 = true;
#ifdef _WIN32
    // Only a route lookup: nothing is sent to this address.
    SOCKADDR_INET destination {};
    destination.Ipv6.sin6_family = AF_INET6;
    if (inet_pton(AF_INET6, "2001:4860:4860::8888", &destination.Ipv6.sin6_addr) != 1) {
        return std::nullopt;
    }
    MIB_IPFORWARD_ROW2 row {};
    SOCKADDR_INET source {};
    if (GetBestRoute2(nullptr, 0, nullptr, &destination, 0, &row, &source) != NO_ERROR ||
        row.NextHop.si_family != AF_INET6) {
        return std::nullopt;
    }
    std::memcpy(gateway.address6.data(), &row.NextHop.Ipv6.sin6_addr, 16);
    gateway.scope = row.InterfaceIndex;
#else
    std::ifstream file("/proc/net/ipv6_route");
    const std::string table((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const auto parsed = route::parseLinuxIpv6(table);
    if (!parsed) {
        return std::nullopt;
    }
    gateway.address6 = parsed->address;
    gateway.scope = if_nametoindex(parsed->interfaceName.c_str());
#endif
    if (isZero(gateway.address6.data(), gateway.address6.size())) {
        return std::nullopt; // on-link: no router in the way
    }
    if (!(gateway.address6[0] == 0xfe && (gateway.address6[1] & 0xc0) == 0x80)) {
        gateway.scope = 0;
    }
    return gateway;
#else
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
    // `client` is our address as PCP carries it.
    bool open(const RouterGateway &gateway, const std::optional<Ipv6Address> &source, Ipv6Address &client) {
#ifdef _WIN32
        if (!winsock) {
            return false;
        }
#endif
        if (gateway.ipv6) {
            handle = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
            if (handle == kNoSocket) {
                return false;
            }
            if (source) {
                sockaddr_in6 from {};
                from.sin6_family = AF_INET6;
                std::memcpy(&from.sin6_addr, source->data(), 16);
                if (bind(handle, reinterpret_cast<sockaddr *>(&from), sizeof(from)) != 0) {
                    return false;
                }
            }
            sockaddr_in6 to {};
            to.sin6_family = AF_INET6;
            std::memcpy(&to.sin6_addr, gateway.address6.data(), 16);
            to.sin6_port = htons(gateway.port);
            to.sin6_scope_id = gateway.scope;
            if (connect(handle, reinterpret_cast<sockaddr *>(&to), sizeof(to)) != 0) {
                return false;
            }
            sockaddr_in6 local {};
            socklen_t length = sizeof(local);
            if (getsockname(handle, reinterpret_cast<sockaddr *>(&local), &length) != 0) {
                return false;
            }
            std::memcpy(client.data(), &local.sin6_addr, 16);
            return !isZero(client.data(), client.size());
        }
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
        const auto address = ntohl(local.sin_addr.s_addr);
        client = pcp::mapIpv4(address);
        return address != 0;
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

RouterPortClient::RouterPortClient(RouterGateway gateway, uint16_t internalPort, std::function<bool()> cancelled, Waits waits,
                                   std::optional<Ipv6Address> source) :
    _gateway(gateway),
    _internalPort(internalPort),
    _cancelled(std::move(cancelled)),
    _waits(std::move(waits)),
    _source(source) {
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
RouterPortClient::Outcome RouterPortClient::exchange(const Request &request, const Waits &waits, bool cancellable, Accept accept, bool *sent) {
    Socket socket;
    Ipv6Address client {};
    if (!socket.open(_gateway, _source, client)) {
        return Outcome::NoAnswer;
    }
    _client = client;
    uint8_t buffer[kMaxReply + 4];
    for (const auto wait : waits) {
        if (cancellable && _cancelled && _cancelled()) {
            return Outcome::Cancelled;
        }
        socket.drain();
        if (!socket.send(request.data(), request.size())) {
            return Outcome::NoAnswer;
        }
        if (sent) {
            *sent = true;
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

void RouterPortClient::observeEpoch(RouterMethod method, uint32_t epoch) {
    const auto now = Clock::now();
    if (_epoch.known &&
        !epochContinuous(method, _epoch.value, epoch, std::chrono::duration_cast<std::chrono::milliseconds>(now - _epoch.at))) {
        _restarted = true;
    }
    _epoch = {true, epoch, now};
}

RouterPortClient::Outcome RouterPortClient::mapPcp(uint32_t lifetime, uint16_t suggestedPort, const Ipv6Address &suggestedAddress, bool &tryNatPmp) {
    // The request carries our own address, which only the socket knows.
    {
        Socket socket;
        if (!socket.open(_gateway, _source, _client)) {
            return Outcome::NoAnswer;
        }
    }
    const auto request = pcp::encodeMap(_nonce, _client, _internalPort, suggestedPort, suggestedAddress, lifetime);
    std::optional<pcp::MapReply> reply;
    bool unsupported = false;
    bool sent = false;
    const auto outcome = exchange(request, _waits, true, [&](const uint8_t *data, size_t size) {
        reply = pcp::parseMap(data, size, _nonce, _internalPort);
        // A NAT-PMP gateway, or one that speaks only PCP version 1.
        unsupported = !reply && (natpmp::isUnsupportedVersion(data, size) ||
                                 (size >= 24 && data[0] == 1 && data[1] == (0x80 | pcp::kOpMap) &&
                                  data[3] == pcp::kResultUnsupportedVersion));
        return reply || unsupported;
    }, &sent);
    if (outcome != Outcome::Mapped) {
        // The router may answer after we stopped listening.
        _maybePcp = _maybePcp || (sent && lifetime != 0);
        return outcome;
    }
    _maybePcp = false; // a reply says what exists: _owned covers a mapping
    if (unsupported) {
        tryNatPmp = !_gateway.ipv6; // NAT-PMP is IPv4 only
        return Outcome::Refused;
    }
    observeEpoch(RouterMethod::Pcp, reply->epoch);
    if (reply->result != 0) {
        _lastResult = reply->result;
        return Outcome::Refused;
    }
    if (!reply->lifetime || !reply->externalPort) {
        return Outcome::Refused;
    }
    RouterLease lease;
    lease.method = RouterMethod::Pcp;
    lease.externalAddress = reply->externalAddress;
    lease.externalPort = reply->externalPort;
    lease.lifetime = reply->lifetime;
    lease.externalAddress6 = reply->externalAddress6;
    _lease = lease;
    _owned = true;
    // An IPv4 gateway must give an IPv4 address and an IPv6 one an IPv6
    // address; anything else is unusable, and the caller releases it.
    if (_gateway.ipv6 ? reply->externalAddress != 0 || isZero(reply->externalAddress6.data(), 16) : !reply->externalAddress) {
        return Outcome::Refused;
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
    observeEpoch(RouterMethod::NatPmp, address->epoch);
    if (address->result != 0) {
        _lastResult = address->result;
        return Outcome::Refused;
    }
    std::optional<natpmp::MapReply> reply;
    bool sent = false;
    outcome = exchange(natpmp::encodeMapUdp(_internalPort, suggestedPort, lifetime), waits, true,
                       [&](const uint8_t *data, size_t size) {
                           reply = natpmp::parseMapUdp(data, size, _internalPort);
                           return reply.has_value();
                       }, &sent);
    if (outcome != Outcome::Mapped) {
        _maybeNatPmp = _maybeNatPmp || (sent && lifetime != 0);
        return outcome;
    }
    _maybeNatPmp = false;
    observeEpoch(RouterMethod::NatPmp, reply->epoch);
    if (reply->result != 0) {
        _lastResult = reply->result;
        return Outcome::Refused;
    }
    if (!reply->lifetime || !reply->externalPort) {
        return Outcome::Refused;
    }
    RouterLease lease;
    lease.method = RouterMethod::NatPmp;
    lease.externalAddress = address->address;
    lease.externalPort = reply->externalPort;
    lease.lifetime = reply->lifetime;
    lease.externalAddress6 = pcp::mapIpv4(address->address);
    _lease = lease;
    _owned = true;
    return Outcome::Mapped;
}

RouterPortClient::Outcome RouterPortClient::map(uint32_t lifetime) {
    release();
    _epoch = {};
    bool tryNatPmp = false;
    // A pinhole asks for our own address and port: an IPv6 firewall maps
    // them unchanged (RFC 6887 section 11.1).
    const auto suggested = _gateway.ipv6 && _source ? *_source : pcp::mapIpv4(0);
    const auto outcome = mapPcp(lifetime, _gateway.ipv6 ? _internalPort : 0, suggested, tryNatPmp);
    if (outcome == Outcome::Mapped || outcome == Outcome::Cancelled || (outcome == Outcome::Refused && !tryNatPmp) ||
        _gateway.ipv6) {
        _restarted = false;
        return outcome;
    }
    // A gateway that ignored PCP gets a shorter NAT-PMP chance before the
    // player sees the fallback; one that rejected the version gets them all.
    Waits waits = _waits;
    if (!tryNatPmp && waits.size() > 2) {
        waits.resize(2);
    }
    _epoch = {};
    const auto natPmp = mapNatPmp(lifetime, _internalPort, waits);
    _restarted = false;
    return natPmp;
}

RouterPortClient::Outcome RouterPortClient::remap(uint32_t lifetime) {
    const auto &previous = _lease;
    bool tryNatPmp = false;
    return previous.method == RouterMethod::Pcp
               ? mapPcp(lifetime, previous.externalPort, previous.externalAddress6, tryNatPmp)
               : mapNatPmp(lifetime, previous.externalPort, _waits);
}

RouterPortClient::Outcome RouterPortClient::renew(uint32_t lifetime) {
    if (!_owned) {
        return Outcome::Refused;
    }
    const auto previous = _lease;
    _restarted = false;
    const auto outcome = remap(lifetime);
    const bool restarted = std::exchange(_restarted, false);
    if (outcome != Outcome::Mapped) {
        return outcome;
    }
    if (restarted) {
        // The renewal made a new mapping on a gateway that had forgotten the
        // old one, so a different port is news, not a refusal.
        return Outcome::Rebooted;
    }
    if (_lease.method != previous.method || _lease.externalPort != previous.externalPort ||
        _lease.externalAddress6 != previous.externalAddress6) {
        return Outcome::Refused;
    }
    return Outcome::Mapped;
}

RouterPortClient::Outcome RouterPortClient::checkEpoch(uint32_t lifetime) {
    if (!_owned) {
        return Outcome::Refused;
    }
    const Waits waits(2, _waits.front());
    std::optional<uint32_t> epoch;
    Outcome outcome;
    if (_lease.method == RouterMethod::Pcp) {
        outcome = exchange(pcp::encodeAnnounce(_client), waits, true, [&](const uint8_t *data, size_t size) {
            const auto reply = pcp::parseAnnounce(data, size);
            if (reply && reply->result == 0) {
                epoch = reply->epoch;
            }
            return reply.has_value();
        });
    } else {
        outcome = exchange(natpmp::encodeAddress(), waits, true, [&](const uint8_t *data, size_t size) {
            const auto reply = natpmp::parseAddress(data, size);
            if (reply) {
                epoch = reply->epoch;
            }
            return reply.has_value();
        });
    }
    if (outcome != Outcome::Mapped || !epoch) {
        return outcome == Outcome::Cancelled ? outcome : Outcome::NoAnswer;
    }
    _restarted = false;
    observeEpoch(_lease.method, *epoch);
    if (!std::exchange(_restarted, false)) {
        return Outcome::Mapped;
    }
    // RFC 6887 section 8.5 and RFC 6886 section 3.7: the gateway lost its
    // mappings, so make ours again now rather than at the next renewal.
    const auto recreated = remap(lifetime);
    _restarted = false;
    if (recreated == Outcome::Mapped) {
        return Outcome::Rebooted;
    }
    return recreated == Outcome::Cancelled ? recreated : Outcome::Refused;
}

void RouterPortClient::release() {
    const bool owned = std::exchange(_owned, false);
    const auto ownedMethod = owned ? _lease.method : RouterMethod::None;
    const bool maybePcp = std::exchange(_maybePcp, false) && ownedMethod != RouterMethod::Pcp;
    const bool maybeNatPmp = std::exchange(_maybeNatPmp, false) && ownedMethod != RouterMethod::NatPmp;
    // Only ever the mapping this client created or may have created: PCP
    // matches it by nonce, and NAT-PMP by our internal port, which this
    // process has bound.
    const auto deletePcp = [&](const Waits &waits) {
        const auto request = pcp::encodeMap(_nonce, _client, _internalPort, 0, _gateway.ipv6 ? Ipv6Address {} : pcp::mapIpv4(0), 0);
        exchange(request, waits, false, [&](const uint8_t *data, size_t size) {
            return pcp::parseMap(data, size, _nonce, _internalPort).has_value();
        });
    };
    const auto deleteNatPmp = [&](const Waits &waits) {
        exchange(natpmp::encodeMapUdp(_internalPort, 0, 0), waits, false, [&](const uint8_t *data, size_t size) {
            return natpmp::parseMapUdp(data, size, _internalPort).has_value();
        });
    };
    if (owned) {
        const Waits waits(2, _waits.front());
        if (ownedMethod == RouterMethod::Pcp) {
            deletePcp(waits);
        } else if (ownedMethod == RouterMethod::NatPmp) {
            deleteNatPmp(waits);
        }
    }
    // Unconfirmed: one try, and a short wait, so a silent or cancelled
    // gateway does not hold up stop() or the fallback.
    const Waits once(1, (std::min)(_waits.front(), std::chrono::milliseconds(250)));
    if (maybePcp) {
        deletePcp(once);
    }
    if (maybeNatPmp) {
        deleteNatPmp(once);
    }
}

} // namespace reone::net
