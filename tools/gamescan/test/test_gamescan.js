// node tools/gamescan/test/test_gamescan.js
// Hand-made code and data only, no game file. With your own dumps (GAMESCAN_CORPUS=<folder of <TITLEID> folders>), DAVE THE
// DIVER is read for real too and compared with the app's list.
'use strict';
const fs = require('fs'), os = require('os'), path = require('path'), { spawnSync } = require('child_process');
const { loadNso, lz4 } = require('../nso.js'), { loadMetadata } = require('../il2cpp.js'), { Code } = require('../replay.js'), { merge } = require('../analyze.js'), X = require('../scan.js');
let bad = 0;
const ok = (c, what) => { if (!c) { bad++; console.log('FAIL ' + what); } else console.log('ok   ' + what); };
const eq = (a, b, what) => { const x = JSON.stringify(a), y = JSON.stringify(b); ok(x === y, what + (x === y ? '' : ': ' + x + ' instead of ' + y)); };
const throws = (f, re, what) => { try { f(); ok(false, what + ': no error'); } catch (e) { ok(re.test(e.message), what + (re.test(e.message) ? '' : ': ' + e.message)); } };

// ---- NSO: three segments (the first LZ4), one relative pointer
function nso(words) {
  const text = Buffer.alloc(0x200), ro = Buffer.alloc(0x40), data = Buffer.alloc(0x100);
  text.writeUInt32LE(0x100, 4); text.write('MOD0', 0x100, 'latin1'); text.writeUInt32LE(0x2000 - 0x100, 0x104);   // dynamic section at 0x2000
  words.forEach((w, i) => text.writeUInt32LE(w, 0x10 + 4 * i));
  [[7, 0x2060], [8, 24], [0, 0]].forEach(([t, v], i) => { data.writeUInt32LE(t, 16 * i); data.writeUInt32LE(v, 16 * i + 8); });
  data.writeUInt32LE(0x20A0, 0x60); data.writeUInt32LE(0x403, 0x68); data.writeUInt32LE(0x1234, 0x70);   // RELA: [0x20A0] = 0x1234
  const packed = Buffer.concat([Buffer.from([0xF0, 255, 0x200 - 15 - 255]), text]);   // literals only
  const h = Buffer.alloc(0x100); h.write('NSO0', 0, 'latin1'); h.writeUInt32LE(1, 0x0C);
  let at = 0x100;
  [[packed, 0, 0x200], [ro, 0x1000, 0x40], [data, 0x2000, 0x100]].forEach(([b, mem, size], i) => { h.writeUInt32LE(at, 0x10 + 16 * i); h.writeUInt32LE(mem, 0x14 + 16 * i); h.writeUInt32LE(size, 0x18 + 16 * i); h.writeUInt32LE(b.length, 0x60 + 4 * i); at += b.length; });
  h.write('abcd', 0x40, 'latin1');
  return Buffer.concat([h, packed, ro, data]);
}
const img = loadNso(nso([0xD65F03C0]));
eq([img.u32(0x10), img.u64(0x20A0), img.buildId], [0xD65F03C0, 0x1234, '61626364'], 'NSO: code unpacked, pointer in place, build id');
{ const d = Buffer.alloc(9); lz4(Buffer.from([0x32, 97, 98, 99, 3, 0]), d, 0, 9); eq(d.toString(), 'abcabcabc', 'LZ4: a copy that overlaps itself'); }
throws(() => loadNso(Buffer.from('MZ')), /not an NSO/, 'NSO: another file is refused');
throws(() => loadNso(nso([]).subarray(0, 0x180)), /out of range|damaged/, 'NSO: a cut file is refused');
throws(() => loadMetadata(Buffer.alloc(400)), /metadata/i, 'metadata: another file is refused');
{ const b = Buffer.alloc(400); b.writeUInt32LE(0xFAB11BAF, 0); b.writeUInt32LE(39, 4); throws(() => loadMetadata(b), /39 is not supported/, 'metadata: an unknown version is named'); }

