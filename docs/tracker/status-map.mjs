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
    ['open', 'Open / planned', '#8a93a6'],
    ['blocked', 'Blocked', '#e6ac8b'],
    ['closed', 'Closed issues', '#5fd39a']
  ];
  const counts = Object.fromEntries(groups.map(([key]) => [key, snapshot.issues.filter(i => issueStatus(i) === key).length]));
  const accepted = snapshot.baselineAccepted === true && !!snapshot.acceptedRevision && !!snapshot.acceptedManifest && snapshot.gates.length > 0 && snapshot.gates.every(g => g.state === 'verified');
  const gates = snapshot.gates.filter(gate => gate.id !== 'three-player');
  const gateStart = 356;
  const footer = gateStart + gates.length * 38;
  const height = footer + 103;
  const summary = `${snapshot.issues.length} tracked issues: ${counts.active} in progress, ${counts.pending} validation needed, ${counts.open} open, ${counts.blocked} blocked, ${counts.closed} closed.`;
  let svg = `<svg xmlns="http://www.w3.org/2000/svg" width="600" height="${height}" viewBox="0 0 600 ${height}" role="img" aria-labelledby="title desc"><title id="title">Bonds of the Force mission status</title><desc id="desc">${escape(snapshot.summary)} ${escape(summary)} Closed issues do not establish campaign acceptance. Full backlog is available from the README and tracker dashboard.</desc><rect x=".5" y=".5" width="599" height="${height - 1}" rx="16" fill="#0d1016" stroke="#222835"/><path d="M24 25H56M24 25V57M576 25H544M576 25V57" fill="none" stroke="#ff6b2c"/><g font-family="Geist,Segoe UI,system-ui,-apple-system,Helvetica Neue,Arial,sans-serif">`;
  const text = (x,y,value,size=20,color='#8a93a6',weight=400) => {svg += `<text x="${x}" y="${y}" font-size="${size}" fill="${color}" font-weight="${weight}">${escape(value)}</text>`;};
  text(40,49,'BONDS OF THE FORCE',18,'#8fb3ff',700);
  text(40,86,'Shared campaign validation',30,'#e9ecf2',700);
  text(40,116,'Campaign, networking, mods and release',20,'#ff6b2c',600);
  text(40,146,accepted ? 'Campaign baseline accepted' : 'Campaign baseline validation ongoing',18);
  groups.forEach(([key,label,color], index) => {
    const x=28+(index%2)*278, y=164+Math.floor(index/2)*51;
    svg += `<g data-state="${key}" data-count="${counts[key]}"><rect x="${x}" y="${y}" width="266" height="43" rx="6" fill="#181d27"/>`;
    text(x+13,y+29,counts[key],27,color,700);
    text(x+62,y+28,label,18,'#e9ecf2');
    svg += '</g>';
  });
  text(320,294,`${snapshot.issues.length} tracked issues`,18,'#8a93a6',600);
  text(28,338,'GAMEPLAY GATES',17,'#8fb3ff',700);
  text(303,338,'Curated evidence',17);
  gates.forEach((gate,index) => {
    const y=gateStart+index*38;
    const verified=gate.state==='verified', pending=gate.state==='test-pending';
    const color=verified?'#5fd39a':pending?'#f7ce7c':'#8a93a6';
    const label=verified?'VERIFIED':pending?'CHECKING':gate.state==='not-tested'?'UNTESTED':short(gate.state.replaceAll('-',' ').toUpperCase(),12);
    svg += `<g data-gate="${escape(gate.id || String(index))}" data-gate-state="${escape(gate.state)}"><title>${escape(gate.name+': '+gate.detail)}</title><path d="M40 ${y-5}V${y+33}" stroke="#2a3140" stroke-width="2"/><circle cx="40" cy="${y+13}" r="5" fill="${color}"/>`;
    text(58,y+20,short(gate.name,30),19,'#e9ecf2');
    text(450,y+20,label,15,color,700);
    svg+='</g>';
  });
  svg+=`<path d="M28 ${footer+8}H572" stroke="#2a3140"/>`;
  text(28,footer+37,'Closed issues are not campaign acceptance.',18,'#c9cfdb');
  text(28,footer+65,`Issues ${date(snapshot.generatedAt)} / Evidence ${date(snapshot.evidenceUpdatedAt)}`,15);
  text(28,footer+88,'Full backlog and evidence: README links / dashboard',15,'#8a93a6');
  return svg+'</g></svg>\n';
}

