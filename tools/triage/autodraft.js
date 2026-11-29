#!/usr/bin/env node
// Draft an achievement list from ONE save and the game's Steam achievement list, by matching names: the words of each Steam
// achievement (internal name, title) against the words of the save's own keys, flags and list entries.
//   node tools/triage/autodraft.js <save dir or file> --steam <appid | file.txt> [--title-id <TITLEID>] [--name "Game"] [--out draft.json] [--min 0.6]
// A candidate is NOT a verified rule: it is where the save probably records the achievement. Each one carries the matched path, the
// value in the sample save and a score, and the draft goes to drafts/ (never to romfs/games). A human (or the Save Lab) confirms it.
// --steam file.txt: lines "internal_name | title | description" (what tools/triage/steam_list.js writes).
'use strict';
const fs = require('fs'), path = require('path');
const E = require('../savelab/engine.js');

const args = process.argv.slice(2);
const opt = (n, d) => { const i = args.indexOf('--' + n); return i >= 0 ? args[i + 1] : d; };
const target = args.find(a => !a.startsWith('--') && args[args.indexOf(a) - 1] !== '--steam' && !['--title-id', '--name', '--out', '--min'].includes(args[args.indexOf(a) - 1]));
if (!target || !opt('steam')) { console.error('usage: autodraft.js <save dir|file> --steam <appid|file.txt> [--title-id ID] [--name N] [--out file] [--min 0.6]'); process.exit(2); }
const MIN = parseFloat(opt('min', '0.6'));

const STOP = new Set(['the', 'a', 'an', 'of', 'to', 'in', 'on', 'and', 'or', 'with', 'for', 'is', 'at', 'as', 'by', 'all', 'complete', 'completed', 'get', 'unlock', 'unlocked', 'achievement', 'times', 'time', 'your', 'you']);
const words = (s) => String(s).replace(/([a-z])([A-Z])/g, '$1 $2').toLowerCase().split(/[^a-z0-9]+/).filter(w => w && !STOP.has(w)).map(w => w.length > 3 && w.endsWith('s') ? w.slice(0, -1) : w);

// ---- the save: every named scalar becomes a leaf { path, label words, value }
function leaves(tree) {
  const out = [];
  const walk = (n, p, depth) => {
    if (out.length > 60000 || depth > 8) return;
    if (Array.isArray(n)) {
      if (n.length && n.every(x => typeof x === 'string')) {   // a list of names: each is "present"
        for (const s of new Set(n)) if (s.length < 80) out.push({ path: p + '[=' + s + ']', label: s, value: 1, kind: 'member' });
        return;
      }
      n.slice(0, 40).forEach((c, i) => walk(c, p + '[' + i + ']', depth + 1));
      return;
    }
    if (n && typeof n === 'object') {
      for (const k of Object.keys(n)) {
        const v = n[k];
        const q = p ? p + '/' + k : k;
        if (typeof v === 'number' || typeof v === 'boolean') out.push({ path: q, label: k, value: +v, kind: typeof v === 'boolean' ? 'bool' : 'number' });
        else if (typeof v === 'string' && v.length > 1 && v.length < (4 << 20) && (v[0] === '{' || v[0] === '[')) { let j = null; try { j = JSON.parse(v); } catch (e) { } if (j) walk(j, q, depth + 1); }   // JSON text inside a value (CrossCode): paths go through it
        else walk(v, q, depth + 1);
      }
    }
  };
  walk(tree, '', 0);
  return out.map(l => Object.assign(l, { w: new Set(words(l.label)) })).filter(l => l.w.size);
}

