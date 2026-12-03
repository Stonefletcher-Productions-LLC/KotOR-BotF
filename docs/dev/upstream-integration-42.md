# Upstream integration #42

This isolated integration starts at Bonds `041c80288` and merges
McChaffeeFAF/reone `coop/next` at `63574680c`. It does not include the later,
independently developed fingerprint-cache hardening from issue #20.

## Conflict decisions

| Area | Resolution |
| --- | --- |
| Game fields and script analysis | Adopt upstream `CoopScriptAnalysis`, including module-exit classification, and remove the duplicate Bonds cache type. Retain asynchronous preparation fields and every Bonds runtime/module invalidation point. |
| Party selection | Retain forced-slot validation, remembered hub choices and unavailable-crew protection. Adopt upstream documentation and equivalent Back/Escape cancellation guard; keep K1's no-fourth-argument cancellation default. |
| Texture defaults | Adopt upstream one-frame-per-second default for cycle textures without an explicit rate. |
| TXI parsing | Retain Bonds finite, nonnegative, fully consumed fractional FPS parsing and integer-count parsing. Preserve upstream recovery for missing values and incomplete coordinate vectors, counted/endlist coordinate support, and bounded allocation behavior. |
| Action bar test access | Keep the reusable Bonds helper, adding upstream's separate icon-control argument. Preserve host/guest authority regression coverage and the upstream icon test. |
| TXI tests | Keep fractional FPS, malformed FPS/integer-count and renderer-frame assertions alongside upstream missing-value and coordinate recovery assertions. Supply four real frame layers for the renderer test, matching upstream's frame-count safety check. |

The automatically merged additions include configured TSL content folders. The
Bonds co-op resource-root guard continues to reject unsupported external roots;
solo resource loading retains upstream behavior. Story co-op continues to use
actual recruited companions, with no replacement clones, and retains the
host plus two guests admission limit.

## Validation

Validation runs use a separate `build-coop-next-42` output directory. No active
campaign executable or save is replaced. Build and test results are recorded
below after the candidate is linked.

### Initial upstream merge checkpoint

- Release MSVC/Ninja engine and tests build passed.
- Focused `TxiReader.*:P3Menus.*:*script_classifications*:*module_reload_rescans*`: **20 passed**.
- Full native suite: **4,161 total; 4,149 passed, 12 skipped, 0 failed** (128.189 seconds).
- Receipts: `build-coop-next-42/issue42-focused.json` and `issue42-full.json` in the sibling build directory.
- engine.exe SHA256: `66573ca4f6f8ce87e5f4e6066071e542c71f3190414c4f1f186ba989f623f64f`.
- tests.exe SHA256: `43d6aca7bdc763b6cbb7a36f5936f2cffff2545b832c983422fdd2bf93003fb0`.

The historical shuffled seeds, Linux CI, and an installed multiplayer campaign
transition are not covered by this checkpoint. The known cross-Game recovery
state leak and VFX fixture lifetime fix are being integrated separately from
the migration branch; its later validation must be attributed to that combined
revision. No native test result is evidence of full modded campaign acceptance.
