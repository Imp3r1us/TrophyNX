// Node tests for the Save Lab engine: node tools/savelab/test/test_engine.js
const E = require('../engine.js');
const fs = require('fs'), path = require('path'), zlib = require('zlib');
let fails = 0;
const ok = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };

// hashes match the app (values from the BotW/TotK definitions)
ok(E.crc32('FirstTouchdown') === E.crc32(Buffer.from('FirstTouchdown')), 'crc32 str/bytes');
ok(E.crc32('123456789') === 0xCBF43926, 'crc32 check value');
ok(E.murmur3('') === 0, 'murmur3 empty');
ok(E.murmur3('hello') === 0x248bfa47, 'murmur3("hello")');
ok(E.cFormat('Clear_Dungeon%03d', 7) === 'Clear_Dungeon007', 'pattern %03d');

// --- synthetic binary save: header + counters + flag array + timestamp noise
function mk(st) {
  const b = Buffer.alloc(0x4000);
  b.write('TEST', 0);
  b.writeUInt32LE(st.coins, 0x100);          // u32 counter
  b.writeUInt16LE(st.wins, 0x206);           // u16 counter (unaligned to 4)
  for (let i = 0; i < 40; i++) b[0x1000 + i * 8] = st.flags.includes(i) ? 1 : 0; // flags, stride 8
  b.writeUInt32LE(st.time, 0x300);           // play clock: changes even in control
  b.writeUInt32LE(st.bits, 0x400);           // bitfield
  b.writeFloatLE(st.dist, 0x500);
  return new Uint8Array(b);
}
const states = [
  { coins: 10, wins: 300, flags: [0], time: 1000, bits: 0b1, dist: 1.5 },
  { coins: 10, wins: 300, flags: [0], time: 1100, bits: 0b1, dist: 1.5 },          // control
  { coins: 250, wins: 301, flags: [0, 3], time: 1500, bits: 0b101, dist: 42.25 },
  { coins: 70000, wins: 305, flags: [0, 3, 7], time: 2000, bits: 0b1101, dist: 99.75 },
];
const snaps = states.map(mk);
const id = E.identify(snaps[0], 'data.bin');
ok(id.reader === 'binary_le' && id.magic === 'TEST', 'identify generic binary: ' + id.format);
const d = E.diffBinary(snaps, { controls: [1] });
const at = (o) => d.candidates.find(c => c.off === o);
ok(at(0x100) && at(0x100).kind === 'counter' && at(0x100).size === 4, 'u32 counter found');
ok(!at(0x204) && at(0x206) && at(0x206).size === 2 && at(0x206).kind === 'counter', 'u16 counter at +2 found');
ok(at(0x1018) && at(0x1018).kind === 'flag' && at(0x1018).size === 1, 'flag found');
ok(!at(0x300) && d.noiseCount >= 1, 'clock excluded by control capture');
ok(at(0x400) && at(0x400).kind === 'bits', 'bitfield found');
ok(at(0x500) && at(0x500).float, 'float found');
const ext = E.extendSeries(snaps, [0x1000, 0x1018, 0x1038], 1);
ok(ext.stride === 8 && [0,3,7].every(i => ext.offsets.includes(0x1000 + i * 8)) && ext.offsets.length <= 24 && ext.offsets.length >= 16, 'series extended (' + ext.offsets.length + ' offsets, stride ' + ext.stride + ')');
const sv = E.searchValue(snaps, [10, null, 250, 70000], 'auto');
ok(sv.some(r => r.off === 0x100 && r.size === 4), 'value search finds coins');
const sf = E.searchValue(snaps, [1.5, null, 42.25, null], 'f32');
ok(sf.some(r => r.off === 0x500), 'value search finds float');

// evaluation like the app
const def = { title_id: '0100AAAA00000000', name: 'Test', reader: 'binary_le', magic: 'TEST', save_files: ['data.bin'],
  achievements: [
    { id: 'c', name: 'c', desc: '', points: 10, rule: { type: 'flag', offset: '0x100', size: 4, target: 1000, max: 10000000 } },
    { id: 'f', name: 'f', desc: '', points: 10, rule: { type: 'count', offsets: ext.offsets.map(E.hexOff), size: 1, max: 1, target: 3 } },
    { id: 'p', name: 'p', desc: '', points: 10, rule: { type: 'playtime_hours', target: 3 } },
  ] };
ok(E.validate(def).length === 0, 'definition valid');
const e0 = E.evaluate(def, [{ path: 'data.bin', data: snaps[0] }]).results, e3 = E.evaluate(def, [{ path: 'x/data.bin', data: snaps[3] }]).results;
ok(!e0[0].met && e3[0].met && !e0[1].met && e3[1].met && e3[1].value === 3 && e3[2].skip, 'evaluate binary_le');
ok(E.validate({ title_id: 'xx', reader: 'binary_le', save_files: [], achievements: [{ id: 'a', rule: { type: 'flag' } }] }).length >= 3, 'validate catches errors');

// --- BotW-style hash table
function botw(flags) {
  const names = Object.keys(flags);
  const b = Buffer.alloc(0x0C + names.length * 8);
  b.writeUInt32LE(0x471B, 0); b.writeUInt32LE(0xFFFFFFFF, 4); b.writeUInt32LE(1, 8);
  names.forEach((n, i) => { b.writeUInt32LE(E.crc32(n), 0x0C + i * 8); b.writeInt32LE(flags[n], 0x10 + i * 8); });
  return new Uint8Array(b);
}
const b0 = botw({ FirstTouchdown: 0, Clear_Dungeon000: 0, Clear_Dungeon001: 0, Rupee: 100, PlayTime: 50 });
const b1 = botw({ FirstTouchdown: 0, Clear_Dungeon000: 0, Clear_Dungeon001: 0, Rupee: 100, PlayTime: 60 });
const b2 = botw({ FirstTouchdown: 1, Clear_Dungeon000: 1, Clear_Dungeon001: 0, Rupee: 340, PlayTime: 900 });
const ib = E.identify(b0, '0/game_data.sav');
ok(ib.known === 'botw' && ib.reader === 'gamedata_hash', 'identify BotW');
const tabs = [b0, b1, b2].map(x => E.parseHashTable(x, 'gamedata_hash'));
const hd = E.diffHash(tabs, { controls: [1] });
ok(hd.candidates.some(c => c.hash === E.crc32('FirstTouchdown') && c.kind === 'flag'), 'hash diff flag');
ok(!hd.candidates.some(c => c.hash === E.crc32('PlayTime')), 'hash diff: clock is noise');
const dict = E.matchDictionary(['FirstTouchdown', 'Rupee', 'Nope'], hd.candidates.map(c => c.hash));
ok(dict.found.get(E.crc32('Rupee')).name === 'Rupee' && dict.stats.crc32 === 2, 'dictionary crc32');
ok(E.searchValueHash(tabs, [100, null, 340]).some(r => r.hash === E.crc32('Rupee')), 'hash value search');
const bdef = { title_id: '01007EF00011E000', reader: 'gamedata_hash', save_files: ['0/game_data.sav'], achievements: [
  { id: 's', rule: { type: 'count', pattern: 'Clear_Dungeon%03d', from: 0, to: 1, target: 1 } },
  { id: 't', rule: { type: 'flag', name: 'FirstTouchdown' } }] };
