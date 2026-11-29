#!/usr/bin/env node
// Cross-platform achievement discovery: metadata from the original game (Steam, Xbox 360 XDBF), read-only save analysis,
// evidence-graded candidate rules for the Switch port. Reads TrophyNX's own data; never touches game files, saves or romfs/.
//
//   node tools/discovery/discover.js [--steam] [--steam-appid N]... [--xdbf FILE=TITLEID]...
//        [--xex FILE]... [--scan-dir DIR]... [--game KEY --run A;B;C [--run ...] --achievement ID --unlocked-at N [--endian big|little] [--control N]...]
//        [--max N] [--refresh] [--dry-run] [--json]
//   (a run lists its snapshots separated by the platform path delimiter: ';' on Windows, ':' elsewhere)
//
// Outputs  data/discovery/games/<platform>-<id>.json   normalized records (metadata + condition status)
//          data/discovery/state.json                    source hashes: unchanged sources are not read again (--refresh forces)
//          drafts/discovery/<TITLEID>.json              candidate / validated definitions (never installed)
//          drafts/discovery/report.md                   counts, unresolved matches, diagnostics (deterministic: no dates)
// Inputs   data/pc2switch/steam/*.json + catalog.json (catalog.js), data/discovery/ports.json (manual port mapping),
//          data/discovery/validations/<key>.json (attestations)
'use strict';
const fs = require('fs'), path = require('path');
const IR = require('./ir.js'), SteamA = require('./adapters/steam.js'), Xdbf = require('./adapters/xdbf.js'), Xex = require('./adapters/xex.js');
const Saves = require('./saves.js'), An = require('./analyze.js'), Gen = require('./generate.js');

const rootDir = () => process.env.DISCOVERY_ROOT ? path.resolve(process.env.DISCOVERY_ROOT) : process.env.PC2SWITCH_ROOT ? path.resolve(process.env.PC2SWITCH_ROOT) : path.resolve(__dirname, '..', '..');
const REPEAT = ['steam-appid', 'xdbf', 'xex', 'scan-dir', 'run', 'control'];
const VALUE = ['game', 'achievement', 'unlocked-at', 'endian', 'max'].concat(REPEAT);
const BOOL = ['steam', 'refresh', 'dry-run', 'json', 'help'];

function parseArgs(argv) {
  const o = {};
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (!a.startsWith('--')) throw new Error('unexpected argument "' + a + '"');
    const k = a.slice(2);
    if (BOOL.includes(k)) o[k] = true;
    else if (VALUE.includes(k)) {
      if (i + 1 >= argv.length) throw new Error('--' + k + ' needs a value');
      const v = argv[++i];
      if (REPEAT.includes(k)) (o[k] = o[k] || []).push(v); else o[k] = v;
    } else throw new Error('unknown option "' + a + '"');
  }
  for (const k of ['unlocked-at', 'max']) if (o[k] !== undefined && !/^\d+$/.test(o[k])) throw new Error('--' + k + ' must be a whole number');
  if (o.endian && !['big', 'little'].includes(o.endian)) throw new Error('--endian is big or little');
  if (o.run && !(o.game && o.achievement && o['unlocked-at'] !== undefined)) throw new Error('--run needs --game, --achievement and --unlocked-at');
  for (const c of o.control || []) if (!/^\d+$/.test(c)) throw new Error('--control must be a snapshot index');
  return o;
}

