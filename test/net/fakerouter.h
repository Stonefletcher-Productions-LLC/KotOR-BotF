/* Copyright (c) 2026 The reone project contributors */

// A PCP (RFC 6887) and NAT-PMP (RFC 6886) gateway on 127.0.0.1 (or ::1) for
// tests. It keeps its own mapping table so tests can check what a client
// created, renewed and removed, and it can misbehave the ways real routers
// do. Over IPv6 it acts as a PCP firewall: a MAP opens a pinhole for the
// client's own address.

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace reone::net::test {

class FakeRouter {
public:
    enum class Speaks {
        Pcp,        // PCP and NAT-PMP, like miniupnpd
        NatPmpOnly, // answers PCP with "unsupported version"
        Silent      // a gateway with neither
    };

    struct Mapping {
        std::array<uint8_t, 12> nonce {}; // zero for NAT-PMP
        uint16_t externalPort {0};
        uint32_t lifetime {0};
    };

    Speaks speaks {Speaks::Pcp};
    uint32_t external {0x08080404}; // 8.8.4.4
    uint16_t assignPort {49155};
    uint32_t grant {0};             // seconds; 0 grants what was asked
    uint8_t pcpError {0};
    uint16_t natPmpError {0};
    bool moveOnRenew {false};
    bool junkBeforeReply {false};   // send malformed lookalikes first
    bool junkOnly {false};          // never send a valid reply
    bool answerAnnounce {true};
    uint16_t pinholePort {0};       // IPv6: 0 keeps the client's port

    std::atomic_int replyDelayMs {0}; // answer late: after the client gave up
    std::atomic_int pcpRequests {0};
    std::atomic_int announceRequests {0};
    std::atomic_int addressMismatches {0};
    std::atomic_int natPmpAddressRequests {0};
    std::atomic_int natPmpMapRequests {0};
    std::atomic_int deletes {0};
    std::atomic_int refusedDeletes {0};

    explicit FakeRouter(bool ipv6 = false) :
        _ipv6(ipv6) {
#ifdef _WIN32
        WSADATA data {};
        WSAStartup(MAKEWORD(2, 2), &data);
#endif
        _socket = socket(ipv6 ? AF_INET6 : AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        sockaddr_storage address {};
        socklen_t length;
        if (ipv6) {
            auto &in6 = reinterpret_cast<sockaddr_in6 &>(address);
            in6.sin6_family = AF_INET6;
            in6.sin6_addr.s6_addr[15] = 1; // ::1
            length = sizeof(in6);
        } else {
            auto &in = reinterpret_cast<sockaddr_in &>(address);
            in.sin_family = AF_INET;
            in.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            length = sizeof(in);
        }
        _ready = bind(_socket, reinterpret_cast<sockaddr *>(&address), length) == 0;
        length = sizeof(address);
        getsockname(_socket, reinterpret_cast<sockaddr *>(&address), &length);
        _port = ntohs(ipv6 ? reinterpret_cast<sockaddr_in6 &>(address).sin6_port : reinterpret_cast<sockaddr_in &>(address).sin_port);
        _thread = std::thread([this]() { serve(); });
    }

    ~FakeRouter() {
        _stop = true;
        _thread.join();
#ifdef _WIN32
        closesocket(_socket);
        WSACleanup();
#else
        close(_socket);
#endif
    }

    uint16_t port() const { return _port; }
    // False when the loopback address could not be bound (no IPv6 here).
    bool ready() const { return _ready; }

    // A restart: every mapping is gone and the epoch starts again, from 0
    // unless a test needs a second restart to go backwards too.
    void reboot(uint32_t epochAfter = 0) {
        std::lock_guard lock(_mutex);
        _mappings.clear();
        _epochBase = epochAfter;
        _epochStart = std::chrono::steady_clock::now();
    }

    uint32_t epoch() const {
        std::lock_guard lock(_mutex);
        return epochNow();
    }

    // A mapping some other client owns, keyed by internal port.
    void addForeign(uint16_t internalPort, uint16_t externalPort) {
        std::lock_guard lock(_mutex);
        Mapping mapping;
        mapping.nonce.fill(0xee);
        mapping.externalPort = externalPort;
        mapping.lifetime = 600;
        _mappings[internalPort] = mapping;
    }

    bool has(uint16_t internalPort) const {
        std::lock_guard lock(_mutex);
        return _mappings.count(internalPort) != 0;
    }

    size_t size() const {
        std::lock_guard lock(_mutex);
        return _mappings.size();
    }

    std::vector<uint16_t> suggestedPorts() const {
        std::lock_guard lock(_mutex);
        return _suggested;
    }

private:
    using Bytes = std::vector<uint8_t>;

#ifdef _WIN32
    SOCKET _socket;
#else
    int _socket;
#endif
    bool _ipv6 {false};
    bool _ready {false};
    uint32_t _epochBase {1000};
    std::chrono::steady_clock::time_point _epochStart {std::chrono::steady_clock::now()};
    uint16_t _port {0};
    std::atomic_bool _stop {false};
    std::thread _thread;
    mutable std::mutex _mutex;
    std::map<uint16_t, Mapping> _mappings;
    std::vector<uint16_t> _suggested;
    Bytes _lastMap; // serve thread only

    static void put16(uint8_t *out, uint16_t value) {
        out[0] = uint8_t(value >> 8);
        out[1] = uint8_t(value);
    }
    static void put32(uint8_t *out, uint32_t value) {
        put16(out, uint16_t(value >> 16));
        put16(out + 2, uint16_t(value));
    }
    static uint16_t get16(const uint8_t *in) { return uint16_t((in[0] << 8) | in[1]); }
    static uint32_t get32(const uint8_t *in) { return (uint32_t(get16(in)) << 16) | get16(in + 2); }

    // Caller holds _mutex.
    uint32_t epochNow() const {
        return _epochBase + uint32_t(std::chrono::duration_cast<std::chrono::seconds>(
                                         std::chrono::steady_clock::now() - _epochStart)
                                         .count());
    }

    uint32_t currentEpoch() {
        std::lock_guard lock(_mutex);
        return epochNow();
    }

    static bool isMapped(const uint8_t *address) {
        static constexpr uint8_t prefix[12] {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
        return std::memcmp(address, prefix, sizeof(prefix)) == 0;
    }

    void serve() {
        uint8_t buffer[2048];
        while (!_stop) {
            fd_set readable;
            FD_ZERO(&readable);
            FD_SET(_socket, &readable);
            timeval timeout {0, 10000};
            if (select(int(_socket + 1), &readable, nullptr, nullptr, &timeout) <= 0) {
                continue;
            }
            sockaddr_storage from {};
            socklen_t length = sizeof(from);
            const auto size = recvfrom(_socket, reinterpret_cast<char *>(buffer), sizeof(buffer), 0,
                                       reinterpret_cast<sockaddr *>(&from), &length);
            if (size <= 0) {
                continue;
            }
            // The sender as a PCP address: IPv4-mapped or IPv6.
            std::array<uint8_t, 16> source {};
            if (_ipv6) {
                std::memcpy(source.data(), &reinterpret_cast<sockaddr_in6 &>(from).sin6_addr, 16);
            } else {
                source[10] = source[11] = 0xff;
                std::memcpy(&source[12], &reinterpret_cast<sockaddr_in &>(from).sin_addr, 4);
            }
            const auto replies = answer(Bytes(buffer, buffer + size), source);
            if (replyDelayMs > 0 && !replies.empty()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(replyDelayMs.load()));
            }
            for (const auto &reply : replies) {
                sendto(_socket, reinterpret_cast<const char *>(reply.data()), int(reply.size()), 0,
                       reinterpret_cast<sockaddr *>(&from), length);
            }
        }
    }

    std::vector<Bytes> answer(const Bytes &request, const std::array<uint8_t, 16> &source) {
        if (speaks == Speaks::Silent || request.size() < 2) {
            return {};
        }
        std::vector<Bytes> replies;
        Bytes reply;
        // A slow machine makes the client resend before our reply lands.
        // Counters and suggestions count requests, not retransmissions.
        const bool isMap = (request[0] == 2 && request.size() == 60 && request[1] == 1) ||
                           (request[0] == 0 && request[1] == 1 && request.size() == 12);
        const bool repeat = isMap && request == _lastMap;
        if (isMap) {
            _lastMap = request;
        }
        if (request[0] == 2 && request.size() == 60 && request[1] == 1) {
            pcpRequests += repeat ? 0 : 1;
            reply = speaks == Speaks::NatPmpOnly ? Bytes {0, 0x81, 0, 1, 0, 0, 0, 7} : pcp(request, source, repeat);
        } else if (request[0] == 2 && request.size() == 24 && request[1] == 0) {
            ++announceRequests;
            if (!answerAnnounce) {
                return {};
            }
            if (speaks == Speaks::NatPmpOnly) {
                reply = Bytes {0, 0x80, 0, 1, 0, 0, 0, 7};
            } else {
                reply = request;
                reply[1] = 0x80;
                put32(&reply[8], currentEpoch());
                std::memset(&reply[12], 0, 12);
            }
        } else if (request[0] == 0 && request[1] == 0 && request.size() == 2) {
            ++natPmpAddressRequests;
            reply = Bytes(12);
            reply[1] = 128;
            put16(&reply[2], natPmpError);
            put32(&reply[4], currentEpoch());
            put32(&reply[8], external);
        } else if (request[0] == 0 && request[1] == 1 && request.size() == 12) {
            natPmpMapRequests += repeat ? 0 : 1;
            reply = natPmp(request, repeat);
        } else {
            return {};
        }
        if (junkBeforeReply || junkOnly) {
            Bytes truncated(reply.begin(), reply.begin() + reply.size() / 2);
            Bytes wrongVersion = reply;
            wrongVersion[0] = 9;
            Bytes wrongOpcode = reply;
            wrongOpcode[1] = 0x82;
            Bytes padded = reply;
            padded.push_back(0); // PCP: not a multiple of four; NAT-PMP: odd size still parses
            replies = {truncated, wrongVersion, wrongOpcode};
            if (reply.size() == 60) {
                Bytes otherNonce = reply;
                otherNonce[30] ^= 0xff;
                Bytes otherPort = reply;
                otherPort[41] ^= 0x01;
                replies.push_back(otherNonce);
                replies.push_back(otherPort);
                replies.push_back(padded);
            } else if (reply.size() == 16) {
                Bytes otherPort = reply;
                otherPort[9] ^= 0x01;
                replies.push_back(otherPort);
            }
        }
        if (!junkOnly) {
            replies.push_back(reply);
        }
        return replies;
    }

    Bytes pcp(const Bytes &request, const std::array<uint8_t, 16> &source, bool repeat) {
        Bytes reply(request.begin(), request.end());
        reply[1] = 0x81;
        reply[2] = 0;
        const bool pinhole = !isMapped(&request[8]);
        const bool mismatch = std::memcmp(&request[8], source.data(), 16) != 0;
        std::memset(&reply[8], 0, 16);
        const auto lifetime = get32(&request[4]);
        const auto internalPort = get16(&request[40]);
        std::array<uint8_t, 12> nonce;
        std::memcpy(nonce.data(), &request[24], nonce.size());
        std::lock_guard lock(_mutex);
        put32(&reply[8], epochNow());
        if (!repeat) {
            _suggested.push_back(get16(&request[42]));
        }
        auto existing = _mappings.find(internalPort);
        uint8_t result = pcpError;
        if (!result && mismatch) {
            ++addressMismatches;
            result = 12; // ADDRESS_MISMATCH
        }
        if (!result && existing != _mappings.end() && existing->second.nonce != nonce) {
            result = 2; // NOT_AUTHORIZED: someone else's mapping
        }
        if (result) {
            if (!lifetime) {
                ++refusedDeletes;
            }
            reply[3] = result;
            put32(&reply[4], 30);
            return reply;
        }
        if (!lifetime) {
            if (existing != _mappings.end()) {
                _mappings.erase(existing);
                ++deletes;
            }
            put32(&reply[4], 0);
            return reply;
        }
        const uint16_t fresh = pinhole ? (pinholePort ? pinholePort : internalPort) : assignPort;
        Mapping mapping;
        mapping.nonce = nonce;
        mapping.externalPort = existing == _mappings.end() ? fresh
                               : moveOnRenew               ? uint16_t(existing->second.externalPort + 1)
                                                           : existing->second.externalPort;
        mapping.lifetime = grant ? grant : lifetime;
        _mappings[internalPort] = mapping;
        reply[3] = 0;
        put32(&reply[4], mapping.lifetime);
        put16(&reply[42], mapping.externalPort);
        if (pinhole) {
            std::memcpy(&reply[44], &request[8], 16); // a firewall: the address is the client's own
        } else {
            std::memset(&reply[44], 0, 10);
            reply[54] = reply[55] = 0xff;
            put32(&reply[56], external);
        }
        return reply;
    }

    Bytes natPmp(const Bytes &request, bool repeat) {
        Bytes reply(16);
        reply[1] = 129;
        put32(&reply[4], currentEpoch());
        const auto internalPort = get16(&request[4]);
        const auto lifetime = get32(&request[8]);
        put16(&reply[8], internalPort);
        if (natPmpError) {
            put16(&reply[2], natPmpError);
            reply.resize(8); // RFC 6886 error replies may stop after the epoch
            return reply;
        }
        std::lock_guard lock(_mutex);
        if (!repeat) {
            _suggested.push_back(get16(&request[6]));
        }
        auto existing = _mappings.find(internalPort);
        if (!lifetime) {
            if (existing != _mappings.end()) {
                _mappings.erase(existing);
                ++deletes;
            }
            return reply;
        }
        Mapping mapping;
        mapping.externalPort = existing == _mappings.end() ? assignPort
                               : moveOnRenew               ? uint16_t(existing->second.externalPort + 1)
                                                           : existing->second.externalPort;
        mapping.lifetime = grant ? grant : lifetime;
        _mappings[internalPort] = mapping;
        put16(&reply[10], mapping.externalPort);
        put32(&reply[12], mapping.lifetime);
        return reply;
    }
};

} // namespace reone::net::test
