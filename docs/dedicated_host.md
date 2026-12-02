# Dedicated hosting is retired

KotOR: Bonds of the Force supports player-hosted Story sessions with up to three
people: the host and at most two guests. Leaderless dedicated hosting and Free
Mode are unsupported. `--dedicated` reports this limitation instead of starting
a server. Use the normal Story host/join flow. Headless execution for isolated
validation is separate from dedicated hosting.

The historical dedicated controller and its fake-backend tests remain as internal
compatibility infrastructure. They are not evidence that dedicated gameplay is
supported. The production `DedicatedGameBackend::startHost` refuses every request,
including direct calls that bypass command-line validation, before preparing files,
starting a session, loading a world or writing a save.

The optional `tools/coopserver` service remains available for join codes and
STUN/TURN signaling. It does not run the campaign or replace the player host.
A room may advertise one or two guests; larger advertisements are rejected.
A third simultaneous guest receives `host_full`, and a vacated guest seat can
be joined again. No gameplay assets or campaign saves are needed by that service.

Validation:

- Engine CLI: `--dedicated` must fail with an explicit unsupported diagnostic.
- C++: `DedicatedTest.*` and `DedicatedAdminTest.*` exercise retained historical
  bookkeeping only; production entry rejection requires the CLI smoke check.
- Service: from `tools/coopserver`, run `python -m unittest test_coopserver`.
  This includes two-guest admission, third-guest rejection, replacement after
  departure, join-code lifecycle and relay tests on isolated local ports.
