# Bonds of the Force co-op

## Campaign party design

**Host Co-op** is the two-player campaign. The host plays the protagonist and
the guest creates or reuses a custom character. The guest's character profile
is stored separately on the guest's computer, and that character steps out
during shared scenes.

When two recruited companions are active, each player gets one partner. The
guest can choose their partner around the Taris hideout and Ebon Hawk, and the
host gets the other companion. Press **Tab** to switch between the characters
you control. Equipment stays on the character wearing it, while items and
credits are shared within each pair. Campaign plot loot goes to the campaign
inventory.

Personal menus leave the world running. Either player can pause or resume the
shared simulation. The normal area-exit ready check waits for both players,
with the existing host override.

**Host Three-Player** uses Story Mode. The host plays the protagonist and up
to two guests play recruited companions. A guest spectates when the active
party has no eligible companion. The host retains authority over dialogue and
scripted party changes in both modes.

Command-line hosts can select `--coop-mode story` or `--coop-mode paired`.
Guests joining from the menu or using `--join` follow the host's mode by
default.

## Joining by IP:port

Co-op uses [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets)
over UDP (`net/gnstransport.cpp`). The host listens on UDP **27015** by default
(`--host` or `--host <port>`). A guest joins with `--join <ip>:<port>`, or the Co-op screen
in the menus. A bare IP or host name uses port 27015. Direct IP play across the
internet requires a reachable host address and UDP port. A home router with a
public IPv4 address can forward that port. Carrier-grade NAT can prevent this.

A configured join-code service (`--coop-server host[:port]`) exchanges
signaling messages so the peers can negotiate a path using ICE. STUN helps
discover reachable addresses. TURN relays game traffic when a direct route
fails. The campaign simulation and save stay on the host in both cases.

The shipping Windows transport exchanged bidirectional payloads between separate
processes using a join code, then with TURN forced on a private network interface.
Relay counters confirmed traffic in both directions. Independent residential
internet connections, gameplay under WAN conditions and a publicly operated
default service remain open. [Internet play milestone](https://github.com/stonefletcher/KotOR-BotF/issues/38)

See the [upstream co-op guide](../doc/coop.md) for network setup and controls (note: upstream documents Free Mode and `--dedicated`, which are retired in Bonds of the Force; see [dedicated_host.md](dedicated_host.md)).
