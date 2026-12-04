# Fork lineage and downstream changes

Bonds of the Force builds on McChaffeeFAF's host-authoritative co-op implementation for reone. That fork supplied multiplayer replication, guest commands, direct-IP hosting, join codes and optional relay support. Our focus is a faithful KotOR 1 campaign with the Community Portal's mod setup. Development is solo and AI-assisted, with automated checks and gameplay testing on a second Windows PC. [Starting revision](https://github.com/McChaffeeFAF/kotor-coop/tree/36afec05e1395d3ec84be32dbab357e2116f27be) | [Full downstream diff](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/compare/36afec05e1395d3ec84be32dbab357e2116f27be...main)

## Engine lineage

The original downstream branch started from McChaffeeFAF/kotor-coop v0.5.2
(`36afec05`). The current branch carries the Bonds changes onto
McChaffeeFAF/reone's modawan-based `coop/next` through `63574680c`.
The verified integration checkpoint is `e91578834` and uses protocol 21.
Both Windows machines passed 4,151 tests. The physical replay covered
the earned Hawk banter, companion reassignment, save/reload and normal departure.

[Initial migration](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/40) |
[Upstream sync and validation](upstream-integration-42.md)

## Changes on the current base

| Area | Changes in Bonds of the Force |
| --- | --- |
| Campaign party | Hosting is capped at three people. The host plays the protagonist and owns the save and dialogue decisions. Guests control real recruited companions. Before recruitment or during forced solo scenes they spectate, then regain control when the story permits. Paired mode gives each of two players two actors; it passed a scoped Taris hideout playtest, while full campaign validation remains open. |
| Ebon Hawk and Taris hideout | Record each guest's companion by roster identity across boarding, departure, save/load and reconnect, even when runtime IDs change. Yield crew to dialogue and native scripts. Recheck plot eligibility when the host confirms departure, retain valid choices, and honor forced companions. |
| Saves and replication | Improved matching of saved creatures, doors with repeated tags, and equipped items. Discard stale commands and held movement across module transitions. Reject late answers to previous ready checks. Publish changes in guest ownership around the opening movie. |
| Gameplay | Fixed guest movement stopping short in hubs, room collision outside the host camera, and host input reaching a guest-owned surviving companion after a knockout. Fixed tutorial interactions racing dialogue, module-specific co-op script classification, and an NWScript VM case involving returned vectors. Fixed force pushes that laid a restraining state before their forced move, so the target now travels under the push. Fixed stealth entered while a hostile was watching: perception now rechecks a stealthed creature on every pass. |
| Mod compatibility | Strengthened install fingerprinting, including merged K2 resources when used. Fixed fractional animation frame rates in modded Taris textures. Exposed the destination position to module load scripts so installed Hawk banter can start on ordinary boarding. |
| Packaging and project | Restored upstream notices in five adapted shaders and added the full GPL text and contributor credits to Windows and Linux packaging. Added player-facing setup and mod guidance, branding, a public issue roadmap and an interactive tracker. |

## Test coverage

- Three players shared ordinary hubs on two PCs. Two-PC campaign checkpoints include the Taris escape, turret sequence, first Council visit and Dantooine ruins. The physical guest fought as Canderous and saw the Star Map conversation. Some later scenes, including the Leviathan rescuer handoff, used a staged starting point.
- Two fresh saves bracketing an ordinary Hawk guest session retained identical shared inventory bytes, credits, pooled XP, roster records and 11 journal entries. All 1,189 reported globals and six actors' XP, items and equipment matched across the session.
- The recorded installation matched across 21,398 game resources in three copies. On the knockout fix, each Windows machine passed 4,011 native tests, with 14 skipped and zero failures. The totals include upstream tests.
- The Windows transport exchanged data over direct join-code P2P and forced authenticated TURN on a private network. A full campaign and gameplay across independent residential internet connections remain open.

The module-load and off-camera collision fixes are good candidates to compare across engine forks. The knockout and departure-picker changes are particularly relevant to co-op. [Module loading](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/36) | [Off-camera collision](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/34) | [Knockout controls](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/37) | [Departure picker](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/35) | [active co-op upstream integration trial](https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/40)
