/* Copyright (c) 2026 The reone project contributors */

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace reone::net {

// Network byte order.
using Ipv6Address = std::array<uint8_t, 16>;

// The PCP (RFC 6887) and NAT-PMP (RFC 6886) server on the default gateway.
// IPv4 addresses are in host byte order. An IPv6 gateway speaks PCP only.
struct RouterGateway {
    uint32_t address {0};
    uint16_t port {5351};
    bool ipv6 {false};
    Ipv6Address address6 {};
    uint32_t scope {0}; // interface index, for a link-local address6
};

// The IPv4 default route's next hop, or nothing when there is none or the
// platform lookup is not implemented.
std::optional<RouterGateway> findDefaultGateway();
// The IPv6 default route's next hop (usually link-local, with its scope).
std::optional<RouterGateway> findDefaultGatewayV6();

// Route table parsing, kept free of system calls so every platform's format
// can be tested anywhere.
namespace route {

// /proc/net/route: the lowest-metric IPv4 default gateway, in host order.
std::optional<uint32_t> parseLinuxIpv4(std::string_view table);

struct LinuxIpv6Gateway {
    Ipv6Address address {};
    std::string interfaceName;
};

// /proc/net/ipv6_route: the lowest-metric IPv6 default gateway.
std::optional<LinuxIpv6Gateway> parseLinuxIpv6(std::string_view table);

// Where struct rt_msghdr keeps its fields, and the kernel constants, on the
// BSD whose sysctl(CTL_NET, PF_ROUTE, 0, family, NET_RT_FLAGS, RTF_GATEWAY)
// dump is parsed. The platform code fills it from <net/route.h>.
struct BsdLayout {
    size_t headerSize {0};    // sizeof(struct rt_msghdr)
    size_t indexOffset {0};   // rtm_index, u_short
    size_t flagsOffset {0};   // rtm_flags, int
    size_t addrsOffset {0};   // rtm_addrs, int
    size_t align {4};         // sockaddr padding (ROUNDUP / SA_SIZE)
    uint8_t version {0};      // RTM_VERSION
    int upFlag {0};           // RTF_UP
    int gatewayFlag {0};      // RTF_GATEWAY
    int hostFlag {0};         // RTF_HOST
    int scopedFlag {0};       // RTF_IFSCOPE on macOS: a secondary interface's default
    uint8_t familyInet {2};   // AF_INET
    uint8_t familyInet6 {0};  // AF_INET6, which differs between the BSDs
};

// The default route's gateway from a routing socket dump. A route scoped to
// one interface is used only when there is no unscoped default.
std::optional<RouterGateway> parseBsdDump(const uint8_t *data, size_t size, bool ipv6, const BsdLayout &layout);

} // namespace route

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
    Ipv6Address externalAddress6 {}; // the full PCP external address
};

// Whether a gateway's seconds-since-epoch value is consistent with the
// previous one and the time that passed here: RFC 6887 section 8.5 for PCP,
// RFC 6886 section 3.6 for NAT-PMP. False means the gateway restarted or
// otherwise lost its mappings.
bool epochContinuous(RouterMethod method, uint32_t previous, uint32_t current, std::chrono::milliseconds elapsed);

namespace pcp {

using Nonce = std::array<uint8_t, 12>;

constexpr size_t kHeaderSize = 24;
constexpr size_t kMapSize = 60;
constexpr uint8_t kVersion = 2;
constexpr uint8_t kOpAnnounce = 0;
constexpr uint8_t kOpMap = 1;
constexpr uint8_t kResultUnsupportedVersion = 1;

// RFC 6887 section 5: an IPv4 address travels as ::ffff:a.b.c.d.
Ipv6Address mapIpv4(uint32_t address);
std::optional<uint32_t> unmapIpv4(const Ipv6Address &address);

std::array<uint8_t, kMapSize> encodeMap(const Nonce &nonce, uint32_t client, uint16_t internalPort,
                                        uint16_t suggestedPort, uint32_t suggestedAddress, uint32_t lifetime);
std::array<uint8_t, kMapSize> encodeMap(const Nonce &nonce, const Ipv6Address &client, uint16_t internalPort,
                                        uint16_t suggestedPort, const Ipv6Address &suggestedAddress, uint32_t lifetime);
// Asks for the server's epoch (RFC 6887 section 14.1).
std::array<uint8_t, kHeaderSize> encodeAnnounce(const Ipv6Address &client);

struct MapReply {
    uint8_t result {0};
    uint32_t lifetime {0};
    uint32_t epoch {0};
    uint16_t externalPort {0};
    uint32_t externalAddress {0}; // 0 unless an IPv4-mapped address
    Ipv6Address externalAddress6 {};
};

// Nothing when the datagram is not a reply to this exact MAP request.
std::optional<MapReply> parseMap(const uint8_t *data, size_t size, const Nonce &nonce, uint16_t internalPort);

struct AnnounceReply {
    uint8_t result {0};
    uint32_t epoch {0};
};

std::optional<AnnounceReply> parseAnnounce(const uint8_t *data, size_t size);

} // namespace pcp