// Stonefletcher brand stacks. README images cannot load web fonts, so each falls back to system fonts.
const mono = 'Geist Mono,ui-monospace,SFMono-Regular,Consolas,Menlo,monospace';
const serif = 'Instrument Serif,Georgia,Times New Roman,serif';
const modeStates = {
  verified: { label: 'VERIFIED', color: '#5fd39a' },
  'test-pending': { label: 'CHECKING', color: '#f7ce7c' },
  'not-tested': { label: 'UNTESTED', color: '#8a93a6' }
};

function renderModeCard({ title, menu, description, gates, evidenceUpdatedAt }) {
  const width = 600;
  const rowHeight = 54;
  const firstRow = 150;
  const footer = firstRow + gates.length * rowHeight;
  const height = footer + 48;
  const rows = gates.map((gate, index) => {
    const { label, color } = modeStates[gate.state] ?? modeStates['not-tested'];
    const y = firstRow + index * rowHeight;
    return `<g><title>${escape(gate.detail)}</title><rect x="24" y="${y}" width="552" height="44" rx="6" fill="#181d27"/><circle cx="40" cy="${y + 22}" r="4" fill="${color}"/><text x="54" y="${y + 28}" font-size="16" fill="#e9ecf2">${escape(gate.name)}</text><text x="562" y="${y + 27}" text-anchor="end" font-size="13" font-weight="700" fill="${color}">${label}</text></g>`;
  }).join('');
  // Brand heading: the part after the comma is set in the serif accent.
  const [lead, ...rest] = title.split(', ');
  const heading = rest.length
    ? `${escape(lead)}, <tspan font-family="${serif}" font-style="italic" font-weight="400" font-size="30" letter-spacing="0" fill="#ff6b2c">${escape(rest.join(', '))}</tspan>`
    : escape(title);
  const accessibleSummary = gates.map(gate => `${gate.name}: ${modeStates[gate.state]?.label ?? 'UNTESTED'}. ${gate.detail}`).join(' ');
  return `<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}" viewBox="0 0 ${width} ${height}" role="img" aria-labelledby="title desc"><title id="title">${escape(title)}</title><desc id="desc">${escape(description)} ${escape(accessibleSummary)}</desc><rect x=".5" y=".5" width="${width - 1}" height="${height - 1}" rx="16" fill="#0d1016" stroke="#222835"/><g font-family="Geist,Segoe UI,system-ui,-apple-system,Helvetica Neue,Arial,sans-serif"><text x="28" y="40" font-family="${mono}" font-size="12" font-weight="500" letter-spacing="2.4" fill="#8fb3ff">${escape(menu)}</text><text x="28" y="78" font-size="25" font-weight="600" letter-spacing="-.5" fill="#e9ecf2">${heading}</text><text x="28" y="107" font-size="17" fill="#8a93a6">${escape(description)}</text><text x="28" y="137" font-family="${mono}" font-size="11" font-weight="500" letter-spacing="2" fill="#8fb3ff">PLAYTEST MILESTONES</text>${rows}<path d="M24 ${footer + 4}H576" stroke="#2a3140"/><text x="28" y="${footer + 30}" font-size="14" fill="#8a93a6">Evidence reviewed ${date(evidenceUpdatedAt)}</text><text x="572" y="${footer + 30}" text-anchor="end" font-size="14" fill="#ff6b2c">Open full roadmap &#8594;</text></g></svg>\n`;
}

export function renderModeCards(snapshot) {
  return {
    'coop-two-player.svg': renderModeCard({
      title: 'Two players, four characters',
      menu: 'HOST CO-OP',
      description: 'Each player controls a main character and one companion.',
      gates: snapshot.pairedGates ?? [],
      evidenceUpdatedAt: snapshot.evidenceUpdatedAt
    }),
    'coop-three-player.svg': renderModeCard({
      title: 'Three players, three characters',
      menu: 'HOST THREE-PLAYER',
      description: 'The host plays the protagonist. Two guests play companions.',
      gates: [...snapshot.gates.filter(gate => gate.id === 'three-player'), ...(snapshot.threePlayerGates ?? [])],
      evidenceUpdatedAt: snapshot.evidenceUpdatedAt
    })
  };
}
