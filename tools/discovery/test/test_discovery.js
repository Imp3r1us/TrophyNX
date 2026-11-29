// node tools/discovery/test/test_discovery.js - offline; every sample is SYNTHETIC (built here), except the Hollow Knight Steam
// list of tools/pc2switch/test/fixtures (a real Steam schema). Nothing here proves a console unlock: see the README, "Validation".
const fs = require('fs'), os = require('os'), path = require('path');
const IR = require('../ir.js'), SteamA = require('../adapters/steam.js'), Xdbf = require('../adapters/xdbf.js');
const Saves = require('../saves.js'), An = require('../analyze.js'), Gen = require('../generate.js'), Disc = require('../discover.js');
const E = require('../../savelab/engine.js'), Xex = require('../adapters/xex.js');
let fails = 0;
const ok = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
const throws = (f, re) => { try { f(); return false; } catch (e) { return e instanceof Error && (!re || re.test(e.message)); } };
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'discovery test '));   // a space on purpose
const FX = path.join(__dirname, '..', '..', 'pc2switch', 'test', 'fixtures');

// ---- XDBF writer (spec: Free60 / Xenia), to build samples
function buildXdbf(achs, { cap = 8, free = 1, langs = { 1: {} } } = {}) {
  const strTables = Object.keys(langs).map(l => {
    const parts = [];
    for (const [id, text] of Object.entries(langs[l])) { const b = Buffer.from(text, 'utf8'); const h = Buffer.alloc(4); h.writeUInt16BE(+id, 0); h.writeUInt16BE(b.length, 2); parts.push(h, b); }
    const head = Buffer.alloc(14); head.writeUInt32BE(0x58535452, 0); head.writeUInt32BE(1, 4); head.writeUInt32BE(0, 8); head.writeUInt16BE(parts.length / 2, 12);
    return { id: +l, data: Buffer.concat([head, ...parts]) };
  });
  const xach = Buffer.alloc(14 + achs.length * 0x24);
  xach.writeUInt32BE(0x58414348, 0); xach.writeUInt32BE(1, 4); xach.writeUInt16BE(achs.length, 12);
  achs.forEach((a, i) => { const o = 14 + i * 0x24; xach.writeUInt16BE(a.id, o); xach.writeUInt16BE(a.label, o + 2); xach.writeUInt16BE(a.desc, o + 4); xach.writeUInt16BE(a.locked, o + 6); xach.writeUInt32BE(a.image, o + 8); xach.writeUInt16BE(a.gs, o + 12); xach.writeUInt32BE(a.flags || 0, o + 16); });
  const xstc = Buffer.alloc(16); xstc.writeUInt32BE(0x58535443, 0); xstc.writeUInt32BE(1, 4); xstc.writeUInt32BE(4, 8); xstc.writeUInt32BE(1, 12);
  const blocks = [{ section: 1, id: 0x58414348, data: xach }, { section: 1, id: 0x58535443, data: xstc }, ...strTables.map(t => ({ section: 3, id: t.id, data: t.data }))];
  let off = 0;
  const table = Buffer.alloc(cap * 18 + free * 8);
  blocks.forEach((b, i) => { const o = i * 18; table.writeUInt16BE(b.section, o); table.writeBigUInt64BE(BigInt(b.id), o + 2); table.writeUInt32BE(off, o + 10); table.writeUInt32BE(b.data.length, o + 14); off += b.data.length; });
  const head = Buffer.alloc(24); head.write('XDBF', 0, 'latin1'); head.writeUInt32BE(0x10000, 4); head.writeUInt32BE(cap, 8); head.writeUInt32BE(blocks.length, 12); head.writeUInt32BE(free, 16); head.writeUInt32BE(0, 20);
  return Buffer.concat([head, table, ...blocks.map(b => b.data)]);
}
const ACHS = [{ id: 1, label: 1, desc: 2, locked: 3, image: 10, gs: 25 }, { id: 2, label: 4, desc: 5, locked: 3, image: 11, gs: 50, flags: 0x20 }];
const LANGS = { 1: { 1: 'First Win', 2: 'Win a race', 3: 'Keep playing', 4: 'Blacklist 15', 5: 'Defeat Razor' }, 3: { 1: 'Erster Sieg', 2: 'Gewinne ein Rennen' } };
const xbuf = buildXdbf(ACHS, { langs: LANGS });
// the same blocks as separate files (what XeXtractor writes: Bins/58414348.XACH, Strings/<locale>.xstr)
function writeParts(dir, achs, langs, names) {
  const x = Buffer.from(buildXdbf(achs, { langs }));
  const base = 24 + 8 * 18 + 8; let o = 24;
  const ents = []; for (let i = 0; i < x.readUInt32BE(12); i++, o += 18) ents.push({ sec: x.readUInt16BE(o), id: Number(x.readBigUInt64BE(o + 2)), off: x.readUInt32BE(o + 10), len: x.readUInt32BE(o + 14) });
  fs.mkdirSync(path.join(dir, 'Bins'), { recursive: true }); fs.mkdirSync(path.join(dir, 'Strings'), { recursive: true });
  for (const e of ents) {
    const data = x.subarray(base + e.off, base + e.off + e.len);
    if (e.sec === 1 && e.id === 0x58414348) fs.writeFileSync(path.join(dir, 'Bins', '58414348.XACH'), data);
    else if (e.sec === 1 && e.id === 0x58535443) fs.writeFileSync(path.join(dir, 'Bins', '58535443.XSTC'), data);
    else if (e.sec === 3) fs.writeFileSync(path.join(dir, 'Strings', names[e.id] + '.xstr'), data);
  }
}

