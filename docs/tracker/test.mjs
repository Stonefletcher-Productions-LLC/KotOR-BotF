import assert from 'node:assert/strict';
import fs from 'node:fs/promises';
import path from 'node:path';
import os from 'node:os';
import { spawnSync } from 'node:child_process';
import vm from 'node:vm';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { embedSnapshot, fetchIssues, sanitizeIssue, inlinePreview } from './build.mjs';
import { renderRoadmaps } from './roadmaps.mjs';
import { renderModeCards, renderStatusMap, issueStatus } from './status-map.mjs';
const mapFixture = { summary: 'Test & evidence', generatedAt: '2026-12-02', gates: [{name:'Campaign',state:'not-tested',detail:'Untested <story>'}], baselineAccepted:true, issues:[{number:1,title:'Unsafe <script> & title',state:'closed',labels:['status:in-progress']},{number:2,title:'Active',state:'open',labels:['status:in-progress']},{number:3,title:'Blocked',state:'open',labels:['status:blocked']},{number:4,title:'Open',state:'open',labels:[]}] };
const mapSvg = renderStatusMap(mapFixture);
assert.equal(mapSvg, renderStatusMap(mapFixture));
assert.equal(issueStatus(mapFixture.issues[0]), 'closed');
for (const state of ['closed','active','blocked','open']) assert.ok(mapSvg.includes(`data-state="${state}" data-count="1"`));
assert.ok(mapSvg.includes('data-state="pending" data-count="0"'));
assert.equal(issueStatus({state:'open',labels:['status:validation-needed']}), 'pending');
assert.match(mapSvg, /<text[^>]*>Shared campaign validation<\/text>.*<text[^>]*>Campaign baseline validation ongoing<\/text>/);
const acceptedMap = renderStatusMap({...mapFixture,acceptedRevision:'abc',acceptedManifest:'sha256',gates:[{name:'Campaign',state:'verified',detail:'Receipt'}]});
assert.ok(acceptedMap.includes('Campaign baseline accepted'));
assert.ok(!acceptedMap.includes('Campaign baseline validation ongoing'));
assert.ok(mapSvg.includes('Untested &lt;story&gt;'));
assert.ok(!/<script|<image|href=|url\(/i.test(mapSvg));
const busyMap = renderStatusMap({...mapFixture, issues:Array.from({length:300},(_,i)=>({...mapFixture.issues[1],number:i+1}))});
assert.equal(mapSvg.match(/viewBox="([^"]+)"/)[1],busyMap.match(/viewBox="([^"]+)"/)[1], 'backlog growth does not grow the graphic');
assert.equal((busyMap.match(/data-state=/g)||[]).length,5,'only grouped counts, not backlog tiles');
assert.ok(!busyMap.includes('data-issue='));
assert.ok(mapSvg.includes('Evidence not dated'));

const here = path.dirname(fileURLToPath(import.meta.url));
const template = await fs.readFile(path.join(here, 'index.template.html'), 'utf8');
const snapshot = JSON.parse(await fs.readFile(path.join(here, 'snapshot.json'), 'utf8'));
const cards = renderModeCards(snapshot);
const pairedCard = cards['coop-two-player.svg'];
const threePlayerCard = cards['coop-three-player.svg'];
assert.match(pairedCard, /<title id="title">Two players, four characters<\/title>/);
assert.match(threePlayerCard, /<title id="title">Three players, three characters<\/title>/);
assert.ok(pairedCard.includes('Four-character party and ownership'));
assert.ok(!pairedCard.includes('Complete three-player campaign'));
assert.ok(threePlayerCard.includes('Complete three-player campaign'));
assert.ok(!threePlayerCard.includes('Four-character party and ownership'));
const roadmaps = renderRoadmaps(snapshot);
const artifactRoadmaps = renderRoadmaps(snapshot, '.');
for (const name of ['coop-two-player.svg', 'coop-three-player.svg', 'coop-status.svg']) {
  assert.ok(roadmaps.includes('](../assets/' + name + ')'));
  assert.ok(artifactRoadmaps.includes('](./' + name + ')'));
}
assert.match(roadmaps, /## Help test[\s\S]*## Playtest evidence[\s\S]*## Issue index/);
assert.match(roadmaps, /## Two players, four characters[\s\S]*## Three players, three characters[\s\S]*## Shared campaign validation/);
assert.equal(roadmaps.split('\n').filter(line => line.startsWith('| [#')).length, snapshot.issues.length);
assert.ok(!renderRoadmaps(mapFixture).includes('<script>'));
assert.ok(!/ \? /.test(roadmaps), 'roadmap separators must not be mojibake question marks');
assert.ok(!roadmaps.includes('undefined'), 'every roadmap state needs a display name');
const failedRoadmap = renderRoadmaps({...snapshot, receipts: [{title: 'Blocked route', state: 'failed', detail: 'Stalled'}, {title: 'Odd', state: 'mystery', detail: 'x'}]});
assert.ok(failedRoadmap.includes('**Failed** · Stalled'));
assert.ok(failedRoadmap.includes('**Unknown** · x'));
assert.ok(template.includes('failed:"Failed"') && template.includes('.pill.failed{'));
assert.ok(snapshot.gates.some(g => g.id === 'three-player' && g.issues.includes(25)));
assert.ok(template.includes('The host plays the protagonist and up to two guests each play a recruited companion.'));
assert.ok(template.includes('The host plays the protagonist and the guest creates their own character.'));
assert.match(template, /<h2>Paired co-op<\/h2>[^\n]*<h2>Campaign baseline<\/h2>/);
assert.ok(template.includes('/pull/61'));
assert.ok(!template.includes('Separate feature branches'));

const script = template.match(/<script id="tracker-app">([\s\S]*?)<\/script>/)?.[1];
assert.ok(script, 'inline application script exists');
const context = { module: { exports: {} } };
vm.runInNewContext(script, context);
const logic = context.module.exports;
const issue = { number: 9, title: 'Bug: join fingerprint misses Override', state: 'open', labels: [] };
assert.ok(logic.categories(issue).includes('bugs'));
assert.ok(logic.categories(issue).includes('compatibility'));
assert.ok(logic.categories(issue).includes('network'));
assert.equal(logic.filterIssues([issue], '#9', 'network', 'open').length, 1);
assert.equal(logic.filterIssues([issue], 'unrelated', 'all', 'all').length, 0);
const future = { ...issue, number: 8, title: 'Deferred: two players with four characters' };
assert.equal(logic.filterIssues([issue, future], '', 'features', 'deferred').length, 1);
assert.equal(logic.verification({ ...issue, state: 'closed' }), 'test-pending', 'closed is not verified');
assert.equal(logic.baselineReady({ baselineAccepted: true, gates: [{ state: 'verified' }] }), false, 'acceptance requires revision and manifest');
assert.equal(logic.baselineReady({ baselineAccepted: true, acceptedRevision: 'abc', acceptedManifest: 'sha256', gates: [{ state: 'verified' }] }), true);
assert.equal(logic.safeIssueUrl({ number: -1, url: 'javascript:bad()' }), 'https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues');

const sanitized = sanitizeIssue({ number: 3, title: '</script><script>alert(1)</script>', state: 'closed', body: '- [x] Done\n- [ ] Next\nPrivate text', labels: [{ name: 'bug' }], user: { email: 'private' } });
assert.deepEqual(sanitized.checklist, { done: 1, total: 2 });
assert.ok(!('body' in sanitized) && !('user' in sanitized));
const html = embedSnapshot(template, { issues: [sanitized] });
assert.ok(!html.includes('</script><script>alert(1)'));
assert.equal(JSON.parse(html.match(/id="tracker-data">([\s\S]*?)<\/script>/)[1]).issues[0].title, sanitized.title);
const preview = inlinePreview(html);
assert.ok(!preview.includes('<header class="masthead">'));
assert.ok(!preview.includes('<h1>'));
assert.ok(preview.includes('html,body{background:none!important'));
assert.ok(preview.includes('var(--foreground)'));
assert.ok(!preview.match(/<script[^>]*\bsrc=/));

const row = (number, state = 'OPEN') => ({ number, title: `Issue ${number}`, state,
  body: '- [x] Done\n- [ ] Next', updatedAt: '2026-12-02T12:00:00Z', closedAt: state === 'CLOSED' ? '2026-12-02T12:00:00Z' : null,
  labels: {totalCount: 1, nodes: [{name: 'bug'}]} });
const response = (nodes, totalCount = nodes.length, hasNextPage = false, endCursor = null) => ({
  ok: true, url: 'https://api.github.com/graphql', json: async () => ({data: {repository: {
    nameWithOwner: 'Stonefletcher-Productions-LLC/KotOR-BotF', issues: {nodes, totalCount, pageInfo: {hasNextPage, endCursor}}
  }}})
});
let calls = 0;
const fetched = await fetchIssues('Stonefletcher-Productions-LLC/KotOR-BotF', 'TEST_TOKEN', async (url, options) => {
  assert.equal(url, 'https://api.github.com/graphql');
  assert.equal(options.method, 'POST');
  assert.equal(options.redirect, 'error');
  const request = JSON.parse(options.body);
  assert.ok(request.query.includes('states: [OPEN, CLOSED]'));
  assert.equal(request.variables.owner, 'Stonefletcher-Productions-LLC');
  assert.equal(request.variables.name, 'KotOR-BotF');
  assert.equal(request.variables.after, calls === 0 ? null : 'next-page');
  calls++;
  return calls === 1 ? response([row(1)], 2, true, 'next-page') : response([row(34, 'CLOSED')], 2);
});
assert.equal(calls, 2);
assert.deepEqual(fetched.map(issue => issue.number), [1, 34]);
assert.equal(fetched[1].state, 'closed');
assert.equal(fetched[1].closedAt, '2026-12-02T12:00:00Z');
assert.deepEqual(fetched[1].labels, ['bug']);
assert.deepEqual(fetched[1].checklist, {done: 1, total: 2});
assert.equal(fetched[0].updatedAt, '2026-12-02T12:00:00Z');
assert.ok(!('body' in fetched[0]));
await assert.rejects(fetchIssues('Stonefletcher-Productions-LLC/KotOR-BotF', 'TEST_TOKEN', async () => ({ok:false,status:403})), /HTTP 403/);
await assert.rejects(fetchIssues('Stonefletcher-Productions-LLC/KotOR-BotF', ''), /server-side token/);
await assert.rejects(fetchIssues('stonefletcher/other', 'TEST_TOKEN'), /Unexpected repository/);
const reject = (mock, pattern) => assert.rejects(fetchIssues('Stonefletcher-Productions-LLC/KotOR-BotF', 'TEST_TOKEN', async () => mock), pattern);
await reject(response([]), /Empty issue response/);
await reject({...response([row(1)]), url:'https://evil.invalid/graphql'}, /Unexpected response endpoint/);
await reject({ok:true,json:async()=>({errors:[{message:'sensitive raw message'}],data:{repository:{}}})}, /refusing partial/);
await reject({ok:true,json:async()=>({data:{repository:null}})}, /Unexpected response repository/);
await reject({ok:true,json:async()=>({data:{repository:{nameWithOwner:'stonefletcher/KotOR-BotF'}}})}, /Unexpected response repository/);
await reject(response([{...row(1),state:'unknown'}]), /Malformed/);
await reject(response([{...row(1),labels:{nodes:[],totalCount:1}}]), /incomplete issue/);
await reject(response([row(1),row(1)]), /Duplicate/);
await reject(response([row(1)],2), /Incomplete issue pagination/);
await reject(response([row(1)],2,true,null), /pagination cursor/);
let page = 0;
await assert.rejects(fetchIssues('Stonefletcher-Productions-LLC/KotOR-BotF','TEST_TOKEN',async()=>response([row(++page)],3,true,'repeat')), /repeated pagination cursor/);
page = 0;
await assert.rejects(fetchIssues('Stonefletcher-Productions-LLC/KotOR-BotF','TEST_TOKEN',async()=>response([row(++page)],page === 1 ? 2 : 3,page === 1,'next')), /count changed/);
const mixedCase = await fetchIssues('STONEFLETCHER-PRODUCTIONS-LLC/kotor-botf', 'TEST_TOKEN', async () => response([row(34)]));
assert.equal(mixedCase[0].url,'https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF/issues/34');
const temp = await fs.mkdtemp(path.join(os.tmpdir(), 'coop-tracker-test-'));
try {
  const tracker = path.join(temp, 'tracker');
  const assets = path.join(temp, 'assets');
  const snapshotFile = path.join(tracker, 'snapshot.json');
  const svgFile = path.join(assets, 'coop-status.svg');
  await fs.mkdir(tracker);
  await fs.mkdir(assets);
  for (const file of ['build.mjs', 'roadmaps.mjs', 'status-map.mjs', 'index.template.html', 'snapshot.json', 'ROADMAPS.md']) {
    await fs.copyFile(path.join(here, file), path.join(tracker, file));
  }
  const originalSnapshot = await fs.readFile(snapshotFile);
  const roadmapsFile = path.join(tracker, 'ROADMAPS.md');
  const originalRoadmaps = await fs.readFile(roadmapsFile);
  const originalSvg = renderStatusMap(snapshot);
  await fs.writeFile(svgFile, originalSvg);

  const run = (...args) => spawnSync(process.execPath, [path.join(tracker, 'build.mjs'), ...args], {
    env: { ...process.env, GITHUB_TOKEN: '' }, encoding: 'utf8', timeout: 10000
  });
  const fallback = run('--output', path.join(temp, 'fallback'));
  assert.equal(fallback.status, 0, fallback.stderr);
  const fallbackHtml = await fs.readFile(path.join(temp, 'fallback', 'index.html'), 'utf8');
  const fallbackData = JSON.parse(fallbackHtml.match(/id="tracker-data">([\s\S]*?)<\/script>/)[1]);
  assert.equal(fallbackData.issueSnapshotMode, 'fallback');
  assert.equal(fallbackData.generatedAt, snapshot.generatedAt);
  assert.equal(fallbackData.evidenceUpdatedAt, snapshot.evidenceUpdatedAt);
  assert.deepEqual(fallbackData.issues, snapshot.issues);

  const strictOutput = path.join(temp, 'strict');
  const refresh = run('--refresh-snapshot', '--write-status', '--output', strictOutput);
  assert.notEqual(refresh.status, 0);
  assert.match(refresh.stderr, /live refresh failed/);
  await assert.rejects(fs.access(strictOutput), { code: 'ENOENT' });
  assert.deepEqual(await fs.readFile(snapshotFile), originalSnapshot);
  assert.deepEqual(await fs.readFile(roadmapsFile), originalRoadmaps);
  assert.equal(await fs.readFile(svgFile, 'utf8'), originalSvg);

  const mockFile = path.join(temp, 'mock-github.mjs');
  await fs.writeFile(mockFile, `
    globalThis.fetch = async () => (${response.toString()})(JSON.parse(process.env.TRACKER_FIXTURE_ISSUES));
    globalThis.Date = class extends Date {
      constructor(...args) { super(...(args.length ? args : [process.env.TRACKER_FIXTURE_TIME])); }
    };
  `);
  const live = (time, ...args) => spawnSync(process.execPath, [
    '--import', pathToFileURL(mockFile).href, path.join(tracker, 'build.mjs'), '--output', path.join(temp, 'live'), ...args
  ], { env: { ...process.env, GITHUB_TOKEN: 'TEST_TOKEN', GITHUB_ACTIONS: 'true',
    TRACKER_FIXTURE_ISSUES: JSON.stringify([row(1, 'CLOSED')]), TRACKER_FIXTURE_TIME: time
  }, encoding: 'utf8', timeout: 10000 });

  const publishedAt = '2026-12-04T00:00:00.000Z';
  const fetchedLaterAt = '2026-12-05T00:00:00.000Z';
  const publish = live(publishedAt, '--refresh-snapshot', '--write-status');
  assert.equal(publish.status, 0, publish.stderr);
  const publishedBytes = await fs.readFile(snapshotFile, 'utf8');
  const publishedSnapshot = JSON.parse(publishedBytes);
  assert.deepEqual(publishedSnapshot.issues, [{
    ...fetched[0], state: 'closed', closedAt: '2026-12-02T12:00:00Z'
  }]);
  assert.equal(publishedSnapshot.generatedAt, publishedAt);
  assert.equal(publishedSnapshot.evidenceUpdatedAt, snapshot.evidenceUpdatedAt);
  assert.deepEqual(publishedSnapshot.receipts, snapshot.receipts);
  assert.deepEqual(publishedSnapshot.gates, snapshot.gates);
  const publishedRoadmaps = await fs.readFile(roadmapsFile, 'utf8');
  assert.equal(publishedRoadmaps, renderRoadmaps(publishedSnapshot));
  const publishedSvg = await fs.readFile(svgFile, 'utf8');
  assert.equal(publishedSvg, renderStatusMap(publishedSnapshot));

  const repeat = live(fetchedLaterAt, '--refresh-snapshot', '--write-status');
  assert.equal(repeat.status, 0, repeat.stderr);
  assert.equal(await fs.readFile(snapshotFile, 'utf8'), publishedBytes);
  assert.equal(await fs.readFile(roadmapsFile, 'utf8'), publishedRoadmaps);
  assert.equal(await fs.readFile(svgFile, 'utf8'), publishedSvg);
  for (const [filename, card] of Object.entries(renderModeCards(publishedSnapshot))) {
    assert.equal(await fs.readFile(path.join(assets, filename), 'utf8'), card);
  }

  const standalone = live(fetchedLaterAt);
  assert.equal(standalone.status, 0, standalone.stderr);
  const standaloneHtml = await fs.readFile(path.join(temp, 'live', 'index.html'), 'utf8');
  const standaloneData = JSON.parse(standaloneHtml.match(/id="tracker-data">([\s\S]*?)<\/script>/)[1]);
  assert.equal(standaloneData.generatedAt, fetchedLaterAt);
  assert.equal(await fs.readFile(snapshotFile, 'utf8'), publishedBytes);

  const reviewedSnapshot = { ...publishedSnapshot, summary: 'Reviewed campaign evidence' };
  await fs.writeFile(snapshotFile, JSON.stringify(reviewedSnapshot, null, 2) + '\n');
  const review = live(fetchedLaterAt, '--refresh-snapshot', '--write-status');
  assert.equal(review.status, 0, review.stderr);
  assert.deepEqual(JSON.parse(await fs.readFile(snapshotFile, 'utf8')), reviewedSnapshot);
  assert.equal(await fs.readFile(roadmapsFile, 'utf8'), renderRoadmaps(reviewedSnapshot));
} finally {
  await fs.rm(temp, { recursive: true, force: true });
}

console.log('Tracker checks passed: filters, acceptance guard, privacy, HTML escaping, GraphQL pagination, issue updates, no-op refreshes and partial/error rejection.');
