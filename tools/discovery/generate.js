// IR + evidence -> TrophyNX definitions, in three separate categories:
//   metadata-only   the achievement is known (title, description...) but nothing says how it unlocks: never written as a rule
//   candidate       a rule with graded evidence, not validated: written to drafts/discovery/ only, "_draft": "unverified"
//   validated       a candidate whose exact rule was attested in data/discovery/validations/<key>.json (console test, by a person):
//                   still written to drafts/discovery/ (installing is bulk.js --install's decision, not this tool's)
// Only save-file rules (the app's existing `flag` rule on a path or an offset) are generated: the runtime evaluates those today.
// A memory trigger cannot be derived from a save field: memory addresses come from cheats2memory or a hand-made list.
'use strict';
const fs = require('fs'), path = require('path');
const IR = require('./ir.js');

const ruleOf = f => f.kind === 'tree'
  ? { type: 'flag', path: f.path, target: f.values[f.first] }
  : { type: 'flag', offset: f.offset, size: f.size, target: f.values[f.first] };
const ruleHash = (file, rule, endian) => IR.sha256(Buffer.from(IR.stringify({ file, rule, endian: endian || '' })));

// condition for the IR from a picked field (see analyze.pick)
function conditionFrom(field, snapshotHashes) {
  const rule = ruleOf(field);
  return { status: 'candidate', rule, save_file: field.file, reader: field.reader, endian: field.endian || '', magic: field.magic || '',
    rule_hash: ruleHash(field.file, rule, field.endian),
    evidence: { strength: field.strength, runs: field.runs || 1, reasons: field.reasons, kind: field.cls.kind, values: field.values, snapshots: snapshotHashes } };
}

// Applies attestations. Hash mismatch (the rule changed since it was tested) = back to candidate.
function applyValidations(game, validations) {
  for (const a of game.achievements) {
    const c = a.condition, v = validations && validations.achievements && validations.achievements[a.id];
    if (c.status === 'candidate' && v && v.rule_hash === c.rule_hash && v.method) a.condition = { ...c, status: 'validated', validation: { method: v.method, by: v.by || '', note: v.note || '' } };
    else if (c.status === 'validated' && !(v && v.rule_hash === c.rule_hash)) a.condition = { ...c, status: 'candidate' };
  }
}

// -> { def, skipped:[{id, why}] } or null when the game has no usable candidate / no resolved Switch id.
function buildDefinition(game, opts = {}) {
  const tid = game.switch.resolved;
  if (!tid) return null;
  const withRule = game.achievements.filter(a => a.condition.status !== 'metadata-only' && a.condition.rule);
  if (!withRule.length) return null;
  // one definition = one reader and one set of files: the most common (file, reader, endian) wins, the rest is reported
  const groups = new Map();
  for (const a of withRule) { const k = [a.condition.save_file, a.condition.reader, a.condition.endian, a.condition.magic].join('|'); (groups.get(k) || groups.set(k, []).get(k)).push(a); }
  const main = [...groups.entries()].sort((a, b) => b[1].length - a[1].length || a[0].localeCompare(b[0]))[0][1];
  const skipped = withRule.filter(a => !main.includes(a)).map(a => ({ id: a.id, why: 'reads another file or format than the rest' }));
  const known = new Set(((opts.existing && opts.existing.achievements) || []).map(a => a.id));   // hand-made definition: its ids are never touched
  const keep = main.filter(a => !known.has(a.id));
  for (const a of main) if (known.has(a.id)) skipped.push({ id: a.id, why: 'already in the hand-made definition (romfs/games)' });
  if (!keep.length) return { def: null, skipped };
  const c0 = keep[0].condition;
  const def = { title_id: tid, name: game.name, reader: c0.reader || 'json', save_files: [c0.save_file] };
  if (c0.reader === 'binary_le' && c0.endian === 'big') def.endian = 'big';
  if (c0.magic) def.magic = c0.magic;
  def.achievements = keep.map(a => ({ id: a.id, name: a.title || a.id, desc: a.description, points: a.points || 10, rule: a.condition.rule,
    _discovery: { status: a.condition.status, strength: a.condition.evidence && a.condition.evidence.strength, reasons: a.condition.evidence && a.condition.evidence.reasons,
      rule_hash: a.condition.rule_hash, source: game.platform + ':' + game.game_id } }));
  def._draft = 'unverified';
  def._generated = 'tools/discovery (candidates from save snapshots; test on a console before use)';
  return { def, skipped };
}

function counts(games) {
  const c = { 'metadata-only': 0, candidate: 0, validated: 0 };
  for (const g of games) for (const a of g.achievements) c[a.condition.status]++;
  return c;
}
module.exports = { conditionFrom, applyValidations, buildDefinition, counts, ruleHash };
