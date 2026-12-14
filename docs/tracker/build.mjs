import { realpathSync } from 'node:fs';
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { isDeepStrictEqual } from 'node:util';
import { renderRoadmaps } from './roadmaps.mjs';
import { renderModeCards, renderStatusMap } from './status-map.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
const canonicalRepository = 'Stonefletcher-Productions-LLC/KotOR-BotF';
const [owner, name] = canonicalRepository.split('/');
const offline = args.includes('--offline');
const refreshSnapshot = args.includes('--refresh-snapshot');
if (offline && refreshSnapshot) throw new Error('--refresh-snapshot requires a live GitHub refresh');
const outputIndex = args.indexOf('--output');
const output = outputIndex >= 0 ? args[outputIndex + 1] : path.join(here, 'dist');
if (!output || (outputIndex >= 0 && output.startsWith('--'))) throw new Error('--output needs a directory');

export function sanitizeIssue(issue) {
  const tasks = [...(issue.body || '').matchAll(/^\s*-\s+\[([ xX])\]\s/gm)];
  return {
    number: issue.number,
    title: String(issue.title || ''),
    state: issue.state === 'closed' ? 'closed' : 'open',
    url: `https://github.com/${canonicalRepository}/issues/${issue.number}`,
    labels: (issue.labels || []).map(label => typeof label === 'string' ? label : label.name).filter(Boolean),
    updatedAt: issue.updated_at || null,
    closedAt: issue.closed_at || null,
    checklist: tasks.length ? { done: tasks.filter(task => task[1].toLowerCase() === 'x').length, total: tasks.length } : null
  };
}

export async function fetchIssues(repository, token, fetcher = fetch) {
  const canonicalIdentity = canonicalRepository.toLowerCase();
  if (String(repository).toLowerCase() !== canonicalIdentity) throw new Error('Unexpected repository');
  if (!token) throw new Error('Authenticated refresh requires a server-side token');
  // The repository connection excludes pull requests and avoids stale REST
  // issue-list responses observed immediately after issue creation/events.
  const query = `query TrackerIssues($owner: String!, $name: String!, $after: String) {
    repository(owner: $owner, name: $name) {
      nameWithOwner
      issues(first: 100, after: $after, states: [OPEN, CLOSED], orderBy: {field: CREATED_AT, direction: ASC}) {
        totalCount
        pageInfo { hasNextPage endCursor }
        nodes { number title state body updatedAt closedAt labels(first: 100) { totalCount nodes { name } } }
      }
    }
  }`;
  const result = [], numbers = new Set(), cursors = new Set();
  let after = null, total = null;
  for (let page = 0; page < 100; page++) {
    const response = await fetcher('https://api.github.com/graphql', {
      method: 'POST', redirect: 'error',
      headers: { Accept: 'application/vnd.github+json', 'Content-Type': 'application/json', Authorization: `Bearer ${token}` },
      body: JSON.stringify({ query, variables: { owner, name, after } }),
      signal: AbortSignal.timeout(20000)
    });
    if (!response.ok) throw new Error(`GitHub returned HTTP ${response.status}`);
    if (response.url && response.url !== 'https://api.github.com/graphql') throw new Error('Unexpected response endpoint');
    const payload = await response.json();
    // GraphQL can return HTTP 200 with partial data and errors. Never publish it.
    if (payload.errors?.length) throw new Error('GitHub GraphQL returned errors; refusing partial issue data');
    const repo = payload.data?.repository;
    if (repo?.nameWithOwner?.toLowerCase() !== canonicalIdentity) throw new Error('Unexpected response repository');
    const connection = repo.issues;
    if (!connection || !Number.isSafeInteger(connection.totalCount) || connection.totalCount < 0 ||
        !Array.isArray(connection.nodes) || typeof connection.pageInfo?.hasNextPage !== 'boolean') throw new Error('Malformed issue connection');
    if (total !== null && total !== connection.totalCount) throw new Error('Issue count changed during pagination; retry refresh');
    total = connection.totalCount;
    for (const issue of connection.nodes) {
      if (!issue || !Number.isSafeInteger(issue.number) || issue.number <= 0 || !['OPEN', 'CLOSED'].includes(issue.state) ||
          typeof issue.title !== 'string' || typeof issue.body !== 'string' ||
          !Number.isFinite(Date.parse(issue.updatedAt)) ||
          (issue.state === 'CLOSED' ? !Number.isFinite(Date.parse(issue.closedAt)) : issue.closedAt !== null) ||
          !Array.isArray(issue.labels?.nodes) || issue.labels.totalCount !== issue.labels.nodes.length ||
          issue.labels.nodes.some(label => !label || typeof label.name !== 'string')) throw new Error('Malformed or incomplete issue response');
      if (numbers.has(issue.number)) throw new Error('Duplicate issue response');
      numbers.add(issue.number);
      result.push(sanitizeIssue({ ...issue, state: issue.state.toLowerCase(), labels: issue.labels.nodes,
        updated_at: issue.updatedAt, closed_at: issue.closedAt }));
    }
    if (!connection.pageInfo.hasNextPage) {
      if (!result.length) throw new Error('Empty issue response; refusing to erase the tracked backlog');
      if (result.length !== total) throw new Error('Incomplete issue pagination');
      return result;
    }
    const cursor = connection.pageInfo.endCursor;
    if (typeof cursor !== 'string' || !cursor || cursors.has(cursor) || !connection.nodes.length) throw new Error('Invalid or repeated pagination cursor');
    cursors.add(cursor);
    after = cursor;
  }
  throw new Error('Issue pagination exceeded safe bound');
}