// ---- IR
ok(throws(() => IR.normGame({ platform: 'gog', game_id: '1' }), /platform/), 'unknown platform refused');
ok(throws(() => IR.normGame({ platform: 'steam', game_id: '', achievements: [] }), /id/), 'game without id refused');
ok(throws(() => IR.normGame({ platform: 'steam', game_id: '1', achievements: [{ title: 'x' }] }), /achievement without an id/), 'achievement without id refused');
const g1 = IR.normGame({ platform: 'steam', game_id: '1', name: 'A', achievements: [{ id: 'B', title: 'b' }, { id: 'A', title: 'a' }, { id: 'A', title: 'dup' }] });
ok(g1.achievements.map(a => a.id).join() === 'A,B' && g1.achievements[0].title === 'a', 'duplicates dropped (first wins), sorted by id');
ok(IR.stringify(IR.sortKeys({ b: 1, a: { d: 1, c: 2 } })) === IR.stringify({ a: { c: 2, d: 1 }, b: 1 }), 'output is deterministic (sorted keys)');
ok(IR.stringify(IR.merge(g1, g1)) === IR.stringify(g1), 'merging a record into itself changes nothing');
const cand = { ...g1, achievements: g1.achievements.map(a => a.id === 'A' ? { ...a, condition: { status: 'candidate', evidence: { strength: 'moderate' } } } : a) };
const m1 = IR.merge(IR.normGame(cand), g1);
ok(m1.achievements[0].condition.status === 'candidate', 'refreshing metadata never drops a condition');
ok(IR.merge(IR.normGame(cand), { ...g1, achievements: [{ id: 'A', title: 'new title', condition: { status: 'candidate', evidence: { strength: 'weak' } } }] }).achievements[0].condition.evidence.strength === 'moderate', 'a weaker candidate never replaces a stronger one');
ok(IR.resolveSwitch([{ id: 'X', how: 'exact' }]) === 'X', 'one exact match resolves');
ok(IR.resolveSwitch([{ id: 'X', how: 'exact' }, { id: 'Y', how: 'exact' }]) === null, 'two candidates stay unresolved');
ok(IR.resolveSwitch([{ id: 'X', how: 'exact-short' }]) === null, 'a short generic title is not enough');
const warns = [];
const bad = path.join(tmp, 'bad.json'); fs.writeFileSync(bad, '{"truncated": ');
ok(IR.readJson(bad, 'fallback', m => warns.push(m)) === 'fallback' && warns.length === 1, 'corrupted cache: fallback + warning, no exception');
ok(IR.readJson(path.join(tmp, 'nope.json'), 7) === 7, 'missing cache: fallback');
const wf = path.join(tmp, 'sub', 'w.json');
ok(IR.writeIfChanged(wf, 'a') === true && IR.writeIfChanged(wf, 'a') === false && fs.readFileSync(wf, 'utf8') === 'a' && !fs.existsSync(wf + '.tmp'), 'write only when changed, no temp file left');

// ---- Steam adapter (real Hollow Knight schema + the real catalogue row)
const hk = JSON.parse(fs.readFileSync(path.join(FX, 'hk_schema.json'), 'utf8'));
const cat = { games: [{ id: '0100633007D48000', name: 'Hollow Knight', appid: 367520, steam: 'Hollow Knight', how: 'exact' }] };
const sg = SteamA.fromSteamList(hk, { appid: 367520, catalog: cat, ref: 'fixture' });
ok(sg.achievements.length > 50 && sg.achievements.every(a => a.condition.status === 'metadata-only'), 'Steam: every record starts metadata-only (' + sg.achievements.length + ')');
ok(sg.switch.resolved === '0100633007D48000' && sg.switch.candidates[0].rationale.includes('Hollow Knight'), 'Steam: the Switch port is matched with its rationale');
ok(SteamA.fromSteamList(hk, { appid: 367520, catalog: { games: [...cat.games, { id: '0100AAAAAAAAA000', name: 'Hollow Knight Edition', appid: 367520, how: 'normalized', steam: 'x' }] }, ref: 'f' }).switch.resolved === null, 'Steam: two Switch games for one app stay unresolved');
ok(SteamA.fromSteamList({ appid: 1, name: 'x', achievements: [{ name: 'A' }, null, {}, { displayName: 'no name' }] }, { ref: 'f' }).achievements.length === 1, 'Steam: malformed entries skipped');
ok(throws(() => SteamA.fromSteamList({ nope: 1 }, { appid: 1 }), /not a Steam/), 'Steam: not a list refused');
ok(throws(() => SteamA.fromSteamList({ achievements: [] }, {}), /app id/), 'Steam: no app id refused');

