// Tests of the gvas / nrbf format modules: node tools/savelab/test/test_formats.js
// Cross-check with the app's readers (same tree on both sides):
//   /tmp/test_formats --dump /tmp/dump [files...]   (host/test/test_formats.cpp)
//   CPP_DUMP=/tmp/dump node tools/savelab/test/test_formats.js [files...]
const E = require('../engine.js');
const fs = require('fs'), path = require('path');
let fails = 0;
const ok = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
const fx = path.join(__dirname, 'fixtures');
const load = (f) => new Uint8Array(fs.readFileSync(path.join(fx, f)));
const one = (tree, p) => { const v = E.queryByml(tree, p); return v && v.length === 1 ? v[0] : undefined; };

// ---- GVAS
const s1 = load('gvas/Slot1.sav');
const id = E.identify(s1);
ok(id.reader === 'gvas' && /Unreal Engine 4\.27\.2/.test(id.format), 'identify: GVAS, engine version');
const t1 = E.parseTree(s1).tree;
ok(E.parseTree(s1).reader === 'gvas', 'parseTree picks the gvas module');
ok(one(t1, 'u8_test') === 129 && one(t1, 'i8_test') === -123 && one(t1, 'int32_test') === -2147483647 && one(t1, 'uint32_test') === 4294967294, 'integer properties');
ok(one(t1, 'f_property') === 3.14159 && one(t1, 'd_property') === 3.14159265358979 && one(t1, 'str_property') === 'Hello world', 'float / double / string');
ok(one(t1, 'struct_property/test_field') === 12345 && E.queryByml(t1, 'array_of_structs[*]/test_field').length === 2, 'structs and arrays of structs');
const af = E.parseTree(load('gvas/assert_failed.sav')).tree;
ok(one(af, 'Achievements/Ironman_95_5DB8DC864790570EF83371B36654A0D2') === true, 'bool in nested struct');
ok(E.queryByml(af, 'Achievements/BooksCollected_91_CA78AEE9434D1D051FE547B257A574FB[=E_Books::NewEnumerator0]').length === 1, 'enum array membership');
ok(E.queryByml(E.parseTree(load('gvas/tagcontainer.sav')).tree, 'TagTest[=Character.Appearance.OverallColor.Gold]').length === 1, 'GameplayTagContainer');
ok(one(E.parseTree(load('gvas/regression_01.bin')).tree, 'Thing') === 'B38299D449D53DDFC757AEB4E438581D', 'Guid as hex');
const vd = E.parseGvas(load('gvas/vector2d.sav'));
ok(vd.meta.skipped === 0 && vd.tree.SettingsChanged === null, 'UE 5.3 file, delegates read as null');
const u54 = E.parseGvas(load('gvas/ue54_checkpoint.sav'));
ok(u54.meta.ue5 === 1012 && u54.meta.skipped === 0 && u54.tree.Checkpoint === 36 && u54.tree.TrophyDataWrapper.length === 9 &&
   u54.tree.TrophyDataWrapper[3].Collected_17_531EBC9943642622D65F1BB1ECB9B21E === true && u54.tree.HasDied === true, 'UE 5.4 file (complete type names, struct array without inner tag)');
let threw = false; try { E.parseGvas(s1.slice(0, 200)); } catch (e) { threw = true; }
ok(threw, 'truncated GVAS rejected');
ok(E.identify(s1.slice(0, 200)).treeError, 'identify reports the GVAS error');
// a rule on a GVAS save, evaluated like the app does
const defG = { title_id: '0100000000000001', reader: 'gvas', save_files: ['Slot1.sav'], achievements: [
  { id: 'ints', rule: { type: 'count', path: 'array_of_ints[*]', target: 5 } },
  { id: 'field', rule: { type: 'flag', path: 'struct_property/test_field', target: 12345 } },
  { id: 'str', rule: { type: 'flag', path: 'str_property', equals: 'Hello world', target: 1 } },
  { id: 'missing', rule: { type: 'flag', path: 'nope', target: 1 } }] };
ok(!E.validate(defG).length, 'gvas definition validates');
const rg = E.evaluate(defG, [{ path: 'Slot1.sav', data: s1 }]).results;
ok(rg[0].met && rg[1].met && rg[2].met && !rg[3].met && /not found/.test(rg[3].note), 'evaluate on GVAS');

