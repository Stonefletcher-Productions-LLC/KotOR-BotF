# README status cards and public progress tracker

The repository README embeds two mode cards. [Paired co-op](../assets/coop-two-player.svg)
shows two players controlling four characters. [Three-player co-op](../assets/coop-three-player.svg)
shows the protagonist and two guest-controlled companions. Each card links to its
own roadmap. The [shared validation card](../assets/coop-status.svg) summarizes
campaign gates and the project-wide issue counts. Issue closure never marks a
playtest milestone verified automatically.

Generate a reviewed checkpoint from the bundled snapshot:

```powershell
node docs/tracker/test.mjs
node docs/tracker/build.mjs --offline --write-status
```

For fresh issue states, supply `GITHUB_TOKEN` through the local process environment
or GitHub Actions and use `--refresh-snapshot --write-status` instead of `--offline`.
Do not put credentials in a command argument, README, SVG or browser. Review and
commit `snapshot.json`, `ROADMAPS.md` and the three generated SVGs together. Curated evidence
and its timestamp change only after a human or agent reviews the actual receipts.
The generator always writes all three SVGs into `--output` (default `dist/`);
only explicit `--write-status` replaces the repository assets and generated `ROADMAPS.md`. The read-only artifact job bundles a self-contained offline dashboard and cards.
The separate `update-readme-image` job has job-scoped `contents: write` and
`issues: read`: on issue events, the daily schedule, or manual dispatch on main, it refreshes issue
records, regenerates the cards, runs tracker checks, and commits only
`snapshot.json`, `ROADMAPS.md` and the three SVGs to main. Curated mode milestones, shared gates, receipts
and evidence timestamps are preserved; issue closure never grants acceptance.
Unchanged issue records keep their published timestamp, so a routine refresh only
commits when tracked data or generated content changes. Standalone artifacts show
the time of their successful GitHub fetch.

[ROADMAPS.md](ROADMAPS.md) opens directly on GitHub and lists both mode roadmaps, shared gates, playtest evidence and the issue index. The optional HTML dashboard adds issue search and filters.

The tracker is a self-contained, dependency-free HTML dashboard. It leads with
the two-player, four-character draft and its playtest status. It also shows baseline
acceptance gates, scoped evidence and filterable GitHub issues. Issue closure and task checkboxes are not campaign
acceptance. There is no estimated completion percentage or delivery date.

## Open it

Run the **Co-op progress tracker** GitHub Actions workflow, download its
`coop-progress-tracker` artifact, extract it and open `index.html`. It works offline,
including search, area/status filters and issue links. GitHub issue links are public; downloading Actions artifacts may require a GitHub sign-in. The snapshot date is visible; an old file does not live-update.

For a local preview using bundled data:

```powershell
node docs/tracker/test.mjs
node docs/tracker/build.mjs --offline
```

Open `docs/tracker/dist/index.html`. No server is needed. `dist/` is ignored.
The same build also writes `dist/preview.html`, an inline T3 variant using the host
theme, a transparent canvas and no outer page banner/padding.

## Privacy and updates

The repository is public (`Stonefletcher-Productions-LLC/KotOR-BotF`). The browser makes no API requests and receives no token.
The artifact job uses its short-lived `GITHUB_TOKEN` with read-only issues/content
access to fetch the GraphQL repository `issues` connection with cursor pagination.
This avoids stale REST list responses observed after new issue events. The query
includes open and closed issues; pull requests are not part of that connection. Only the separate image-refresh job
receives content-write permission, scoped to that job. Pull requests are excluded. Only issue numbers,
titles, labels, state, dates, canonical links and task checkbox counts are embedded;
raw bodies, comments, user profiles, filesystem paths and game assets are omitted.
The snapshot, SVG and artifact are public-facing: review issue titles and curated
evidence for personal information before publication. No Pages deployment or
repository visibility change is configured by this workflow.

Pushes affecting the tracker or its two source documents build an artifact on
`main` and `codex/stable-coop-baseline`; manual dispatch is also supported. GitHub
issue events only trigger once this workflow exists on the default branch. The
pre-merge feature branch therefore relies on push/manual runs. Issue comments do
not trigger refresh because comments are not included in the snapshot.

On API failure or absent credentials, the build retains the bundled snapshot's
original date and displays **GitHub refresh unavailable**. It never silently calls
stale data current. Update the bundled `snapshot.json` during reviewed checkpoints.
For a live local build, pass an existing authenticated token through the process
environment as `GITHUB_TOKEN`; never put it in command arguments, files or output.
`--refresh-snapshot` also updates the bundled issue records after a successful fetch
and fails without overwriting them on errors, an unexpected repository/response
endpoint, GraphQL errors (including HTTP 200 partial responses), malformed or
duplicate records, incomplete pagination/labels, a changing total count, or an
empty issue response. Failed refreshes leave the complete dated snapshot intact;
retry after concurrent issue creation/deletion. Repository
validation accepts only the canonical owner/name, case-insensitively. Local refreshes say **Authenticated
GitHub snapshot**, Actions builds say **GitHub Actions snapshot**, and offline builds
say **Bundled snapshot (offline)**. Curated gate/receipt fields remain unchanged.

## Evidence policy

`snapshot.json` contains curated gate states and limited evidence receipts. Update
`evidenceUpdatedAt` and the relevant gate only when the recorded acceptance evidence
supports it; closed issues do not update gates. Use `verified`, `test-pending` or
`not-tested`. The four-character mode has merged into main. Campaign playtests for both layouts remain open. The baseline gate clears only when `baselineAccepted` is true,
every gate is verified, and both `acceptedRevision` and `acceptedManifest` exist.
This is an explicit acceptance record, not a calculation from unit-test counts.

Issue cards use an explicit `acceptance:verified` or `acceptance:not-tested` label
when present; otherwise they say **Test pending**. Classification uses title/label
keywords and can place an issue in several areas. GitHub remains authoritative.

The acceptance matrix lives in
[../dev/coop-baseline-validation.md](../dev/coop-baseline-validation.md), and the mod
audit in [../dev/mod-compatibility.md](../dev/mod-compatibility.md). Before a future
public Pages deployment, obtain the owner's publication decision, review every
embedded field, and configure a separate explicitly authorized deployment.

References: [GitHub GraphQL repository issues](https://docs.github.com/en/graphql/reference/objects#repository),
[workflow event behavior](https://docs.github.com/en/actions/reference/workflows-and-actions/events-that-trigger-workflows#issues),
[artifact downloads](https://docs.github.com/en/actions/how-tos/manage-workflow-runs/download-workflow-artifacts).
