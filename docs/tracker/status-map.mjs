// Deterministic, dependency-free README artwork. No remote resources or scripts.
export function issueStatus(issue) {
  if (issue.state === 'closed') return 'closed';
  if (issue.labels.includes('status:blocked')) return 'blocked';
  if (issue.labels.includes('status:validation-needed')) return 'pending';
  if (issue.labels.includes('status:in-progress')) return 'active';
  return 'open';
}
const escape = value => String(value).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&apos;'}[c]));
const short = (value, count) => value.length > count ? value.slice(0, count - 1) + '…' : value;
export function tileLines(title) {
  const words = title.replace(/^(?:(?:bug(?: investigation)?|compatibility|validation|deferred|performance|private)\s*:?\s*)+/i, '').split(/\s+/);
  let first = '';
  while (words.length && (first + ' ' + words[0]).trim().length <= 32) first = (first + ' ' + words.shift()).trim();
  if (!first) first = short(words.shift() || '', 32);
  return [first, short(words.join(' '), 32)];
}
export function renderStatusMap(snapshot) {
  const groups = [
    ['active', 'IN PROGRESS', '#5d471e', '#ffcf76'],
    ['pending', 'VALIDATION NEEDED', '#493f24', '#ffdb91'],
    ['open', 'OPEN / PLANNED', '#223249', '#b5c7de'],
    ['blocked', 'BLOCKED', '#493d32', '#edbc8a'],
    ['closed', 'CLOSED ISSUES', '#183e36', '#87ddbd']
  ];
  const issues = [...snapshot.issues].sort((a,b) => a.number-b.number);
  const counts = Object.fromEntries(groups.map(([key]) => [key, issues.filter(i => issueStatus(i) === key).length]));
  const gateRows = Math.ceil(snapshot.gates.length / 3);
  const issueHeight = groups.reduce((sum,[key]) => sum + (counts[key] ? 42 + Math.ceil(counts[key]/3)*90 : 0), 0);
  const height = 214 + gateRows*76 + issueHeight + 110;
  const accepted = snapshot.baselineAccepted === true && !!snapshot.acceptedRevision && !!snapshot.acceptedManifest && snapshot.gates.length > 0 && snapshot.gates.every(g => g.state === 'verified');
  let svg = `<svg xmlns="http://www.w3.org/2000/svg" width="1040" height="${height}" viewBox="0 0 1040 ${height}" role="img" aria-labelledby="title desc"><title id="title">KotOR: Bonds of the Force development status</title><desc id="desc">${escape(snapshot.summary)} ${issues.length} tracked issues. ${counts.active} in progress, ${counts.pending} validation needed, ${counts.open} open, ${counts.blocked} blocked, ${counts.closed} closed. Issue closure does not establish campaign acceptance.</desc><rect width="1040" height="${height}" rx="18" fill="#0b1322"/><g font-family="Segoe UI,Arial,sans-serif">`;
  const text = (x,y,value,size=14,color='#b5c7de',weight=400) => {svg += `<text x="${x}" y="${y}" font-size="${size}" fill="${color}" font-weight="${weight}">${escape(value)}</text>`;};
  text(26,38,'KOTOR: BONDS OF THE FORCE  /  STATUS',15,'#87ddbd',700);
  text(26,75,'Stable modded co-op first',29,'#f1f5fc',700);
  text(26,101,`${issues.length} tracked issues · ${counts.active} active · ${counts.pending} validation needed · ${counts.open} open · ${counts.blocked} blocked · ${counts.closed} closed`,16);
  text(26,128,`Stage 1: ${accepted ? 'accepted baseline' : 'baseline validation ongoing'}  |  Stage 2: two players / four characters ${accepted ? 'eligible to begin' : 'blocked by baseline'}`,15,'#ffcf76');
  text(26,154,'Baseline: 3 players / 3 real characters (1 each). Later: host protagonist + 1 recruit; guest 2 recruits.',14);
  text(26,185,'ACCEPTANCE GATES  /  curated evidence, independent of issue state',13,'#f1f5fc',700);
  snapshot.gates.forEach((gate,index) => {
    const x=26+(index%3)*332, y=200+Math.floor(index/3)*76;
    const color=gate.state==='verified'?'#87ddbd':gate.state==='test-pending'?'#ffcf76':'#b5c7de';
    svg += `<rect x="${x}" y="${y}" width="320" height="64" rx="7" fill="#172439"/><rect x="${x}" y="${y}" width="4" height="64" fill="${color}"/><g><title>${escape(gate.detail)}</title>`;
    text(x+14,y+25,short(gate.name,33),15,'#f1f5fc',600);
    text(x+14,y+47,gate.state.replaceAll('-',' ').toUpperCase(),12,color,700);
    svg += '</g>';
  });
  let y=214+gateRows*76;
  for (const [key,label,fill,color] of groups) {
    if (!counts[key]) continue;
    text(26,y+18,`${label}  ·  ${counts[key]}`,13,color,700); y+=30;
    const rows=issues.filter(i=>issueStatus(i)===key);
    rows.forEach((issue,index)=>{
      const x=26+(index%3)*332, top=y+Math.floor(index/3)*90;
      svg += `<g data-issue="${issue.number}" data-state="${key}"><title>${escape('#'+issue.number+' '+issue.title)}</title><rect x="${x}" y="${top}" width="320" height="80" rx="7" fill="${fill}"/>`;
      text(x+12,top+20,`#${issue.number}`,12,color,700);
      const lines=tileLines(issue.title);
      text(x+12,top+44,lines[0],16,'#f1f5fc');
      text(x+12,top+65,lines[1],16,'#f1f5fc'); svg+='</g>';
    });
    y+=Math.ceil(rows.length/3)*90+12;
  }
  text(26,y+20,'Tile sizes are equal: issue counts are not effort estimates or completion percentages.',13);
  text(26,y+41,'Closed issues ≠ full campaign accepted. Green gates require explicit verification.',13);
  text(26,y+62,`Issues: ${snapshot.generatedAt}  ·  Evidence: ${snapshot.evidenceUpdatedAt || 'not dated'}`,12);
  return svg+'</g></svg>\n';
}