namespace natpmp {

constexpr uint8_t kOpAddress = 0;
constexpr uint8_t kOpMapUdp = 1;
constexpr uint16_t kResultUnsupportedVersion = 1;

std::array<uint8_t, 2> encodeAddress();
std::array<uint8_t, 12> encodeMapUdp(uint16_t internalPort, uint16_t suggestedPort, uint32_t lifetime);

struct AddressReply {
    uint16_t result {0};
    uint32_t epoch {0};
    uint32_t address {0};
};

struct MapReply {
    uint16_t result {0};
    uint32_t epoch {0};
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
// Over IPv6 it asks for a PCP firewall pinhole (MAP for our own address).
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
        Cancelled,
        // The gateway's epoch showed that it restarted and lost the mapping,
        // which was then created again: lease() may name a new port.
        Rebooted
    };

    using Waits = std::vector<std::chrono::milliseconds>;

    // RFC 6886 and RFC 6887 retry for a minute; a player is waiting, so try
    // three times within 1.75 s and fall back.
    static Waits defaultWaits();

    // `source` binds an IPv6 client to that address, so the pinhole is for
    // the address the invite names rather than a temporary one.
    RouterPortClient(RouterGateway gateway, uint16_t internalPort, std::function<bool()> cancelled,
                     Waits waits = defaultWaits(), std::optional<Ipv6Address> source = std::nullopt);
    ~RouterPortClient();
    RouterPortClient(const RouterPortClient &) = delete;
    RouterPortClient &operator=(const RouterPortClient &) = delete;

    Outcome map(uint32_t lifetime);
    // Asks for the same external port again. Refused if the router moved it,
    // unless the gateway restarted (Rebooted).
    Outcome renew(uint32_t lifetime);
    // Asks the gateway for its epoch (PCP ANNOUNCE, NAT-PMP address request)
    // and re-creates the mapping at once if it restarted. Mapped when nothing
    // changed; NoAnswer when the gateway did not reply, which is no evidence
    // of anything; Refused when it restarted and refused a new mapping.
    Outcome checkEpoch(uint32_t lifetime);
    void release();

    const RouterLease &lease() const { return _lease; }
    // The last error result code from the gateway, for logs and tests.
    unsigned int lastResult() const { return _lastResult; }

private:
    struct Socket;

    Outcome mapPcp(uint32_t lifetime, uint16_t suggestedPort, const Ipv6Address &suggestedAddress, bool &tryNatPmp);
    Outcome mapNatPmp(uint32_t lifetime, uint16_t suggestedPort, const Waits &waits);
    Outcome remap(uint32_t lifetime);
    // `sent` becomes true once the request has left, whatever happens next.
    template <typename Request, typename Accept>
    Outcome exchange(const Request &request, const Waits &waits, bool cancellable, Accept accept, bool *sent = nullptr);
    // Records a reply's epoch and sets _restarted when it shows a restart.
    void observeEpoch(RouterMethod method, uint32_t epoch);

    struct Epoch {
        bool known {false};
        uint32_t value {0};
        std::chrono::steady_clock::time_point at {};
    };

    RouterGateway _gateway;
    uint16_t _internalPort;
    std::function<bool()> _cancelled;
    Waits _waits;
    std::optional<Ipv6Address> _source;
    pcp::Nonce _nonce {};
    Ipv6Address _client {}; // as PCP carries it: IPv4-mapped or IPv6
    RouterLease _lease;
    bool _owned {false};
    // A create request went out and no reply settled it (cancelled, or no
    // answer): the gateway may hold a mapping we never saw confirmed.
    // release() deletes it too; a delete for nothing is harmless, because
    // PCP matches our nonce and NAT-PMP our internal port.
    bool _maybePcp {false};
    bool _maybeNatPmp {false};
    unsigned int _lastResult {0};
    Epoch _epoch;
    bool _restarted {false};
};

} // namespace reone::net
