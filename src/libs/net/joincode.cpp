/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/joincode.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#endif

namespace reone {

namespace net {

std::string normalizeJoinCode(std::string_view text) {
    if (text.size() > 16) {
        return std::string();
    }
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
        --end;
    }
    std::string code;
    int dashes = 0;
    for (size_t i = begin; i < end; ++i) {
        char c = static_cast<char>(std::toupper(static_cast<unsigned char>(text[i])));
        if (c == '-') {
            ++dashes;
            continue;
        }
        if (!std::strchr(kJoinCodeAlphabet, c) || c == '\0') {
            return std::string();
        }
        code.push_back(c);
    }
    if (dashes > 1 || code.size() != kJoinCodeLength) {
        return std::string();
    }
    return code;
}

std::string displayJoinCode(const std::string &code) {
    if (code.size() != kJoinCodeLength) {
        return code;
    }
    return code.substr(0, 4) + "-" + code.substr(4);
}

bool looksLikeAddress(std::string_view text) {
    auto colon = text.rfind(':');
    if (colon == std::string_view::npos || colon == 0 || colon + 1 >= text.size()) {
        return false;
    }
    auto port = text.substr(colon + 1);
    return std::all_of(port.begin(), port.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
}

bool parseServiceAddress(std::string_view text, std::string &host, uint16_t &port) {
    for (std::string_view scheme : {"kc://", "tcp://"}) {
        if (text.size() > scheme.size() && text.substr(0, scheme.size()) == scheme) {
            text.remove_prefix(scheme.size());
            break;
        }
    }
    while (!text.empty() && text.back() == '/') {
        text.remove_suffix(1);
    }
    if (text.empty() || text.size() > 253) {
        return false;
    }
    port = kDefaultServicePort;
    std::string_view name = text;
    auto colon = text.rfind(':');
    if (colon != std::string_view::npos) {
        auto digits = text.substr(colon + 1);
        if (digits.empty() || digits.size() > 5 ||
            !std::all_of(digits.begin(), digits.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) {
            return false;
        }
        int value = std::stoi(std::string(digits));
        if (value < 1 || value > 65535) {
            return false;
        }
        port = static_cast<uint16_t>(value);
        name = text.substr(0, colon);
    }
    if (name.size() >= 2 && name.front() == '[' && name.back() == ']') {
        name = name.substr(1, name.size() - 2);
    }
    if (name.empty()) {
        return false;
    }
    for (char c : name) {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == ':')) {
            return false;
        }
    }
    host = std::string(name);
    return true;
}

bool hasPeerInvitePrefix(std::string_view text) {
    constexpr std::string_view prefix = "BOTF-";
    return text.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), text.begin(), [](char expected, char actual) {
        return expected == std::toupper(static_cast<unsigned char>(actual));
    });
}

namespace {

std::string parsePeerEndpoint(std::string_view text) {
    std::string host;
    uint16_t port;
    if (!looksLikeAddress(text) || text.find('/') != std::string_view::npos || !parseServiceAddress(text, host, port)) {
        return {};
    }
    in_addr ipv4 {};
    in6_addr ipv6 {};
    if (inet_pton(AF_INET, host.c_str(), &ipv4) == 1) {
        return host + ":" + std::to_string(port);
    }
    if (text.front() == '[' && inet_pton(AF_INET6, host.c_str(), &ipv6) == 1) {
        return "[" + host + "]:" + std::to_string(port);
    }
    return {};
}

} // namespace

std::vector<std::string> peerInviteAddresses(std::string_view text) {
    if (!hasPeerInvitePrefix(text)) {
        return {};
    }
    text.remove_prefix(5);
    const auto separator = text.find(',');
    auto first = parsePeerEndpoint(text.substr(0, separator));
    if (first.empty()) return {};
    if (separator == std::string_view::npos) return {std::move(first)};
    auto second = parsePeerEndpoint(text.substr(separator + 1));
    if (second.empty() || (first.front() == '[') == (second.front() == '[')) return {};
    return {std::move(first), std::move(second)};
}

std::string combinePeerInvites(const std::string &ipv6, const std::string &mappedIpv4) {
    if (ipv6.empty()) return mappedIpv4;
    if (mappedIpv4.empty()) return ipv6;
    return ipv6 + "," + mappedIpv4.substr(5);
}

