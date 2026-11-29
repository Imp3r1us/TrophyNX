#!/usr/bin/env node
// What can the app read? Runs the Save Lab's identify() over every file of a cache made by fetch_archive.py and writes a report.
//   node tools/triage/classify.js <cache dir> [--out report.md]
// readable = a tree reader (json, gvas, nrbf, byml, gamemaker, xml, lua ...). binary = only the fixed-offset fallback: those games
// need before / after saves. encrypted = repeated 16-byte blocks (ecb) or flat bytes (strong): a game key is needed.
'use strict';
const fs = require('fs'), path = require('path');
const E = require('../savelab/engine.js');
const root = process.argv[2];
if (!root) { console.error('usage: classify.js <cache dir> [--out report.md]'); process.exit(2); }
const outArg = process.argv.indexOf('--out');
const titles = fs.existsSync(path.join(root, 'titles.json')) ? JSON.parse(fs.readFileSync(path.join(root, 'titles.json'), 'utf8')) : {};
const walk = (d, o = []) => { for (const f of fs.readdirSync(d, { withFileTypes: true })) { const p = path.join(d, f.name); f.isDirectory() ? walk(p, o) : o.push(p); } return o; };
const rows = [];
for (const tid of fs.readdirSync(root, { withFileTypes: true }).filter(x => x.isDirectory()).map(x => x.name)) {
  const kinds = {};
  for (const f of walk(path.join(root, tid))) {
    if (/^(edizon_save_metadata\.json|notes\.json)$/i.test(path.basename(f))) continue;   // a save manager's own sidecar file, not game data: counting it makes a binary-only game look "readable"
    const sz = fs.statSync(f).size;
    if (sz < 16 || sz > (20 << 20)) continue;
    let k = 'binary';
    try {
      const r = E.identify(new Uint8Array(fs.readFileSync(f)), path.basename(f));
      k = r.known ? r.reader : (r.cipher ? r.cipher.kind : 'binary');
    } catch (e) { k = 'error'; }
    kinds[k] = (kinds[k] || 0) + 1;
  }
  const readable = Object.keys(kinds).filter(k => !['binary', 'ecb', 'strong', 'error'].includes(k));
  rows.push({ tid, name: ((titles[tid] || [])[0] || '').replace(/\s*\[.*$/, ''), kinds, status: readable.length ? 'readable' : (kinds.ecb || kinds.strong ? 'encrypted' : 'binary') });
}
const order = { readable: 0, encrypted: 1, binary: 2 };
rows.sort((a, b) => order[a.status] - order[b.status] || a.name.localeCompare(b.name));
const sum = rows.reduce((m, r) => (m[r.status] = (m[r.status] || 0) + 1, m), {});
let md = '# Save triage\n\n' + rows.length + ' titles: ' + (sum.readable || 0) + ' readable, ' + (sum.encrypted || 0) + ' encrypted, ' + (sum.binary || 0) + ' binary only.\n\n| Title id | Game | Status | Files |\n|---|---|---|---|\n';
for (const r of rows) md += '| ' + r.tid + ' | ' + r.name + ' | ' + r.status + ' | ' + Object.entries(r.kinds).map(e => e[0] + ':' + e[1]).join(', ') + ' |\n';
if (outArg > 0) { fs.writeFileSync(process.argv[outArg + 1], md); console.log('wrote ' + process.argv[outArg + 1]); }
console.log(md.split('\n').slice(0, 3).join('\n'));