// ---- NRBF
const n0 = load('nrbf/save0.dat'), n1 = load('nrbf/save1.dat');
ok(E.identify(n0).reader === 'nrbf' && /SaveData/.test(E.identify(n0).format), 'identify: NRBF, root class');
const a = E.parseTree(n0).tree, b = E.parseTree(n1).tree;
ok(one(a, 'level') === 1 && one(b, 'level') === 12 && one(b, 'beatBoss') === true && one(b, 'difficulty') === 7, 'fields, bool, enum');
ok(one(b, 'stats/kills') === 250 && one(b, 'statsAgain/kills') === 250, 'nested class + shared reference');
ok(E.queryByml(b, 'collected[*]').length === 3 && one(b, 'flags[Key=Ending_A]/Value') === true && one(b, 'perLevel[Key=2]/Value/kills') === 9, 'List, Dictionary');
ok(E.queryByml(b, 'unlocked[=Bow]').length === 1 && one(b, 'Coins') === 77, 'HashSet, auto-property');
ok(E.queryByml(a, 'mixed[*]').length === 300 && one(a, 'loop/next/next') === null && one(a, 'grade') === 'é', 'null runs, cycle, char');
ok(one(E.parseTree(load('nrbf/string.dat')).tree, 'value') === 'base64-payload==' && /only holds a string/.test(E.identify(load('nrbf/string.dat')).notes.join(' ')), 'string root');
{ // Odin Serializer data in a byte[] (BALL x PIT): read as a tree; other byte[] stay lists of bytes
  const o = E.parseTree(load('nrbf/odin.dat')).tree, m = 'platformSaveFileList[*]/data/';
  ok(one(o, 'platformSaveFileList[0]/data[8]') === 9 && E.queryByml(o, 'platformSaveFileList[0]/data[*]').length === 9, 'byte[] that is not Odin: list of bytes');
  ok(one(o, m + 'NumKills') === 100000 && one(o, m + 'TotalResources[2]') === 1000 && one(o, m + 'WorldTime') === 1015562, 'Odin int, Int32[] primitive array, Int64');
  ok(one(o, m + 'Note') === 'Ballbylon \u00e9' && one(o, m + 'Wide') === 'Pit \u2713 \u{1F600}' && one(o, m + 'Grade') === 'S', 'Odin 8-bit / UTF-16 strings, char');
  ok(one(o, m + 'Nothing') === null && one(o, m + 'Again') === null && one(o, m + 'LastHarvestAim[1]') === -2.25, 'Odin null, reference -> null, unnamed struct values -> list');
  ok(one(o, m + 'Seen[1]') === false && one(o, m + 'Times[1]') === 818.301636 && one(o, m + 'Big[1]') === 1099511627776, 'Odin Boolean / Single / Int64 arrays');
  ok(one(o, m + 'LvlData[Type=2]/DidComplete') === true && E.queryByml(o, m + 'LvlData[Type=0]/BestDifficultyByChar[*]').filter(Boolean).length === 11, 'Odin node arrays, [Field=value]');
  ok(one(o, m + 'Buildings[Type=68]/Id') === 1 && E.queryByml(o, m + 'Blueprints[*]/HasBlueprint').filter(Boolean).length === 50, 'Odin List<T>');
}
// differences + automatic achievements work on NRBF trees
const fa = E.flattenByml(a), fb = E.flattenByml(b);
const d = E.diffByml([fa, fb]);
const kinds = Object.fromEntries(d.candidates.map(c => [c.path, c.kind]));
ok(kinds['flags[Key=Ending_A]/Value'] === 'flag' && kinds['stats/kills'] === 'counter' && kinds['unlocked[=Bow]'] === 'flag', 'diff classes on NRBF');
const defN = { title_id: '0100000000000002', reader: 'nrbf', save_files: ['save.dat'], achievements: [
  { id: 'ending', rule: { type: 'flag', path: 'flags[Key=Ending_A]/Value', target: 1 } },
  { id: 'items', rule: { type: 'count', path: 'collected[*]', target: 3 } }] };
const r0 = E.evaluate(defN, [{ path: 'save.dat', data: n0 }]).results, r1 = E.evaluate(defN, [{ path: 'save.dat', data: n1 }]).results;
ok(!r0[0].met && !r0[1].met && r1[0].met && r1[1].met, 'evaluate on NRBF');

// ---- XOR-obfuscated text saves (SIGNALIS lstr.replika: JSON XORed with a fixed phrase)
const F = require('../formats.js');
const sigPlain = new TextEncoder().encode(JSON.stringify({ StringData: [], IntData: [{ Key: 'lastSlot', Value: 1 }], FloatData: [],
  BoolData: [{ Key: 'Calibrated', Value: true }, { Key: 'ach_pen', Value: true }, { Key: 'ach_det', Value: false }, { Key: 'NGP', Value: false }] }));
const sigKey = 'ALL WATCHED OVER BY MACHINES OF LOVING GRACE';
const sig = F.xorBytes(sigPlain, sigKey);
const idx = E.identify(sig);
ok(idx.reader === 'json' && idx.xorKey === sigKey && /SIGNALIS/.test(idx.format), 'XOR: known key (SIGNALIS) found');
const defS = JSON.parse(fs.readFileSync(path.join(__dirname, '../../../romfs/games/0100307018934000.json'), 'utf8'));
ok(!E.validate(defS).length && defS.xor_key === sigKey, 'SIGNALIS definition validates');
const rs = Object.fromEntries(E.evaluate(defS, [{ path: 'Save/01/lstr.replika', data: sig }]).results.filter(x => !x.skip).map(x => [x.id, x.met]));
ok(rs.ach_pen === true && rs.ach_det === false && rs.ach_all === false, 'SIGNALIS rules on the XORed file');
ok(!E.evaluate(Object.assign({}, defS, { xor_key: '' }), [{ path: 'Save/01/lstr.replika', data: sig }]).results.some(x => x.met), 'no key in the definition: nothing read (like the app)');
const other = F.xorBytes(new TextEncoder().encode(JSON.stringify({ player: { name: 'Player01', level: 12 },
  rooms: Array.from({ length: 40 }, (_, i) => ({ id: 'room_' + i, visited: i % 3 === 0, items: i * 7 % 11 })) })), 'Sup3rSecretKey!');
const ido = E.identify(other);
ok(ido.xorKey === 'Sup3rSecretKey!' && ido.reader === 'json', 'XOR: unknown key recovered from the text');
const noise = new Uint8Array(4000).map((_, i) => (i * 2654435761 >>> 24) & 0x7F);
ok(!E.identify(noise).xorKey, 'no XOR false positive on 7-bit noise');

