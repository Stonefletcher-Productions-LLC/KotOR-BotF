/* Copyright (c) 2026 The reone project contributors */

#include "reone/net/joincode.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cwctype>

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
    if (text.front() != '[' && inet_pton(AF_INET, host.c_str(), &ipv4) == 1) {
        return host + ":" + std::to_string(port);
    }
    if (text.front() == '[' && inet_pton(AF_INET6, host.c_str(), &ipv6) == 1) {
        char canonical[INET6_ADDRSTRLEN] {};
        if (inet_ntop(AF_INET6, &ipv6, canonical, sizeof(canonical))) {
            return "[" + std::string(canonical) + "]:" + std::to_string(port);
        }
    }
    return {};
}

} // namespace

std::vector<std::string> peerInviteAddresses(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    if (text.size() > kMaxPeerInviteLength) return {};
    if (!hasPeerInvitePrefix(text)) {
        return {};
    }
    text.remove_prefix(5);
    std::vector<std::string> addresses;
    while (true) {
        const auto separator = text.find(',');
        auto endpoint = parsePeerEndpoint(text.substr(0, separator));
        if (endpoint.empty() || addresses.size() == kMaxPeerInviteCandidates ||
            std::find(addresses.begin(), addresses.end(), endpoint) != addresses.end()) {
            return {};
        }
        addresses.push_back(std::move(endpoint));
        if (separator == std::string_view::npos) break;
        text.remove_prefix(separator + 1);
    }
    return addresses;
}

std::string combinePeerInvites(const std::string &ipv6, const std::string &mappedIpv4, const std::vector<std::string> &lan) {
    std::vector<std::string> endpoints;
    auto add = [&](const std::string &invite) {
        auto parsed = peerInviteAddresses(invite);
        if (parsed.size() == 1 && endpoints.size() < kMaxPeerInviteCandidates &&
            std::find(endpoints.begin(), endpoints.end(), parsed.front()) == endpoints.end()) {
            endpoints.push_back(std::move(parsed.front()));
        }
    };
    add(ipv6);
    add(mappedIpv4);
    if (endpoints.empty()) return {};
    for (const auto &invite : lan) add(invite);
    std::string out = "BOTF-";
    for (size_t i = 0; i < endpoints.size(); ++i) {
        out += (i ? "," : "") + endpoints[i];
    }
    return out;
}

std::string normalizePeerInvite(std::string_view text) {
    const auto addresses = peerInviteAddresses(text);
    if (addresses.empty()) return {};
    std::string out = "BOTF-";
    for (size_t i = 0; i < addresses.size(); ++i) {
        out += (i ? "," : "") + addresses[i];
    }
    return out;
}