// ---- replay: bool Check(int id) { switch (id) { case 1: return IsClear(42); case 2: return IsClear(1) && IsClear(2); case 3: return this.score >= 100; } }
{
  const mem = Buffer.alloc(0x3000), B = 0x1000, w = {}, put = (a, v) => { w[a] = 1; mem.writeUInt32LE(v >>> 0, a); };
  const bl = (at, to) => (0x94000000 | (((to - at) / 4) & 0x3FFFFFF)) >>> 0, clear = 0x1100, movz = (r, v) => 0x52800000 | (v << 5) | r, ret = 0xD65F03C0;
  const code = [0xAA0003F3 /* mov x19,x0 */, 0x51000428 /* sub w8,w1,#1 */, 0x7100091F /* cmp w8,#2 */, 0x540002E8 /* b.hi +0x5c */, 0xB0000009 /* adrp x9,+1 page */,
    0x10000088 /* adr x8',+0x10: x8 is the index, x10 below */, 0, 0, 0];
  code[5] = 0x1000008A;                  // adr x10, case 1
  code[6] = 0x7868792B;                  // ldrh w11,[x9,x8,lsl#1]
  code[7] = 0x8B0B094A;                  // add x10,x10,x11,lsl#2
  code[8] = 0xD61F0140;                  // br x10
  code.forEach((v, i) => put(B + 4 * i, v));
  const c1 = B + 0x24;                   // adr at 0x14 + 0x10 = 0x24
  put(c1, movz(1, 42)); put(c1 + 4, bl(c1 + 4, clear)); put(c1 + 8, ret);
  const c2 = c1 + 12;
  put(c2, movz(1, 1)); put(c2 + 4, bl(c2 + 4, clear)); put(c2 + 8, 0x34000000 | (3 << 5)); put(c2 + 12, movz(1, 2)); put(c2 + 16, bl(c2 + 16, clear)); put(c2 + 20, ret);
  const c3 = c2 + 24;
  put(c3, 0xB9401268); put(c3 + 4, 0x7101911F); put(c3 + 8, 0x1A9FB7E0); put(c3 + 12, ret);   // ldr w8,[x19,#0x10]; cmp w8,#100; cset w0,ge
  put(0x1068, ret); put(clear, ret);
  [0, 3, 9].forEach((v, i) => mem.writeUInt16LE(v, 0x2000 + 2 * i));
  const types = [{ kind: 'prim', name: 'bool' }, { kind: 'prim', name: 'int' }];
  const methods = [{ i: 0, name: 'Check', type: 0, ret: 0, isStatic: false, paramStart: 0, paramCount: 1, addr: B }, { i: 1, name: 'IsClear', type: 0, ret: 0, isStatic: false, paramStart: 1, paramCount: 1, addr: clear }];
  const at = a => a >= 0 && a + 8 <= mem.length;
  const g = { md: { methods, types: [{ full: 'Save', parent: -1 }], param: () => ({ name: 'id', type: 1 }) }, typeOf: i => types[i], parentOf: () => -1, usage: () => null, sig: m => 'Save.' + m.name,
    fields: () => [{ name: '<score>k__BackingField', type: types[1], offset: 0x10, isStatic: false, isConst: false }],
    img: { mem, text: { mem: B, size: 0x200 }, ro: { mem: 0x2000, size: 0x40 }, u8: a => at(a) ? mem[a] : 0, u16: a => at(a) ? mem.readUInt16LE(a) : 0, u32: a => at(a) ? mem.readUInt32LE(a) : 0, u64: a => at(a) ? Number(mem.readBigUInt64LE(a)) : 0 } };
  const c = new Code(g), say = n => c.run(methods[0], [{ n }]).map(e => e.kind === 'call' ? e.name + '(' + e.args + ')' : e.kind === 'test' ? e.path + ' ' + e.cond + ' ' + e.value : '').filter(Boolean);
  eq(say(1), ['Save.IsClear(42)'], 'replay: case 1 goes through the jump table to its own call');
  eq(say(2).filter(x => /^Save\.IsClear\(\d+\)$/.test(x)), ['Save.IsClear(1)', 'Save.IsClear(2)'], 'replay: case 2 asks for both, whatever the first answers');
  eq(say(3), ['this.score ge 100'], 'replay: case 3 compares a field of the object with a number');
  eq(say(9), [], 'replay: a number outside the table does nothing');
  eq([c.isEmpty(methods[0]), c.isEmpty(methods[1])], [false, true], 'replay: an emptied function is told apart');
  eq(c.callMap().get(clear).length, 3, 'replay: every direct call is listed');
}
eq(merge([{ text: 'user[0].end != 0' }, { text: 'user[1].end != 0' }, { text: 'n > 3' }]).map(p => p.text), ['user[0,1].end != 0', 'n > 3'], 'the same test on several save slots is one line');