// ---- XDBF adapter
const px = Xdbf.parse(xbuf);
ok(px.achievements.length === 2 && px.achievements[1].gamerscore === 50 && px.languages.join() === 'en,de', 'XDBF: achievements and languages parsed');
ok(px.achievements[0].localized.en.title === 'First Win' && px.achievements[0].localized.de.description === 'Gewinne ein Rennen' && px.achievements[0].localized.en.lockedDescription === 'Keep playing', 'XDBF: localized strings');
const xg = Xdbf.fromXdbf(xbuf, { titleId: '454107d9', name: 'NFSMW', ref: 'x.xdbf' });
ok(xg.platform === 'xbox360' && xg.game_id === '454107D9' && xg.achievements[0].points === 25 && xg.achievements[0].title === 'First Win' && xg.achievements[0].hidden === null, 'XDBF: normalized (hidden stays unknown)');
ok(xg.achievements.every(a => a.condition.status === 'metadata-only') && xg.switch.resolved === null, 'XDBF: metadata-only, no Switch match without a mapping');
ok(throws(() => Xdbf.parse(Buffer.from('nope, definitely not xdbf data...')), /magic/), 'XDBF: wrong magic');
let allErr = true;
for (let n = 0; n < xbuf.length; n++) if (!throws(() => Xdbf.parse(xbuf.subarray(0, n)))) { allErr = false; console.log('  prefix', n, 'did not fail cleanly'); break; }
ok(allErr, 'XDBF: every truncation fails with a clear Error');
const lie = Buffer.from(xbuf); lie.writeUInt32BE(1000, 12);
ok(throws(() => Xdbf.parse(lie), /more entries/), 'XDBF: inconsistent header');
ok(throws(() => Xdbf.fromXdbf(xbuf, {}), /title id/), 'XDBF: a title id is required');

// extracted folder
const pdir = path.join(tmp, 'extracted title');
writeParts(pdir, ACHS, LANGS, { 1: 'en-US', 3: 'de-DE' });
const pg = Xdbf.fromXdbf(Buffer.alloc(0), { titleId: '454107D9', ref: 'folder', parts: Xdbf.readFolder(pdir) });
ok(pg.achievements.length === 2 && pg.achievements[0].title === 'First Win' && pg.achievements[0].localized.de.title === 'Erster Sieg' && pg.achievements[1].points === 50, 'XDBF folder: same achievements as the single file');
ok(throws(() => Xdbf.readFolder(path.join(tmp, 'nothing here')), /no Bins/), 'XDBF folder: not an extracted folder');
fs.writeFileSync(path.join(pdir, 'Bins', '58414348.XACH'), fs.readFileSync(path.join(pdir, 'Bins', '58414348.XACH')).subarray(0, 30));
ok(throws(() => Xdbf.fromXdbf(Buffer.alloc(0), { titleId: '454107D9', parts: Xdbf.readFolder(pdir) }), /truncated/), 'XDBF folder: truncated achievement table');
const realDir = process.env.NFSMW_XDBF_DIR;   // optional: a real extracted folder (not distributed)
if (realDir && fs.existsSync(realDir)) { const rg = Xdbf.fromXdbf(Buffer.alloc(0), { titleId: '454107D9', parts: Xdbf.readFolder(realDir) }); ok(rg.achievements.length === 15 && rg.achievements.reduce((n, a) => n + a.points, 0) === 1000, 'real NFSMW XDBF folder: 15 achievements, 1000 gamerscore'); }


