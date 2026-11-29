// Snapshot comparison: which fields of a save changed between ordered snapshots, and how well that links to an achievement.
// A field changing is NOT proof that it is the achievement: evidence is graded and never reaches "candidate" by itself.
//
//   run = ordered snapshots (oldest first) of the same save; opts.unlockedAt = index of the first snapshot in which the
//   achievement was unlocked in game (so the field must change exactly between unlockedAt-1 and unlockedAt).
//   strength: none (noise, or changes at the wrong moment) < weak (right moment, 2 snapshots or several changes)
//             < moderate (right moment, >= 3 snapshots, changes once and keeps its value) < strong (>= 2 independent runs agree)
// Nothing is guessed: unknown formats give a diagnostic, never fields.
'use strict';
const E = require('../savelab/engine.js');
const S = require('./saves.js');

const KIND_SCORE = { flag: 3, counter: 2, bits: 2, variable: 0, noise: 0 };
const num = v => (typeof v === 'boolean' ? +v : typeof v === 'number' && Number.isFinite(v) ? v : null);

function persistent(vals, first) { for (let i = first + 1; i < vals.length; i++) if (vals[i] < vals[first]) return false; return true; }

function grade(f, nSnaps, opts) {
  f.reasons = [];
  if (f.cls.kind === 'noise') { f.strength = 'none'; f.reasons.push('changes between snapshots that should be identical (control)'); return f; }
  const changes = f.values.reduce((n, v, i) => n + (i && v !== f.values[i - 1] ? 1 : 0), 0);
  f.linked = opts.unlockedAt !== undefined && f.first === opts.unlockedAt && !f.values.slice(0, opts.unlockedAt).some((v, i) => i && v !== f.values[i - 1]);
  if (opts.unlockedAt === undefined) { f.strength = 'none'; f.reasons.push('no unlock moment given: listed, not linked to an achievement'); return f; }
  if (!f.linked) { f.strength = 'none'; f.reasons.push('first change is at snapshot ' + f.first + ', not at the unlock (snapshot ' + opts.unlockedAt + ')'); return f; }
  if (!['flag', 'counter', 'bits'].includes(f.cls.kind)) { f.strength = 'none'; f.reasons.push('behaves as "' + f.cls.kind + '": not a progression value'); return f; }
  f.persistent = persistent(f.values, f.first);
  f.reasons.push('changes exactly when the achievement unlocked (' + f.values[f.first - 1] + ' -> ' + f.values[f.first] + ')');
  if (!f.persistent) { f.strength = 'weak'; f.reasons.push('but the value goes back down later'); return f; }
  if (nSnaps >= 3 && changes === 1) { f.strength = 'moderate'; f.reasons.push('stays at its new value over ' + (nSnaps - f.first - 1) + ' later snapshot(s) and changed only once'); }
  else { f.strength = 'weak'; f.reasons.push(nSnaps < 3 ? 'only two snapshots: another run is needed to rule out coincidence' : 'changed more than once'); }
  const nums = (opts.achievement && opts.achievement.description || '').match(/\d[\d,]*/g) || [];
  if (f.cls.kind === 'counter' && nums.some(n => +n.replace(/,/g, '') === f.values[f.first] && +n.replace(/,/g, '') > 1)) f.reasons.push('its value at the unlock equals a number of the description');
  return f;
}