namespace {

void addPeerInvite(PeerInvites &invites, bool &hasGlobalAddress, const sockaddr *address, uint16_t port, bool overlayInterface) {
    char buffer[INET6_ADDRSTRLEN] {};
    if (address->sa_family == AF_INET6) {
        const auto &ip = reinterpret_cast<const sockaddr_in6 *>(address)->sin6_addr;
        // Only advertise globally scoped IPv6. Link-local addresses need a zone
        // on the guest and cannot be used across networks.
        if (!overlayInterface && (ip.s6_addr[0] & 0xe0) == 0x20 && invites.globalIpv6.empty() &&
            inet_ntop(AF_INET6, &ip, buffer, sizeof(buffer))) {
            invites.globalIpv6 = "BOTF-[" + std::string(buffer) + "]:" + std::to_string(port);
            invites.direct = invites.globalIpv6;
            hasGlobalAddress = true;
        }
        return;
    }
    if (address->sa_family != AF_INET) {
        return;
    }
    const auto &ip = reinterpret_cast<const sockaddr_in *>(address)->sin_addr;
    const auto value = ntohl(ip.s_addr);
    if ((value >> 24) == 127 || (value >> 16) == 0xa9fe || !value ||
        !inet_ntop(AF_INET, &ip, buffer, sizeof(buffer))) {
        return;
    }
    auto invite = "BOTF-" + std::string(buffer) + ":" + std::to_string(port);
    if ((value & 0xffc00000) == 0x64400000) {
        if (overlayInterface && invites.tailscale.empty()) {
            invites.tailscale = std::move(invite);
        }
        return;
    }
    const bool privateAddress = (value >> 24) == 10 || (value >> 20) == 0xac1 || (value >> 16) == 0xc0a8;
    if (invites.direct.empty() || (!privateAddress && !hasGlobalAddress)) {
        invites.direct = std::move(invite);
        hasGlobalAddress = !privateAddress;
    }
}

} // namespace

PeerInvites localPeerInvites(uint16_t port) {
    PeerInvites invites;
    bool hasGlobalAddress = false;
#ifdef _WIN32
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG size = 15000;
    std::vector<unsigned char> buffer(size);
    auto *adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
    auto result = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, adapters, &size);
    if (result == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(size);
        adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data());
        result = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, adapters, &size);
    }
    if (result == NO_ERROR) {
        for (auto *adapter = adapters; adapter; adapter = adapter->Next) {
            if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
                continue;
            }
            const bool overlayInterface = adapter->FriendlyName &&
                std::wstring_view(adapter->FriendlyName).find(L"Tailscale") != std::wstring_view::npos;
            for (auto *address = adapter->FirstUnicastAddress; address; address = address->Next) {
                addPeerInvite(invites, hasGlobalAddress, address->Address.lpSockaddr, port, overlayInterface);
            }
        }
    }
#else
    ifaddrs *addresses = nullptr;
    if (getifaddrs(&addresses) == 0) {
        for (auto *address = addresses; address; address = address->ifa_next) {
            if (address->ifa_addr && (address->ifa_flags & IFF_UP) && !(address->ifa_flags & IFF_LOOPBACK)) {
                const std::string_view name(address->ifa_name);
#ifdef __APPLE__
                const bool overlayInterface = name.rfind("utun", 0) == 0;
#else
                const bool overlayInterface = name.rfind("tailscale", 0) == 0;
#endif
                addPeerInvite(invites, hasGlobalAddress, address->ifa_addr, port, overlayInterface);
            }
        }
        freeifaddrs(addresses);
    }
#endif
    return invites;
}

namespace {

constexpr char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int base64Value(char c) {
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    if (c == '+') {
        return 62;
    }
    if (c == '/') {
        return 63;
    }
    return -1;
}

} // namespace

std::string base64Encode(const uint8_t *data, size_t size) {
    std::string out;
    out.reserve((size + 2) / 3 * 4);
    for (size_t i = 0; i < size; i += 3) {
        uint32_t n = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < size) {
            n |= static_cast<uint32_t>(data[i + 1]) << 8;
        }
        if (i + 2 < size) {
            n |= data[i + 2];
        }
        out.push_back(kBase64[(n >> 18) & 63]);
        out.push_back(kBase64[(n >> 12) & 63]);
        out.push_back(i + 1 < size ? kBase64[(n >> 6) & 63] : '=');
        out.push_back(i + 2 < size ? kBase64[n & 63] : '=');
    }
    return out;
}

bool base64Decode(std::string_view text, std::vector<uint8_t> &out) {
    out.clear();
    if (text.size() % 4 != 0) {
        return false;
    }
    out.reserve(text.size() / 4 * 3);
    for (size_t i = 0; i < text.size(); i += 4) {
        int v[4];
        int padding = 0;
        for (int k = 0; k < 4; ++k) {
            char c = text[i + k];
            if (c == '=') {
                // Padding only at the very end, in the last two places.
                if (i + 4 != text.size() || k < 2) {
                    return false;
                }
                ++padding;
                v[k] = 0;
            } else {
                if (padding) {
                    return false;
                }
                v[k] = base64Value(c);
                if (v[k] < 0) {
                    return false;
                }
            }
        }
        // Padding stands in for bits that must be zero; otherwise two different
        // texts would decode to the same bytes (not canonical).
        if ((padding == 2 && (v[1] & 0x0f) != 0) || (padding == 1 && (v[2] & 0x03) != 0)) {
            return false;
        }
        uint32_t n = (v[0] << 18) | (v[1] << 12) | (v[2] << 6) | v[3];
        out.push_back(static_cast<uint8_t>(n >> 16));
        if (padding < 2) {
            out.push_back(static_cast<uint8_t>(n >> 8));
        }
        if (padding < 1) {
            out.push_back(static_cast<uint8_t>(n));
        }
    }
    return true;
}

} // namespace net

} // namespace reone