// ---- XEX2 (synthetic images: header and resource table as Xenia documents them; nothing proprietary)
function buildXex({ enc = 0, comp = 0, titleId = 0x00AB0001, resName = '00AB0001', base = 0x82000000, resAt = 0x3000, resSize, basic = false, noResources = false, magic = 'XEX2' }) {
  const L = xbuf.length, rs = resSize === undefined ? L : resSize;
  const image = basic ? Buffer.concat([Buffer.alloc(0x1000, 0x41), Buffer.alloc(0x2000), xbuf]) : Buffer.concat([Buffer.alloc(resAt, 0x41), xbuf]);
  const stored = basic ? Buffer.concat([Buffer.alloc(0x1000, 0x41), xbuf]) : image;
  const ff = Buffer.alloc(basic ? 8 + 16 : 8); ff.writeUInt32BE(ff.length, 0); ff.writeUInt16BE(enc, 4); ff.writeUInt16BE(basic ? 1 : comp, 6);
  if (basic) { ff.writeUInt32BE(0x1000, 8); ff.writeUInt32BE(0x2000, 12); ff.writeUInt32BE(L, 16); ff.writeUInt32BE(0, 20); }
  const res = Buffer.alloc(4 + (noResources ? 0 : 16)); res.writeUInt32BE(res.length, 0);
  if (!noResources) { res.write(resName, 4, 'latin1'); res.writeUInt32BE(base + (basic ? 0x3000 : resAt), 12); res.writeUInt32BE(rs, 16); }
  const ex = Buffer.alloc(24); ex.writeUInt32BE(titleId, 12);
  const heads = [[0x10201, base], [0x40006, 'ex'], [0x2ff, 'res'], [0x3ff, 'ff']];
  let off = 0x18 + heads.length * 8;
  const blocks = { ex, res, ff }, pos = {};
  for (const k of Object.keys(blocks)) { pos[k] = off; off += blocks[k].length; }
  const peOff = Math.ceil((off + 0x100) / 0x1000) * 0x1000;
  const h = Buffer.alloc(peOff); h.write(magic, 0, 'latin1'); h.writeUInt32BE(1, 4); h.writeUInt32BE(peOff, 8); h.writeUInt32BE(0x40, 16); h.writeUInt32BE(heads.length, 20);
  heads.forEach(([id, v], i) => { h.writeUInt32BE(id, 0x18 + i * 8); h.writeUInt32BE(typeof v === 'number' ? v : pos[v], 0x1c + i * 8); });
  for (const k of Object.keys(blocks)) blocks[k].copy(h, pos[k]);
  return Buffer.concat([h, stored]);
}
let xr = Xex.extract(buildXex({}));
ok(xr.status === 'ok' && xr.titleId === '00AB0001' && xr.resource.name === '00AB0001' && Xdbf.parse(xr.xdbf).achievements.length === 2, 'XEX: unencrypted image -> resource found -> XDBF parsed');
xr = Xex.extract(buildXex({ basic: true }));
ok(xr.status === 'ok' && Xdbf.parse(xr.xdbf).achievements[0].gamerscore === 25, 'XEX: basic compression (zero blocks) rebuilt');
xr = Xex.extract(buildXex({ enc: 1 }));
ok(xr.status === 'encrypted' && xr.step === 'extraction' && /00AB0001/.test(xr.diagnostic) && /console keys/.test(xr.diagnostic) && !xr.xdbf, 'XEX: encrypted image -> diagnostic naming the unavailable step, no data');
xr = Xex.extract(buildXex({ comp: 2 }));
ok(xr.status === 'compressed' && /LZX/.test(xr.diagnostic), 'XEX: LZX-compressed image -> diagnostic');
xr = Xex.extract(buildXex({ noResources: true }));
ok(xr.status === 'no-resource' && xr.step === 'resource table', 'XEX: no title-data resource');
ok(Xex.extract(buildXex({ resSize: 100000000 })).status === 'invalid', 'XEX: resource outside the image');
ok(Xex.extract(buildXex({ resSize: 10 })).step === 'XDBF parsing', 'XEX: a resource that is not a valid XDBF is refused');
ok(Xex.extract(buildXex({ magic: 'XEX1' })).diagnostic.includes('XEX1') && Xex.extract(Buffer.from('MZ not an xex file at all......')).step === 'identification', 'XEX: wrong magic');
const xfull = buildXex({});
let xclean = true;
for (let n = 0; n < 0x180 && n < xfull.length; n++) { try { const r = Xex.extract(xfull.subarray(0, n)); if (r.status === 'ok') { xclean = false; console.log('  prefix', n, 'accepted'); break; } } catch (e) { xclean = false; console.log('  prefix', n, 'threw', e.message); break; } }
ok(xclean, 'XEX: truncated headers never throw and are never accepted');
const evil = Buffer.from(xfull); evil.writeUInt32BE(100000, 20);
ok(Xex.extract(evil).status === 'invalid', 'XEX: absurd optional header count refused');
const realXex = process.env.NFSMW_XEX;   // optional: the real default.xex of a Most Wanted copy (not distributed)
if (realXex && fs.existsSync(realXex)) {
  const rr = Xex.extract(fs.readFileSync(realXex));
  ok(rr.titleId === '454107D9' && rr.resource.name === '454107D9' && rr.resource.address === 0x82C90000 && rr.resource.size === 237124, 'real NFSMW default.xex: title and resource table identified');
  ok(rr.status === 'encrypted' && !rr.xdbf, 'real NFSMW default.xex: encrypted, extraction reported unavailable (no key used)');
}