// ---- THEATRHYTHM FINAL BAR LINE (AES-128-CBC + raw DEFLATE + MessagePack), synthetic saves with a DUMMY password
// (tools/savelab/test/make_theatrhythm_fixtures.js). The game's password is never in the repo.
{
  const zlib = require('zlib'), crypto = require('crypto');
  const TH = (f) => load('theatrhythm/' + f);
  const PW = fs.readFileSync(path.join(fx, 'theatrhythm/password.txt'), 'utf8').trim();
  // primitives against Node's own implementations
  const rnd = Buffer.from(Array.from({ length: 3000 }, (_, i) => (i * 2654435761 >>> 13) & 0xff));
  ok(Buffer.from(F.sha1(rnd)).equals(crypto.createHash('sha1').update(rnd).digest()) && Buffer.from(F.sha1(new Uint8Array(55))).equals(crypto.createHash('sha1').update(Buffer.alloc(55)).digest()), 'SHA-1');
  const salt = Buffer.from('0123456789abcdef'), longPw = Buffer.alloc(100, 7);
  ok(Buffer.from(F.pbkdf2Sha1(Buffer.from(PW), salt, 1000, 16)).equals(crypto.pbkdf2Sync(PW, salt, 1000, 16, 'sha1')) &&
     Buffer.from(F.pbkdf2Sha1(longPw, salt, 3, 16)).equals(crypto.pbkdf2Sync(longPw, salt, 3, 16, 'sha1')), 'PBKDF2-HMAC-SHA1 (short and > 64-byte password)');
  const k = Buffer.alloc(16, 3), iv = Buffer.alloc(16, 9), c = crypto.createCipheriv('aes-128-cbc', k, iv).setAutoPadding(false);
  const ct = Buffer.concat([c.update(rnd.subarray(0, 1024)), c.final()]);
  ok(Buffer.from(F.aes128CbcDecrypt(k, iv, ct)).equals(rnd.subarray(0, 1024)), 'AES-128-CBC decryption');
  const words = Buffer.from(Array.from({ length: 4000 }, (_, i) => 'lorem ipsum dolor sit amet '[i % 27]).join('') + rnd.toString('latin1'), 'latin1');
  const inf = [0, 1, 6, 9].every(l => Buffer.from(F.inflateRawSync(zlib.deflateRawSync(words, { level: l }))).equals(words));
  ok(inf && Buffer.from(F.inflateRawSync(zlib.deflateRawSync(Buffer.from('short text short text')))).toString() === 'short text short text', 'raw inflate: stored, fixed and dynamic blocks');
  let bad = 0;
  for (const junk of [Buffer.from([0xff, 0xff]), zlib.deflateRawSync(words).subarray(0, 100), Buffer.from([0x07])]) { try { F.inflateRawSync(junk); } catch (e) { bad++; } }
  ok(bad === 3, 'raw inflate rejects malformed / truncated data');
  threw = false; try { F.inflateRawSync(zlib.deflateRawSync(Buffer.alloc(100000)), 5000); } catch (e) { threw = /too large/.test(e.message); }
  ok(threw, 'raw inflate output limit');

  // without the password nothing is recognised; with it, every file decodes
  F.setPassword('theatrhythm', '');
  ok(E.parseTree(TH('backup.inf')) === null && /encrypted|chiffr/.test(E.identify(TH('backup.inf'), 'backup.inf').format), 'no password: not decoded, identified as encrypted');
  F.setPassword('theatrhythm', 'wrong password');
  ok(E.parseTree(TH('backup.inf')) === null, 'wrong password: not decoded');
  F.setPassword('theatrhythm', PW + '\n');
  const bk = E.parseTree(TH('backup.inf')), mu = E.parseTree(TH('musicBackup.inf')), pr = E.parseTree(TH('proficaBackup.inf'));
  ok(bk.reader === 'theatrhythm' && mu.reader === 'theatrhythm' && pr.reader === 'theatrhythm', 'parseTree picks the theatrhythm module (Switch + PS4 layouts)');
  ok(mu.meta.ps4 && !bk.meta.ps4 && /Switch/.test(E.identify(TH('backup.inf'), 'backup.inf').format), 'PS4 length prefix detected');
  const b = bk.tree, one1 = (t, p) => one(t, p);
  ok(one1(b, 'MusicStageInfo/TotalScore') === 5000000123 && one1(b, 'RhythpoInfo/TotalRhythpoValue') === 123456 && one1(b, 'UserInfo/PlayTimeDouble') === 3600.25, '64-bit int, int, double');
  ok(one1(b, 'MusicSelectInfo/PickupLastLottedDateUniversal') === 1795262771 && one1(b, 'RhythpoInfo/EverydayPlayBonus/LastDateTime') === -62135596800, 'timestamps -> seconds');
  ok(one1(b, 'SeriesQuestInfo/WorldDictionary/50000003/Cleared') === true && E.queryByml(b, 'SeriesQuestInfo/WorldDictionary[*]/Completed').filter(Boolean).length === 11, 'int-keyed Dictionary -> object');
  ok(Object.keys(b.CharacterInfo.Characters['230000003'].AbilityData).join() === '240000229,4294967295', 'key order: integer-like keys, then 4294967295');
  const ps = mu.tree.MusicInfo.MusicRecordDictionary['160000005'].DifficultyRecordDictionary['1'].PlayStyleRecordDictionary['0'];
  ok(ps.Highscore === 9900000 && ps.TotalPlayCount === 11 && ps.TotalFullChainClearCount === 6 && ps.BestClearMark === 0 && ps.CriticalBarZones[1] === 0.05, 'PlayStyleRecord fields labelled');
  ok(Object.keys(mu.tree.MusicInfo.MusicRecordDictionary).join() === '160000000,160000001,160000005', 'music ids in ascending order');
  ok(one1(pr.tree, 'ProficaInfo/MyProfica/ProficaIllustID') === 150000031 && one1(pr.tree, 'ProficaInfo/MyProfica/LatestPlayedMusics[0]') === 160000005, 'MyProfica labelled');
  const ed = F.parseTheatrhythm(TH('edge.inf')).tree;
  ok(Object.keys(ed).slice(0, 3).join() === '2,5,10' && ed.dup === 2 && Object.keys(ed).indexOf('dup') < Object.keys(ed).indexOf('ts4'), 'MessagePack keys: order, duplicates');
  ok(ed['4294967295'] === 'max u32 key' && ed['12345678901234567890'] === 'u64 key' && ed['-1'] === 'neg key' && ed.null === 'nil key' && ed['<float>'] === 'float key' && ed['<map>'] === 'map key', 'MessagePack keys of every type');
  ok(ed.nul === 'a' && ed.bin === '0001ABFF' && ed.f32 === 0.1 && ed.nan === null && ed.inf === null && ed.ts4 === 1700000000 && ed.ts8 === 1700000001 && ed.ext === 'ext:7:DEAD', 'MessagePack values: NUL, bin, float, non-finite, ext');
  ok(Object.getPrototypeOf(ed) === Object.prototype && ed.__proto__ && !({}).polluted, '__proto__ key stored as data');
  threw = false; try { F.parseMsgpack(new Uint8Array([0xdd, 0xff, 0xff, 0xff, 0xff])); } catch (e) { threw = true; }
  ok(threw, 'MessagePack: absurd length rejected');
  // the definition, evaluated on the synthetic saves
  const defT = JSON.parse(fs.readFileSync(path.join(__dirname, '../../../romfs/games/010081B01777C000.json'), 'utf8'));
  ok(!E.validate(defT).length && defT.reader === 'theatrhythm', 'THEATRHYTHM definition validates');
  const rt = E.evaluate(defT, [{ path: 'backup.inf', data: TH('backup.inf') }, { path: 'musicBackup.inf', data: TH('musicBackup.inf') }, { path: 'proficaBackup.inf', data: TH('proficaBackup.inf') }]).results.filter(x => !x.skip);
  const met = rt.filter(x => x.met).map(x => x.id);
  const notFound = rt.filter(x => /not found/.test(x.note || '')).map(x => x.id);
  ok(!notFound.length, 'every rule path exists in the synthetic saves' + (notFound.length ? ' (missing: ' + notFound + ')' : ''));
  ok(['first_perfect_chain', 'all_critical', 'ending', 'played_300', 'encore', 'chains_100', 'points_5b', 'items_100', 'abilities_1000', 'enemies_5000', 'lv99_x4', 'star9',
      'rhythmia_100k', 'cards_300', 'drops_1000', 'summonstones_30', 'quests_10', 'quest_complete_10', 'endless_20', 'top_hits_5'].every(i => met.includes(i)) &&
     !met.includes('cards_1000') && !met.includes('quest_complete_20'), 'THEATRHYTHM rules on the synthetic saves (met: ' + met.length + ')');
  ok(['feat_first_summon', 'feat_played_200', 'feat_quests_5', 'feat_endless_chain_1500', 'feat_moogles', 'feat_score_expert'].every(i => met.includes(i)) &&
     !['feat_airships', 'feat_score_basic', 'feat_score_supreme', 'feat_played_500', 'feat_proficard_edit', 'feat_star9_x4'].some(i => met.includes(i)), 'THEATRHYTHM feats on the synthetic saves');
  F.setPassword('theatrhythm', '');
}

