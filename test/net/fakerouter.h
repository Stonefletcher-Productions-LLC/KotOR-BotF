/* Copyright (c) 2026 The reone project contributors */

// A PCP (RFC 6887) and NAT-PMP (RFC 6886) gateway on 127.0.0.1 for tests.
// It keeps its own mapping table so tests can check what a client created,
// renewed and removed, and it can misbehave the ways real routers do.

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

    std::atomic_int pcpRequests {0};
    std::atomic_int natPmpAddressRequests {0};
    std::atomic_int natPmpMapRequests {0};
    std::atomic_int deletes {0};
    std::atomic_int refusedDeletes {0};

    FakeRouter() {
#ifdef _WIN32
        WSADATA data {};
        WSAStartup(MAKEWORD(2, 2), &data);
#endif
        _socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        sockaddr_in address {};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(_socket, reinterpret_cast<sockaddr *>(&address), sizeof(address));
        socklen_t length = sizeof(address);
        getsockname(_socket, reinterpret_cast<sockaddr *>(&address), &length);
        _port = ntohs(address.sin_port);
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
    uint16_t _port {0};
    std::atomic_bool _stop {false};
    std::thread _thread;
    mutable std::mutex _mutex;
    std::map<uint16_t, Mapping> _mappings;
    std::vector<uint16_t> _suggested;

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
            sockaddr_in from {};
            socklen_t length = sizeof(from);
            const auto size = recvfrom(_socket, reinterpret_cast<char *>(buffer), sizeof(buffer), 0,
                                       reinterpret_cast<sockaddr *>(&from), &length);
            if (size <= 0) {
                continue;
            }
            for (const auto &reply : answer(Bytes(buffer, buffer + size))) {
                sendto(_socket, reinterpret_cast<const char *>(reply.data()), int(reply.size()), 0,
                       reinterpret_cast<sockaddr *>(&from), length);
            }
        }
    }

    std::vector<Bytes> answer(const Bytes &request) {
        if (speaks == Speaks::Silent || request.size() < 2) {
            return {};
        }
        std::vector<Bytes> replies;
        Bytes reply;
        if (request[0] == 2 && request.size() == 60 && request[1] == 1) {
            ++pcpRequests;
            reply = speaks == Speaks::NatPmpOnly ? Bytes {0, 0x81, 0, 1, 0, 0, 0, 7} : pcp(request);
        } else if (request[0] == 0 && request[1] == 0 && request.size() == 2) {
            ++natPmpAddressRequests;
            reply = Bytes(12);
            reply[1] = 128;
            put16(&reply[2], natPmpError);
            put32(&reply[4], 7);
            put32(&reply[8], external);
        } else if (request[0] == 0 && request[1] == 1 && request.size() == 12) {
            ++natPmpMapRequests;
            reply = natPmp(request);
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

    Bytes pcp(const Bytes &request) {
        Bytes reply(request.begin(), request.end());
        reply[1] = 0x81;
        reply[2] = 0;
        std::memset(&reply[8], 0, 16);
        put32(&reply[8], 7); // epoch
        const auto lifetime = get32(&request[4]);
        const auto internalPort = get16(&request[40]);
        std::array<uint8_t, 12> nonce;
        std::memcpy(nonce.data(), &request[24], nonce.size());
        std::lock_guard lock(_mutex);
        _suggested.push_back(get16(&request[42]));
        auto existing = _mappings.find(internalPort);
        uint8_t result = pcpError;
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
        Mapping mapping;
        mapping.nonce = nonce;
        mapping.externalPort = existing == _mappings.end() ? assignPort
                               : moveOnRenew               ? uint16_t(existing->second.externalPort + 1)
                                                           : existing->second.externalPort;
        mapping.lifetime = grant ? grant : lifetime;
        _mappings[internalPort] = mapping;
        reply[3] = 0;
        put32(&reply[4], mapping.lifetime);
        put16(&reply[42], mapping.externalPort);
        std::memset(&reply[44], 0, 10);
        reply[54] = reply[55] = 0xff;
        put32(&reply[56], external);
        return reply;
    }

    Bytes natPmp(const Bytes &request) {
        Bytes reply(16);
        reply[1] = 129;
        put32(&reply[4], 7);
        const auto internalPort = get16(&request[4]);
        const auto lifetime = get32(&request[8]);
        put16(&reply[8], internalPort);
        if (natPmpError) {
            put16(&reply[2], natPmpError);
            reply.resize(8); // RFC 6886 error replies may stop after the epoch
            return reply;
        }
        std::lock_guard lock(_mutex);
        _suggested.push_back(get16(&request[6]));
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