// ---- save recognition (read-only)
const mc = (n, words = {}) => { const b = Buffer.alloc(n); b.write('MC02', 0, 'latin1'); b.writeUInt32BE(n, 4); for (const [o, v] of Object.entries(words)) b.writeUInt32BE(v, +o); return b; };
ok(Saves.recognize(mc(256)).format === 'ea-mc02', 'recognize: MC02 with a matching size field');
ok(Saves.recognize(mc(256).subarray(0, 200)).format === 'ea-mc02-damaged', 'recognize: truncated MC02 is reported, not read');
ok(Saves.recognize(Buffer.alloc(8)).format === 'too-small', 'recognize: tiny file');
ok(Saves.recognize(require('crypto').randomBytes(4096)).format === 'encrypted-or-compressed', 'recognize: random bytes = encrypted or compressed');
ok(Saves.recognize(Buffer.from('{"gold": 5, "level": 2}')).format === 'tree', 'recognize: JSON tree');
const realMc = process.env.NFSMW_SAMPLE;   // optional: a real Xbox 360 NFSMW save (not distributed)
if (realMc && fs.existsSync(realMc)) ok(Saves.recognize(fs.readFileSync(realMc)).format === 'ea-mc02', 'recognize: real NFSMW save');
const sdir = path.join(tmp, 'saves one'); fs.mkdirSync(sdir);
fs.writeFileSync(path.join(sdir, 'profile 1'), mc(256));
const before = IR.sha256(fs.readFileSync(path.join(sdir, 'profile 1'))), mt = fs.statSync(path.join(sdir, 'profile 1')).mtimeMs;
const snap = Saves.readSnapshot(sdir);
ok(snap.files.size === 1 && snap.files.get('profile 1').sha256 === before, 'snapshot: folder with spaces, hashed');
ok(IR.sha256(fs.readFileSync(path.join(sdir, 'profile 1'))) === before && fs.statSync(path.join(sdir, 'profile 1')).mtimeMs === mt, 'snapshot: the source file is untouched');
ok(Saves.readSnapshot(path.join(tmp, 'missing')).notes[0].includes('not found'), 'snapshot: missing path reported');

// ---- analysis. SYNTHETIC: a flag at 0x40, a counter at 0x50, noise at 0x80 (changes between two snapshots that should be identical)
const S = (words, n = 256) => ({ path: 'x', files: new Map([['profile', { rel: 'profile', size: n, sha256: IR.sha256(mc(n, words)), data: new Uint8Array(mc(n, words)) }]]) });
const run1 = [S({ 0x40: 0, 0x50: 3, 0x80: 7 }), S({ 0x40: 1, 0x50: 4, 0x80: 8 }), S({ 0x40: 1, 0x50: 4, 0x80: 9 })];
const opts = { unlockedAt: 1, endian: 'big', controls: [2], achievement: { description: 'Win 4 races' } };
const r1 = An.analyzeRun(run1, opts);
const f40 = r1.fields.find(f => f.offset === 0x40), f50 = r1.fields.find(f => f.offset === 0x50), f80 = r1.fields.find(f => f.offset === 0x80);
ok(f40 && f40.strength === 'moderate' && f40.cls.kind === 'flag' && f40.endian === 'big', 'analysis: flag changing at the unlock = moderate (3 snapshots, persistent)');
ok(f50 && f50.strength === 'moderate' && f50.reasons.some(x => /number of the description/.test(x)), 'analysis: counter reaching a number of the description is noted');
ok(f80 && f80.strength === 'none', 'analysis: a field changing in the control pair is noise');
ok(An.analyzeRun(run1.slice(0, 2), { ...opts, controls: [] }).fields.find(f => f.offset === 0x40).strength === 'weak', 'analysis: two snapshots are only weak');
ok(An.analyzeRun(run1, { ...opts, unlockedAt: 2, controls: [] }).fields.find(f => f.offset === 0x40).strength === 'none', 'analysis: a change at another moment is not linked');
ok(An.analyzeRun(run1, { endian: 'big' }).fields.every(f => f.strength === 'none'), 'analysis: no unlock moment given = nothing linked');
const dropping = [S({ 0x40: 0 }), S({ 0x40: 1 }), S({ 0x40: 0 })];
ok(An.analyzeRun(dropping, { unlockedAt: 1, endian: 'big' }).fields.find(f => f.offset === 0x40).strength === 'none', 'analysis: a value that goes back down is not a progression value');
ok(An.analyzeRun([S({}, 256), S({}, 200)], opts).notes.some(n => /sizes differ/.test(n)), 'analysis: different sizes reported');
ok(An.analyzeRun([S({ 0x40: 0 }), { path: 'y', files: new Map() }], opts).notes.length > 0, 'analysis: a file missing from a snapshot is reported');
ok(An.analyzeRun([S({})], opts).notes[0].includes('two snapshots'), 'analysis: one snapshot is refused');
const byteRun = (v) => { const a = mc(256), b = mc(256); b[0x61] = v; return [{ path: 'a', files: new Map([['p', { rel: 'p', size: 256, sha256: IR.sha256(a), data: new Uint8Array(a) }]]) }, { path: 'b', files: new Map([['p', { rel: 'p', size: 256, sha256: IR.sha256(b), data: new Uint8Array(b) }]]) }]; };
ok(An.analyzeRun(byteRun(1), { unlockedAt: 1, endian: 'big' }).fields.some(f => f.offset === 0x61 && f.size === 1), 'analysis: a single flag byte is reported as 1 byte, not as a word');
// two flags flip together: ambiguous; a second run that separates them gives a strong, unique field
const together = [S({ 0x40: 0, 0x44: 0 }), S({ 0x40: 1, 0x44: 1 }), S({ 0x40: 1, 0x44: 1 })];
const amb = An.pick(An.analyzeRuns([together], { unlockedAt: 1, endian: 'big' }));
ok(!amb.field && amb.ambiguous && amb.ambiguous.length === 2, 'analysis: two fields changing together stay ambiguous');
const apart = [S({ 0x40: 0, 0x44: 5 }), S({ 0x40: 1, 0x44: 5 }), S({ 0x40: 1, 0x44: 5 })];
const two = An.pick(An.analyzeRuns([together, apart], { unlockedAt: 1, endian: 'big' }));
ok(two.field && two.field.offset === 0x40 && two.field.strength === 'strong' && two.field.runs === 2, 'analysis: two independent runs agreeing = strong');
// tree saves
const J = o => ({ path: 'j', files: new Map([['save.json', { rel: 'save.json', size: 1, sha256: IR.sha256(Buffer.from(JSON.stringify(o))), data: new Uint8Array(Buffer.from(JSON.stringify(o))) }]]) });
const jr = An.analyzeRun([J({ gold: 10, bossDead: false, name: 'a' }), J({ gold: 900, bossDead: true, name: 'b' }), J({ gold: 950, bossDead: true, name: 'b' })], { unlockedAt: 1, controls: [] });
ok(jr.fields.find(f => f.path.endsWith('bossDead')).cls.kind === 'flag' && jr.fields.find(f => f.path.endsWith('bossDead')).strength === 'moderate', 'analysis: JSON boolean flag');
ok(!jr.fields.some(f => f.path.endsWith('name')), 'analysis: strings are not progression fields');