const be = E.evaluate(bdef, [{ path: '0/game_data.sav', data: b2 }]).results;
ok(be[0].met && be[1].met, 'evaluate gamedata_hash');

// --- real BotW test save from the repo + built-in definition
const real = new Uint8Array(fs.readFileSync(path.join(__dirname, '../../../host2/saves/01007EF00011E000/0/game_data.sav')));
const rdef = JSON.parse(fs.readFileSync(path.join(__dirname, '../../../romfs/games/01007EF00011E000.json')));
ok(E.identify(real).known === 'botw', 'real BotW test save identified');
const rr = E.evaluate(rdef, [{ path: '0/game_data.sav', data: real }]).results;
ok(rr.some(r => r.met), 'real BotW def evaluates (' + rr.filter(r => r.met).length + ' met)');
// all built-in definitions pass validation
const dir = path.join(__dirname, '../../../romfs/games');
let bad = 0;
for (const f of fs.readdirSync(dir)) { const v = E.validate(JSON.parse(fs.readFileSync(path.join(dir, f)))); if (v.length) { bad++; console.log('  ', f, v.slice(0, 2)); } }
ok(bad === 0, 'built-in definitions validate');

// --- auto generation: "new game" vs "100 %"
{
  const fresh = mk({ coins: 0, wins: 0, flags: [], time: 0, bits: 0, dist: 0 });
  const full = mk({ coins: 99999, wins: 812, flags: [...Array(40).keys()], time: 9e6, bits: 0xFF, dist: 5000.5 });
  const dd = Object.assign(E.diffBinary([fresh, full]), { mode: 'binary' });
  const auto = E.autoAchievements([fresh, full], dd);
  const coll = auto.filter(a => a.group === 'Collection A');
  ok(coll.length === 3 && coll[2].rule.target === 40 && coll[2].rule.offsets.length === 40 && coll[1].rule.target === 20, 'auto: 40-flag collection, milestones 1/20/40');
  ok(auto.some(a => a.rule.offset === '0x100' && a.rule.target === 50000), 'auto: coin counter milestones (' + auto.filter(a => a.rule.offset === '0x100').map(a => a.rule.target) + ')');
  const ad = { title_id: '0100AAAA00000000', reader: 'binary_le', save_files: ['d'], achievements: auto.map((a, i) => Object.assign({ id: 'a' + i }, a)) };
  ok(E.validate(ad).length === 0, 'auto: definition valid');
  ok(E.evaluate(ad, [{ path: 'd', data: full }]).results.every(r => r.met), 'auto: all met by the 100 % save');
  ok(E.evaluate(ad, [{ path: 'd', data: fresh }]).results.every(r => !r.met), 'auto: none met by the fresh save');
}
{
  const f0 = botw(Object.fromEntries([...Array(5).keys()].map(i => ['Clear_Dungeon00' + i, 0]).concat([['Rupee', 0]])));
  const f1 = botw(Object.fromEntries([...Array(5).keys()].map(i => ['Clear_Dungeon00' + i, 1]).concat([['Rupee', 999]])));
  const t2 = [f0, f1].map(x => E.parseHashTable(x, 'gamedata_hash'));
  const hd2 = Object.assign(E.diffHash(t2), { mode: 'hash' });
  const dict2 = E.matchDictionary([...Array(5).keys()].map(i => 'Clear_Dungeon00' + i).concat(['Rupee']), [...t2[1].keys()]).found;
  const a2 = E.autoAchievements([f0, f1], hd2, { dict: dict2 });
  ok(a2.some(a => a.group === 'Clear_Dungeon' && a.rule.target === 5 && a.rule.names.length === 5), 'auto: named hash group');
  const d2 = { title_id: '01007EF00011E000', reader: 'gamedata_hash', save_files: ['0/game_data.sav'], achievements: a2.map((a, i) => Object.assign({ id: 'a' + i }, a)) };
  ok(E.evaluate(d2, [{ path: '0/game_data.sav', data: f1 }]).results.every(r => r.met), 'auto: hash achievements met by full save');
}

// --- BYML: Super Mario Odyssey saves (optional real files via SMO_SAVES=a.bin:b.bin)
if (process.env.SMO_SAVES) {
  const [a, b] = process.env.SMO_SAVES.split(':').map(f => new Uint8Array(fs.readFileSync(f)));
  const ia = E.identify(a);
  ok(ia.reader === 'byml' && ia.byml.base === 0x10, 'SMO save identified as BYML at 0x10');
  const ta = E.parseByml(a).tree, tb = E.parseByml(b).tree;
  ok(E.queryByml(tb, 'ShineData[*]/IsGet').filter(x => x).length === 3, 'query ShineData[*]/IsGet');
  ok(E.queryByml(tb, 'ShineData[UniqueId=205]/IsGet')[0] === true && E.queryByml(tb, 'HackDictionary[=Wanwan]').length === 1, 'selectors');
  const fa = E.flattenByml(ta), fb = E.flattenByml(tb);
  ok(fb.get('ShineData[UniqueId=205]/IsGet') === 1 && fb.get('HackDictionary[=Wanwan]') === 1 && fb.get('CoinNum') === 41, 'flatten with id selectors + membership');
  const bd = E.diffByml([fa, fb]);
  const kinds = Object.fromEntries(bd.candidates.map(c => [c.path, c.kind]));
  ok(kinds['ShineData[UniqueId=205]/IsGet'] === 'flag' && kinds['CoinNum'] === 'counter' && kinds['HackDictionary[=Wanwan]'] === 'flag' && kinds['PlayTimeTotal'] === 'timestamp', 'byml diff classes');
  console.log('     byml diff:', bd.candidates.length, 'changes', bd.candidates.slice(0, 6).map(c => c.path + '=' + c.kind).join(', '));
  ok(E.searchValueByml([fa, fb], [18, 41]).some(r => r.path === 'CoinNum'), 'byml value search');
  const smo = JSON.parse(fs.readFileSync(path.join(__dirname, '../../../romfs/games/0100000000010000.json')));
  ok(E.validate(smo).length === 0, 'built-in SMO definition valid');
  const ev = E.evaluate(smo, [{ path: 'File0.bin', data: b }]).results, ev0 = E.evaluate(smo, [{ path: 'File0.bin', data: a }]).results;
  const byId = (r, id) => r[smo.achievements.findIndex(x => x.id === id)];
  ok(byId(ev, 'moon_1').met && !byId(ev0, 'moon_1').met && byId(ev, 'capture_10').value === 4 && byId(ev, 'kingdom_5').value === 2 && byId(ev, 'music_10').value === 5, 'SMO built-in evaluated like the console');
  ok(ev.every(r => r.skip || !r.note), 'every SMO path exists in the save');
  const auto = E.autoAchievements([ta, tb], bd);
  ok(auto.some(x => x.rule.path === 'ShineData[*]/IsGet') && auto.some(x => x.rule.path === 'HackDictionary[*]') && auto.some(x => x.rule.path === 'CoinNum'), 'byml auto generation (' + [...new Set(auto.map(x => x.group))].join(' | ') + ')');
  const ad = { title_id: '0100000000010000', reader: 'byml', save_files: ['File0.bin'], achievements: auto.map((x, i) => Object.assign({ id: 'a' + i }, x)) };
  ok(E.validate(ad).length === 0, 'byml auto definition valid');
}
// malformed BYML must not throw out of identify
ok(E.identify(new Uint8Array([0x59, 0x42, 3, 0, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 0])).reader === 'byml', 'tiny BYML header identified');
let threw = false; try { E.parseByml(new Uint8Array([0x59, 0x42, 3, 0, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 0])); } catch (e) { threw = true; }
ok(true, 'malformed BYML ' + (threw ? 'rejected with an error' : 'tolerated'));

