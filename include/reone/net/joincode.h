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

/**
 * A pasteable peer invite is "BOTF-" plus up to kMaxPeerInviteCandidates
 * numeric endpoints separated by commas, tried in order with a short stagger
 * (the first route that completes a handshake wins). Invites with one or two
 * endpoints keep the format older builds read; older builds reject longer
 * invites as invalid (doc/coop.md, "Invite routes").
 */
constexpr size_t kMaxPeerInviteCandidates = 4;
/** Private LAN endpoints appended to an internet invite, at most. */
constexpr size_t kMaxLanInviteCandidates = 2;
/** Four bracketed IPv6 endpoints with ports, three commas and the prefix fit. */
constexpr size_t kMaxPeerInviteLength = 200;

struct PeerInvites {
    std::string direct;
    std::string globalIpv6;
    std::string tailscale;
    // Private LAN routes for the internet invite (RFC 1918 IPv4 first, then a
    // ULA IPv6), best first. Same-LAN guests reach these without hairpin NAT.
    std::vector<std::string> lan;
};

struct PeerInviteCandidate {
    std::string address;
    bool defaultGateway {false};
    uint32_t metric {0};
    bool virtualInterface {false};
    bool tailscale {false};
};

// Direct invites use IPv4; global IPv6 remains separate for internet invites.
PeerInvites selectPeerInvites(const std::vector<PeerInviteCandidate> &candidates, uint16_t port);
// Preserve partial typed entries; extract a complete invite token from chat pastes.
std::string sanitizeJoinEntry(std::string_view text);

std::string normalizePeerInvite(std::string_view text);

// Portable invites contain numeric endpoints only and need no lookup service.
PeerInvites localPeerInvites(uint16_t port);
bool hasPeerInvitePrefix(std::string_view text);
// The endpoints in order, or empty when the invite is malformed, repeats an
// endpoint or lists more than kMaxPeerInviteCandidates.
std::vector<std::string> peerInviteAddresses(std::string_view text);
// One internet invite: public IPv6, router-mapped IPv4, then LAN routes. Empty
// without a public route (a LAN-only invite is PeerInvites::direct).
std::string combinePeerInvites(const std::string &ipv6, const std::string &mappedIpv4,
                               const std::vector<std::string> &lan = {});

constexpr uint16_t kDefaultServicePort = 27200;

std::string base64Encode(const uint8_t *data, size_t size);
/** Strict: false for anything but canonical, padded base64. */
bool base64Decode(std::string_view text, std::vector<uint8_t> &out);

} // namespace net

} // namespace reone