// ---- generation and runtime compatibility
const pickBin = An.pick(An.analyzeRuns([run1], opts));
const condBin = Gen.conditionFrom(pickBin.field, []);
ok(pickBin.field && condBin.status === 'candidate' && condBin.rule.offset === 0x40 && condBin.rule.target === 1 && condBin.rule_hash.length === 64, 'generate: candidate rule on the picked field');
const game = IR.normGame({ platform: 'xbox360', game_id: '00AB0001', name: 'Synthetic', switch: { candidates: [{ id: '0100AAAAAAAAA000', how: 'manual', confidence: 1 }] },
  achievements: [{ id: '1', title: 'First Win', description: 'Win a race', points: 25, condition: condBin }, { id: '2', title: 'Meta only' }] });
const built = Gen.buildDefinition(game, {});
ok(built.def.achievements.length === 1 && built.def.achievements[0].id === '1' && built.def._draft === 'unverified', 'generate: metadata-only achievements are never written as rules');
ok(built.def.endian === 'big' && built.def.magic === 'MC02' && built.def.reader === 'binary_le' && built.def.save_files[0] === 'profile', 'generate: big-endian binary definition');
const jsonDef = JSON.parse(JSON.stringify(built.def));
const evalAt = (u8) => E.evaluate(jsonDef, [{ path: 'profile', data: u8 }]).results.find(r => r.id === '1');
ok(!evalAt(new Uint8Array(mc(256, { 0x40: 0 }))).met && evalAt(new Uint8Array(mc(256, { 0x40: 1 }))).met, 'runtime: the generated rule is met after the unlock and not before (Save Lab engine, big-endian)');
ok(Gen.buildDefinition(IR.normGame({ ...game, switch: { candidates: [], resolved: null } }), {}) === null, 'generate: nothing without a resolved Switch title id');
ok(Gen.buildDefinition(game, { existing: { achievements: [{ id: '1' }] } }).def === null, 'generate: ids of a hand-made definition are never touched');
const gv = JSON.parse(JSON.stringify(game));
Gen.applyValidations(gv, { achievements: { 1: { rule_hash: condBin.rule_hash, method: 'console' } } });
ok(gv.achievements.find(a => a.id === '1').condition.status === 'validated', 'validation: an attestation for this exact rule validates it');
const gw = JSON.parse(JSON.stringify(game));
Gen.applyValidations(gw, { achievements: { 1: { rule_hash: 'f'.repeat(64), method: 'console' } } });
ok(gw.achievements.find(a => a.id === '1').condition.status === 'candidate', 'validation: an attestation for another rule does not count');
ok(JSON.stringify(Gen.counts([gv])) === '{"metadata-only":1,"candidate":0,"validated":1}', 'counts by status');