std::string sanitizeJoinEntry(std::string_view text) {
    // Do not join words across separators: a chat message may surround an invite.
    for (size_t i = 0; i < text.size(); ++i) {
        if ((i == 0 || !std::isalnum(static_cast<unsigned char>(text[i - 1]))) &&
            hasPeerInvitePrefix(text.substr(i))) {
            auto token = text.substr(i);
            auto end = token.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-:.[],");
            token = token.substr(0, end);
            // In a chat message, sentence punctuation may follow the invite
            // ("join BOTF-1.2.3.4:27015."). An entry that is only the token is
            // being typed, so keep a separator the player just entered there.
            const bool surrounded = i > 0 || i + token.size() < text.size();
            for (;;) {
                if (auto address = normalizePeerInvite(token); !address.empty()) {
                    return address;
                }
                if (!surrounded || token.empty() || std::string_view(".,:").find(token.back()) == std::string_view::npos) {
                    break;
                }
                token.remove_suffix(1);
            }
        }
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    if (text.size() > kMaxPeerInviteLength) {
        return {};
    }
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

namespace {

// Ahead in the LAN list: an adapter with a default gateway, then a lower metric.
bool betterLanRoute(const PeerInviteCandidate &a, const PeerInviteCandidate &b) {
    if (a.defaultGateway != b.defaultGateway) return a.defaultGateway;
    return a.metric < b.metric;
}

} // namespace

PeerInvites selectPeerInvites(const std::vector<PeerInviteCandidate> &candidates, uint16_t port) {
    PeerInvites invites;
    const PeerInviteCandidate *best = nullptr;
    std::vector<const PeerInviteCandidate *> lanIpv4;
    std::vector<const PeerInviteCandidate *> lanUla;
    for (const auto &candidate : candidates) {
        in6_addr ipv6 {};
        if (inet_pton(AF_INET6, candidate.address.c_str(), &ipv6) == 1) {
            const auto *bytes = ipv6.s6_addr;
            const bool teredo = bytes[0] == 0x20 && bytes[1] == 0x01 && bytes[2] == 0 && bytes[3] == 0;
            const bool sixToFour = bytes[0] == 0x20 && bytes[1] == 0x02;
            if (!candidate.virtualInterface && !candidate.tailscale && (bytes[0] & 0xe0) == 0x20 &&
                !teredo && !sixToFour && invites.globalIpv6.empty()) {
                invites.globalIpv6 = "BOTF-[" + candidate.address + "]:" + std::to_string(port);
            }
            // Unique local fc00::/7, except Tailscale's fd7a:115c:a1e0::/48 (its own invite).
            const bool ula = (bytes[0] & 0xfe) == 0xfc;
            const bool tailscaleUla = bytes[0] == 0xfd && bytes[1] == 0x7a && bytes[2] == 0x11 && bytes[3] == 0x5c &&
                                      bytes[4] == 0xa1 && bytes[5] == 0xe0;
            if (ula && !tailscaleUla && !candidate.virtualInterface && !candidate.tailscale) {
                lanUla.push_back(&candidate);
            }
            continue;
        }
        in_addr ip {};
        if (inet_pton(AF_INET, candidate.address.c_str(), &ip) != 1) {
            continue;
        }
        const auto value = ntohl(ip.s_addr);
        if ((value >> 24) == 0 || (value >> 24) == 127 || (value >> 16) == 0xa9fe || (value >> 28) >= 14) {
            continue;
        }
        auto invite = "BOTF-" + candidate.address + ":" + std::to_string(port);
        if (candidate.tailscale) {
            if ((value & 0xffc00000) == 0x64400000 && invites.tailscale.empty()) {
                invites.tailscale = std::move(invite);
            }
            continue;
        }
        if (candidate.virtualInterface) {
            continue;
        }
        // RFC 1918 only: 100.64.0.0/10 (carrier-grade NAT, Tailscale) and public
        // addresses are not LAN routes.
        if ((value >> 24) == 10 || (value & 0xfff00000) == 0xac100000 || (value >> 16) == 0xc0a8) {
            lanIpv4.push_back(&candidate);
        }
        if (!best || (candidate.defaultGateway && !best->defaultGateway) ||
            (candidate.defaultGateway == best->defaultGateway && candidate.metric < best->metric)) {
            best = &candidate;
            invites.direct = std::move(invite);
        }
    }
    // Best IPv4 first, then one ULA (a second family when IPv4 differs per
    // network), then any other IPv4 adapters.
    std::stable_sort(lanIpv4.begin(), lanIpv4.end(), [](auto *a, auto *b) { return betterLanRoute(*a, *b); });
    std::stable_sort(lanUla.begin(), lanUla.end(), [](auto *a, auto *b) { return betterLanRoute(*a, *b); });
    std::vector<std::string> ordered;
    if (!lanIpv4.empty()) ordered.push_back("BOTF-" + lanIpv4.front()->address + ":" + std::to_string(port));
    if (!lanUla.empty()) ordered.push_back("BOTF-[" + lanUla.front()->address + "]:" + std::to_string(port));
    for (size_t i = 1; i < lanIpv4.size(); ++i) {
        ordered.push_back("BOTF-" + lanIpv4[i]->address + ":" + std::to_string(port));
    }
    for (auto &invite : ordered) {
        if (invites.lan.size() == kMaxLanInviteCandidates) break;
        if (std::find(invites.lan.begin(), invites.lan.end(), invite) == invites.lan.end()) {
            invites.lan.push_back(std::move(invite));
        }
    }
    return invites;
}

PeerInvites localPeerInvites(uint16_t port) {
    std::vector<PeerInviteCandidate> candidates;
#ifdef _WIN32
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS;
    ULONG size = 15000;
    std::vector<unsigned char> adapterBuffer(size);
    auto *adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(adapterBuffer.data());
    auto result = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, adapters, &size);
    if (result == ERROR_BUFFER_OVERFLOW) {
        adapterBuffer.resize(size);
        adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(adapterBuffer.data());
        result = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, adapters, &size);
    }
    if (result == NO_ERROR) {
        for (auto *adapter = adapters; adapter; adapter = adapter->Next) {
            if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
                continue;
            }
            std::wstring name = adapter->FriendlyName ? adapter->FriendlyName : L"";
            name += L" ";
            name += adapter->Description ? adapter->Description : L"";
            std::transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return std::towlower(c); });
            const bool tailscale = name.find(L"tailscale") != std::wstring::npos;
            bool virtualInterface = adapter->IfType != IF_TYPE_ETHERNET_CSMACD && adapter->IfType != IF_TYPE_IEEE80211;
            for (auto marker : {L"vethernet", L"hyper-v", L"virtualbox", L"vmware", L"docker", L"vpn", L"tap-", L"wintun"}) {
                virtualInterface = virtualInterface || name.find(marker) != std::wstring::npos;
            }
            bool gateway = false;
            for (auto *entry = adapter->FirstGatewayAddress; entry; entry = entry->Next) {
                auto *address = entry->Address.lpSockaddr;
                gateway = gateway || (address && address->sa_family == AF_INET &&
                                      reinterpret_cast<const sockaddr_in *>(address)->sin_addr.s_addr != 0);
            }
            for (auto *address = adapter->FirstUnicastAddress; address; address = address->Next) {
                auto *socket = address->Address.lpSockaddr;
                if (!socket || (socket->sa_family != AF_INET && socket->sa_family != AF_INET6) ||
                    address->DadState != IpDadStatePreferred || address->ValidLifetime == 0 ||
                    (socket->sa_family == AF_INET6 && address->SuffixOrigin == IpSuffixOriginRandom)) {
                    continue;
                }
                char buffer[INET6_ADDRSTRLEN] {};
                const void *ip = socket->sa_family == AF_INET ? static_cast<const void *>(&reinterpret_cast<const sockaddr_in *>(socket)->sin_addr)
                                                              : static_cast<const void *>(&reinterpret_cast<const sockaddr_in6 *>(socket)->sin6_addr);
                if (inet_ntop(socket->sa_family, ip, buffer, sizeof(buffer))) {
                    candidates.push_back({buffer, gateway, adapter->Ipv4Metric, virtualInterface, tailscale});
                }
            }
        }
    }
