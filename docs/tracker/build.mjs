import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { renderStatusMap } from './status-map.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const args = process.argv.slice(2);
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
    url: `https://github.com/stonefletcher/KotOR-BotF/issues/${issue.number}`,
    labels: (issue.labels || []).map(label => typeof label === 'string' ? label : label.name).filter(Boolean),
    updatedAt: issue.updated_at || null,
    closedAt: issue.closed_at || null,
    checklist: tasks.length ? { done: tasks.filter(task => task[1].toLowerCase() === 'x').length, total: tasks.length } : null
  };
}

export async function fetchIssues(repository, token, fetcher = fetch) {
  if (String(repository).toLowerCase() !== 'stonefletcher/kotor-botf') throw new Error('Unexpected repository');
  repository = 'stonefletcher/KotOR-BotF';
  if (!token) throw new Error('Authenticated refresh requires a server-side token');
  const result = [];
  let url = `https://api.github.com/repos/${repository}/issues?state=all&per_page=100&sort=created&direction=asc`;
  const seen = new Set();
  for (let page = 0; url && page < 100; page++) {
    if (seen.has(url)) throw new Error('Repeated pagination URL');
    seen.add(url);
    const parsed = new URL(url);
    if (parsed.origin !== 'https://api.github.com' || parsed.pathname.toLowerCase() !== `/repos/${repository}/issues`.toLowerCase()) throw new Error('Unexpected pagination endpoint');
    const response = await fetcher(url, {
      headers: { Accept: 'application/vnd.github+json', Authorization: `Bearer ${token}`, 'X-GitHub-Api-Version': '2022-11-28' },
      signal: AbortSignal.timeout(20000)
    });
    if (!response.ok) throw new Error(`GitHub returned HTTP ${response.status}`);
    if (response.url) {
      const actual = new URL(response.url);
      if (actual.origin !== 'https://api.github.com' || actual.pathname.toLowerCase() !== `/repos/${repository}/issues`.toLowerCase()) throw new Error('Unexpected response endpoint');
    }
    const rows = await response.json();
    if (!Array.isArray(rows)) throw new Error('Unexpected issue response');
    for (const issue of rows) {
      if (issue.pull_request) continue;
      if (!Number.isSafeInteger(issue.number) || issue.number <= 0 || !['open','closed'].includes(issue.state)) throw new Error('Malformed issue response');
      if (result.some(saved => saved.number === issue.number)) throw new Error('Duplicate issue response');
      result.push(sanitizeIssue(issue));
    }
    const next = (response.headers.get('link') || '').split(',').find(part => /rel="next"/.test(part));
    url = next ? next.match(/<([^>]+)>/)?.[1] : null;
    if (next && !url) throw new Error('Malformed pagination link');
  }
  if (url) throw new Error('Issue pagination exceeded safe bound');
  if (!result.length) throw new Error('Empty issue response; refusing to erase the tracked backlog');
  return result;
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
    '#0b111b': 'var(--background)', '#121c2a': 'var(--card)', '#29384b': 'var(--border)',
    '#edf2f8': 'var(--foreground)', '#adbbcf': 'var(--muted-foreground)', '#eecb80': 'var(--warning)',
    '#85dbc8': 'var(--success)', '#f1a5a5': 'var(--destructive)', '#a6c7ff': 'var(--info)'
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
  const snapshot = JSON.parse(await fs.readFile(path.join(here, 'snapshot.json'), 'utf8'));
  if (!offline) {
    try {
      snapshot.issues = await fetchIssues(snapshot.repository, process.env.GITHUB_TOKEN);
      snapshot.generatedAt = new Date().toISOString();
      snapshot.source = process.env.GITHUB_ACTIONS === 'true' ? 'GitHub Actions snapshot' : 'Authenticated GitHub snapshot';
      if (refreshSnapshot) await fs.writeFile(path.join(here, 'snapshot.json'), JSON.stringify(snapshot, null, 2) + '\n', 'utf8');
    } catch (error) {
      // Never serialize request objects, headers, raw responses or credentials.
      console.warn(`Tracker refresh unavailable: ${error.message}. Retaining dated bundled snapshot.`);
      snapshot.source = 'Bundled snapshot · GitHub refresh unavailable';
      if (refreshSnapshot) throw new Error('Bundled snapshot was not changed because the live refresh failed');
    }
  } else {
    snapshot.source = 'Bundled snapshot (offline)';
  }
  const template = await fs.readFile(path.join(here, 'index.template.html'), 'utf8');
  const html = embedSnapshot(template, snapshot);
  await fs.mkdir(output, { recursive: true });
  await fs.writeFile(path.join(output, 'index.html'), html, 'utf8');
  await fs.writeFile(path.join(output, 'preview.html'), inlinePreview(html), 'utf8');
  const statusSvg = renderStatusMap(snapshot);
  await fs.writeFile(path.join(output, 'coop-status.svg'), statusSvg, 'utf8');
  if (args.includes('--write-status')) {
    const assetDirectory = path.resolve(here, '../assets');
    await fs.mkdir(assetDirectory, { recursive: true });
    await fs.writeFile(path.join(assetDirectory, 'coop-status.svg'), statusSvg, 'utf8');
  }
  console.log(`Tracker written to ${path.join(output, 'index.html')} (${snapshot.issues.length} issues; ${snapshot.source}; ${snapshot.generatedAt})`);
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) await build();
