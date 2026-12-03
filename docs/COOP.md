# Bonds of the Force co-op

## Campaign party design

Bonds of the Force targets a player-hosted campaign with at most two guests.
Three people share the protagonist and two recruited story companions, one actor
per person. The two-person target is four actors, with each person controlling a
pair. Four-actor support follows acceptance of the modded baseline. The host
retains authority over dialogue and scripted party changes.

The upstream engine includes Free Mode, dedicated hosting and temporary stand-ins.
In the campaign build, guests spectate when the active party has no eligible
companion. The host assigns each available companion to one guest and revokes
control when a script removes that actor. Live validation is tracked in #25. See the
[campaign party design](dev/campaign-party-design.md) for the implementation plan.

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
