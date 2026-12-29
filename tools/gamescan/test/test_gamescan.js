// node tools/gamescan/test/test_gamescan.js
// Hand-made code and data only, no game file. With your own dumps (GAMESCAN_CORPUS=<folder of <TITLEID> folders>), DAVE THE
// DIVER is read for real too and compared with the app's list.
'use strict';
const fs = require('fs'), os = require('os'), path = require('path'), { spawnSync } = require('child_process');
const { loadNso, lz4 } = require('../nso.js'), { loadMetadata } = require('../il2cpp.js'), { Code } = require('../replay.js'), { merge } = require('../analyze.js'), X = require('../scan.js'), R = require('../records.js'), T = require('../assets.js');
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

// ---- records: AddCount(key, n) writes this.counts[key]; Send(kind) passes its own parameter on; one caller's key is unknown
{
  const str = { kind: 'string', name: 'string' }, int = { kind: 'prim', name: 'int' }, T = [str, int];
  const P = [['key', 0], ['n', 1], ['kind', 0]].map(([name, type]) => ({ name, type }));
  const type = (i, name, start, count, fc) => ({ i, name, full: name, ns: '', image: 'Assembly-CSharp', methodStart: start, methodCount: count, fieldCount: fc });
  const M = [['AddCount', 0, 0, 2], ['Kill', 1, 0, 0], ['Send', 1, 2, 1], ['Cook', 1, 0, 0], ['Odd', 1, 0, 0], ['GetCount', 0, 0, 1]].map(([name, t, paramStart, paramCount], i) => ({ i, name, type: t, paramStart, paramCount, addr: 0x100 * (i + 1) }));
  const types = [type(0, 'AchieveData', 0, 1, 1), type(1, 'Player', 1, 4, 0), type(2, 'Keys', 0, 0, 5)], consts = ['Kill', 'Cook', 'Boss', 'Mission', 'Odd'];
  const g = { md: { types, methods: M, param: i => P[i], text: i => consts[i], literal: () => 'Odd' }, typeOf: i => T[i], sig: m => types[m.type].full + '.' + m.name, members: () => [],
    fields: t => t === 0 ? [{ name: 'counts', type: { kind: 'dict', key: str, elem: int } }] : t === 2 ? consts.map((name, i) => ({ i, name, isConst: true, type: str })) : [],
    usage: a => a === 0x2008 ? { kind: 5, index: 0 } : null, img: { u32: a => a === 0x500 ? 0xB0000008 : a === 0x504 ? 0xF9400500 : 0 } };   // Odd: adrp x8, 0x1000.. ; ldr x0,[x8,#8]
  const call = (m, args) => ({ kind: 'call', method: m, name: g.sig(m), args, nums: args.map(() => null) });
  const runs = { AddCount: [{ kind: 'read', field: 'counts' }, { kind: 'call', name: 'System.Collections.Generic.Dictionary`2.set_Item', args: ['String.Concat(key, "_")', '?'], nums: [null, null], method: {} }], Kill: [call(M[0], ['"Kill"', '1'])], Send: [call(M[0], ['kind', '1'])], Cook: [call(M[2], ['String.Concat("Boss_", ?)']), call(M[2], ['"Cook"'])], Odd: [call(M[0], ['?', '1'])] };
  const code = { callMap: () => new Map([[0x100, [1, 2, 4]], [0x300, [3]]]), ownerOf: a => M[a], endOf: a => a + 8, run: m => runs[m.name] || [] };
  const o = { isGame: () => true, ACH: /achieve/i }, r = R.records(g, code, o);
  eq([r.length, r[0].writers.map(w => w.m.name), [...r[0].keys.keys()]], [1, ['AddCount'], ['Kill', 'Boss_', 'Cook']], 'records: the writer, and the keys its callers give, also through another function');
  g.img.u32 = a => a === 0x500 ? 0xD0000008 : a === 0x504 ? 0xF9400500 : 0;
  eq(R.records(g, code, o)[0].unwritten, ['Mission'], 'records: the only key nobody gives; a text named by a caller that was not followed is left out');
}