// One run -> { files:[{rel, format, note}], fields:[...], skipped:[...] }
function analyzeRun(snaps, opts = {}) {
  const out = { files: [], fields: [], notes: [] };
  if (snaps.length < 2) { out.notes.push('a run needs at least two snapshots'); return out; }
  const rels = [...snaps[0].files.keys()].filter(r => snaps.every(s => s.files.has(r)));
  for (const r of snaps[0].files.keys()) if (!rels.includes(r)) out.notes.push(r + ': not present in every snapshot, skipped');
  const controls = opts.controls || [];
  for (const rel of rels.sort()) {
    const fl = snaps.map(s => s.files.get(rel));
    const recs = fl.map(f => S.recognize(f.data));
    const fmt = recs[0].format;
    const info = { rel, format: fmt, note: recs[0].note || '', reader: recs[0].reader || '', endian: recs[0].endian || '' };
    out.files.push(info);
    if (recs.some(r => r.format !== fmt)) { info.note = 'format differs between snapshots (' + [...new Set(recs.map(r => r.format))].join(', ') + '): not compared'; continue; }
    if (fl.every(f => f.sha256 === fl[0].sha256)) { info.note = 'identical in every snapshot: nothing changed'; continue; }
    if (fmt === 'tree') {
      const flats = recs.map(r => E.flattenByml(r.tree));
      const keys = new Set(); flats.forEach(m => { for (const k of m.keys()) keys.add(k); });
      for (const k of [...keys].sort()) {
        const raw = flats.map(m => m.get(k));
        const vals = raw.map(v => (v === undefined ? 0 : num(v)));
        if (vals.some(v => v === null) || vals.every(v => v === vals[0])) continue;
        const cls = E.classify(vals, controls);
        if (!cls) continue;
        const first = vals.findIndex((v, i) => i && v !== vals[i - 1]);
        out.fields.push(grade({ file: rel, kind: 'tree', path: k, reader: info.reader, values: vals, cls, first }, snaps.length, opts));
      }
    } else if (fmt === 'ea-mc02' || fmt === 'binary') {
      const be = (opts.endian || info.endian || 'little') === 'big';
      info.endian = be ? 'big' : 'little';
      const len = Math.min(...fl.map(f => f.size));
      if (fl.some(f => f.size !== len)) out.notes.push(rel + ': sizes differ (' + fl.map(f => f.size).join(', ') + '): compared over the shortest');
      const dvs = fl.map(f => new DataView(f.data.buffer, f.data.byteOffset, f.data.byteLength));
      for (let w = 0; w + 4 <= len; w += 4) {
        const words = dvs.map(d => d.getUint32(w, !be));
        if (words.every(v => v === words[0])) continue;
        const bytesChanged = [0, 1, 2, 3].filter(b => fl.some(f => f.data[w + b] !== fl[0].data[w + b]));
        // one byte changed: a 1-byte field, unless it is the low byte of a word whose other bytes are all zero (a small 32-bit value)
        const lowByte = be ? 3 : 0, wordLike = bytesChanged.length === 1 && bytesChanged[0] === lowByte && words.every(v => v <= 0xff);
        const units = bytesChanged.length === 1 && !wordLike ? [{ off: w + bytesChanged[0], size: 1, vals: fl.map(f => f.data[w + bytesChanged[0]]) }] : [{ off: w, size: 4, vals: words }];
        for (const u of units) {
          if (u.size === 4 && u.vals.some(v => v > 0x7fffffff)) continue;   // hashes, floats, timestamps: not a progression value
          const cls = E.classify(u.vals, controls);
          if (!cls) continue;
          const first = u.vals.findIndex((v, i) => i && v !== u.vals[i - 1]);
          out.fields.push(grade({ file: rel, kind: 'binary', offset: u.off, size: u.size, endian: be ? 'big' : 'little', reader: info.reader || 'binary_le', magic: recs[0].magic || '', values: u.vals, cls, first }, snaps.length, opts));
        }
      }
    } else info.note = (info.note || fmt) + ' - no fields extracted (diagnostic only)';
  }
  return out;
}

const keyOf = f => f.file + '|' + (f.kind === 'tree' ? f.path : f.offset + ':' + f.size);
const RANK = { none: 0, weak: 1, moderate: 2, strong: 3 };

// Several independent runs of the same milestone: a field that links in two or more of them is "strong".
function analyzeRuns(runs, opts = {}) {
  const results = runs.map(r => analyzeRun(r, opts));
  const by = new Map();
  results.forEach((res, ri) => {
    for (const f of res.fields) {
      if (f.strength === 'none') continue;
      const k = keyOf(f), e = by.get(k) || { ...f, runs: 0, strength: f.strength };
      e.runs++;
      if (RANK[f.strength] > RANK[e.strength]) e.strength = f.strength;
      by.set(k, e);
    }
  });
  const fields = [...by.values()];
  for (const f of fields) if (f.runs >= 2) { f.strength = 'strong'; f.reasons = (f.reasons || []).concat('the same field links in ' + f.runs + ' independent runs'); }
  fields.sort((a, b) => RANK[b.strength] - RANK[a.strength] || (KIND_SCORE[b.cls.kind] || 0) - (KIND_SCORE[a.cls.kind] || 0) || keyOf(a).localeCompare(keyOf(b)));
  const unlinked = results.reduce((n, r) => n + r.fields.filter(f => f.strength === 'none').length, 0);
  return { runs: results, linked: fields, unlinkedFields: unlinked, files: results[0] ? results[0].files : [], notes: results.flatMap(r => r.notes) };
}

// Picks the field for an achievement: the single best-graded one. Several fields with the same top grade = ambiguous: none chosen.
function pick(analysis) {
  const best = analysis.linked.filter(f => f.strength !== 'none');
  if (!best.length) return { field: null, why: analysis.unlinkedFields ? analysis.unlinkedFields + ' field(s) changed, none at the unlock moment' : 'no field changed' };
  const top = best.filter(f => RANK[f.strength] === RANK[best[0].strength] && (KIND_SCORE[f.cls.kind] || 0) === (KIND_SCORE[best[0].cls.kind] || 0));
  if (top.length > 1) return { field: null, ambiguous: top.slice(0, 8), why: top.length + ' fields changed together at the unlock: another run is needed to tell them apart' };
  return { field: best[0] };
}
module.exports = { analyzeRun, analyzeRuns, pick, keyOf };