#else
    ifaddrs *addresses = nullptr;
    if (getifaddrs(&addresses) == 0) {
        for (auto *address = addresses; address; address = address->ifa_next) {
            if (!address->ifa_addr || (address->ifa_addr->sa_family != AF_INET && address->ifa_addr->sa_family != AF_INET6) ||
                !(address->ifa_flags & IFF_UP) || (address->ifa_flags & IFF_LOOPBACK)) {
                continue;
            }
            const std::string_view name(address->ifa_name);
#ifdef __APPLE__
            const bool tailscale = name.rfind("utun", 0) == 0;
#else
            const bool tailscale = name.rfind("tailscale", 0) == 0;
#endif
            bool virtualInterface = (address->ifa_flags & IFF_POINTOPOINT) != 0;
            for (auto prefix : {"veth", "docker", "virbr", "vbox", "vmnet", "br-", "tun", "tap", "utun", "wg"}) {
                virtualInterface = virtualInterface || name.rfind(prefix, 0) == 0;
            }
            char buffer[INET6_ADDRSTRLEN] {};
            const auto *socket = address->ifa_addr;
            const void *ip = socket->sa_family == AF_INET ? static_cast<const void *>(&reinterpret_cast<const sockaddr_in *>(socket)->sin_addr)
                                                          : static_cast<const void *>(&reinterpret_cast<const sockaddr_in6 *>(socket)->sin6_addr);
            if (inet_ntop(socket->sa_family, ip, buffer, sizeof(buffer))) {
                candidates.push_back({buffer, false, 0, virtualInterface, tailscale});
            }
        }
        freeifaddrs(addresses);
    }
#endif
    return selectPeerInvites(candidates, port);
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
