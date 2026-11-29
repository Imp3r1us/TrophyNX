// Normalized achievement records ("IR"): what a source says about a game's achievements, kept apart from the
// unlock condition TrophyNX would evaluate. One file per original game: data/discovery/games/<platform>-<id>.json.
//
//   { platform: 'steam'|'xbox360', game_id: '367520' | '454107D9', name,
//     switch: { candidates: [{ id, how, confidence, rationale }], resolved: '0100...' | null },
//     achievements: [{ id, title, description, hidden: bool|null, points: int|null, icon: string|null,
//                      localized: { en: { title, description } }, source: { adapter, ref },
//                      condition: { status: 'metadata-only' | 'candidate' | 'validated', rule?, evidence? } }] }
//
// Deterministic: sorted keys and lists, no clock. Merging the same source again changes nothing.
'use strict';
const fs = require('fs'), path = require('path'), crypto = require('crypto');

const PLATFORMS = ['steam', 'xbox360'];
const STATUS = ['metadata-only', 'candidate', 'validated'];
const SURE_MATCH = ['exact', 'normalized', 'main-title', 'manual'];   // manual = data/discovery/ports.json, a person's mapping   // catalogue titles that identify a game (exact-short does not)

const gameKey = (platform, id) => platform + '-' + String(id).toLowerCase();
const str = v => (v === undefined || v === null ? '' : String(v));

function normAchievement(a, source) {
  if (!a || a.id === undefined || a.id === null || str(a.id) === '') throw new Error('achievement without an id');
  const hidden = a.hidden === undefined || a.hidden === null ? null : !!+a.hidden;
  const points = a.points === undefined || a.points === null || !Number.isFinite(+a.points) ? null : Math.round(+a.points);
  return {
    id: str(a.id), title: str(a.title), description: str(a.description), hidden, points, icon: a.icon ? str(a.icon) : null,
    localized: a.localized || {}, source: a.source || source, condition: a.condition || { status: 'metadata-only' },
  };
}

// Ambiguous matches stay candidates: resolved only when exactly one Switch game fits with a reliable title match.
function resolveSwitch(candidates) {
  const sure = candidates.filter(c => SURE_MATCH.includes(c.how));
  return sure.length === 1 && candidates.length === 1 ? sure[0].id : null;
}

function normGame(g) {
  if (!g || !PLATFORMS.includes(g.platform)) throw new Error('unknown platform "' + (g && g.platform) + '"');
  if (!g.game_id || !str(g.game_id)) throw new Error('game without an id');
  const cands = (g.switch && g.switch.candidates || []).map(c => ({ id: str(c.id).toUpperCase(), how: str(c.how), confidence: +(+c.confidence || 0).toFixed(2), rationale: str(c.rationale) }));
  cands.sort((a, b) => a.id < b.id ? -1 : a.id > b.id ? 1 : 0);
  const seen = new Set();
  const achs = [];
  for (const a of g.achievements || []) {
    const n = normAchievement(a, g.source || { adapter: str(g.adapter), ref: '' });
    if (seen.has(n.id)) continue;   // a source listing the same id twice: first wins
    seen.add(n.id); achs.push(n);
  }
  achs.sort((a, b) => (a.id < b.id ? -1 : a.id > b.id ? 1 : 0));
  return { platform: g.platform, game_id: str(g.game_id), name: str(g.name),
    switch: { candidates: cands, resolved: (g.switch && g.switch.resolved) || resolveSwitch(cands) }, achievements: achs };
}

const RANK = { 'metadata-only': 0, candidate: 1, validated: 2 };
const STRENGTH = { none: 0, weak: 1, moderate: 2, strong: 3 };
// Same game seen again: metadata is refreshed from the new source; a condition is never lost or downgraded.
function merge(old, incoming) {
  if (!old) return normGame(incoming);
  const n = normGame(incoming);
  const byId = new Map(old.achievements.map(a => [a.id, a]));
  for (const a of n.achievements) {
    const o = byId.get(a.id);
    if (!o) { byId.set(a.id, a); continue; }
    const keepOld = RANK[o.condition.status] > RANK[a.condition.status] ||
      (RANK[o.condition.status] === RANK[a.condition.status] && (STRENGTH[(o.condition.evidence || {}).strength] || 0) > (STRENGTH[(a.condition.evidence || {}).strength] || 0));
    byId.set(a.id, { ...a, condition: keepOld ? o.condition : a.condition });
  }
  return normGame({ ...n, switch: { candidates: n.switch.candidates.length ? n.switch.candidates : old.switch.candidates, resolved: n.switch.resolved || old.switch.resolved },
    achievements: [...byId.values()] });
}

function sortKeys(v) {
  if (Array.isArray(v)) return v.map(sortKeys);
  if (v && typeof v === 'object') { const o = {}; for (const k of Object.keys(v).sort()) o[k] = sortKeys(v[k]); return o; }
  return v;
}
const stringify = v => JSON.stringify(sortKeys(v), null, 1) + '\n';
const sha256 = buf => crypto.createHash('sha256').update(buf).digest('hex');

// Reads a JSON file; a missing or corrupted one gives `fallback` (and a warning), never an exception.
function readJson(file, fallback, warn) {
  let text;
  try { text = fs.readFileSync(file, 'utf8'); } catch (e) { return fallback; }
  try { return JSON.parse(text); } catch (e) { if (warn) warn(file + ': corrupted JSON, ignored (' + e.message + ')'); return fallback; }
}
// Atomic: a crash leaves the old file, not a half-written one. No write when nothing changed.
function writeIfChanged(file, text) {
  try { if (fs.readFileSync(file, 'utf8') === text) return false; } catch (e) { /* new file */ }
  fs.mkdirSync(path.dirname(file), { recursive: true });
  const tmp = file + '.tmp';
  fs.writeFileSync(tmp, text);
  fs.renameSync(tmp, file);
  return true;
}

module.exports = { PLATFORMS, STATUS, STRENGTH, gameKey, normGame, merge, resolveSwitch, stringify, sha256, readJson, writeIfChanged, sortKeys };
