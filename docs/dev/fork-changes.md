# Fork lineage and downstream changes

Bonds of the Force builds on McChaffeeFAF's host-authoritative co-op implementation for reone. That fork supplied multiplayer replication, guest commands, direct-IP hosting, join codes and optional relay support. Our focus is a faithful KotOR 1 campaign with the Community Portal's mod setup. Development is solo and AI-assisted, with automated checks and gameplay testing on a second Windows PC. [Starting revision](https://github.com/McChaffeeFAF/kotor-coop/tree/36afec05e1395d3ec84be32dbab357e2116f27be) | [Full downstream diff](https://github.com/stonefletcher/KotOR-BotF/compare/36afec05e1395d3ec84be32dbab357e2116f27be...main)

## Current base and upstream trial

The implemented campaign behavior and test receipts below belong to our existing
**v0.5.2-derived branch**, whose starting revision is
[`36afec05`](https://github.com/McChaffeeFAF/kotor-coop/tree/36afec05e1395d3ec84be32dbab357e2116f27be).
They do not certify a migration to a newer engine.

McChaffeeFAF now develops co-op in
[`McChaffeeFAF/reone`, default branch `coop/next`](https://github.com/McChaffeeFAF/reone/tree/coop/next).
GitHub identifies that repository as a fork of **modawan/reone**, whose original
source is **seedhartha/reone**. This is the active co-op upstream to evaluate,
rather than treating the old `kotor-coop` v0.5.2 repository as its current development line.

The migration candidate is based on [`4b0f05cf`](https://github.com/McChaffeeFAF/reone/commit/4b0f05cfa11aa048a88e3e7b14626d722b2f154f), which includes McChaffee's co-op guide. The first attempted commit replay hit documentation conflicts. A three-way port on isolated branch `migration/mcchaffee-reone` (`a95979aa5`) uses v0.5.2 as the baseline to isolate the Bonds changes and reserves protocol 21 for matching host and guest builds. The trial builds cleanly, passes 4,142 local native tests (13 skipped, 0 failed), 13/13 Python `coopserver` tests, and `SF-NODE-01` validation, fixes a core modded K1 UI crash (`BTN_CHARLEFT`/`BTN_CHARRIGHT` null guards for `Override/equip.gui`), and clears the `#41` courtyard rubble stall in local two-process testing.

GitHub lists this repository as a fork of McChaffeeFAF/reone. The project URL and issue tracker are still here. The default branch uses the original v0.5.2 code lineage pending acceptance of the migration branch. The old stonefletcher/reone URL redirects here. Contributors can use topic branches in this fork to open focused pull requests against McChaffeeFAF/reone or modawan/reone.
**Migration is not merged or accepted.** Two-PC LAN campaign re-validation (including natural Enclave -> Hawk boarding/banter, `#35`, `#37`, and Endar Spire) must complete before any replacement becomes the supported base.
[Integration scope and acceptance checks: #40](https://github.com/stonefletcher/KotOR-BotF/issues/40).

## Changes on the current base

| Area | Changes in Bonds of the Force |
| --- | --- |
| Campaign party | Hosting is capped at three people. The host plays the protagonist and owns the save and dialogue decisions. Guests control real recruited companions. Before recruitment or during forced solo scenes they spectate, then regain control when the story permits. Two players controlling two actors each remains a future phase. |
| Ebon Hawk and Taris hideout | Record each guest's companion by roster identity across boarding, departure, save/load and reconnect, even when runtime IDs change. Yield crew to dialogue and native scripts. Recheck plot eligibility when the host confirms departure, retain valid choices, and honor forced companions. |
| Saves and replication | Improved matching of saved creatures, doors with repeated tags, and equipped items. Discard stale commands and held movement across module transitions. Reject late answers to previous ready checks. Publish changes in guest ownership around the opening movie. |
| Gameplay | Fixed guest movement stopping short in hubs, room collision outside the host camera, and host input reaching a guest-owned surviving companion after a knockout. Fixed tutorial interactions racing dialogue, module-specific co-op script classification, and an NWScript VM case involving returned vectors. |
| Mod compatibility | Strengthened install fingerprinting, including merged K2 resources when used. Fixed fractional animation frame rates in modded Taris textures. Exposed the destination position to module load scripts so installed Hawk banter can start on ordinary boarding. |
| Packaging and project | Restored upstream notices in five adapted shaders and added the full GPL text and contributor credits to Windows and Linux packaging. Added player-facing setup and mod guidance, branding, a public issue roadmap and an interactive tracker. |

## Test coverage

- Three players shared ordinary hubs on two PCs. Two-PC campaign checkpoints include the Taris escape, turret sequence, first Council visit and Dantooine ruins. The physical guest fought as Canderous and saw the Star Map conversation. Some later scenes, including the Leviathan rescuer handoff, used a staged starting point.
- Two fresh saves bracketing an ordinary Hawk guest session retained identical shared inventory bytes, credits, pooled XP, roster records and 11 journal entries. All 1,189 reported globals and six actors' XP, items and equipment matched across the session.
- The recorded installation matched across 21,398 game resources in three copies. On the knockout fix, each Windows machine passed 4,011 native tests, with 14 skipped and zero failures. The totals include upstream tests.
- The Windows transport exchanged data over direct join-code P2P and forced authenticated TURN on a private network. A full campaign and gameplay across independent residential internet connections remain open.

The module-load and off-camera collision fixes are good candidates to compare across engine forks. The knockout and departure-picker changes are particularly relevant to co-op. [Module loading](https://github.com/stonefletcher/KotOR-BotF/issues/36) | [Off-camera collision](https://github.com/stonefletcher/KotOR-BotF/issues/34) | [Knockout controls](https://github.com/stonefletcher/KotOR-BotF/issues/37) | [Departure picker](https://github.com/stonefletcher/KotOR-BotF/issues/35) | [active co-op upstream integration trial](https://github.com/stonefletcher/KotOR-BotF/issues/40)
