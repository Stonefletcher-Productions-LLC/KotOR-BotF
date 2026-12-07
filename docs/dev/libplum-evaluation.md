# libplum for PCP and NAT-PMP: evaluation

Part of [#49](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/49).
This note asks whether [libplum](https://github.com/paullouisageneau/libplum)
should replace or supplement BoTF's router port mapping. Nothing is adopted
here.

## Current BoTF path

`net::PortMapping` (`src/libs/net/portmapping.cpp`) runs on one worker thread
per host session. It tries the following in order:

1. MiniUPnPc (UPnP IGD v2 first via `UPNP_AddAnyPortMapping`, with a safe IGD v1
   probe + `UPNP_AddPortMapping` fallback), when built with `REONE_HAVE_MINIUPNPC`.
   Both paths avoid replacing an existing mapping.
2. An in-house client, `net::RouterPortClient` (`src/libs/net/routermapping.cpp`,
   added in a8fe30431). It sends PCP MAP (RFC 6887) and falls back to NAT-PMP
   (RFC 6886). It handles IPv4 only.

Both paths enforce the policy from [#46](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/46):

- Every request asks for a lease of 600 s.
- The worker rejects a lease longer than 600 s or shorter than 20 s
  (`acceptableLifetime`).
- It never falls back to a permanent lease.
- It renews at half the lease and requires the same external port. If the
  router moves the port, the invite is withdrawn.
- It removes only the mapping that this session owns, either by PCP nonce or by
  the internal port that it bound.

`test/net/routermapping.cpp` and `test/net/portmapping_mock.cpp` test this
logic against a fake gateway.

## libplum facts

These facts come from the libplum master sources (README, LICENSE,
`include/plum/plum.h`, `src/pcp.c`, `src/natpmp.c`, `src/upnp.c` and
`src/client.c`), read on 2026-12-04. The latest release is v0.6.0.

| Topic | libplum |
| --- | --- |
| License | MPL-2.0. No "Incompatible With Secondary Licenses" notice. |
| Protocols | PCP with NAT-PMP fallback, and its own UPnP stack (SSDP, HTTP and XML; not MiniUPnPc). `plum_config_t.protocol` selects `PLUM_PROTOCOL_PCP` (PCP and NAT-PMP only) or `PLUM_PROTOCOL_UPNP`. There is no NAT-PMP-only mode. |
| Lease requested | PCP: `lifetime = 7200`. NAT-PMP: 7200. UPnP: 7200. UPnP error 725 (OnlyPermanentLeasesSupported) switches to `lifetime = 0`, which is a permanent lease. |
| Lease visibility | `plum_mapping_t` has no lifetime field, and no config field sets one. The caller cannot choose or see the lease. |
| Renewal | PCP refreshes after 50 to 75 % of the granted lease (with jitter). NAT-PMP refreshes at half the lease. UPnP refreshes at half the requested lease. After a gateway or epoch reset, or a local address change, the mapping returns silently to PENDING. libplum then remaps it and calls the callback again with SUCCESS, possibly with a new external address or port. |
| Cleanup | `plum_destroy_mapping` sends MAP with lifetime 0 (PCP or NAT-PMP) or `DeletePortMapping` (UPnP). The client stop path joins the thread and frees mappings without sending unmaps. Unless `plum_cleanup` marks them for destruction first, they stay on the router until the lease expires. That path is in `plum.c`, which was not reviewed, so the behavior is unverified. After a crash, a lease lingers for up to 2 hours. |
| Ports | Suggests a port only. UPnP without a suggestion picks a random port and retries on conflict (718 or 729). It never overwrites an existing mapping. |
| Threading | One library thread per process, created by `plum_init`. It calls callbacks while holding a recursive mutex. |
| Address family | IPv4 control plane only. It has no PCP IPv6 pinholes. |
| Build | CMake, with shared and static targets. It has no dependencies. Vendoring would go under `extern/`; we have not checked for a vcpkg port. |

## License compatibility

BoTF is GPL-3.0 (`COPYING`). MPL-2.0 section 3.3 allows a "Larger Work" to
combine MPL-covered files with code under a Secondary License, and GPL-3.0 is
one. libplum carries no Exhibit B notice, so static or dynamic linking into
the GPL-3.0 engine is compatible. The obligations are:

- Keep the MPL headers and the LICENSE file on the libplum sources.
- Make the source of the MPL files available. The GPL source offer already
  covers this.
- Changes to libplum files themselves stay under MPL-2.0.

License compatibility does not block adoption.

## Fit beside MiniUPnPc

The PCP-only mode (`PLUM_PROTOCOL_PCP`) would replace `RouterPortClient`, and
MiniUPnPc would stay first. This avoids running two UPnP stacks against the
same router. libplum would replace about 500 lines of in-house code and its
retry and parsing details. However, these semantic gaps conflict with the
current policy:

1. **Lease length.** The fixed 7200 s lease is 12 times the 600 s policy, and
   the public API neither sets nor reports it. A crashed host would leave a
   mapping open for 2 hours instead of 10 minutes. BoTF could not enforce
   `acceptableLifetime`.
2. **Moved mappings.** libplum remaps silently after an epoch reset and reports
   SUCCESS with whatever the router returns. BoTF withdraws the invite when the
   external port changes, because the copied invite would then be stale. An
   adapter would have to compare each callback with the published invite and
   withdraw it.
3. **Shutdown cleanup.** BoTF's `stop()` clears the invite immediately and
   removes the mapping asynchronously and within a bounded time. With libplum,
   BoTF would have to call `plum_destroy_mapping` and wait for DESTROYED before
   calling `plum_cleanup`. Whether `plum_cleanup` alone unmaps is unverified.
4. **Process-global state.** `plum_init` and `plum_cleanup` are process-wide,
   whereas `PortMapping` is per session. Tests that point a mapping at a fake
   gateway (`PortMappingRoutes::gateway`) would need a libplum hook for the
   gateway address. libplum does not expose one; it discovers the default
   gateway itself.
5. **Permanent UPnP leases.** These apply only if libplum's UPnP were enabled.
   It must stay disabled (PCP mode), because #46 forbids permanent leases.

## Recommendation

Do not adopt libplum now. Keep the in-house PCP and NAT-PMP client, which
already enforces the 10-minute policy and has fake-gateway tests. Reconsider
libplum if upstream adds the following:

- A configurable lease (a lifetime field in `plum_config_t` or
  `plum_mapping_t`) and a reported granted lifetime.
- A way to disable the permanent-lease fallback.
- Either an injectable gateway address for tests, or a documented guarantee
  that `plum_cleanup` unmaps.

If those land, integrate a pinned version in PCP-only mode behind the existing
`PortMapping` interface, replacing `RouterPortClient` and keeping MiniUPnPc
first. Gate it on the same mock-gateway tests and on a real-router renewal and
cleanup check from an independent connection.
