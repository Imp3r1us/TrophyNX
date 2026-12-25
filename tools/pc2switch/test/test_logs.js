// node tools/pc2switch/test/test_logs.js : logs players sent (logs.js), with a made-up collector.
const fs = require('fs'), os = require('os'), path = require('path'), zlib = require('zlib');
const L = require('../logs.js'), { sanitize } = require('../inbox.js');
let fails = 0;
const ok = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };
(async () => {
  const A = '0100AAAA00000000', B = '0100BBBB00000000', up = [];
  const add = (id, day, o) => { const gz = zlib.gzipSync(JSON.stringify(o)); up.push({ key: `inbox/x/${id}.json.gz`, size: gz.length, uploaded: `2026-12-${day}T00:00:00Z`, gz }); };
  const logs = (tid, text) => ({ format: 'trophynx-logs', version: 1, app_version: '0.58.1', title_id: tid, name: 'Game', game_display: '1.0', user: 'x',
    files: [{ name: 'hook.txt', text }, { name: '../evil.txt', text: 'no' }, { name: 'scout_log.txt', text: 5 }] });
  add('aaaaaaaa00000001', 10, logs(A, 'old')); add('aaaaaaaa00000002', 12, logs(A, 'new \u00e9')); add('bbbbbbbb00000003', 11, logs(B, 'b'));
  add('cccccccc00000004', 13, { format: 'trophynx-scan', games: [] }); add('dddddddd00000005', 14, { format: 'trophynx-logs', title_id: '../..', files: [] });
  const fetchFn = async (url, o) => { const u = new URL(url);
    if (o.headers.authorization !== 'Bearer tok') return { ok: false, status: 401 };
    if (u.pathname === '/list') return { ok: true, json: async () => ({ objects: up.map(({ gz, ...x }) => x), cursor: null }) };
    return { ok: true, arrayBuffer: async () => up.find(x => x.key === u.searchParams.get('key')).gz }; };
  const find = o => L.find({ base: 'https://c/', token: 'tok', fetchFn, ...o });
  ok((await find({})).map(l => l.id.slice(-1)).join('') === '231', 'newest first, only logs');
  const a = await find({ tid: A });
  ok(a.length === 2 && a[0].files.length === 1 && a[0].files[0].text === 'new \u00e9' && !('user' in a[0]), 'one game, known fields only');
  ok((await find({ id: 'bbbbbbbb' })).length === 1 && (await find({ id: 'eeeeeeee' })).length === 0, 'by the number the app shows');
  ok(await find({ id: '../x' }).then(() => false, () => true) && await find({ tid: 'x' }).then(() => false, () => true), 'bad filters are refused');
  const k = L.makeKey(), sealed = L.seal(a, k.publicKey);
  ok(!sealed.includes('hook') && JSON.stringify(L.open(sealed, k.privateKey)) === JSON.stringify(a), 'sealed, then opened');
  const no = f => { try { f(); return false; } catch (e) { return true; } };
  ok(no(() => L.open(sealed, L.makeKey().privateKey)) && no(() => { const s = JSON.parse(sealed); s.data = 'AAAA' + s.data.slice(4); L.open(JSON.stringify(s), k.privateKey); }) && no(() => L.seal(a, 'AAAA')), 'another key, a changed file, a bad key: refused');
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'logs-'));
  L.write(a, dir);
  ok(fs.readFileSync(path.join(dir, 'aaaaaaaa00000002/hook.txt'), 'utf8') === 'new \u00e9' && fs.readdirSync(dir).length === 2, 'written, a folder each');
  fs.rmSync(dir, { recursive: true });
  ok(sanitize(logs(A, 'x')) === null, 'not a scan for inbox.js');
  console.log(fails ? fails + ' FAILED' : 'ALL PASSED');
  process.exit(fails ? 1 : 0);
})();