// ---- Steam names, ids, drafts
const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'gamescan-'));
try {
  const f = path.join(dir, 'l.txt');
  fs.writeFileSync(f, '# title: Game\n# appid: 12\nACH_1 | One | First | hidden\nACH_2 | Two |\n');
  eq(X.readSteam(f), { appid: '12', name: 'Game', achievements: [{ name: 'ACH_1', displayName: 'One', description: 'First', hidden: 1 }, { name: 'ACH_2', displayName: 'Two', description: '', hidden: 0 }] }, 'Steam list: the text of fetch_steam.py');
  const L = n => n.map(name => ({ name, displayName: name })), ids = n => n.map((name, value) => ({ name, value }));
  eq([...X.mapIds(L(['ACH_A', 'ACH_B']), ids(['ach_b', 'AchA'])).map.values()].map(i => i.name), ['AchA', 'ach_b'], 'ids: same name, whatever the case');
  eq(X.mapIds(L(['ACH_1', 'ACH_2']), ids(['Trophy02', 'Trophy01'])).map.get('ACH_1').name, 'Trophy01', 'ids: same number');
  eq(X.mapIds(L(['WIN', 'LOSE']), ids(['Trophy02', 'Trophy01'])).map.size, 0, 'ids: nothing in common, nothing claimed');
  const cls = (path, name, kind, key, elem) => [{ name: 'Save', earned: [{ path, name, kind, key, elem, type: '' }], fields: [] }], S = L(['Achievement_1001', 'Achievement_1002', 'Achievement_1003']);
  eq(X.recordOf(cls('u/Cleared', 'ClearedAch', 'dict', 'int', 'bool'), S).ruleFor(S[0]).path, 'u/Cleared/1001', 'record: a dictionary by number');
  eq(X.recordOf(cls('Ach', 'Ach', 'list', '', 'string'), L(['WIN', 'LOSE', 'X'])).ruleFor({ name: 'WIN' }).path, 'Ach[=WIN]', 'record: a list of names');
  eq(X.recordOf(cls('AchClaimed', 'AchRewardClaimed', 'dict', 'int', 'bool'), S), null, 'record: claimed rewards are not earned achievements');
  eq(X.recordOf(cls('AchTicks', 'AchDone', 'dict', 'int', 'long'), S), null, 'record: only yes / no values');

  const a = () => ({ saves: [Object.assign(cls('u/Cleared', 'ClearedAch', 'dict', 'int', 'bool')[0], { partOf: '' })], enums: [], ids: [], tests: [], writers: [], unlocks: [], buildId: 'AB', unity: 29, types: 1 });
  const none = X.draftFor(a(), { appid: '1', achievements: S }, [], [], { tid: '0100000000000001', name: 'G' });
  ok(none.drafts.length === 3 && none.drafts.every(d => d.level === 'to check'), 'without a save nothing is "sure"');
  const save = [{ path: 'save.json', data: new Uint8Array(Buffer.from('{"Achievements":["Achievement_1001","Achievement_1002","Achievement_1003"],"gold":5}')) }], E = require('../../savelab/engine.js'), D = require('../../pc2switch/draft.js');
  const trees = save.map(x => { const t = D.treeOf(x); return Object.assign(t, { path: x.path, flat: E.flattenByml(t.tree) }); });
  const S3 = S.concat(L(['Achievement_1004']));
  ok(trees.length === 1, 'the save is read');
  const w = X.draftFor(a(), { appid: '1', achievements: S3 }, trees, save, { tid: '0100000000000001', name: 'G' });
  eq(w.drafts.map(d => d.level), ['sure', 'sure', 'sure', 'to check'], 'with a save: what it holds is "sure", the rest "to check"');
  eq(w.tried.map(r => !!r.met), [true, true, true, false], 'with a save: the draft is tried on it');
  throws(() => X.findGame(dir), /no "main"/, 'an empty folder is refused');
  const cli = (...x) => spawnSync(process.execPath, [path.join(__dirname, '..', 'scan.js'), ...x], { encoding: 'utf8' });
  const r = cli(dir); ok(r.status === 1 && /^gamescan: no "main"/.test(r.stderr), 'the command says it in one line');
  ok(cli().status === 2 && cli('--help').status === 0 && cli(dir, '--nope').status === 1, 'the command: usage, help, unknown option');
} finally { fs.rmSync(dir, { recursive: true, force: true }); }

// ---- your own dump, when there is one
const real = process.env.GAMESCAN_CORPUS && path.join(process.env.GAMESCAN_CORPUS, '010097F018538000');
if (real && fs.existsSync(real)) {
  const s = X.scan({ dir: real }), truth = new Map(JSON.parse(fs.readFileSync(path.join(__dirname, '../../../romfs/games/010097F018538000.json'), 'utf8')).achievements.map(x => [x.name, x.rule]));
  const last = p => String(p).split('/').slice(-2).join('/');
  if (s.def) { const n = s.def.achievements.filter(x => truth.has(x.name) && last(truth.get(x.name).path) === last(x.rule.path)).length; ok(n >= 45, 'DAVE THE DIVER: ' + n + ' rules of ' + s.def.achievements.length + ' as in the list'); ok(/SaveData/.test(X.report(s)), 'DAVE THE DIVER: report'); }
} else console.log('skip real games (GAMESCAN_CORPUS not set)');
console.log(bad ? bad + ' FAILED' : 'ALL PASSED'); process.exitCode = bad ? 1 : 0;