// ---- the command, end to end in a temporary repository (path with spaces)
const root = path.join(tmp, 'repo root');
const w = (rel, data) => { const p = path.join(root, rel); fs.mkdirSync(path.dirname(p), { recursive: true }); fs.writeFileSync(p, data); return p; };
w('data/pc2switch/catalog.json', JSON.stringify(cat));
w('data/pc2switch/steam/367520.json', JSON.stringify(hk));
w('data/discovery/ports.json', JSON.stringify({ 'xbox360-00AB0001': { name: 'Synthetic', switch: '0100AAAAAAAAA000', port: { repo: 'example/port' } } }));
const xfile = w('x/00AB0001.xdbf', buildXdbf(ACHS, { langs: LANGS }));
const logs = [];
const run = (a, o = {}) => { process.env.DISCOVERY_ROOT = root; return Disc.main(a, m => logs.push(m)); };
const tree = () => { const out = {}; const walk = d => { for (const n of fs.readdirSync(d).sort()) { const p = path.join(d, n); if (fs.statSync(p).isDirectory()) walk(p); else out[path.relative(root, p)] = IR.sha256(fs.readFileSync(p)); } }; walk(root); return out; };
const t0 = tree();
run(['--steam', '--dry-run', '--scan-dir', sdir]);
ok(JSON.stringify(tree()) === JSON.stringify(t0), 'dry run writes nothing');
let res = run(['--steam', '--xdbf', xfile + '=00AB0001', '--scan-dir', sdir]);
ok(res.stats.sources === 2 && res.counts['metadata-only'] > 50 && res.counts.candidate === 0 && res.counts.validated === 0, 'discover: Steam + XDBF records written, all metadata-only');
const gj = JSON.parse(fs.readFileSync(path.join(root, 'data/discovery/games/xbox360-00ab0001.json'), 'utf8'));
ok(gj.switch.resolved === '0100AAAAAAAAA000' && gj.switch.candidates[0].rationale.includes('example/port'), 'discover: Switch port from ports.json, with provenance');
const t1 = tree();
res = run(['--steam', '--xdbf', xfile + '=00AB0001']);
ok(res.stats.sources === 0 && res.stats.skipped === 2 && JSON.stringify(Object.keys(tree()).filter(k => !k.includes('report'))) === JSON.stringify(Object.keys(t1).filter(k => !k.includes('report'))), 'repeat run: unchanged sources are skipped, no new files');
res = run(['--steam', '--xdbf', xfile + '=00AB0001', '--refresh']);
ok(res.stats.sources === 2 && JSON.stringify(tree()['data/discovery/games/xbox360-00ab0001.json']) === JSON.stringify(t1['data/discovery/games/xbox360-00ab0001.json']), '--refresh reads again and gives identical records (idempotent)');
res = run(['--steam', '--max', '0', '--refresh']);
ok(res.stats.sources === 0, '--max 0 bounds the run');
fs.writeFileSync(path.join(root, 'data/discovery/state.json'), '{ corrupted');
res = run(['--steam']);
ok(res.stats.sources >= 1 && logs.some(l => /corrupted JSON/.test(l)), 'corrupted state file: warning, the run still works');
let thrown = ''; try { Disc.parseArgs(['--bogus']); } catch (e) { thrown = e.message; }
ok(/unknown option/.test(thrown), 'unknown option refused');
ok(throws(() => Disc.parseArgs(['--run', 'a']), /needs --game/), '--run without --game/--achievement/--unlocked-at refused');
res = run(['--xdbf', path.join(root, 'x', 'missing.xdbf=00AB0001')]);
ok(res.stats.failed === 1, 'missing XDBF file: counted as failed, the run goes on');
const badx = w('x/BAD.xdbf', xbuf.subarray(0, 100));
res = run(['--xdbf', badx + '=BAD00001']);
ok(res.stats.failed === 1 && logs.some(l => /truncated XDBF/.test(l)), 'truncated XDBF file: reported, the run goes on');

