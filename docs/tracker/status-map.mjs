// Deterministic, dependency-free README artwork. No remote resources or scripts.
export function issueStatus(issue) {
  if (issue.state === 'closed') return 'closed';
  if (issue.labels.includes('status:blocked')) return 'blocked';
  if (issue.labels.includes('status:validation-needed')) return 'pending';
  if (issue.labels.includes('status:in-progress')) return 'active';
  return 'open';
}
const escape = value => String(value).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&apos;'}[c]));
const short = (value, count) => value.length > count ? value.slice(0, count - 3) + '...' : value;
const date = value => /^\d{4}-\d{2}-\d{2}/.test(value || '') ? value.slice(0,10) : 'not dated';
export function renderStatusMap(snapshot) {
  const groups = [
    ['active', 'In progress', '#f7ce7c'],
    ['pending', 'Needs validation', '#f7ce7c'],
    ['open', 'Open / planned', '#b7c9df'],
    ['blocked', 'Blocked', '#e6ac8b'],
    ['closed', 'Closed issues', '#83d8b9']
  ];
  const counts = Object.fromEntries(groups.map(([key]) => [key, snapshot.issues.filter(i => issueStatus(i) === key).length]));
  const accepted = snapshot.baselineAccepted === true && !!snapshot.acceptedRevision && !!snapshot.acceptedManifest && snapshot.gates.length > 0 && snapshot.gates.every(g => g.state === 'verified');
  const gateStart = 356;
  const footer = gateStart + snapshot.gates.length * 38;
  const height = footer + 130;
  const summary = `${snapshot.issues.length} tracked issues: ${counts.active} in progress, ${counts.pending} validation needed, ${counts.open} open, ${counts.blocked} blocked, ${counts.closed} closed.`;
  let svg = `<svg xmlns="http://www.w3.org/2000/svg" width="600" height="${height}" viewBox="0 0 600 ${height}" role="img" aria-labelledby="title desc"><title id="title">Bonds of the Force mission status</title><desc id="desc">${escape(snapshot.summary)} ${escape(summary)} Closed issues do not establish campaign acceptance. Full backlog is available from the README and tracker dashboard.</desc><rect width="600" height="${height}" rx="18" fill="#0b1526"/><path d="M24 25H56M24 25V57M576 25H544M576 25V57" fill="none" stroke="#527d92"/><g font-family="Segoe UI,Arial,sans-serif">`;
  const text = (x,y,value,size=20,color='#b7c9df',weight=400) => {svg += `<text x="${x}" y="${y}" font-size="${size}" fill="${color}" font-weight="${weight}">${escape(value)}</text>`;};
  text(40,49,'BONDS OF THE FORCE',18,'#8be4d2',700);
  text(40,86,'Campaign readiness',30,'#f2f6fc',700);
  text(40,116,accepted ? 'Baseline accepted' : 'Baseline validation ongoing',20,'#f7ce7c',600);
  text(40,146,'Baseline: 3 players / 3 real characters',18);
  groups.forEach(([key,label,color], index) => {
    const x=28+(index%2)*278, y=164+Math.floor(index/2)*51;
    svg += `<g data-state="${key}" data-count="${counts[key]}"><rect x="${x}" y="${y}" width="266" height="43" rx="6" fill="#17283c"/>`;
    text(x+13,y+29,counts[key],27,color,700);
    text(x+62,y+28,label,18,'#e1ebf7');
    svg += '</g>';
  });
  text(320,294,`${snapshot.issues.length} tracked issues`,18,'#b7c9df',600);
  text(28,338,'GAMEPLAY GATES',17,'#8be4d2',700);
  text(303,338,'Curated evidence',17);
  snapshot.gates.forEach((gate,index) => {
    const y=gateStart+index*38;
    const verified=gate.state==='verified', pending=gate.state==='test-pending';
    const color=verified?'#83d8b9':pending?'#f7ce7c':'#9fadc2';
    const label=verified?'VERIFIED':pending?'CHECKING':gate.state==='not-tested'?'UNTESTED':short(gate.state.replaceAll('-',' ').toUpperCase(),12);
    svg += `<g data-gate="${escape(gate.id || String(index))}" data-gate-state="${escape(gate.state)}"><title>${escape(gate.name+': '+gate.detail)}</title><path d="M40 ${y-5}V${y+33}" stroke="#34516a" stroke-width="2"/><circle cx="40" cy="${y+13}" r="5" fill="${color}"/>`;
    text(58,y+20,short(gate.name,30),19,'#e1ebf7');
    text(450,y+20,label,15,color,700);
    svg+='</g>';
  });
  svg+=`<path d="M28 ${footer+8}H572" stroke="#34516a"/>`;
  text(28,footer+37,'Closed issues are not campaign acceptance.',18,'#d2ddeb');
  text(28,footer+64,`2 players / 4 characters: ${accepted?'draft, baseline gate cleared':'draft, baseline gate pending'}`,18,'#f7ce7c');
  text(28,footer+92,`Issues ${date(snapshot.generatedAt)} / Evidence ${date(snapshot.evidenceUpdatedAt)}`,15);
  text(28,footer+115,'Full backlog and evidence: README links / dashboard',15,'#8ca7bd');
  return svg+'</g></svg>\n';
}