// ---- same tree as the app (C++), on the fixtures and any extra files given
if (process.env.CPP_DUMP) {
  // THEATRHYTHM files need a password: THEATRHYTHM_KEY=<file> (default: the dummy one of the fixtures)
  F.setPassword('theatrhythm', fs.readFileSync(process.env.THEATRHYTHM_KEY || path.join(fx, 'theatrhythm/password.txt'), 'utf8'));
  const files = process.argv.slice(2).length ? process.argv.slice(2) : ['gvas/Slot1.sav', 'gvas/assert_failed.sav', 'gvas/tagcontainer.sav', 'gvas/regression_01.bin',
    'gvas/vector2d.sav', 'gvas/Options.sav', 'gvas/ue54_checkpoint.sav', 'nrbf/save0.dat', 'nrbf/save1.dat', 'nrbf/string.dat', 'nrbf/list.dat', 'nrbf/odin.dat',
    'theatrhythm/backup.inf', 'theatrhythm/musicBackup.inf', 'theatrhythm/proficaBackup.inf', 'theatrhythm/edge.inf',
    'rpgmaker/file1.rpgsave', 'rpgmaker/file1.rmmzsave', 'rpgmaker/global.rpgsave', 'gamemaker/save.ini', 'gamemaker/save_b64.sav', 'gamemaker/file0'].map(f => path.join(fx, f));
  const same = (x, y, p) => {
    if (typeof x === 'number' && typeof y === 'number') return x === y || Math.abs(x - y) <= 1e-9 * Math.max(1, Math.abs(x)) ? null : p + ': ' + x + ' ≠ ' + y;
    if (x === null || y === null || typeof x !== 'object' || typeof y !== 'object') return x === y ? null : p + ': ' + JSON.stringify(x) + ' ≠ ' + JSON.stringify(y);
    if (Array.isArray(x) !== Array.isArray(y)) return p + ': liste ≠ objet';
    const kx = Object.keys(x), ky = Object.keys(y);
    if (kx.join('\u0001') !== ky.join('\u0001')) return p + ': clés ' + kx.slice(0, 5) + ' ≠ ' + ky.slice(0, 5);
    for (const k of kx) { const e = same(x[k], y[k], p + '/' + k); if (e) return e; }
    return null;
  };
  for (const f of files) {
    const dump = path.join(process.env.CPP_DUMP, path.basename(f) + '.json');
    if (!fs.existsSync(dump)) { console.log('     (pas de sortie C++ pour ' + path.basename(f) + ')'); continue; }
    let js; try { js = E.parseTree(new Uint8Array(fs.readFileSync(f))); } catch (e) { js = null; }
    if (!js) { console.log('     (illisible côté Save Lab : ' + path.basename(f) + ')'); continue; }
    const err = same(js.tree, JSON.parse(fs.readFileSync(dump, 'utf8')), '');
    ok(!err, 'app = Save Lab : ' + path.basename(f) + (err ? ' → ' + err : ''));
  }
}
// ---------------------------------------------------------------- RPG Maker MV/MZ and GameMaker (same checks as host/test/test_formats.cpp)
{
  const E = require('../engine.js');
  const rd = (f) => new Uint8Array(fs.readFileSync(path.join(fx, f)));
  const q1 = (t, p) => { const v = E.queryByml(t, p); return v.length === 1 ? v[0] : 'none'; };
  for (const f of ['rpgmaker/file1.rpgsave', 'rpgmaker/file1.rmmzsave']) {
    const b = rd(f);
    ok(F.isRpgMaker(b) && E.identify(b, f).reader === 'rpgmaker', f + ' identified as rpgmaker');
    const t = F.parseRpgMaker(b).tree;
    ok(q1(t, 'switches/_data[3]') === true && q1(t, 'variables/_data[5]') === 42 && q1(t, 'party/_gold') === 9876, f + ': switches / variables / gold');
    ok(q1(t, 'party/_items/12') === 1 && q1(t, 'actors/_data[1]/_level') === 17 && q1(t, 'selfSwitches/_data/1,4,A') === true, f + ': items / actors / self switches');
    ok(!('@' in t.system) && !('@c' in t.system) && Array.isArray(t.party._actors) && t.party._leader === null, f + ': JsonEx markers removed');
    ok(q1(t, 'variables/_data[10]') === 'Pépé ★', f + ': UTF-8 text');
  }
  ok(E.parseTree(rd('rpgmaker/global.rpgsave')).tree[1].title === 'Test', 'global.rpgsave');
  ok(!F.isRpgMaker(new TextEncoder().encode('{"name": 1}')), 'plain JSON left to the json reader');
  for (const f of ['gamemaker/save.ini', 'gamemaker/save_b64.sav']) {
    const b = rd(f);
    ok(E.identify(b, f).reader === 'gamemaker', f + ' identified as gamemaker');
    const t = F.parseGameMaker(b).tree;
    ok(q1(t, 'Progress/Level') === 12 && q1(t, 'Progress/Name') === 'Frisk' && q1(t, '10/Best') === 1000, f + ': INI values');
    ok(q1(t, 'Stats/Deaths') === 5 && q1(t, 'Progress/Flags/coins') === 300 && q1(t, 'Progress/Flags/1') === -7 && q1(t, 'Progress/Flags/nested[2]') === 3, f + ': ds_map / ds_list hex');
  }
  const l = F.parseGameMaker(rd('gamemaker/file0')).tree;
  ok(l.lines[1] === 120 && l.lines[2][4] === 'item' && l.lines[3] === -3.5 && l.lines.length === 5, 'GameMaker line file');
  ok(!F.isGameMaker(new TextEncoder().encode('{"a": 1}\n')) && !F.isGameMaker(new TextEncoder().encode('hello\nworld\n')), 'JSON / plain text not taken');
  // end to end: a definition with the rpgmaker reader, evaluated like the app
  const def = { title_id: '0100000000000001', reader: 'rpgmaker', save_files: ['file1.rpgsave'], achievements: [
    { id: 'sw', name: 's', rule: { type: 'flag', path: 'switches/_data[20]' } },
    { id: 'gold', name: 'g', rule: { type: 'flag', path: 'party/_gold', target: 5000 } },
    { id: 'lv', name: 'l', rule: { type: 'flag', path: 'actors/_data[1]/_level', target: 20 } } ] };
  ok(E.validate(def).length === 0, 'rpgmaker definition validates');
}
// ---------------------------------------------------------------- Hades SGB1 (same bytes as host/test/test_sgb.cpp)
{
  const E = require('../engine.js');
  const sgb = Uint8Array.from(Buffer.from('5347423100000000100000000000000000000000110000004c6f636174696f6e5f54617274617275732a000000070000000300000000010000000004000000526f6f6d000000003f010000f10901540000000003000000530900000047616d6553746174651700f10504000000530b00000051756573745374617475731900f10602000000530c000000576561706f6e436c656172734100914361736865644f75741f00f50c5061637455706772616465735308000000556e6c6f636b6564530d3d00021300025800140171005253776f72645d00325402000100124e070023f03f0900231440090014000900f701f03f530a000000456e656d794b696c6c5500f3020d000000547261696e696e674d656c65653c00b230405305000000466c61672e00010b01f12808000000486172644d6f64653153030000004f66663053070000004e6f7468696e672d530f000000546578744c696e65735265636f72641c0101c400110887007164696e673031313800df50616464696e6753c8000000780100af507878787878', 'hex'));
  ok(F.isSgb(sgb), 'SGB1 detected');
  const d = F.parseSgb(sgb), t = d.tree;
  ok(t._header.runs === 42 && t._header.hell_mode === 1 && t._header.location === 'Location_Tartarus', 'SGB1 header');
  ok(t.GameState.EnemyKills.TrainingMelee === 16 && t.GameState.QuestStatus.WeaponClears === 'CashedOut', 'luabins values');
  ok(E.queryByml(t, 'GameState/WeaponUnlocks/SwordWeapon/1')[0] === 5, 'number keys as "1"');
  ok(E.queryByml(t, 'GameState/WeaponUnlocks[*][*]').join() === '5,1', '[*] over objects');
  ok(E.identify(sgb, 'Profile1.sav').reader === 'sgb', 'identify -> sgb');
  let threw = 0;
  for (const cut of [20, 60, sgb.length - 30]) { try { F.parseSgb(sgb.subarray(0, cut)); } catch (e) { threw++; } }
  ok(threw === 3, 'truncated SGB1 rejected');
}
// ---------------------------------------------------------------- DELTARUNE deltarune.sav (same checks as host/test/test_deltarune.cpp)
// Synthetic saves from tools/deltarune/make_test_save.py (run here, or given with DELTARUNE_SAVES=dir).
// With CPP_DUMP=dir (test_deltarune <saves> --dump dir), the trees must be identical to the app's.
{
  const os = require('os'), { spawnSync } = require('child_process');
  let dir = process.env.DELTARUNE_SAVES;
  if (!dir) {
    dir = fs.mkdtempSync(path.join(os.tmpdir(), 'drsave-'));
    const gen = path.join(__dirname, '..', '..', 'deltarune', 'make_test_save.py');
    for (const py of [process.env.PYTHON, 'python3', 'python'].filter(Boolean)) {
      const r = spawnSync(py, ['-I', gen, dir], { stdio: 'ignore', timeout: 60000 });
      if (r.status === 0 && fs.existsSync(path.join(dir, 'deltarune.sav'))) break;
    }
  }
  const file = path.join(dir, 'deltarune.sav');
  if (!fs.existsSync(file)) ok(false, 'DELTARUNE: no python to run tools/deltarune/make_test_save.py (set PYTHON or DELTARUNE_SAVES)');
  else {
    const buf = new Uint8Array(fs.readFileSync(file));
    const id = E.identify(buf, 'deltarune.sav');
    ok(id.reader === 'deltarune' && F.isDeltarune(buf), 'identify -> deltarune (not plain json)');
    const t = E.parseTree(buf).tree, q = (p) => E.queryByml(t, p), o = (p) => { const v = q(p); return v && v.length === 1 ? v[0] : undefined; };
    const nz = (p) => q(p).map((v, i) => v ? i : -1).filter(i => i >= 0).join();
    ok(q('files[*]').length === 5 && o('files[0]/name') === 'filech1_0' && o('files[name=filech1_3]/completion') === 1, 'chapter files, completion slots');
    ok(o('files[name=filech5_0_b]/route') === '_b' && o('files[name=filech5_0_b]/chapter') === 5, 'chapter 5 route suffix');
    ok(o('files[0]/gold') === 30 && o('files[0]/plot') === 40 && o('files[0]/time') === 9000 && o('files[0]/chararmor1[1]') === 1 && q('files[0]/weapon[*]').length === 13, 'chapter 1 layout');
    ok(o('files[0]/flags/106') === 1 && o('files[0]/flags/2405') === 1 && q('files[0]/flags/107').length === 0, 'sparse flags');
    ok(o('files[name=filech2_0]/time') === 50000.5 && q('files[name=filech2_0]/pocketitem[*]').length === 72 && o('files[name=filech2_0]/weapon[0]') === 13, 'chapter 2+ layout');
    ok(o('ini/dr.ini/G0/Name') === 'Kris' && o('ini/dr.ini/G0/Time') === 9000 && o('ini/config_0.ini/LANG/LANG') === 'en', 'ini files');
    ok(nz('completed[*]') === '1' && nz('patch[*]') === '5,23' && nz('trophy[*]') === '1,5,9,14,18,22,23,27', 'completed / patch / trophy');
    const a = E.parseTree(new Uint8Array(fs.readFileSync(path.join(dir, 'deltarune_all.sav')))).tree;
    ok(E.queryByml(a, 'files[1]/error')[0] === 'unknown file layout' && E.queryByml(a, 'files[1]/time')[0] === 99.5, 'unknown layout: flags + plot/room/time');
    ok(E.queryByml(a, 'trophy[0]')[0] === 1 && E.queryByml(a, 'patch[*]').filter(Boolean).length === 29, 'every trophy -> CONNECTION');
    let threw = 0;
    for (const c of [10, buf.length / 2 | 0]) { try { F.parseDeltarune(buf.subarray(0, c)); } catch (e) { threw++; } }
    ok(threw === 2, 'truncated deltarune.sav rejected');
    if (process.env.CPP_DUMP) {
      for (const f of ['deltarune.sav', 'deltarune_all.sav']) {
        const dump = path.join(process.env.CPP_DUMP, f + '.json');
        if (!fs.existsSync(dump)) { console.log('     (no C++ output for ' + f + ')'); continue; }
        const js = E.parseTree(new Uint8Array(fs.readFileSync(path.join(dir, f)))).tree;
        ok(JSON.stringify(js) === fs.readFileSync(dump, 'utf8'), 'app = Save Lab: ' + f);
      }
    }
  }
}
// ---- THEATRHYTHM password search in a (fake) global-metadata.dat: literal table + data, dummy password at #4
(async () => {
  const PW = fs.readFileSync(path.join(fx, 'theatrhythm/password.txt'), 'utf8').trim();
  const lits = ['UnityEngine', 'password', 'abc', 'Not the key either', PW, 'zzzzzzzz'].map(s => Buffer.from(s));
  const table = Buffer.alloc(8 * lits.length), data = Buffer.concat(lits), head = Buffer.alloc(32);
  let off = 0;
  lits.forEach((l, i) => { table.writeUInt32LE(l.length, 8 * i); table.writeUInt32LE(off, 8 * i + 4); off += l.length; });
  head.writeUInt32LE(0xFAB11BAF, 0); head.writeUInt32LE(29, 4); head.writeUInt32LE(32, 8); head.writeUInt32LE(table.length, 12);
  head.writeUInt32LE(32 + table.length, 16); head.writeUInt32LE(data.length, 20);
  const meta = new Uint8Array(Buffer.concat([head, table, data]));
  const r = await F.theatrhythmFindPassword(meta, load('theatrhythm/proficaBackup.inf'));
  ok(r && r.password === PW && r.index === 4, 'THEATRHYTHM password found in global-metadata.dat');
  let threw = false;
  try { await F.theatrhythmFindPassword(meta.slice(4), load('theatrhythm/proficaBackup.inf')); } catch (e) { threw = true; }
  ok(threw, 'not a metadata file: error');
  if (process.env.TH_META && process.env.TH_SAVE) {   // real files: prints only the index
    const t0 = Date.now(), rr = await F.theatrhythmFindPassword(new Uint8Array(fs.readFileSync(process.env.TH_META)), new Uint8Array(fs.readFileSync(process.env.TH_SAVE)));
    console.log('     real global-metadata.dat: ' + (rr ? 'found #' + rr.index + ', ' + rr.password.length + ' characters' : 'not found') + ' in ' + (Date.now() - t0) + ' ms');
  }
  // The Drifter: gzip block of .NET streams after the thumbnail; only the Global object is kept (same tree as the app)
  {
    const dd = path.join(fx, 'drifter');
    const slot = (n) => new Uint8Array(fs.readFileSync(path.join(dd, n)));
    ok(F.isDrifter(slot('Save1.sav')) && !F.isDrifter(slot('Settings.sav')), 'drifter: slot recognised, Settings.sav is not');
    const g = (n) => F.parseDrifter(slot(n)).tree.Global;
    ok(g('Save1.sav').m_chapter === 1 && g('Save2.sav').m_chapter === 5 && g('Save3.sav').m_chapter === 9, 'drifter: Global/m_chapter');
    ok(g('Save2.sav').m_deathCount === 12 && g('Save3.sav').m_diedInCrypt === true && g('Save1.sav').m_diedInCrypt === false && g('Save1.sav').m_version === 'v1.0.1', 'drifter: deaths, crypt flag, version string');
    ok(Object.keys(F.parseDrifter(slot('Save1.sav')).tree).join() === 'Global', 'drifter: only Global is kept');
    let refused = false;
    try { F.parseDrifter(slot('Settings.sav')); } catch (e) { refused = true; }
    ok(refused, 'drifter: a non-slot file is refused');
  }
  // FEZ: the fields up to the achievements earned (same tree as the app)
  {
    const slot = (n) => new Uint8Array(fs.readFileSync(path.join(fx, 'fez', n)));
    const a = F.parseFez(slot('SaveSlot0')).tree, b = F.parseFez(slot('SaveSlot1')).tree, c = F.parseFez(slot('SaveSlot2')).tree;
    ok(a.level === 'NATURE_HUB' && a.cubes === 1 && a.anti_cubes === 1 && a.artifacts === 0 && a.achievements.join() === 'Achievement_02,Achievement_09', 'fez: started slot');
    ok(b.achievements.length === 12 && b.cubes === 32 && b.artifacts === 4 && c.achievements.length === 0, 'fez: finished slot, new slot');
    ok(F.isFez(slot('SaveSlot0')) && F.isFez(slot('SaveSlot1')) && !F.isFez(slot('SaveSlot2')) && !F.isFez(new Uint8Array(400)), 'fez: recognised by its content only once started');
    let refused = 0;
    const longer = (x) => { const y = new Uint8Array(x.length + 8); y.set(x.slice(0, 8)); y.set([0x80, 0x4f, 0x89, 0x97, 0xe1], 8); y.set(x.slice(8), 16); return y; };   // as in real saves
    ok(F.isFez(longer(slot('SaveSlot1'))) && !F.isFez(longer(slot('SaveSlot2'))) && JSON.stringify(F.parseFez(longer(slot('SaveSlot1'))).tree) === JSON.stringify(b), 'fez: 8 more bytes before the version, same tree');
    for (let n = 0; n < 150; n++) { try { F.parseFez(slot('SaveSlot0').slice(0, n)); } catch (e) { refused++; } }
    ok(refused === 150, 'fez: a cut save is refused');
  }
  // Monster Hunter Rise: the awards of the hunter's record (same tree as the app)
  {
    const slot = (n) => new Uint8Array(fs.readFileSync(path.join(fx, 'mhrise', 'data00' + n + 'Slot.bin')));
    const got = (b) => F.parseMhrise(b).tree.awards.map((v, i) => v ? i : -1).filter((i) => i >= 0).join();
    ok(got(slot(1)) === '0,1,36' && got(slot(2)) === '0,31,32,50,99' && got(slot(3)) === '', 'mhrise: plain, compressed, new hunter');
    ok([1, 2, 3].every((n) => F.isMhrise(slot(n))) && !F.isMhrise(new Uint8Array(400)), 'mhrise: recognised by its content');
    const cuts = [0, 20, 60, 300, slot(2).length - 6].map((n) => slot(2).slice(0, n)).concat([slot(1).slice(0, 40000)]);
    ok(cuts.every((b) => { try { F.parseMhrise(b); return false; } catch (e) { return true; } }), 'mhrise: a cut save is refused');
  }
  // Balatro (.jkr = a Lua table compressed with raw DEFLATE) and the generic unwrap layers; same results as the app
  {
    const bd = path.join(fx, 'balatro');
    const slot = (n) => new Uint8Array(fs.readFileSync(path.join(bd, n)));
    const prof = slot('.lovegame/1/profile.jkr'), plain = slot('plain.lua');
    ok(!F.isLua(prof) && F.isLua(plain), 'lua: plain text recognised, compressed one is not (yet)');
    const a = F.parseLua(prof).tree, b = F.parseLua(plain).tree;
    ok(a.career_stats.c_wins === 3 && b.career_stats.c_cards_played === 2600 && a.name === 'P1' && a.note === 'a"b\\c\n', 'lua: numbers and strings with escapes (compressed and plain)');
    ok(Array.isArray(a.list) && a.list.join() === '10,20,30' && !Array.isArray(a.gap) && a.gap['1'] === 1 && a.gap['3'] === 3, 'lua: keys 1..n become a list, keys 1 and 3 an object');
    ok(a.high_scores.win_streak.amt > 1e300 && Array.isArray(a.challenge_progress.unlocked) && a.challenge_progress.unlocked.length === 0, 'lua: inf kept as a large number, empty table = empty list');
    const w = F.parseLua(new Uint8Array(Buffer.from('return { -- comment\n x = 1, y = {2, 3, true, nil, "s"}; ["k"] = 0x10, z=-5.5e1 }'))).tree;
    ok(w.x === 1 && w.y.length === 5 && w.k === 16 && w.z === -55, 'lua: identifier keys, comments, hex and exponent numbers');
    let threw = 0;
    for (const bad of [new Uint8Array([1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]), new Uint8Array(Buffer.from('return {["a"]={["b"]=1,'))]) { try { F.parseLua(bad); } catch (e) { threw++; } }
    ok(threw === 2, 'lua: random bytes and an unterminated table are refused');
    const isLuaOut = (x) => F.isLua(x);
    ok(isLuaOut(F.unwrapLayers(slot('profile.gz'), ['gzip'])) && isLuaOut(F.unwrapLayers(slot('profile.zlib'), ['zlib'])) && isLuaOut(F.unwrapLayers(prof, ['deflate'])), 'unwrap: gzip, zlib, raw deflate');
    ok(isLuaOut(F.unwrapLayers(slot('profile.gz.gz'), ['auto'])) && F.unwrapLayers(plain, ['auto']).length === plain.length, 'unwrap: auto peels two layers and leaves plain text alone');
    let refused = 0;
    for (const t of [() => F.unwrapLayers(plain, ['gzip']), () => F.unwrapLayers(plain, ['frobnicate'])]) { try { t(); } catch (e) { refused++; } }
    ok(refused === 2, 'unwrap: a step that does not apply, or an unknown one, is refused');
    const E = require('../engine.js');
    ok(E.parseTree(prof, 'lua', { guess: false }).tree.career_stats.c_wins === 3 && E.parseTree(slot('profile.gz'), 'lua', { unwrap: ['gzip'], guess: false }).tree.career_stats.c_wins === 3, 'engine.parseTree: lua reader and the "unwrap" option');
    const id = E.identify(prof, 'profile.jkr');
    ok(id.reader === 'lua' && /Lua table/.test(id.format), 'identify: a compressed Lua table is recognised');
    const idz = E.identify(slot('profile.gz'), 'profile.gz');
    ok(idz.reader === 'lua' && /Lua/.test(idz.format), 'identify: a gzip-wrapped Lua table (the "Lua" reader sees through the layer)');
    // cipher hints on synthetic data: ECB-like (repeated blocks) vs flat random
    const ecb = new Uint8Array(4096); for (let i = 0; i < ecb.length; i++) ecb[i] = (i % 16) * 7 & 255;   // the same 16-byte block over and over
    const rnd = new Uint8Array(4096); let seed = 12345; for (let i = 0; i < rnd.length; i++) { seed = (seed * 1103515245 + 12345) >>> 0; rnd[i] = seed >>> 24; }
    ok(E.cipherHint(ecb).kind === 'ecb' && E.cipherHint(rnd).kind === 'strong' && E.cipherHint(new Uint8Array(10)) === null, 'cipherHint: repeated blocks = ECB-like, flat random = strong');
  }
  // XML saves (Ittle Dew): same tree as the app's "xml" reader
  {
    const xd = path.join(fx, 'xml');
    const rd = (n) => new Uint8Array(fs.readFileSync(path.join(xd, n)));
    const glob = rd('global.ittlesave'), edge = rd('edge.xml');
    ok(F.isXml(glob) && F.isXml(edge) && !F.isXml(new Uint8Array(Buffer.from('{"a":1}'))), 'xml: recognised (XML yes, JSON no)');
    const g = F.parseXml(glob).tree;
    ok(g.IttleSave.version === 2 && g.IttleSave.Data[0].f.find(x => x.k === 'FastestFireIce').v === 2701.5 && g.IttleSave.Cards[0].i.length === 2, 'xml: attributes become fields (numbers as numbers), every child tag is a list');
    ok(Array.isArray(g.IttleSave.Acmnts) && Object.keys(g.IttleSave.Acmnts[0]).length === 0, 'xml: an empty element is an empty object in a list');
    const e = F.parseXml(edge).tree.root;
    ok(e.id === 7 && e.neg === -3.5 && e.lead === '007' && e.flag === 'True' && e.big === '123456789012345678901234567890', 'xml: 007 / True / long digit strings stay text');
    ok(e.Completed[0]._text === true && e.Done[0]._text === false && e.Count[0]._text === 200 && e.Word[0]._text === 'True', 'xml: element text is typed the same as an attribute: true/false -> boolean, 200 -> number, True stays text');
    ok(e['x:item'][0].name === 'a & b <c> AB' && e['x:item'][0].n === 1000 && e['x:item'][0]._text === 'text "one" <raw> & ', 'xml: entities, 1e3, text and CDATA');
    ok(e.item.length === 2 && e.item[1].name === 'third' && e.empty.length === 1, 'xml: repeated tags, self-closing and empty tags');
    let bad = 0;
    for (const b of ['<a><b></a>', '<a><b k="1"', '<'.repeat(1) + 'a '.repeat(3), '<d>'.repeat(400)]) { try { F.parseXml(new Uint8Array(Buffer.from(b))); } catch (er) { bad++; } }
    ok(bad === 4, 'xml: mismatched, truncated, malformed and too deep documents are refused');
    const E = require('../engine.js');
    const id = E.identify(glob, 'global.ittlesave');
    ok(id.reader === 'xml', 'identify: an XML save is recognised (reader xml)');
    const def = JSON.parse(fs.readFileSync(path.join(__dirname, '../../../romfs/games/01005070088E0000.json'), 'utf8'));
    const ev = (names) => E.evaluate(def, names.map(n => ({ path: n, data: rd(n) }))).results.filter(r => r.met).length;
    ok(ev(['save1.ittlesave']) === 0 && ev(['global.ittlesave', 'save1.ittlesave']) === 2 && ev(['save2.ittlesave']) === 1 && ev(['global.ittlesave', 'save1.ittlesave', 'save2.ittlesave']) === 3, 'the built-in Ittle Dew list evaluates like the app');
  }
  // ---- AES-ECB wrapped saves (dummy key: tools/savelab/test/make_aes_fixtures.py)
  {
    const key = Buffer.from(fs.readFileSync(path.join(fx, 'aes/key.txt'))).toString('latin1').trim();
    const props = load('aes/props.sav'), gv = load('aes/gvas.sav');
    ok(F.aesSaveKeyOk(props, key, 20, true) && !F.aesSaveKeyOk(props, key.replace('DUMMY', 'dummy'), 20, true), 'aes: right key accepted, wrong key refused (headerless)');
    ok(F.aesSaveKeyOk(gv, key, 64, false) && !F.aesSaveKeyOk(gv, key, 64, true) && !F.aesSaveKeyOk(props, key, 64, false), 'aes: GVAS and bare property list are told apart');
    const t = F.parseGvas(F.aesSaveUnwrap(props, key, 20, true)).tree;
    ok(t.bTutoFinished === true && t.KillCount === 42, 'aes: headerless save -> made-up GVAS header -> properties');
    const t2 = F.parseGvas(F.aesSaveUnwrap(gv, key, 64, false)).tree;
    ok(t2.bTutoFinished === true && t2.KillCount === 42, 'aes: GVAS save after a 64-byte header');
    let refused = false; try { F.aesSaveUnwrap(props, 'x'.repeat(32), 20, true); } catch (er) { refused = true; }
    ok(refused, 'aes: a wrong key throws');
    // FIPS-197 known answers: the test vectors' ciphertexts decrypt to 00112233..ff
    const hex = (h) => Uint8Array.from(h.match(/../g).map((x) => parseInt(x, 16)));
    const pt = '00112233445566778899aabbccddeeff', toHex = (b) => Array.from(b).map((x) => x.toString(16).padStart(2, '0')).join('');
    ok(toHex(F.aesEcbDecrypt(hex('000102030405060708090a0b0c0d0e0f'), hex('69c4e0d86a7b0430d8cdb78070b4c55a'))) === pt, 'aes: FIPS-197 AES-128');
    ok(toHex(F.aesEcbDecrypt(hex('000102030405060708090a0b0c0d0e0f1011121314151617'), hex('dda97ca4864cdfe06eaf70a0ec0d7191'))) === pt, 'aes: FIPS-197 AES-192');
    ok(toHex(F.aesEcbDecrypt(hex('000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f'), hex('8ea2b7ca516745bfeafc49904b496089'))) === pt, 'aes: FIPS-197 AES-256');
    for (const n of ['main_plain.nso', 'main_lz4.nso']) {
      const k = F.aesSaveFindKey(load('aes/' + n), props, 20, true), k2 = F.aesSaveFindKey(load('aes/' + n), gv, 64, false);
      ok(k === key && k2 === key, 'aes: key found in the NSO strings (' + n + ')');
    }
    ok(F.aesSaveFindKey(load('aes/main_nokey.nso'), props, 20, true) === null, 'aes: no key in the NSO -> null');
    let notNso = false; try { F.nsoSegments(props); } catch (er) { notNso = true; }
    ok(notNso, 'aes: not an NSO file is refused');
  }
  console.log(fails ? fails + ' FAILED' : 'ALL PASSED');
  process.exit(fails ? 1 : 0);
})();