// ---- inputs
function readFiles(t) {
  const st = fs.statSync(t);
  if (st.isFile()) return [{ path: path.basename(t), data: new Uint8Array(fs.readFileSync(t)) }];
  const files = [];
  (function walk(d) { for (const f of fs.readdirSync(d, { withFileTypes: true })) { const p = path.join(d, f.name); if (f.isDirectory()) walk(p); else if (fs.statSync(p).size < (24 << 20)) files.push({ path: path.relative(t, p).split(path.sep).join('/'), data: new Uint8Array(fs.readFileSync(p)) }); } })(t);
  return files;
}
async function steamList(s) {
  if (fs.existsSync(s)) return fs.readFileSync(s, 'utf8').split('\n').map(l => l.split(' | ')).filter(a => a.length >= 2).map(a => ({ id: a[0], name: a[1], desc: a[2] || '' }));
  const r = await fetch('https://api.steampowered.com/IPlayerService/GetGameAchievements/v1/?appid=' + s + '&language=english');
  const j = await r.json();
  return ((j.response || {}).achievements || []).map(a => ({ id: a.internal_name, name: a.localized_name, desc: a.localized_desc || '' }));
}

(async () => {
  const ach = await steamList(opt('steam'));
  const files = readFiles(target);
  const trees = [];
  for (const f of files) {
    let id; try { id = E.identify(f.data, path.basename(f.path)); } catch (e) { continue; }
    if (!id.reader || id.reader === 'binary_le' || !id.known) continue;
    try {
      const p = E.parseTree(f.data, id.reader, { guess: false, ...(id.unwrap ? { unwrap: id.unwrap } : {}) });
      if (p && p.tree) trees.push({ file: f.path, reader: id.reader, leaves: leaves(p.tree) });
    } catch (e) { /* unreadable: skipped */ }
  }
  if (!trees.length) { console.error('no structured save found (only binary / encrypted files): nothing to match'); process.exit(1); }
  const cand = [];
  for (const a of ach) {
    // two word sets: the internal id and the title; the better match counts. Tie: the shorter label (less unrelated words).
    const sets = [new Set(words(a.id)), new Set(words(a.name))].filter(x => x.size);
    let best = null;
    for (const aw of sets) for (const t of trees) for (const l of t.leaves) {
      let hit = 0; for (const w of aw) if (l.w.has(w)) hit++;
      if (!hit || (aw.size === 1 && l.w.size > 2)) continue;
      if (l.kind === 'number' && !/\d/.test(a.desc)) continue;   // a counter only matches an achievement that names a number   // one word alone only matches a short label
      if (aw.size > 1 && hit < 2) continue;
      const score = hit / aw.size - 0.02 * (l.w.size - hit);
      if (!best || score > best.score) best = { score, t, l };
    }
    if (best && best.score >= MIN) cand.push({ a, ...best });
  }
  const readers = [...new Set(trees.map(t => t.reader))];
  const name = opt('name', 'Unknown game'), tid = opt('title-id', '0000000000000000');
  const rules = cand.map(c => {
    const num = (c.a.desc.match(/\b(\d[\d,]*)\b/) || [])[1];
    const tgt = c.l.kind === 'number' ? (num ? +num.replace(/,/g, '') : 1) : 1;
    const rule = c.l.kind === 'member' ? { type: 'count', path: c.l.path, target: 1, show_progress: false } : { type: 'flag', path: c.l.path, target: tgt };
    return { id: c.a.id.toLowerCase().replace(/[^a-z0-9]+/g, '_'), name: c.a.name, desc: c.a.desc, points: 10, rule, steam: c.a.name,
             _unverified: { file: c.t.file, score: +c.score.toFixed(2), sample_value: c.l.value } };
  });
  const draft = { title_id: tid, name, reader: readers[0], save_files: [...new Set(cand.map(c => c.t.file))].slice(0, 6),
                  _note: 'AUTO-DRAFT by tools/triage/autodraft.js: names matched to the sample save, not verified. Check each rule, then remove the _unverified fields.', achievements: rules };
  console.log(`${ach.length} Steam achievements, ${trees.length} readable save file(s) (${readers.join(', ')}), ${rules.length} candidate rule(s) at score >= ${MIN}; ${ach.length - rules.length} left for a human.`);
  for (const r of rules.slice(0, 200)) console.log(`  ${r._unverified.score.toFixed(2)}  ${r.name.padEnd(30).slice(0, 30)} -> ${r.rule.path}  (sample ${r._unverified.sample_value})`);
  if (opt('out')) { fs.writeFileSync(opt('out'), JSON.stringify(draft, null, 1) + '\n'); console.log('wrote ' + opt('out')); }
})();