function main(argv, out = console.log) {
  const o = parseArgs(argv);
  const ROOT = rootDir();
  const logs = [];
  const log = (event, data) => { logs.push({ event, ...data }); out(o.json ? JSON.stringify({ event, ...data }) : '[discovery] ' + event + (data && data.msg ? ': ' + data.msg : '')); };
  const warn = m => log('warning', { msg: m });
  const D = (...p) => path.join(ROOT, ...p);
  const write = (file, text) => { if (o['dry-run']) { log('dry-run', { msg: 'would write ' + path.relative(ROOT, file) }); return false; } return IR.writeIfChanged(file, text); };
  const MAX = o.max !== undefined ? +o.max : 200;
  const refresh = !!o.refresh;

  const state = IR.readJson(D('data', 'discovery', 'state.json'), { sources: {} }, warn);
  if (!state.sources || typeof state.sources !== 'object') state.sources = {};
  const catalog = IR.readJson(D('data', 'pc2switch', 'catalog.json'), { games: [] }, warn);
  const ports = IR.readJson(D('data', 'discovery', 'ports.json'), {}, warn);
  const gameFile = key => D('data', 'discovery', 'games', key + '.json');
  const loadGame = key => IR.readJson(gameFile(key), null, warn);
  const saveGame = g => { const k = IR.gameKey(g.platform, g.game_id); if (write(gameFile(k), IR.stringify(g))) log('record', { msg: k + ' (' + g.achievements.length + ' achievements)', key: k }); return g; };
  const touched = new Set();
  const stats = { sources: 0, skipped: 0, failed: 0 };

  // ---- 1. metadata
  const addGame = (g, srcRef, srcHash) => {
    const k = IR.gameKey(g.platform, g.game_id);
    saveGame(IR.merge(loadGame(k), g)); touched.add(k);
    state.sources[srcRef] = srcHash; stats.sources++;
  };
  const steamFiles = [];
  if (o.steam) { try { for (const f of fs.readdirSync(D('data', 'pc2switch', 'steam')).sort()) if (/^\d+\.json$/.test(f)) steamFiles.push(D('data', 'pc2switch', 'steam', f)); } catch (e) { warn('no data/pc2switch/steam folder: run tools/pc2switch/catalog.js first'); } }
  for (const id of o['steam-appid'] || []) {
    if (!/^\d+$/.test(id)) { warn('--steam-appid ' + id + ': not a number'); stats.failed++; continue; }
    const f = D('data', 'pc2switch', 'steam', id + '.json');
    if (fs.existsSync(f)) { if (!steamFiles.includes(f)) steamFiles.push(f); } else { warn('Steam list ' + id + ' is not cached (run tools/pc2switch/catalog.js): skipped'); stats.failed++; }
  }
  let done = 0;
  for (const f of steamFiles) {
    if (done >= MAX) { log('bounded', { msg: 'stopped after --max ' + MAX + ' Steam lists; run again to continue (unchanged ones are skipped)' }); break; }
    const ref = 'data/pc2switch/steam/' + path.basename(f);
    let buf; try { buf = fs.readFileSync(f); } catch (e) { warn(ref + ': ' + e.code); stats.failed++; continue; }
    const hash = IR.sha256(buf);
    if (!refresh && state.sources[ref] === hash) { stats.skipped++; continue; }
    const g = SteamA.fromFile(f, { catalog, warn });
    if (!g) { stats.failed++; continue; }
    addGame(g, ref, hash); done++;
  }
  for (const spec of o.xdbf || []) {
    const eq = spec.lastIndexOf('=');
    const file = eq > 0 ? spec.slice(0, eq) : spec, titleId = eq > 0 ? spec.slice(eq + 1) : (path.basename(spec).match(/^([0-9A-Fa-f]{8})/) || [])[1];
    // a folder written by an extractor (XeXtractor: Bins/, Strings/) or one XDBF file
    let buf, parts = null;
    try {
      if (fs.statSync(file).isDirectory()) { parts = Xdbf.readFolder(file); buf = Buffer.concat([parts.xach, parts.xstc || Buffer.alloc(0), ...Object.keys(parts.strings).sort().map(k => parts.strings[k])]); }
      else buf = fs.readFileSync(file);
    } catch (e) { warn(file + ': ' + (e.code ? 'cannot read (' + e.code + ')' : e.message)); stats.failed++; continue; }
    const ref = 'xdbf:' + path.basename(file), hash = IR.sha256(buf);
    if (!refresh && state.sources[ref] === hash) { stats.skipped++; continue; }
    const port = titleId && ports['xbox360-' + titleId.toUpperCase()];
    const cands = port && port.switch ? [{ id: port.switch, how: 'manual', confidence: 1, rationale: 'data/discovery/ports.json: ' + (port.port && port.port.repo || 'manual mapping') }] : [];
    try { addGame(Xdbf.fromXdbf(buf, { titleId, name: port && port.name || '', ref, switchCandidates: cands, parts }), ref, hash); }
    catch (e) { warn(file + ': ' + e.message); stats.failed++; }
  }

  // an Xbox 360 executable: identified and its resource table read always; the title data is extracted only from an image readable as it is
  for (const file of o.xex || []) {
    let buf; try { buf = fs.readFileSync(file); } catch (e) { warn(file + ': cannot read (' + e.code + ')'); stats.failed++; continue; }
    const ref = 'xex:' + path.basename(file), hash = IR.sha256(buf);
    if (!refresh && state.sources[ref] === hash) { stats.skipped++; continue; }
    const r = Xex.extract(buf);
    if (r.info) log('xex', { msg: path.basename(file) + ': XEX2, title ' + (r.titleId || '?') + ', encryption ' + r.info.encryption + ', compression ' + r.info.compression + ', ' + r.info.resources.length + ' resource(s)' });
    if (r.status !== 'ok') {
      warn(path.basename(file) + ': step "' + r.step + '" unavailable: ' + r.diagnostic + (r.status === 'encrypted' || r.status === 'compressed' ? ' Extract the title data with a tool you trust (Xenia Manager, XeXtractor...) and read it with --xdbf FOLDER=' + (r.titleId || 'TITLEID') + '.' : ''));
      stats.failed++; continue;
    }
    const port = ports['xbox360-' + r.titleId];
    const cands = port && port.switch ? [{ id: port.switch, how: 'manual', confidence: 1, rationale: 'data/discovery/ports.json: ' + (port.port && port.port.repo || 'manual mapping') }] : [];
    try { addGame(Xdbf.fromXdbf(r.xdbf, { titleId: r.titleId, name: port && port.name || '', ref, switchCandidates: cands }), ref, hash); }
    catch (e) { warn(file + ': ' + e.message); stats.failed++; }
  }

  // ---- 2. scan explicit directories (listing + recognition, read-only)
  const scans = [];
  for (const dir of o['scan-dir'] || []) {
    const snap = Saves.readSnapshot(dir);
    snap.notes.forEach(warn);
    scans.push({ dir: path.basename(dir), files: [...snap.files.values()].map(f => { const r = Saves.recognize(f.data); return { rel: f.rel, size: f.size, sha256: f.sha256, format: r.format, reader: r.reader || '', note: r.note || '' }; }) });
    log('scan', { msg: path.basename(dir) + ': ' + snap.files.size + ' file(s) read' });
  }

  // ---- 3. snapshot analysis -> candidate condition
  const analyses = [];
  if (o.run) {
    const key = o.game;
    const game = loadGame(key);
    if (!game) throw new Error('no record "' + key + '": run the metadata step for it first');
    const ach = game.achievements.find(a => a.id === o.achievement);
    if (!ach) throw new Error(key + ' has no achievement "' + o.achievement + '"');
    const runs = o.run.map(spec => spec.split(path.delimiter).filter(Boolean).map(p => { const s = Saves.readSnapshot(p); s.notes.forEach(warn); return s; }));
    const res = An.analyzeRuns(runs, { unlockedAt: +o['unlocked-at'], endian: o.endian, controls: (o.control || []).map(Number), achievement: ach });
    res.notes.forEach(warn);
    const pk = An.pick(res);
    analyses.push({ key, achievement: ach.id, files: res.files, pick: pk });
    if (pk.field) {
      ach.condition = Gen.conditionFrom(pk.field, runs.map(r => r.map(s => [...s.files.values()].map(f => f.sha256.slice(0, 16)).sort()[0] || '')));
      log('candidate', { msg: key + ' ' + ach.id + ': ' + pk.field.strength + ' evidence (' + pk.field.reasons.join('; ') + ')' });
      saveGame(IR.merge(loadGame(key), game));   // never lowers a stronger condition already recorded
      touched.add(key);
    } else log('no-candidate', { msg: key + ' ' + ach.id + ': ' + pk.why });
  }

  // ---- 4. definitions + report (from every record on disk: reruns give the same files)
  const keys = (() => { try { return fs.readdirSync(D('data', 'discovery', 'games')).filter(f => f.endsWith('.json')).map(f => f.slice(0, -5)).sort(); } catch (e) { return []; } })();
  const games = keys.map(k => loadGame(k)).filter(Boolean);
  const unresolved = [], noTid = [], defs = [], skipped = [];
  for (const g of games) {
    const k = IR.gameKey(g.platform, g.game_id);
    applyAndKeep(g, k);
    if (!g.switch.resolved && g.switch.candidates.length > 1) unresolved.push(g);
    const hasCond = g.achievements.some(a => a.condition.status !== 'metadata-only');
    if (hasCond && !g.switch.resolved) { noTid.push(g); continue; }
    let existing = null;
    if (g.switch.resolved) existing = IR.readJson(D('romfs', 'games', g.switch.resolved + '.json'), null, warn);
    const b = Gen.buildDefinition(g, { existing });
    if (!b) continue;
    b.skipped.forEach(s => skipped.push({ key: k, ...s }));
    if (!b.def) continue;
    const file = D('drafts', 'discovery', b.def.title_id + '.json');
    const prev = IR.readJson(file, null, warn);
    if (prev && !prev._discovery_file) { warn(path.relative(ROOT, file) + ' exists and was not written by this tool: left alone'); continue; }
    b.def._discovery_file = true;
    write(file, IR.stringify(b.def)); defs.push(b.def.title_id);
  }
  function applyAndKeep(g, k) {
    const v = IR.readJson(D('data', 'discovery', 'validations', k + '.json'), null, warn);
    Gen.applyValidations(g, v);
  }
  const c = Gen.counts(games);
  const md = ['# Discovery report', '', 'Generated by `tools/discovery/discover.js` (no dates: reruns give the same file).', '',
    '## Conditions', '', '| status | achievements |', '|---|---|', `| metadata-only | ${c['metadata-only']} |`, `| candidate | ${c.candidate} |`, `| validated | ${c.validated} |`, '',
    `${games.length} game record(s): ` + (games.map(g => IR.gameKey(g.platform, g.game_id)).join(', ') || 'none'), ''];
  md.push('## Unresolved Switch matches', '');
  const amb = games.filter(g => !g.switch.resolved);
  if (!amb.length) md.push('None.'); else for (const g of amb) md.push(`- \`${IR.gameKey(g.platform, g.game_id)}\` ${g.name}: ` + (g.switch.candidates.length ? g.switch.candidates.map(x => `${x.id} (${x.how})`).join(', ') + ' - not assigned' : 'no Switch candidate (add one in data/discovery/ports.json)'));
  md.push('', '## Candidates waiting for a Switch title id', '');
  if (!noTid.length) md.push('None.'); else for (const g of noTid) md.push(`- \`${IR.gameKey(g.platform, g.game_id)}\` ${g.name}`);
  md.push('', '## Skipped on purpose', '');
  if (!skipped.length) md.push('None.'); else for (const s of skipped) md.push(`- \`${s.key}\` ${s.id}: ${s.why}`);
  md.push('', '## Analyses of this run', '');
  if (!analyses.length) md.push('None.');
  for (const a of analyses) {
    md.push(`- \`${a.key}\` ${a.achievement}: ` + (a.pick.field ? `candidate, ${a.pick.field.strength} evidence` : a.pick.why));
    for (const f of a.files) md.push(`  - file \`${f.rel}\`: ${f.format}${f.note ? ' - ' + f.note : ''}`);
  }
  md.push('', '## Scanned folders', '');
  if (!scans.length) md.push('None.');
  for (const s of scans) { md.push(`- \`${s.dir}\``); for (const f of s.files) md.push(`  - \`${f.rel}\` ${f.size} B ${f.format}${f.note ? ' (' + f.note + ')' : ''} sha256 ${f.sha256.slice(0, 12)}`); }
  write(D('drafts', 'discovery', 'report.md'), md.join('\n') + '\n');
  if (!o['dry-run']) IR.writeIfChanged(D('data', 'discovery', 'state.json'), IR.stringify({ sources: state.sources }));
  log('summary', { msg: `${c['metadata-only']} metadata-only, ${c.candidate} candidate, ${c.validated} validated; ${stats.sources} source(s) read, ${stats.skipped} unchanged, ${stats.failed} failed`, counts: c, ...stats, definitions: defs.length });
  return { counts: c, stats, logs, analyses, defs };
}

if (require.main === module) {
  try { main(process.argv.slice(2)); } catch (e) { console.error('discover: ' + e.message); process.exit(e.message.startsWith('unknown option') || e.message.includes('needs') ? 2 : 1); }
}
module.exports = { main, parseArgs };