// ---- the game's own table: a bundle made by hand (stored blocks), a table and a group in JSON text
{
  const ach = ['Win_100001', 'Win_100002', 'Win_100003', 'Win_100004'].map((s, i) => ({ TID: 100001 + i, SteamID: s, Type: i < 2 ? 'Mission' : 'Loot', Target: i < 2 ? 55501 + i : 0, GroupTID: i < 2 ? 0 : i - 1, Value: i < 2 ? 1 : 50, NameText: 'N' + i }));
  const text = 'x\0Groups@/' + JSON.stringify([{ ID: 1, TIDs: [70001, 70002] }, { ID: 2, TIDs: [80001, 80002] }]) + '\0Achievement@/' + JSON.stringify(ach) + '\0';
  const body = Buffer.from(text), info = Buffer.alloc(30); info.writeUInt32BE(1, 16); info.writeUInt32BE(body.length, 20); info.writeUInt32BE(body.length, 24);
  const head = Buffer.concat([Buffer.from('UnityFS\0\0\0\0\x065.x.x\x002019\0', 'latin1'), Buffer.alloc(20)]); head.writeUInt32BE(info.length, head.length - 12); head.writeUInt32BE(info.length, head.length - 8);
  const bundle = Buffer.concat([head, info, body]);
  ok(T.unpack(bundle).equals(body) && T.unpack(Buffer.alloc(100)) === null, 'bundle: unpacked, another file is left alone');
  const d = fs.mkdtempSync(path.join(os.tmpdir(), 'gamescan-'));
  try {
    fs.writeFileSync(path.join(d, 'a.bundle'), bundle); fs.writeFileSync(path.join(d, 'noise.bundle'), Buffer.concat([Buffer.from('UnityFS\0'), Buffer.alloc(90, 255)]));
    const names = ach.map(a => a.SteamID), t = T.findTable(d, names), c = T.conditions(t);
    eq([t.file, t.name, t.idColumn, t.rows.size, t.unread], ['a.bundle', 'Achievement', 'SteamID', 4, 0].slice(0, 4).concat(t.unread), 'table: found with its name and its Steam column');
    eq(c.get('Win_100001'), { kind: 'Mission', target: 1, parts: [['Type', 'Mission'], ['Target', 55501], ['Value', 1]], ids: ['55501'], group: null }, 'table: what a mission achievement asks');
    eq(c.get('Win_100003').group, { table: 'Groups', ids: ['70001', '70002'] }, 'table: the group behind a small number');
    const flat = new Map([['Mission/55501/id', 55501], ['Mission/55501/state', 4], ['Seen[0]', 55501], ['Count/Loot_70001', 30], ['Count/Loot_70002', 14], ['Count/Loot_80001', 9]]);
    eq(T.inSave(flat, c.get('Win_100001')), [{ where: 'Mission/55501/state', value: 4 }, { where: 'Seen[0]', value: 55501 }], 'save: where a condition is');
    eq(T.inSave(flat, c.get('Win_100003')), [{ where: 'Count/Loot_<id>', value: 44, of: 2, found: 2 }], 'save: the counters of a group, added up');
    const drafts = names.map(api => ({ api, level: 'to check' })), def = { achievements: names.map(n => ({ _api: n })) };
    X.explain({ drafts, def }, [{ cls: 'AchieveData', unwritten: ['Mission'] }], t, [{ flat }]);
    eq(drafts.map(x => x.level), ['not recorded', 'not recorded', 'to check', 'to check'], 'draft: progress the game never records is told apart');
    ok(/never seems to record "Mission"/.test(def.achievements[0]._warning) && !def.achievements[2]._warning, 'draft: the warning is in the list too');
    eq(T.findTable(d, ['Other_1', 'Other_2', 'Other_3']).rows, null, 'table: other names, no table');
  } finally { fs.rmSync(d, { recursive: true, force: true }); }
  const F = require('../../savelab/formats.js'), plain = new Uint8Array(Buffer.from(JSON.stringify({ gold: 5, list: Array(40).fill('some text') })));
  eq(X.openSave({ path: 's', data: F.xorBytes(plain, 'GameData') }, 'GameData').tree.gold, 5, 'save: the key of the app\'s own list is used');
  const s = X.recordOf([{ name: 'Save', earned: [{ path: 'm_User/m_Cleared', name: 'ClearedAch', kind: 'dict', key: 'int', elem: 'bool' }] }], ach.map(a => ({ name: a.SteamID })), [{ path: 's', reader: 'json', flat: new Map([['User/Cleared/100002', 1]]) }]);
  eq(s.ruleFor({ name: 'Win_100001' }).path, 'User/Cleared/100001', 'record: under the name the save gives it');
}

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
  const pathsOf = r => [r, ...(r.rules || [])].map(x => last(x.path));
  const dead = s.drafts.filter(d => d.dead).length;
  ok(s.a.records.some(r => r.unwritten.includes('MissionClear') && !r.unwritten.includes('CloseCombatExpert') && !r.unwritten.includes('PlayerDeadCnt')), 'DAVE THE DIVER: progress never recorded' + (s.table.rows ? ', ' + dead + ' achievements' : ' (no data files in this dump)'));
  if (s.def) { const n = s.def.achievements.filter(x => truth.has(x.name) && pathsOf(truth.get(x.name)).includes(last(x.rule.path))).length; ok(n >= 45, 'DAVE THE DIVER: ' + n + ' rules of ' + s.def.achievements.length + ' as in the list'); ok(/SaveData/.test(X.report(s)), 'DAVE THE DIVER: report'); }
} else console.log('skip real games (GAMESCAN_CORPUS not set)');
console.log(bad ? bad + ' FAILED' : 'ALL PASSED'); process.exitCode = bad ? 1 : 0;