const xplain = w('x/plain.xex', buildXex({ titleId: 0x00AB0002, resName: '00AB0002' }));
const xenc = w('x/enc.xex', buildXex({ enc: 1 }));
res = run(['--xex', xplain]);
ok(res.stats.sources === 1 && fs.existsSync(path.join(root, 'data/discovery/games/xbox360-00ab0002.json')), '--xex: a readable image gives a record');
const nl = logs.length; res = run(['--xex', xenc]);
ok(res.stats.failed === 1 && logs.slice(nl).some(l => /step "extraction" unavailable.*--xdbf FOLDER=00AB0001/.test(l)), '--xex: an encrypted image explains what to do instead');
res = run(['--xex', path.join(root, 'x', 'absent.xex')]);
ok(res.stats.failed === 1, '--xex: missing file counted as failed');
// analysis through the command: two snapshot runs for achievement "1" of the synthetic game
const mk = (name, words) => { const d = path.join(tmp, name); fs.mkdirSync(d, { recursive: true }); fs.writeFileSync(path.join(d, 'profile'), mc(256, words)); return d; };
const A0 = mk('r1 s0', { 0x40: 0, 0x44: 0 }), A1 = mk('r1 s1', { 0x40: 1, 0x44: 1 }), A2 = mk('r1 s2', { 0x40: 1, 0x44: 1 });
const B0 = mk('r2 s0', { 0x40: 0, 0x44: 5 }), B1 = mk('r2 s1', { 0x40: 1, 0x44: 5 }), B2 = mk('r2 s2', { 0x40: 1, 0x44: 5 });
const spec = (...d) => d.join(path.delimiter);
res = run(['--game', 'xbox360-00ab0001', '--achievement', '1', '--unlocked-at', '1', '--endian', 'big', '--run', spec(A0, A1, A2)]);
ok(res.counts.candidate === 0 && res.analyses[0].pick.ambiguous, 'one run, two fields moving together: no candidate, reported as ambiguous');
ok(!fs.existsSync(path.join(root, 'drafts/discovery/0100AAAAAAAAA000.json')), 'no definition without a candidate');
res = run(['--game', 'xbox360-00ab0001', '--achievement', '1', '--unlocked-at', '1', '--endian', 'big', '--run', spec(A0, A1, A2), '--run', spec(B0, B1, B2)]);
ok(res.counts.candidate === 1 && res.counts.validated === 0 && res.defs.length === 1, 'two runs: one candidate, none validated');
const dpath = path.join(root, 'drafts/discovery/0100AAAAAAAAA000.json');
const def = JSON.parse(fs.readFileSync(dpath, 'utf8'));
ok(def.achievements.length === 1 && def.achievements[0]._discovery.status === 'candidate' && def.achievements[0]._discovery.strength === 'strong' && def._draft === 'unverified', 'definition written as an unverified candidate');
ok(!fs.existsSync(path.join(root, 'romfs')), 'nothing is installed in romfs/');
ok(!JSON.stringify(def).includes(tmp.replace(/\\/g, '\\\\')) && !JSON.stringify(gj).includes(os.tmpdir().replace(/\\/g, '\\\\')), 'records and definitions carry no local paths');
const t2 = tree(); run(['--game', 'xbox360-00ab0001', '--achievement', '1', '--unlocked-at', '1', '--endian', 'big', '--run', spec(A0, A1, A2), '--run', spec(B0, B1, B2)]);
ok(JSON.stringify(tree()) === JSON.stringify(t2), 'repeated analysis: byte-identical outputs');
// attestation -> validated
w('data/discovery/validations/xbox360-00ab0001.json', JSON.stringify({ achievements: { 1: { rule_hash: def.achievements[0]._discovery.rule_hash, method: 'console', by: 'tester' } } }));
res = run(['--steam']);
ok(res.counts.validated === 1 && res.counts.candidate === 0, 'attested rule is counted as validated');
// hand-written things survive
fs.writeFileSync(dpath, JSON.stringify({ title_id: '0100AAAAAAAAA000', name: 'hand made', achievements: [] }));
const warnN = logs.length; run(['--steam']);
ok(JSON.parse(fs.readFileSync(dpath, 'utf8')).name === 'hand made' && logs.slice(warnN).some(l => /not written by this tool/.test(l)), 'a draft this tool did not write is left alone');
w('romfs/games/0100AAAAAAAAA000.json', JSON.stringify({ title_id: '0100AAAAAAAAA000', name: 'hand', achievements: [{ id: '1' }] }));
const hand = fs.readFileSync(path.join(root, 'romfs/games/0100AAAAAAAAA000.json'), 'utf8'); run(['--steam']);
ok(fs.readFileSync(path.join(root, 'romfs/games/0100AAAAAAAAA000.json'), 'utf8') === hand, 'hand-made definitions in romfs/games are never modified');
ok(/## Unresolved Switch matches/.test(fs.readFileSync(path.join(root, 'drafts/discovery/report.md'), 'utf8')), 'report written');

// ---- the real Xbox 360 NFSMW save (optional, not distributed)
if (realMc && fs.existsSync(realMc)) {
  const one = Saves.readSnapshot(realMc);
  const r = An.analyzeRun([one, one], { unlockedAt: 1 });
  ok(r.fields.length === 0 && /nothing changed/.test(r.files[0].note), 'real NFSMW save compared with itself: nothing changed (diagnostic)');
}
delete process.env.DISCOVERY_ROOT;
fs.rmSync(tmp, { recursive: true, force: true });
console.log(fails ? fails + ' FAILED' : 'ALL PASSED');
process.exit(fails ? 1 : 0);
