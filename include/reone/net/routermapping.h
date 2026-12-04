/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace reone::net {

// The PCP (RFC 6887) and NAT-PMP (RFC 6886) server on the default gateway.
// IPv4 only. Addresses are in host byte order.
struct RouterGateway {
    uint32_t address {0};
    uint16_t port {5351};
};

// The IPv4 default route's next hop, or nothing when there is none or the
// platform lookup is not implemented.
std::optional<RouterGateway> findDefaultGateway();

enum class RouterMethod {
    None,
    Pcp,
    NatPmp
};

const char *routerMethodName(RouterMethod method);

struct RouterLease {
    RouterMethod method {RouterMethod::None};
    uint32_t externalAddress {0};
    uint16_t externalPort {0};
    uint32_t lifetime {0}; // seconds granted by the router
};

namespace pcp {

using Nonce = std::array<uint8_t, 12>;

constexpr size_t kMapSize = 60;
constexpr uint8_t kVersion = 2;
constexpr uint8_t kOpMap = 1;
constexpr uint8_t kResultUnsupportedVersion = 1;

std::array<uint8_t, kMapSize> encodeMap(const Nonce &nonce, uint32_t client, uint16_t internalPort,
                                        uint16_t suggestedPort, uint32_t suggestedAddress, uint32_t lifetime);

struct MapReply {
    uint8_t result {0};
    uint32_t lifetime {0};
    uint16_t externalPort {0};
    uint32_t externalAddress {0}; // 0 unless an IPv4-mapped address
};

// Nothing when the datagram is not a reply to this exact MAP request.
std::optional<MapReply> parseMap(const uint8_t *data, size_t size, const Nonce &nonce, uint16_t internalPort);

} // namespace pcp

namespace natpmp {

constexpr uint8_t kOpAddress = 0;
constexpr uint8_t kOpMapUdp = 1;
constexpr uint16_t kResultUnsupportedVersion = 1;

std::array<uint8_t, 2> encodeAddress();
std::array<uint8_t, 12> encodeMapUdp(uint16_t internalPort, uint16_t suggestedPort, uint32_t lifetime);

struct AddressReply {
    uint16_t result {0};
    uint32_t address {0};
};

struct MapReply {
    uint16_t result {0};
    uint16_t externalPort {0};
    uint32_t lifetime {0};
};

std::optional<AddressReply> parseAddress(const uint8_t *data, size_t size);
std::optional<MapReply> parseMapUdp(const uint8_t *data, size_t size, uint16_t internalPort);

// Any NAT-PMP-format reply that says the request's version is unsupported.
// A NAT-PMP-only gateway answers a PCP request this way (RFC 6887 section 9).
bool isUnsupportedVersion(const uint8_t *data, size_t size);

} // namespace natpmp

// Asks one gateway for a temporary UDP mapping, trying PCP and then NAT-PMP.
// Blocking: run it on a worker. Each exchange polls `cancelled` at least every
// 50 ms. Owns at most one mapping, which release() or the destructor removes;
// release() does not depend on `cancelled` and takes at most twice the first
// retry wait.
class RouterPortClient {
public:
    enum class Outcome {
        Mapped,
        NoAnswer, // no gateway replied
        Refused,  // the gateway replied with an error or an unusable mapping
        Cancelled
    };

    using Waits = std::vector<std::chrono::milliseconds>;

    // RFC 6886 and RFC 6887 retry for a minute; a player is waiting, so try
    // three times within 1.75 s and fall back.
    static Waits defaultWaits();

    RouterPortClient(RouterGateway gateway, uint16_t internalPort, std::function<bool()> cancelled,
                     Waits waits = defaultWaits());
    ~RouterPortClient();
    RouterPortClient(const RouterPortClient &) = delete;
    RouterPortClient &operator=(const RouterPortClient &) = delete;

    Outcome map(uint32_t lifetime);
    // Asks for the same external port again. Refused if the router moved it.
    Outcome renew(uint32_t lifetime);
    void release();

    const RouterLease &lease() const { return _lease; }
    // The last error result code from the gateway, for logs and tests.
    unsigned int lastResult() const { return _lastResult; }

private:
    struct Socket;

    Outcome mapPcp(uint32_t lifetime, uint16_t suggestedPort, uint32_t suggestedAddress, bool &tryNatPmp);
    Outcome mapNatPmp(uint32_t lifetime, uint16_t suggestedPort, const Waits &waits);
    template <typename Request, typename Accept>
    Outcome exchange(const Request &request, const Waits &waits, bool cancellable, Accept accept);

    RouterGateway _gateway;
    uint16_t _internalPort;
    std::function<bool()> _cancelled;
    Waits _waits;
    pcp::Nonce _nonce {};
    uint32_t _client {0};
    RouterLease _lease;
    bool _owned {false};
    unsigned int _lastResult {0};
};

} // namespace reone::net