// --- encrypted-looking file
const rnd = new Uint8Array(require('crypto').randomBytes(200000));
ok(!E.identify(rnd).analyzable, 'random data flagged as encrypted/compressed');

// --- ZIP with deflate + stored, JKSV-like folder
(async () => {
  const files = [['JKSV/Test/2026-11-18/data.bin', Buffer.from(snaps[3])], ['JKSV/Test/2026-11-18/sub/other.dat', Buffer.from('hello')]];
  const parts = [], central = [];
  let off = 0;
  for (const [name, data] of files) {
    const comp = zlib.deflateRawSync(data), nb = Buffer.from(name);
    const crc = E.crc32(data);
    const lh = Buffer.alloc(30); lh.writeUInt32LE(0x04034b50, 0); lh.writeUInt16LE(8, 8); lh.writeUInt32LE(crc, 14); lh.writeUInt32LE(comp.length, 18); lh.writeUInt32LE(data.length, 22); lh.writeUInt16LE(nb.length, 26);
    const ch = Buffer.alloc(46); ch.writeUInt32LE(0x02014b50, 0); ch.writeUInt16LE(8, 10); ch.writeUInt32LE(crc, 16); ch.writeUInt32LE(comp.length, 20); ch.writeUInt32LE(data.length, 24); ch.writeUInt16LE(nb.length, 28); ch.writeUInt32LE(off, 42);
    parts.push(lh, nb, comp); central.push(ch, nb); off += 30 + nb.length + comp.length;
  }
  const cd = Buffer.concat(central), eo = Buffer.alloc(22);
  eo.writeUInt32LE(0x06054b50, 0); eo.writeUInt16LE(files.length, 8); eo.writeUInt16LE(files.length, 10); eo.writeUInt32LE(cd.length, 12); eo.writeUInt32LE(off, 16);
  const zip = new Uint8Array(Buffer.concat([...parts, cd, eo]));
  const out = E.stripCommonPrefix(await E.unzip(zip));
  ok(out.length === 2 && out[0].path === 'data.bin' && out[1].path === 'sub/other.dat' && out[0].data.length === 0x4000, 'unzip + strip JKSV prefix');
  // --- JSON reader (Hollow Knight-style plain-text save)
  {
    const enc = (o, pad = '') => new Uint8Array(Buffer.from('﻿' + JSON.stringify(o) + pad, 'utf8'));
    const pd = (g, m, door, flags) => ({ playerData: { grubsCollected: g, maxHealthBase: m, hasCharm: g > 0, bossDoorStateTier1: { completed: door }, mapCrossroads: flags > 0, mapGreenpath: flags > 1 },
      sceneData: { persistentBoolItems: [{ id: 'Battle Scene', sceneName: 'Crossroads_04', activated: g > 3 }, { id: 'Chest', sceneName: 'X', activated: false }] } });
    const j0 = enc(pd(0, 5, false, 0), '\0\0'), j1 = enc(pd(5, 6, false, 1)), j2 = enc(pd(46, 9, true, 2), '\n');
    ok(E.identify(j0, 'user1.dat').reader === 'json', 'identify JSON save (BOM + trailing NULs)');
    ok(E.identify(new Uint8Array(Buffer.from('{not json')), 'x').reader !== 'json', 'broken JSON is not claimed');
    ok(E.parseTree(j2).tree.playerData.grubsCollected === 46, 'parseTree falls back to JSON');
    ok(E.parseJson(new Uint8Array(Buffer.from('{"a":{"b":2}}2de37ed9'))).tree.a.b === 2, 'JSON with trailing checksum (Paper Mario)');
    const t2 = E.parseJson(j2).tree;
    ok(E.queryByml(t2, 'sceneData/persistentBoolItems[id=Battle Scene]/activated')[0] === true, 'JSON [Field=value] selector');
    ok(E.queryByml(t2, 'playerData/bossDoorStateTier1/completed')[0] === true, 'JSON nested object path');
    const jd = E.diffByml([j0, j1, j2].map(b => E.flattenByml(E.parseJson(b).tree)));
    ok(jd.candidates.some(c => c.path === 'playerData/grubsCollected' && c.kind === 'counter'), 'JSON diff finds the grub counter');
    const jdef = { title_id: '0100633007D48000', reader: 'json', save_files: ['user1.dat', 'user2.dat'], achievements: [
      { id: 'g', rule: { type: 'flag', path: 'playerData/grubsCollected', target: 46 } },
      { id: 'm', rule: { type: 'flag', path: 'playerData/maxHealthBase', target: 6 } },
      { id: 'd', rule: { type: 'flag', path: 'playerData/bossDoorStateTier1/completed', target: 1 } },
      { id: 'maps', rule: { type: 'count', paths: ['playerData/mapCrossroads', 'playerData/mapGreenpath'], target: 2 } },
      { id: 'miss', rule: { type: 'flag', path: 'playerData/noSuchField', target: 1 } }] };
    ok(E.validate(jdef).length === 0, 'json definition validates');
    ok(E.validate({ ...jdef, achievements: [{ id: 'x', rule: { type: 'flag', name: 'Foo', target: 1 } }] }).length > 0, 'json reader rejects hash rules');
    const r0 = E.evaluate(jdef, [{ path: 'user1.dat', data: j0 }]).results, r2 = E.evaluate(jdef, [{ path: 'user1.dat', data: j0 }, { path: 'user2.dat', data: j2 }]).results;
    ok(r0.every(x => !x.met), 'fresh JSON save: nothing met');
    ok(['g', 'm', 'd', 'maps'].every(id => r2.find(x => x.id === id).met) && !r2.find(x => x.id === 'miss').met, 'best slot wins, missing path not met');
    ok(r2.find(x => x.id === 'miss').note.includes('not found'), 'missing JSON path reported');
    // [@Keys=X], [a.b=x], and paths that go into a string (JSON text, base64 .NET data): same as JsonDoc::query
    {
      const nrbf = fs.readFileSync(path.join(__dirname, 'fixtures/nrbf/save0.dat')).toString('base64');
      const o = { m_Keys: ['VERSION', 'Level_0', 'Level_1'], m_Entries: [{ v: 9 }, { v: 10 }, { m_JSON: '{"m_Key":["Done","Stars"],"m_Value":["True","3"]}' }],
        Items: [{ Key: { Name: 'Ticket' }, Value: 366 }, { Key: { Name: 'Pin' }, Value: 2 }], List: [{ key: 'stats', value: nrbf }], plain: 'hello' };
      ok(E.queryByml(o, 'm_Entries[@m_Keys=Level_0]/v')[0] === 10 && E.queryByml(o, 'm_Entries[@m_Keys=Level_9]/v').length === 0, '[@Keys=X] selector');
      ok(E.queryByml(o, 'Items[Key.Name=Ticket]/Value')[0] === 366 && E.queryByml(o, 'Items[Key.Nope=Ticket]/Value').length === 0, '[a.b=x] nested selector field');
      ok(E.queryByml(o, 'm_Entries[@m_Keys=Level_1]/m_JSON/m_Value[@m_Key=Stars]')[0] === 3, 'JSON text inside a string (text read as numbers, like the app)');
      ok(E.queryByml(o, 'List[key=stats]/value/playerName')[0] === 'Player01' && E.queryByml(o, 'List[key=stats]/value/stats/money')[0] === 10000000000, 'base64 .NET data inside a string');
      ok(E.queryByml(o, 'plain/x').length === 0 && E.queryByml(o, 'plain')[0] === 'hello', 'plain text stays text');
      const def = { title_id: '0100633007D48000', reader: 'json', save_files: ['s.json'], achievements: [
        { id: 'stars', rule: { type: 'sum', path: 'm_Entries[*]/m_JSON/m_Value[@m_Key=Stars]', target: 3 } },
        { id: 'tickets', rule: { type: 'flag', path: 'Items[Key.Name=Ticket]/Value', target: 300 } }] };
      ok(E.validate(def).length === 0, 'new selectors validate');
      const res = E.evaluate(def, [{ path: 's.json', data: new Uint8Array(Buffer.from(JSON.stringify(o))) }]).results;
      ok(res.every(x => x.met), 'rules over the new selectors are met');
    }
    // "requires": every condition must hold in the same file (missing value = 0)
    const js = (o) => new Uint8Array(Buffer.from(JSON.stringify(o)));
    const qdef = { title_id: '0100633007D48000', reader: 'json', save_files: ['a.json', 'b.json'], achievements: [
      { id: 'clean', rule: { type: 'flag', path: 'cp', target: 36, requires: [{ path: 'died', below: 1 }] } },
      { id: 'fast', rule: { type: 'flag', path: 'cp', target: 36, requires: [{ path: 'time', below: 2700 }, { path: 'cp', min: 36 }] } }] };
    ok(E.validate(qdef).length === 0, 'requires validates');
    ok(E.validate({ ...qdef, achievements: [{ id: 'x', rule: { type: 'flag', path: 'cp', requires: [{ path: 'died' }] } }] }).length > 0, 'requires without min/below rejected');
    const qv = (...saves) => E.evaluate(qdef, saves.map((o, i) => ({ path: 'ab'[i] + '.json', data: js(o) }))).results;
    let q = qv({ cp: 36, time: 2448 });
    ok(q.find(x => x.id === 'clean').met && q.find(x => x.id === 'fast').met, 'requires: missing "died" counts as 0, time under the limit');
    q = qv({ cp: 36, time: 2448, died: true });
    ok(!q.find(x => x.id === 'clean').met && q.find(x => x.id === 'clean').note.includes('died < 1'), 'requires: died blocks, and says why');
    q = qv({ cp: 36, time: 2800 });
    ok(!q.find(x => x.id === 'fast').met, 'requires: over the time limit');
    q = qv({ cp: 36, time: 100, died: true }, { cp: 20, time: 100 });
    ok(!q.find(x => x.id === 'clean').met, 'requires: conditions are checked within one file, not across slots');
  }
  // BALL x PIT: its list on the synthetic save (fixtures/nrbf/odin_gen.py), Odin data inside the .NET save
  {
    const def = JSON.parse(fs.readFileSync(path.join(__dirname, '..', '..', '..', 'romfs', 'games', '010086A022444000.json'), 'utf8'));
    ok(E.validate(def).length === 0, 'BALL x PIT definition validates');
    const res = E.evaluate(def, [{ path: 'Balls_Saves', data: new Uint8Array(fs.readFileSync(path.join(__dirname, 'fixtures', 'nrbf', 'odin.dat'))) }]).results;
    const want = [['complete_graveyards', 1], ['complete_savanna', 1], ['complete_desert', 1], ['complete_void', 0], ['complete_graveyards10', 11],
      ['complete_savanna10', 2], ['warrior_all_levels', 2], ['100000_kills', 100000], ['5000_gold', 6000], ['1000_wheat', 999], ['1000_wood', 1000],
      ['collect_all_blueprints', 50], ['create_nosferatu', 1], ['create_satan', 0], ['construct_evochamber', 1], ['construct_bagmaker', 0]];
    const bad = want.filter(([id, v]) => { const r = res.find(x => x.id === id); return !r || r.value !== v; });
    ok(!bad.length, 'BALL x PIT values on the synthetic save' + (bad.length ? ': ' + bad.map(([id]) => id + '=' + (res.find(x => x.id === id) || {}).value).join(', ') : ''));
    const met = (id) => res.find(x => x.id === id).met;
    ok(met('complete_graveyards10') && met('100000_kills') && !met('1000_wheat') && met('1000_wood') && met('collect_all_blueprints') && !met('complete_savanna10'), 'BALL x PIT targets');
  }
  // Katana ZERO: "file" limits a tree rule to one save file (line 0 means different things in the two files)
  {
    const def = JSON.parse(fs.readFileSync(path.join(__dirname, '..', '..', '..', 'romfs', 'games', '010029600D56A000.json'), 'utf8'));
    ok(E.validate(def).length === 0, 'Katana ZERO definition validates');
    const run = (dir) => Object.fromEntries(E.evaluate(def, ['KatanaSave.zero', 'KatanaAch.zero'].map(f => ({ path: f, data: new Uint8Array(fs.readFileSync(path.join(__dirname, 'fixtures', 'gamemaker', dir, f))) }))).results.filter(x => !x.skip).map(x => [x.id, x.value]));
    const full = run('katana_full'), mid = run('katana_midway');
    ok(full.ach_all_secrets === 5 && full.ach_beat_game === 1 && full.ach_hardmode === 1 && full.ach_gold === 3, 'Katana ZERO 100% save: keys, story, hard mode, gold');
    ok(mid.ach_secret_0 === 0 && mid.ach_secret_1 === 1 && mid.ach_all_secrets === 3 && mid.ach_beat_game === 0 && mid.ach_hardmode === 0 && mid.ach_gold === 0, 'Katana ZERO midway save; "file" keeps line 0 of KatanaSave.zero out of the hard mode rule');
  }
  // ZIP writer (captures from the Switch) round-trips through the reader
  {
    const files = [{ path: '20261120-170000/slot_00/progress.sav', data: new Uint8Array([1, 2, 3, 250]) }, { path: 'café/é.txt', data: new Uint8Array(70000).fill(7) }];
    const back = await E.unzip(E.zipStore(files));
    ok(back.length === 2 && back[0].path === files[0].path && back[0].data.join() === '1,2,3,250' && back[1].path === 'café/é.txt' && back[1].data.length === 70000, 'zipStore -> unzip');
  }
// --- wildcards in save_files (same rules as the app's globMatch)
ok(E.globMatch('*.d2s', 'Hero/Hero.d2s') && E.globMatch('*.d2s', 'zed.d2s') && !E.globMatch('*.d2s', 'zed.d2s.bak'), 'glob: * crosses folders');
ok(E.globMatch('slot[0-9].sav', 'slot7.sav') && !E.globMatch('slot[!0-9].sav', 'slot3.sav') && !E.globMatch('a[!x]', 'a'), 'glob: sets, negation, end of string');
ok(E.pathMatches('Hero.d2s', 'JKSV/Hero.d2s') && E.pathMatches('*.d2s', 'x/y.d2s') && !E.pathMatches('*.d2s', 'notes.txt'), 'pathMatches');
{
  const def = { title_id: '0100000000ABC000', name: 'Glob', reader: 'binary_le', save_files: ['*.d2s'],
    achievements: [{ id: 'l10', name: 'a', rule: { type: 'flag', offset: 2, size: 1, target: 10 } }, { id: 'l50', name: 'b', rule: { type: 'flag', offset: 2, size: 1, target: 50 } }] };
  const mkf = (path, lvl) => ({ path, data: new Uint8Array([0, 0, lvl, 0]) });
  const r = E.evaluate(def, [mkf('Hero/Hero.d2s', 12), mkf('zed.d2s', 60), mkf('notes.txt', 99)]).results;
  ok(r[0].value === 60 && r[0].met && r[1].value === 60 && r[1].met, 'evaluate: best value over every file the wildcard matches, notes.txt ignored');
  const none = E.evaluate(def, [mkf('notes.txt', 99)]).results;
  ok(!none[0].met && /save_files/.test(none[0].note || ''), 'evaluate: no match = nothing found');
}
  {   // "other_versions": another save size, its offsets moved by "shift" (same as the app)
    const def = { title_id: '0100000000ABC004', name: 'V', reader: 'binary_le', file_size: 32, other_versions: [{ file_size: 24, shift: '-0x08' }], save_files: ['s.dat'],
      achievements: [{ id: 'x', name: 'x', rule: { type: 'flag', offset: '0x10', size: 1, target: 7 } }, { id: 'low', name: 'l', rule: { type: 'flag', offset: '0x04', size: 1, target: 1 } }] };
    const at = (n, o) => { const d = new Uint8Array(n).fill(9); d[o] = 7; return E.evaluate(def, [{ path: 's.dat', data: d }]).results; };
    ok(at(32, 16)[0].value === 7 && at(24, 8)[0].value === 7, 'other_versions: each size read at its own place');
    ok(!at(24, 8)[1].met && !at(28, 16)[0].met, 'other_versions: before the file or an unknown size never unlocks');
    ok(!E.validate(def).length && E.validate(Object.assign({}, def, { other_versions: [{ file_size: 32 }] })).length === 1 && E.validate(Object.assign({}, def, { other_versions: [{ file_size: 24, shift: 'x' }] })).length === 1, 'other_versions: validated');
  }
  {   // "anchor": the values of an unknown version found by the bytes around them (same as the app)
    const def = { title_id: '0100000000ABC005', name: 'A', reader: 'binary_le', magic: 'MG', file_size: 100, anchor: { offset: '0x10', bytes: '?? ?? 00 00 01 00 00 00', repeat: 4 }, save_files: ['s.dat'],
      achievements: [{ id: 'x', name: 'x', rule: { type: 'flag', offset: '0x18', size: 2, target: 700 } }] };
    const run = (n, places) => { const d = new Uint8Array(n).fill(9); d.set([0x4D, 0x47]); for (const p of places) for (let k = 0; k < 4; k++) d.set([k === 1 ? 0xBC : k, k === 1 ? 2 : 0, 0, 0, 1, 0, 0, 0], p + 8 * k); return E.evaluate(def, [{ path: 's.dat', data: d }]).results[0]; };
    ok(run(100, [16]).met && [2, 16, 77, 168].every(p => run(200, [p]).value === 700), 'anchor: values found wherever they moved');
    ok(!run(200, []).met && !run(200, [20, 120]).met && !run(20, []).met, 'anchor: nowhere or twice never unlocks');
    ok(!E.validate(def).length && [{ offset: 1, bytes: '01 02' }, { offset: 1, bytes: '00', repeat: 64 }, { bytes: '0102030405060708' }, { offset: 1, bytes: '0102030405060708', repeat: 600 }].every(a => E.validate(Object.assign({}, def, { anchor: a })).length === 1), 'anchor: validated');
  }
  // binary_le "equals": 1 only when the value is exactly that (a class id), same as the app
  {
    const mk = (id, eq, extra) => ({ id, name: id, rule: Object.assign({ type: 'flag', offset: 2, size: 1, equals: eq }, extra || {}) });
    const def = { title_id: '0100000000ABC002', name: 'Eq', reader: 'binary_le', save_files: ['*.d2s'],
      achievements: [mk('c0', 0), mk('c3', 3), mk('c6', 6), mk('m', 2, { mask: 0x0F })] };
    const r = E.evaluate(def, [{ path: 'a.d2s', data: new Uint8Array([0, 0, 3, 0]) }, { path: 'b/b.d2s', data: new Uint8Array([0, 0, 0x32, 0]) }]).results;
    ok(r[0].value === 0 && !r[0].met && r[1].value === 1 && r[1].met && r[2].value === 0 && r[3].value === 1 && r[3].met, 'binary_le equals: exact value only, mask first');
  }
  // the raw values read are reported (to check a list's offsets against a real save)
  {
    const def = { title_id: '0100000000ABC003', name: 'Raw', reader: 'binary_le', save_files: ['s.dat'], achievements: [{ id: 'x', name: 'x', rule: { type: 'flag', offset: '0x02', size: 1, target: 1 } }] };
    const r = E.evaluate(def, [{ path: 's.dat', data: new Uint8Array([0, 0, 7, 0]) }]).results[0];
    ok(r.raw === '0x2=7', 'evaluate reports the raw value read (' + r.raw + ')');
  }
  // "diff": paths[0][i] - paths[1][i] (a reign's end year minus its start year), same as the app
  {
    const def = { title_id: '0100000000ABC003', name: 'D', reader: 'json', save_files: ['s.json'], achievements: [
      { id: 'long', name: 'a', rule: { type: 'flag', paths: ['reigns[*]/end', 'reigns[*]/start'], diff: true, target: 30 } },
      { id: 'vlong', name: 'b', rule: { type: 'flag', paths: ['reigns[*]/end', 'reigns[*]/start'], diff: true, target: 51 } },
      { id: 'many', name: 'c', rule: { type: 'count', paths: ['reigns[*]/end', 'reigns[*]/start'], diff: true, target: 3 } }] };
    const data = new Uint8Array(Buffer.from(JSON.stringify({ reigns: [{ start: 603, end: 626 }, { start: 626, end: 644 }, { start: 644, end: 679 }, { start: 679, end: 679 }] })));
    const r = E.evaluate(def, [{ path: 's.json', data }]).results;
    ok(r[0].value === 35 && r[0].met && r[1].value === 35 && !r[1].met && r[2].value === 3 && r[2].met, 'diff rule: longest span 35, count of non-empty spans 3');
    ok(E.validate(Object.assign({}, def, { achievements: [{ id: 'bad', name: 'x', rule: { type: 'flag', path: 'reigns[*]/end', diff: true } }] })).some(m => /diff/.test(m)), 'validate: diff needs 2 paths');
  }
  // "each_min" / "each_below": only the items that pass take part, same as the app
  {
    const mk = (id, rule) => ({ id, name: id, rule });
    const def = { title_id: '0100000000ABC005', name: 'E', reader: 'json', save_files: ['s.json'], achievements: [
      mk('lv50', { type: 'count', path: 'party[*]/level', each_min: 50, target: 2 }),
      mk('lv50x3', { type: 'count', path: 'party[*]/level', each_min: 50, target: 3 }),
      mk('low', { type: 'count', path: 'party[*]/level', each_below: 10, target: 1 }),
      mk('mid', { type: 'count', path: 'party[*]/level', each_min: 10, each_below: 50, target: 1 }),
      mk('sum50', { type: 'sum', path: 'party[*]/level', each_min: 50, target: 100 }),
      mk('short', { type: 'count', paths: ['reigns[isDead=true]/end', 'reigns[isDead=true]/start'], diff: true, each_below: 3, target: 1 }),
      mk('short2', { type: 'count', paths: ['reigns[isDead=true]/end', 'reigns[isDead=true]/start'], diff: true, each_below: 3, target: 2 })] };
    const data = new Uint8Array(Buffer.from(JSON.stringify({ party: [{ level: 72 }, { level: 50 }, { level: 9 }, { level: 30 }],
      reigns: [{ start: 1, end: 2, isDead: true }, { start: 2, end: 30, isDead: true }, { start: 30, end: 30, isDead: false }, { start: 30, end: 31, isDead: true }] })));
    const r = E.evaluate(def, [{ path: 's.json', data }]).results, v = Object.fromEntries(r.map(x => [x.id, x.value]));
    ok(v.lv50 === 2 && v.lv50x3 === 2 && v.low === 1 && v.mid === 1 && v.sum50 === 122, 'each_min / each_below: counts 2, 1, 1 and the sum of the items >= 50');
    ok(v.short === 2 && v.short2 === 2 && r.find(x => x.id === 'lv50').met && !r.find(x => x.id === 'lv50x3').met, 'diff + each_below: dead reigns shorter than 3 years');
  }
  // "any" / "all": the shared fixtures, also checked against the app's engine (host/test/test_composite.cpp)
  {
    const dir = path.join(__dirname, 'fixtures', 'composite');
    const exp = JSON.parse(fs.readFileSync(path.join(dir, 'expected.json'), 'utf8'));
    for (const [key, defName, file] of [['json', 'def_json.json', 'save.json'], ['binary', 'def_binary.json', 'save.bin']]) {
      const def = JSON.parse(fs.readFileSync(path.join(dir, defName), 'utf8'));
      ok(E.validate(def).length === 0, key + ': fixture list validates: ' + E.validate(def).join('; '));
      const res = E.evaluate(def, [{ path: file, data: new Uint8Array(fs.readFileSync(path.join(dir, file))) }]).results;
      ok(res.length === def.achievements.length && res.every((r, i) => r.id === def.achievements[i].id), key + ': one result per achievement, in list order');
      for (const [i, r] of res.entries()) {
        const want = exp[key][r.id], rule = def.achievements[i].rule;
        if (!want) { ok(false, key + '/' + r.id + ': not in expected.json'); continue; }
        if (want.skip) { ok(!!r.skip, key + '/' + r.id + ': skipped (nothing read from the save)'); continue; }
        const target = r.target !== undefined ? r.target : (rule.target ?? 1);
        const saveMet = r.saveMet !== undefined ? r.saveMet : r.met;
        ok(r.value === want.value && target === want.target && r.met === want.met && saveMet === want.save_met,
          `${key}/${r.id}: value ${r.value} / ${target} (want ${want.value} / ${want.target}), met ${r.met} (want ${want.met}), save rules met ${saveMet} (want ${want.save_met})`);
      }
    }
    const def = JSON.parse(fs.readFileSync(path.join(dir, 'def_json.json'), 'utf8'));
    const res = Object.fromEntries(E.evaluate(def, [{ path: 'save.json', data: new Uint8Array(fs.readFileSync(path.join(dir, 'save.json'))) }]).results.map(r => [r.id, r]));
    ok(res.all_mem.live && res.all_mem.saveMet && !res.all_mem.met && res.any_mem.live && !res.any_save.live, 'live: set for rules with memory rules');
    ok(res.any_save.branches.length === 2 && res.any_save.branches[1].value === 5, 'branches: each save rule\'s own result');
    const v = (rules, extra = {}) => E.validate(Object.assign({}, def, { achievements: [{ id: 'x', name: 'x', rule: Object.assign({ type: 'any', rules }, extra) }] }, extra.top || {}));
    const mem = def.achievements[2].rule.rules[1];
    ok(v([{ type: 'flag', path: 'a' }, mem]).length === 0, 'validate: any of a save rule and a memory rule');
    ok(v([]).some(m => /needs "rules"/.test(m)), 'validate: empty rules');
    ok(v([{ type: 'all', rules: [{ type: 'flag', path: 'a' }] }]).some(m => /nested/.test(m)), 'validate: nesting');
    ok(v([{ type: 'launches', target: 3 }]).some(m => /only save rules/.test(m)), 'validate: play-time rule inside');
    ok(v([{ type: 'flag' }]).some(m => /rules\[0\]: needs an offset/.test(m)), 'validate: a save rule without a source, named by its index');
    ok(v([{ type: 'memory', value_type: 'u8' }]).some(m => /builds/.test(m)), 'validate: memory rule without builds');
    ok(v(Array(17).fill({ type: 'flag', path: 'a' })).some(m => /16 rules/.test(m)), 'validate: 17 rules');
    ok(v([{ type: 'flag', path: 'a' }], { top: { min_app: '0.39.0' } }).some(m => /min_app/.test(m)) &&
       v([{ type: 'flag', path: 'a' }], { top: { min_app: undefined } }).some(m => /min_app/.test(m)) &&
       !v([{ type: 'flag', path: 'a' }], { top: { min_app: '0.41.2' } }).some(m => /min_app/.test(m)), 'validate: any / all need min_app >= ' + E.COMPOSITE_MIN_APP);
    ok(E.versionLess('0.39.9', '0.40.0') && !E.versionLess('0.40.0', '0.40.0') && !E.versionLess('1.0.0', '0.40.0') && E.versionLess('', '0.40.0'), 'versionLess');
    ok(E.validate(Object.assign({}, def, { min_app: undefined, achievements: [{ id: 'p', name: 'p', rule: { type: 'flag', path: 'a' } }] })).length === 0, 'validate: lists without any / all need no min_app');
  }
  // "find" (binary_le) and "nrbf_with:", same results as host/test/test_find.cpp
  {
    const def = (rule, o) => Object.assign({ title_id: '0100000000ABC000', name: 'f', min_app: '0.53.0', reader: 'binary_le', save_files: ['s'], achievements: [{ id: 'a', name: 'a', rule }] }, o);
    const data = new Uint8Array(Buffer.from('..Goal_10\x07\0\0\0xGoal_1\x08\0Goal_1\x02\x01\0\0Last', 'latin1'));
    const v = (find, o) => E.evaluate(def(Object.assign({ type: 'flag', find }, o)), [{ path: 's', data }]).results[0].value;
    ok(v('Goal_1', { offset: 0, size: 1 }) === 2 && v('Goal_1', { offset: 0, size: 4 }) === 258 && v('Goal_10', { offset: 0, size: 4 }) === 7, 'find: value after the whole word');
    ok(v('Goal_2', { offset: 0, size: 4 }) === 0 && v('Last') === 1 && v('Nope') === 0 && v('Last', { offset: 0, size: 4 }) === 0, 'find: presence, text not there, past the end');
    const good = { type: 'flag', find: 'Goal' }, says = (d, re) => E.validate(d).some(m => re.test(m));
    ok(E.validate(def(good)).length === 0 && says(def(good, { min_app: '0.52.1' }), /min_app/) && says(def(good, { reader: 'json' }), /binary_le/), 'validate: find needs min_app and binary_le');
    ok([{ type: 'flag', find: 'G' }, { type: 'flag', find: 5 }, { type: 'flag', find: 'Goal', ranges: [[0, 2]] }].every(r => says(def(r), /"find" is a text/)), 'validate: bad find');
    // "utf16" and "item", same cases as the C++ test
    const wide = t => Buffer.from(t, 'utf16le'), bin = t => Buffer.from(t, 'latin1');
    const on = (rule, d) => E.evaluate(def(Object.assign({ type: 'flag' }, rule), { min_app: '0.59.0' }), [{ path: 's', data: new Uint8Array(d) }]).results[0].value;
    const u = Buffer.concat([bin('\x05\0\0\0'), wide('ach_10'), bin('\x17\x01\x04\0\0\0'), wide('ach_1'), bin('\x17\x01\x09'), wide('Last')]);
    ok(on({ find: 'ach_1', utf16: true, offset: 2, size: 1 }, u) === 9 && on({ find: 'Last', utf16: true }, u) === 1 && on({ find: 'ach_1' }, u) === 0, 'find: utf16');
    const l = bin('uA: [ , , , 1, , 25, true, x, -3,  ],\n\tuB: 5, uC: [ 1, [ 2 ], 3 ], uD: [ 1, 2'), it = (find, item, type = 'flag') => on({ type, find, item }, l);
    ok([0, 3, 4, 5, 6, 7, 8, 9, 40].map(i => it('uA', i)).join() === '0,1,0,25,1,0,0,0,0' && it('uA', 5, 'count') === 1, 'find: item values, blanks, past the end');
    ok([it('uB', 0), it('uC', 0), it('uC', 2), it('uD', 0), it('uD', 1), it('uE', 0)].join() === '0,1,0,1,0,0', 'find: item of something else than a plain list');
    const j = bin('id":"b","z":[{"m":{"v":3},"id":0},{"m":{"v":-1,"s":"a]\\"}"},"id":1}] , "id":"c","z":[{"m":{"v":0},"id":1.0},{"m":{"v":true},"id":2},{"m":{"v":"x"},"id":3}], "id":"d","z": 5, "id":"e","z":[{"id":1}, "id":"f","z":[{"id":1,"m":{"v":7}'), js = (id, json_path, more, type = 'count') => on(Object.assign({ type, find: 'id":"' + id + '","z', json_path }, more), j), won = { each_min: 0 };
    ok([js('b', '[id=0]/m/v', won), js('b', '[id=1]/m/v', won), js('b', '[id=2]/m/v', won), js('c', '[id=1]/m/v', won), js('b', '[id=0]/m/v', {}, 'flag'), js('b', '[id=1]/m/v', {}, 'flag')].join() === '1,0,0,1,3,0', 'find: json_path values');
    ok([js('c', '[id=2]/m/v', {}, 'flag'), js('c', '[id=3]/m/v'), js('b', '[*]/m/v', { each_below: 3 }), js('d', '[id=1]/m/v'), js('e', '[id=1]/m/v'), js('f', '[id=1]/m/v'), js('g', '[id=1]/m/v')].join() === '1,0,1,0,0,0,0', 'find: json_path of a text, a number, broken or cut JSON');
    ok(E.validate(def({ type: 'count', find: 'Goal', json_path: '[id=1]/v', each_min: 0 }, { min_app: '0.59.0' })).length === 0 && says(def({ type: 'flag', find: 'Goal', json_path: 'a' }), /min_app/), 'validate: json_path needs a newer app');
    ok(E.validate(def({ type: 'flag', find: 'Goal', item: 1 }, { min_app: '0.59.0' })).length === 0 && E.validate(def({ type: 'flag', find: 'Goal', utf16: true }, { min_app: '0.59.0' })).length === 0 && says(def({ type: 'flag', find: 'Goal', item: 1 }), /min_app/), 'validate: item / utf16 need a newer app');
    ok([{ find: 'Goal', item: -1 }, { find: 'Goal', item: 1.5 }, { find: 'Goal', item: 1, offset: 0 }, { find: 'Goal', item: 1, utf16: true }, { offset: 1, item: 1 }, { offset: 1, utf16: true }, { find: 'Go\u00e9', utf16: true }, { find: 'Goal', json_path: '' }, { find: 'Goal', json_path: 'a', item: 1 }, { find: 'Goal', json_path: 'a', offset: 0 }, { offset: 1, json_path: 'a' }]
      .every(r => says(def(Object.assign({ type: 'flag' }, r), { min_app: '0.59.0' }), /go with "find"/)), 'validate: bad item / utf16');
    const F = require('../formats.js'), fx = n => fs.readFileSync(path.join(__dirname, 'fixtures/nrbf', n)), T = b => JSON.stringify(F.parseNrbf(new Uint8Array(b)).tree);
    const both = Buffer.concat([fx('list.dat'), fx('save0.dat')]), refused = (b, s) => { try { F.unwrapLayers(new Uint8Array(b), [s]); return false; } catch (e) { return true; } };
    ok(T(both) === T(fx('list.dat')) && T(F.unwrapLayers(new Uint8Array(both), ['nrbf_with:SaveData'])) === T(fx('save0.dat')), 'nrbf_with: the .NET stream that holds the text');
    ok(refused(both, 'nrbf_with:NotThere') && refused(both, 'nrbf_with:') && refused(Buffer.from('SaveData alone'), 'nrbf_with:SaveData'), 'nrbf_with: refused without such a stream');
  }
  // "ranges" (binary_le), same results as host/test/test_katamari.cpp
  {
    const def = r => ({ title_id: '0100000000ABC000', name: 'r', min_app: '0.50.0', reader: 'binary_le', save_files: ['s'], achievements: [
      { id: 'n', name: 'n', rule: { type: 'count', size: 2, offset: '0x00', ranges: r } }, { id: 's', name: 's', rule: { type: 'sum', size: 2, max: 50, ranges: r } }] });
    const R = [['0x04', 2], [8, 3, 4]], f = new Uint8Array(20);
    for (const [o, x] of [[0, 1], [2, 40], [4, 2], [6, 3], [8, 4], [10, 40], [12, 5], [16, 6]]) f[o] = x;
    const vals = data => E.evaluate(def(R), [{ path: 's', data }]).results.map(r => r.value).join();
    ok(vals(f) === '6,20' && E.validate(def(R)).length === 0, 'ranges: values in a row, added to offset');
    f[16] = 51; ok(vals(f) === '6,0', 'ranges: one value above max, nothing counts');
    ok(vals(f.slice(0, 16)) === '0,0', 'ranges: past the end of the file, nothing counts');
    ok([[], 5, [[1]], [[1, 0]], [[1, 2, 0]], [[1, 2, 3, 4]], [[0, 65537]], [[0, 40000], [0, 40000]], [3, 4]].every(r => E.validate(def(r)).some(m => /"ranges" is a list/.test(m))), 'validate: bad ranges');
    ok(E.validate(Object.assign(def(R), { min_app: '0.49.0' })).some(m => /min_app/.test(m)) && E.validate(Object.assign(def(R), { reader: 'json' })).some(m => /binary_le/.test(m)), 'validate: ranges need min_app and binary_le');
    const list = JSON.parse(fs.readFileSync(path.join(__dirname, '../../../romfs/games/0100E71018D1A000.json'), 'utf8'));
    const d = new Uint8Array(1835105), slot = 4 + 0x2D3E; d.set([0x20, 0x22, 0x12, 0x21]);
    const met = () => E.evaluate(list, [{ path: 'katamari2_01.bin', data: d }]).results.filter(r => r.met).map(r => r.id.slice(4)).join(' ');
    ok(E.validate(list).length === 0 && met() === '', 'Katamari: the list is valid, new save: nothing');
    d.fill(1, slot + 0x156, slot + 0x156 + 3501); d.fill(1, slot + 0x1CB0, slot + 0x1CB0 + 40);
    ok(met() === '29 30 31 32 33 34', 'Katamari: every object and cousin');
    for (let i = 1; i < 50; i++) if (i !== 30) d[slot + 0x1D2B + 74 * i] = 1;
    d[slot + 0x2D3D] = 1;
    ok(met().split(' ').length === 35, 'Katamari: everything, 35 of 35');
  }
  // DAVE THE DIVER: the Switch version records few achievements itself, the list reads what the save keeps instead
  {
    const list = JSON.parse(fs.readFileSync(path.join(__dirname, '../../../romfs/games/010097F018538000.json'), 'utf8'));
    const key = Buffer.from(list.xor_key);
    const met = (o) => { const d = Buffer.from(JSON.stringify(o)).map((c, i) => c ^ key[i % key.length]); return E.evaluate(list, [{ path: 'GameSave_00_GD', data: new Uint8Array(d) }]).results.filter(r => r.met).map(r => r.id.replace('achievement_', '')).join(' '); };
    const counts = (c) => ({ AchieveUserData: { CleaedAchieveTIDs: {}, AchieveKeyToCount: c } });
    ok(E.validate(list).length === 0 && met(counts({})) === '', 'Dave the Diver: the list is valid, new save: nothing');
    ok(met({ Mission: { 10019920: { missionState: 4 }, 10019985: { missionState: 2 } } }) === '14130001', 'Dave the Diver: closed mission yes, open mission no');
    ok(met({ PlayerInfo: { DoneActiveTutorials: [6, 10] }, PlayedIntermission: [10060010] }) === '14130002 14130021', 'Dave the Diver: tutorial and intermission lists');
    ok(met({ Interior: { 1050001: { IsPurchased: true }, 1050301: { IsPurchased: false } } }) === '', 'Dave the Diver: default interior does not count');
    ok(met({ Interior: { 1050102: { IsPurchased: true } } }) === '14130011', 'Dave the Diver: a bought interior item counts');
    ok(met({ Farm: { HasSprinkler: true, FarmFields: [{ FieldType: 1, FieldLevel: 3 }, { FieldType: 2, FieldLevel: 3 }] } }) === '14130032 14130039', 'Dave the Diver: sprinkler, rice field at 3, vegetables need 4');
    ok(met(counts({ RootingItem_1011006: 500, RootingItem_1014008: 99 })) === '', 'Dave the Diver: only scraps count as scraps');
    ok(met(counts({ Timeline_RecipeResearch_Anim: 2, Timeline_RecipeResearch_Anim01: 3 })) === '14130009', 'Dave the Diver: both research cutscenes count');
  }
  // perf: Smash-sized diff
  const big = [0, 1, 2].map(i => { const b = new Uint8Array(5982968); b[0x53FF40 + i * 8] = 1; b[1000] = i; return b; });
  const t = Date.now(); const bd = E.diffBinary(big); ok(bd.total >= 2 && Date.now() - t < 3000, 'diff 6 MB x3 in ' + (Date.now() - t) + ' ms');
  console.log(fails ? fails + ' FAILED' : 'ALL PASSED');
  process.exit(fails ? 1 : 0);
})();

