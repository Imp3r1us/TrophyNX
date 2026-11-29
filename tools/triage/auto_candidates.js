#!/usr/bin/env node
// Draft achievement CANDIDATES from nothing but how a save changes over time — no achievement list, Steam or
// otherwise, is used or needed. For a game that has no official achievement list anywhere (Deltarune on Steam, for
// example), this is the only automatic way to get a starting point.
//
// It is the Save Lab's own "auto-generate achievements" feature (engine.js: diffByml / autoAchievements, the same
// code the in-browser tool uses on loaded captures), run from the command line on save FILES instead of browser
// captures, with no AI involved: a flag that goes from unset to set becomes a milestone, a counter that only rises
// becomes a few "reach N" milestones, by diffing 2 or more snapshots of the SAME save, ideally at different points
// in the game (a fresh save plus one or more further along; more snapshots -> cleaner results).
//
//   node tools/triage/auto_candidates.js <snapshot> <snapshot>... --title-id <ID> --name "Game" [--out draft.json]
//
// Each <snapshot> is one save file (most games), or a directory holding one snapshot's save files (a game that
// splits its save across several files); snapshots are read in the order given — put the oldest / least-progressed
// one first. Every result is a GUESS: names and descriptions are built from the save's own field names, not real
// achievement text, and targets are read off whatever this save happened to reach. Nothing here writes to
// romfs/games; review, rename and re-check against a second save before using any of it.
'use strict';
const fs = require('fs'), path = require('path');
const E = require('../savelab/engine.js');

const args = process.argv.slice(2);
const opt = (n, d) => { const i = args.indexOf('--' + n); return i >= 0 ? args[i + 1] : d; };
const snapshotArgs = args.filter((a, i) => !a.startsWith('--') && args[i - 1] !== '--title-id' && args[i - 1] !== '--name' && args[i - 1] !== '--out');
if (snapshotArgs.length < 2) {
  console.error('usage: auto_candidates.js <snapshot> <snapshot>... [--title-id ID] [--name "Game"] [--out draft.json]\n' +
                '  (at least 2 snapshots of the SAME save, oldest first; a snapshot is one file or a directory of files)');
  process.exit(2);
}
const titleId = (opt('title-id', '0000000000000000') + '').toUpperCase();
const name = opt('name', titleId);

function readSnapshot(p) {
  const st = fs.statSync(p);
  const files = st.isFile() ? [p] : (function walk(d, o = []) { for (const e of fs.readdirSync(d, { withFileTypes: true })) { const q = path.join(d, e.name); e.isDirectory() ? walk(q, o) : o.push(q); } return o; })(p);
  const parsed = [];
  for (const f of files) {
    let data; try { data = new Uint8Array(fs.readFileSync(f)); } catch (e) { continue; }
    if (data.length < 8 || data.length > (24 << 20)) continue;
    let id; try { id = E.identify(data, path.basename(f)); } catch (e) { continue; }
    if (!id.known || !id.reader || id.reader === 'binary_le') continue;
    let tree; try { const d = E.parseTree(data, id.reader, { guess: false, ...(id.unwrap ? { unwrap: id.unwrap } : {}) }); tree = d && d.tree; } catch (e) { continue; }
    if (tree) parsed.push({ file: path.relative(p, f) || path.basename(f), reader: id.reader, tree });
  }
  if (!parsed.length) return null;
  // one readable file: its tree as-is (paths read naturally). several: merged under each file's own name.
  const tree = parsed.length === 1 ? parsed[0].tree : Object.fromEntries(parsed.map(x => [x.file, x.tree]));
  return { tree, readers: [...new Set(parsed.map(x => x.reader))], files: parsed.map(x => x.file) };
}

const snaps = snapshotArgs.map(p => ({ path: p, snap: readSnapshot(p) }));
const missing = snaps.filter(s => !s.snap);
for (const m of missing) console.error(m.path + ': no readable (tree) save file found in it — skipped');
const usable = snaps.filter(s => s.snap);
if (usable.length < 2) { console.error('fewer than 2 readable snapshots: nothing to compare'); process.exit(1); }

const trees = usable.map(s => s.snap.tree);
const flats = trees.map(t => E.flattenByml(t));
const diff = E.diffByml(flats, {});
let list = E.autoAchievements(trees, diff, {});

// a "reach N" target on a field whose own sampled values are all whole numbers should be a whole number too
// (the Save Lab's own niceBelow() can round a small counter to a fraction, fine on screen, not as a target here).
const byPath = new Map(diff.candidates.map(c => [c.path, c]));
const intFields = new Set([...byPath].filter(([, c]) => c.vals.every(v => typeof v !== 'number' || Number.isInteger(v))).map(([p]) => p));
for (const a of list) {
  if (!(a.rule && a.rule.path && intFields.has(a.rule.path) && !Number.isInteger(a.rule.target))) continue;
  const old = a.rule.target;
  a.rule.target = Math.max(1, Math.round(old));
  const c = byPath.get(a.rule.path), best = c ? c.vals[c.vals.length - 1] : null;
  a.name = a.name.replace(String(old), String(a.rule.target));
  a.desc = 'Reach ' + a.rule.target + (best !== null ? ' (' + a.rule.path + ' ; ' + best + ' in the last capture)' : '');
}
// de-dupe (rounding can collapse two milestones of the same group to the same target)
const seen = new Set();
list = list.filter(a => { const k = (a.rule.path || (a.rule.paths || []).join(',')) + ':' + a.rule.target; if (seen.has(k)) return false; seen.add(k); return true; });

function slugId(s) { return String(s).toLowerCase().replace(/[^a-z0-9]+/g, '_').replace(/^_|_$/g, '').slice(0, 40) || 'ach'; }
const ids = new Set();
const achievements = list.map(a => {
  let id = slugId(a.name), k = 2;
  while (ids.has(id)) id = slugId(a.name) + '_' + k++;
  ids.add(id);
  return { id, name: a.name, desc: a.desc, points: a.points, rule: a.rule, _draft: 'guess', _from: a.group };
});

const readers = [...new Set(usable.flatMap(s => s.snap.readers))];
const def = {
  title_id: titleId, name, reader: readers[0] || '', save_files: [...new Set(usable.flatMap(s => s.snap.files))],
  _generated: 'structural (auto; no achievement list anywhere was used — every name, description and target is a guess from how this save changed; review, rename and re-check against another save before using any of it)',
  achievements,
};
const errs = E.validate(def);

console.log(`${usable.length} usable snapshot(s) (${missing.length ? missing.length + ' skipped; ' : ''}reader: ${readers.join(', ') || '?'}), ${diff.candidates.length} changed field(s), ${achievements.length} candidate(s).`);
if (errs.length) console.log('validation: ' + errs.join('; '));
for (const a of achievements) console.log(`  ${a.name}  ->  ${a.rule.path || '(' + (a.rule.paths || []).length + ' paths)'} >= ${a.rule.target}`);
if (opt('out')) { fs.writeFileSync(opt('out'), JSON.stringify(def, null, 1) + '\n'); console.log('wrote ' + opt('out')); }
