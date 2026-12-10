# Co-op join-code service

A small service for the co-op mode of this fork. It is one Python 3.9+ process that uses only the standard library.

It does three things:

- **Join codes.** A host registers and gets an 8-character code. The code lives only while the host stays registered. The host can reissue it (the old one stops working) and lock it while the session is full. Codes also expire after `--code-ttl`.
- **Signalling.** A joining player resolves a code. The service then passes the connection set-up messages between that player and the host. It never sees game traffic.
- **ICE settings.** Every host and player gets the STUN server list and short-lived TURN credentials, so a relay can carry the game when a direct connection fails. The relay can be coturn, or the built-in one (`--builtin-turn`, `turnrelay.py`).

Nothing is stored. There are no accounts, no database and no files. Logs carry no addresses and only a redacted code.

## Run it for tests (Windows)

    powershell -ExecutionPolicy Bypass -File run_local.ps1

This starts the service and the built-in relay in one process, listening on 127.0.0.1. Options:

- `-Lan` puts the relay on this machine's LAN address, so a relay-forced test works. Signalling stays on 127.0.0.1.
- `-LanSignal` also puts signalling on the LAN address.
- `-SignalPort` (default 27200), `-TurnPort` (default 27210) and `-RelayPorts` (default 27211-27240) change the ports.

`run_local.cmd` is also provided.

## Managed relay with Cloudflare

Run the signalling service on a public host, and let Cloudflare carry relayed gameplay.
Create a [Cloudflare TURN key](https://developers.cloudflare.com/realtime/turn/generate-credentials/)
and supply its ID and token to the server through `COOP_CF_TURN_KEY_ID` and
`COOP_CF_TURN_KEY_TOKEN`. Set `COOP_LISTEN=0.0.0.0:27200` and run
`python coopserver.py`. Only TCP 27200 is needed on this host. Leave the local TURN
options unset. The server requests temporary credentials for each admitted player.
Set `coop-server` on both games to the public signalling hostname.

Build the native networking dependency with the project TURN permission renewal
patch. Windows vcpkg builds use `--overlay-ports=tools/network/vcpkg-overlay`
when installing GameNetworkingSockets. The Windows and Linux CI builds apply it.
An unpatched 1.6.1 client can connect initially, then lose gameplay packets
after five minutes when the managed relay expires the unrenewed peer permission.

Test a packaged pair on different networks with relay-only enabled for at least
15 minutes before shipping a public endpoint. Check that guests can move after
five minutes, reconnect, and join using direct and Tailscale invites if the
signalling service is unavailable.

## Run it for real (Docker)

You need a small Linux server with a public IPv4 address and Docker.

    cp .env.example .env
    # edit .env
    docker compose up -d --build

Set these in `.env`:

- `PUBLIC_HOST`: the name or IP that games use to reach the server, for example `coop.example.org`.
- `EXTERNAL_IP`: the server's public IPv4 address. Behind 1:1 NAT (many clouds), give `PUBLIC/PRIVATE`. See the comments in `.env.example` and `turnserver.conf`.
- `TURN_SECRET`: a long random secret shared by the service and coturn, for example from `openssl rand -hex 32`.
- Optional: `TURN_REALM`, `CODE_TTL` (seconds, default 43200), `MAX_SESSIONS` (default 200), `IPV6_PREFIX` (default 64, see [Limits per address](#limits-per-address)).

Never commit your real `.env`, and keep it readable only by you (`chmod 600 .env`).

`docker-compose.yml` starts two containers: the signalling service, and coturn for STUN and the TURN relay. Neither keeps data on disk.

The TURN secret never appears on a command line, so `ps` on the host does not show it. Compose passes `TURN_SECRET`, `TURN_REALM` and `EXTERNAL_IP` to the coturn container as environment variables. Its start-up shell copies `turnserver.conf` into memory (a tmpfs only the container's user can read), appends `static-auth-secret`, `realm` and `external-ip` to the copy, and runs `turnserver -c` on it. Do not add the secret to `turnserver.conf` itself.

If you deployed an earlier version, pull the new `docker-compose.yml` and `turnserver.conf` and run `docker compose up -d --force-recreate turn`. Your `.env` stays as it is. The secret was visible to every user of the host before, so consider changing `TURN_SECRET` and recreating both containers (`docker compose up -d --force-recreate`).

## Ports to open

Docker setup:

| Port | Protocol | Used for |
|---|---|---|
| 27200 | TCP | Join codes and signalling. |
| 3478 | UDP and TCP | STUN and TURN (coturn). |
| 49160-49200 | UDP | TURN relay ports. |

Local setup (`run_local.ps1`): TCP 27200 for signalling, port 27210 for the built-in STUN/TURN, and 27211-27240 for relay ports. By default everything stays on 127.0.0.1, so nothing needs opening. These ports matter only with `-Lan` or `-LanSignal`.

Game traffic does not go through the signalling port. Players connect to each other directly if they can, or through the relay.

## Check the endpoint from outside its network

From a player computer on another internet connection, run:

    python tools/coopserver/check_endpoint.py coop.example.org

The check registers a temporary code, resolves it as a guest, forwards a signalling message, and checks UDP STUN at the advertised address. It prints neither the code nor the credentials. If signalling succeeds but STUN fails, check the advertised hostname and UDP 3478 on the service host.

Then run an actual campaign join with both players using the packaged endpoint. Repeat with `--coop-relay-only 1` on both engines and verify the guest can move a companion. The endpoint check alone does not exercise TURN allocations or the relay UDP port range.

## Point the game at the service

Set `coop-server` to the service's host, with an optional port (default 27200):

    engine --game GAME_DIR --coop-server coop.example.org

or in `reone.cfg`:

    coop-server=coop.example.org

Then host from the Co-op menu to get a join code, or start a game with `--host`. Players join with `--join CODE` or the **Join a game** button. See [doc/coop.md](../../doc/coop.md).

## Settings

Run `python coopserver.py --help`. Every setting also has a `COOP_*` environment variable, which is what Docker uses.

### Limits per address

The connection limit (`--max-per-ip`) and the join and host rate limits (`--join-rate`, `--host-rate`) count clients per address. An IPv4 client, including one seen as IPv4-mapped IPv6 (`::ffff:a.b.c.d`), counts by its own address. An IPv6 client counts by its network prefix, a /64 by default, because one subscriber usually holds a whole /64 and could otherwise rotate through it to get around the limits. Change the prefix length with `--ipv6-prefix` (`COOP_IPV6_PREFIX`, or `IPV6_PREFIX` in `.env` for Docker). A shorter prefix such as 56 or 48 is stricter, but it can also group separate subscribers of one ISP together.

The built-in relay (`turnrelay.py`) keeps no per-address limits. Its allocation quota is per relay credential, and it serves IPv4 only.

## Wire protocol

The protocol is one JSON object per line over TCP. It is documented at the top of `coopserver.py`.

## Tests

`test_coopserver.py` tests the service.

---

<p align="center">
<a href="https://stonefletcher.com"><img src="../../docs/assets/brand/stonefletcher-mark.svg" width="32" alt="Stonefletcher Productions"></a><br>
<sub><b>KotOR: Bonds of the Force</b> is made by <a href="https://stonefletcher.com">Stonefletcher Productions</a><br>
<a href="../../README.md">Project home</a> · <a href="https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/releases">Downloads</a> · <a href="https://stonefletcher.com">stonefletcher.com</a></sub>
</p>