export function embedSnapshot(template, snapshot) {
  const marker = '__TRACKER_SNAPSHOT__';
  if (template.split(marker).length !== 2) throw new Error('Expected exactly one snapshot marker');
  // JSON is data, not HTML: prevent issue titles from terminating the script tag.
  const data = JSON.stringify(snapshot).replace(/</g, '\\u003c').replace(/>/g, '\\u003e').replace(/&/g, '\\u0026').replace(/\u2028/g, '\\u2028').replace(/\u2029/g, '\\u2029');
  return template.replace(marker, () => data);
}

export function inlinePreview(html) {
  // T3 supplies theme variables and the outer canvas. Keep the downloaded
  // standalone dashboard unchanged while removing its page chrome here.
  const themeColors = {
    '#090b0f': 'var(--background)', '#12161e': 'var(--card)', '#222835': 'var(--border)',
    '#e9ecf2': 'var(--foreground)', '#8a93a6': 'var(--muted-foreground)', '#eecb80': 'var(--warning)',
    '#ff6b2c': 'var(--warning)',
    '#5fd39a': 'var(--success)', '#f1a5a5': 'var(--destructive)', '#8fb3ff': 'var(--info)'
  };
  let result = html.replace(/<header class="masthead">[\s\S]*?<\/header>/, '')
    .replace(/<div class="eyebrow">[\s\S]*?<\/div>/, '')
    .replace(/<h1>[\s\S]*?<\/h1>/, '')
    .replace(/<meta name="color-scheme"[^>]*>/, '');
  result = result.replace(/<style>([\s\S]*?)<\/style>/, (_, css) => '<style>' + css
    .replace(/#[0-9a-f]{3,8}\b/gi, color => themeColors[color.toLowerCase()] || 'var(--secondary)')
    .replace(/color-scheme:dark;/, '')
    .replace(/--radius:18px;/, '') + '\n' + `
html,body{background:none!important;color:var(--foreground);font-family:var(--font-sans)}
.wrap{max-width:none;margin:0;padding:0!important;background:none;border:0}
.hero{grid-template-columns:1fr;padding:8px 0 18px;gap:14px}.hero .lede{font-size:15px}
.snapshot{border-color:var(--border);padding-left:14px}.stage-grid{grid-template-columns:1fr 1fr}
.stage,.gate,.issue,.receipt,.stats,.toolbar{background:var(--card);color:var(--foreground);border-color:var(--border);border-radius:var(--radius);padding:16px}
.stage.active{border-top-color:var(--warning)}.stage.future{background:var(--secondary)}
.pill{background:var(--secondary);color:var(--foreground)}
.pill.test-pending,.pill.active{background:var(--warning-surface);color:var(--warning)}
.pill.verified,.pill.open{background:var(--accent-surface);color:var(--success)}
.pill.not-tested,.pill.closed{background:var(--secondary);color:var(--foreground)}
button,input,select{background:var(--code-background);border-color:var(--border);color:var(--foreground)}
.gates{grid-template-columns:repeat(2,1fr)}.evidence{grid-template-columns:1fr}.issues{grid-template-columns:1fr}
.stats{padding:0}.stage p,.gate p,.receipt p,.note,.lede,.snapshot{color:var(--muted-foreground,var(--foreground))}
footer{margin-bottom:12px}.brand{display:none}
@media(max-width:520px){.stage-grid,.gates{grid-template-columns:1fr}}
` + '</style>');
  return result;
}

async function build() {
  const snapshotFile = path.join(here, 'snapshot.json');
  const snapshot = JSON.parse(await fs.readFile(snapshotFile, 'utf8'));
  let issuesChanged = false;
  if (!offline) {
    try {
      const issues = await fetchIssues(snapshot.repository, process.env.GITHUB_TOKEN);
      issuesChanged = !isDeepStrictEqual(snapshot.issues, issues);
      snapshot.issues = issues;
      // Repository assets keep the published date until issue records change.
      // Standalone artifacts date each successful fetch.
      if (!refreshSnapshot || issuesChanged) snapshot.generatedAt = new Date().toISOString();
      snapshot.source = process.env.GITHUB_ACTIONS === 'true' ? 'GitHub Actions snapshot' : 'Authenticated GitHub snapshot';
      snapshot.issueSnapshotMode = 'live';
    } catch (error) {
      // Never serialize request objects, headers, raw responses or credentials.
      console.warn(`Tracker refresh unavailable: ${error.message}. Retaining dated bundled snapshot.`);
      snapshot.source = 'Bundled snapshot · GitHub refresh unavailable';
      snapshot.issueSnapshotMode = 'fallback';
      if (refreshSnapshot) throw new Error('Bundled snapshot was not changed because the live refresh failed');
    }
  } else {
    snapshot.source = 'Bundled snapshot (offline)';
    snapshot.issueSnapshotMode = 'offline';
  }
  const template = await fs.readFile(path.join(here, 'index.template.html'), 'utf8');
  const html = embedSnapshot(template, snapshot);
  await fs.mkdir(output, { recursive: true });
  await fs.writeFile(path.join(output, 'index.html'), html, 'utf8');
  await fs.writeFile(path.join(output, 'preview.html'), inlinePreview(html), 'utf8');
  const roadmaps = renderRoadmaps(snapshot);
  await fs.writeFile(path.join(output, 'ROADMAPS.md'), renderRoadmaps(snapshot, '.'), 'utf8');
  const cards = { 'coop-status.svg': renderStatusMap(snapshot), ...renderModeCards(snapshot) };
  for (const [filename, svg] of Object.entries(cards)) {
    await fs.writeFile(path.join(output, filename), svg, 'utf8');
  }
  if (args.includes('--write-status')) {
    await fs.writeFile(path.join(here, 'ROADMAPS.md'), roadmaps, 'utf8');
    const assetDirectory = path.resolve(here, '../assets');
    await fs.mkdir(assetDirectory, { recursive: true });
    for (const [filename, svg] of Object.entries(cards)) {
      await fs.writeFile(path.join(assetDirectory, filename), svg, 'utf8');
    }
  }
  if (refreshSnapshot && issuesChanged) {
    await fs.writeFile(snapshotFile, JSON.stringify(snapshot, null, 2) + '\n', 'utf8');
  }
  console.log(`Tracker written to ${path.join(output, 'index.html')} (${snapshot.issues.length} issues; ${snapshot.source}; ${snapshot.generatedAt})`);
}

const isMain = Boolean(process.argv[1]) && (() => {
  try {
    const a = realpathSync(process.argv[1]);
    const b = realpathSync(fileURLToPath(import.meta.url));
    return process.platform === 'win32' ? a.toLowerCase() === b.toLowerCase() : a === b;
  } catch {
    return false;
  }
})();
if (isMain) await build();
