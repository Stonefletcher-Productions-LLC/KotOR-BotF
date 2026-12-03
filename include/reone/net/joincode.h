/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace reone {

namespace net {

/**
 * Join codes (CO-OP_DESIGN.md, "Hosting and joining a session"): eight
 * characters from an alphabet without look-alikes (no 0/O, 1/I/L), shown
 * as XXXX-XXXX. Typed codes are case-insensitive and the dash is optional.
 * tools/coopserver/joincode.py has the same rules.
 */
constexpr char kJoinCodeAlphabet[] = "23456789ABCDEFGHJKMNPQRSTUVWXYZ";
constexpr size_t kJoinCodeLength = 8;

/** The canonical code for what a player typed or pasted, or empty when it is not one. */
std::string normalizeJoinCode(std::string_view text);

/** XXXX-XXXX for a canonical code. */
std::string displayJoinCode(const std::string &code);

/** True for "ip:port" or "host:port" (what --join takes besides a code). */
bool looksLikeAddress(std::string_view text);

/**
 * The join-code service address from --coop-server: "host", "host:port",
 * "tcp://host:port" or "kc://host:port". The default port is 27200.
 */
bool parseServiceAddress(std::string_view text, std::string &host, uint16_t &port);

struct PeerInvites {
    std::string direct;
    std::string globalIpv6;
    std::string tailscale;
};

// Portable invites contain up to two numeric endpoints and need no lookup service.
PeerInvites localPeerInvites(uint16_t port);
bool hasPeerInvitePrefix(std::string_view text);
std::vector<std::string> peerInviteAddresses(std::string_view text);
std::string combinePeerInvites(const std::string &ipv6, const std::string &mappedIpv4);

constexpr uint16_t kDefaultServicePort = 27200;

std::string base64Encode(const uint8_t *data, size_t size);
/** Strict: false for anything but canonical, padded base64. */
bool base64Decode(std::string_view text, std::vector<uint8_t> &out);

} // namespace net

} // namespace reone
