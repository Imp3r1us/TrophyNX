// node tools/pc2switch/test/test_inbox.js: inbox.js (shared scans -> samples/), the collector Worker and how
// draft.js merges several scans of one game. Offline: the collector is the Worker itself on an in-memory R2.
const fs = require('fs'), os = require('os'), path = require('path'), zlib = require('zlib');
const I = require('../inbox.js');
let fails = 0;
const ok = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };

const save = obj => Buffer.from(JSON.stringify(obj)).toString('base64');
const bundle = (gold, extra = {}) => ({
  format: 'trophynx-scan', version: 1, app_version: '0.36.0', generated: 1, user: 'ABCDEF0123456789', ...extra,
  games: [
    { title_id: '0100aaaa00000000', name: 'Test Game', reader: '', verdict: 'draftable', secret: 'x',
      files: [{ path: 'save.json', format: 'json', size: 10, data_b64: save({ gold, bossKilled: gold > 100 }), extra: 1 },
              { path: '../evil', format: 'json', size: 1, data_b64: '!!not base64!!' }] },
    { title_id: 'not a title id', name: 'x', files: [] },
  ],
});

// ---- sanitize: only known fields, no user id, bad entries dropped
const s = I.sanitize(bundle(500));
ok(!('user' in s) && s.games.length === 1, 'user id removed, bad title id dropped');
ok(s.games[0].title_id === '0100AAAA00000000' && !('secret' in s.games[0]), 'title id upper-cased, unknown game fields dropped');
ok(s.games[0].files.length === 2 && !('extra' in s.games[0].files[0]) && !('data_b64' in s.games[0].files[1]), 'invalid base64 dropped');
const bin = I.sanitize({ format: 'trophynx-scan', backup: true, games: [{ title_id: '0100AAAA00000000', files: [
  { path: 'a.bin', format: 'binary', size: 3, data_b64: 'QUJD' }, { path: 'b.json', format: 'json', size: 3, data_b64: 'e30=' }] }] });
ok(!bin.games[0].files[0].data_b64 && bin.games[0].files[1].data_b64 === 'e30=', 'backups: only usable formats keep their data in samples/');
const old = I.sanitize({ format: 'trophynx-scan', games: [{ title_id: '0100AAAA00000000', unreadable: true, game_version: 131072, files: [] }, { title_id: '0100AAAA00000001', unreadable: 'x', game_version: 'y', files: [] }] });
ok(old.games[0].unreadable === true && old.games[0].game_version === 131072 && !('unreadable' in old.games[1]) && !('game_version' in old.games[1]), 'a save our list can\'t read: marked, with the game version');
let threw = 0;
for (const b of [null, {}, { format: 'other', games: [] }, { format: 'trophynx-scan', games: 'x' }, { format: 'trophynx-scan', games: [{ title_id: 'x' }] }]) {
  try { I.sanitize(b); } catch (e) { threw++; }
}
ok(threw === 5, 'non-scans refused');
try { I.readShared(Buffer.from('not gzip')); ok(false, 'garbage refused'); } catch (e) { ok(true, 'garbage refused'); }

// ---- the Worker on an in-memory R2, then inbox.js against it
(async () => {
  const src = fs.readFileSync(path.join(__dirname, '..', '..', 'share-worker', 'worker.js'), 'utf8');
  const W = (await import('data:text/javascript,' + encodeURIComponent(src))).default;
  const store = new Map();
  const tick = () => new Promise(r => setImmediate(r));   // lets uploads sent together overlap, as on the real R2
  const etag = o => require('crypto').createHash('md5').update(o.body).digest('hex');
  const r2 = {
    async put(key, body, opts) {
      await tick();
      const c = (opts || {}).onlyIf, o = store.get(key);
      if (c && (c.etagMatches ? !o || etag(o) !== c.etagMatches : c.etagDoesNotMatch === '*' && o)) return null;
      store.set(key, { body: Buffer.from(body), meta: (opts || {}).customMetadata, uploaded: new Date() });
      return { key };
    },
    async get(key) { await tick(); const o = store.get(key); return o ? { etag: etag(o), body: o.body, text: async () => o.body.toString('utf8') } : null; },
    async head(key) { const o = store.get(key); return o ? { size: o.body.length } : null; },
    async delete(keys) { for (const k of [].concat(keys)) store.delete(k); },
    async list({ prefix, cursor }) {
      const keys = [...store.keys()].filter(k => k.startsWith(prefix)).sort();
      const start = cursor ? +cursor : 0, page = keys.slice(start, start + 2);   // 2 per page: pagination is used
      return { objects: page.map(k => ({ key: k, size: store.get(k).body.length, uploaded: store.get(k).uploaded, customMetadata: store.get(k).meta })),
        truncated: start + 2 < keys.length, cursor: String(start + 2) };
    },
  };
  let limited = false;
  const env = { INBOX: r2, INBOX_TOKEN: 'tok', LIMITER: { async limit() { return { success: !limited }; } } };
  const inboxKeys = () => [...store.keys()].filter(k => k.startsWith('inbox/'));
  const usage = () => JSON.parse(store.get('meta/usage.json').body.toString());
  const call = (p, init = {}) => W.fetch(new Request('https://c.example' + p, init), env);
  const up = (body, headers = {}) => call('/upload', { method: 'POST', body, headers: { 'x-trophynx-version': '0.36.0', 'content-length': String(body.length), ...headers } });

  const gz = b => zlib.gzipSync(Buffer.from(JSON.stringify(b)));
  const ids = [];
  for (const g of [5, 500, 50]) {
    const r = await up(gz(bundle(g)));
    const j = await r.json();
    ok(r.status === 200 && j.ok && /^[0-9a-f]{16}$/.test(j.id), 'upload accepted (' + g + ' gold)');
    ids.push(j.id);
  }
  ok((await up(Buffer.from('{"plain":1}'))).status === 400, 'not gzip: refused');
  ok((await call('/upload', { method: 'POST', body: gz(bundle(1)) })).status === 400, 'no app version: refused');
  ok((await up(gz(bundle(1)), { 'content-length': String(64 * 1024 * 1024) })).status === 413, 'too large: refused');
  limited = true;
  ok((await up(gz(bundle(1)))).status === 429, 'rate limited');
  limited = false;
  ok((await call('/list')).status === 401 && (await call('/list', { headers: { authorization: 'Bearer nope' } })).status === 401, 'list needs the token');
  ok((await call('/object?key=../x', { headers: { authorization: 'Bearer tok' } })).status === 404, 'only inbox keys');
  ok(inboxKeys().length === 3, 'three scans stored');
  const stored = inboxKeys().reduce((n, k) => n + store.get(k).body.length, 0);
  ok(usage().total === stored && usage().day_bytes === stored && usage().count === 3, 'usage counts what was stored');

  // ---- cost guard: total and daily caps refuse before anything is written
  env.MAX_TOTAL_BYTES = String(stored + 10);
  let r = await up(gz(bundle(7)));
  ok(r.status === 507 && /full/.test((await r.json()).error) && inboxKeys().length === 3, 'total cap: refused, nothing written');
  delete env.MAX_TOTAL_BYTES;
  env.MAX_DAY_BYTES = String(stored + 10);
  r = await up(gz(bundle(7)));
  ok(r.status === 507 && /today/.test((await r.json()).error) && inboxKeys().length === 3, 'daily cap: refused, nothing written');
  const u0 = usage();
  store.get('meta/usage.json').body = Buffer.from(JSON.stringify({ ...u0, day: '2000-01-01' }));   // a new day
  r = await up(gz(bundle(7)));
  ok(r.status === 200, 'daily cap resets the next day');
  delete env.MAX_DAY_BYTES;
  await call('/object?key=' + inboxKeys().find(k => !k.includes('/' + ids[0]) && !k.includes(ids[1]) && !k.includes(ids[2])), { method: 'DELETE', headers: { authorization: 'Bearer tok' } });
  ok(inboxKeys().length === 3 && usage().total === stored && usage().count === 3, 'delete lowers the usage');
  const listed = await (await call('/list', { headers: { authorization: 'Bearer tok' } })).json();
  ok(listed.usage && listed.usage.total === stored && listed.usage.max_total === 8e9 && listed.usage.keep_days === 90, '/list reports usage and caps');
  ok(I.usageWarning({ total: 7e9, max_total: 8e9 }).includes('88 %') && I.usageWarning({ total: 1e9, max_total: 8e9 }) === '' && I.usageWarning(null) === '',
    'pipeline warns from 80 % of the cap');

  // ---- uploads at the same moment can't pass the cap together, and the counter misses none of them
  const before = new Map(store), one1 = gz(bundle(7)).length;
  env.MAX_TOTAL_BYTES = String(stored + 2 * one1 + 5);
  const burst = await Promise.all(Array.from({ length: 8 }, () => up(gz(bundle(7)))));
  const accepted = burst.filter(x => x.status === 200).length;
  const held = inboxKeys().reduce((n, k) => n + store.get(k).body.length, 0);
  ok(accepted === 2 && burst.every(x => [200, 429, 507].includes(x.status)) && held === usage().total && held <= +env.MAX_TOTAL_BYTES,
    '8 uploads at once, room for 2: ' + burst.map(x => x.status).join(' '));
  store.delete('meta/usage.json');   // counter lost: rebuilt from the bucket, not taken as 0
  ok((await up(gz(bundle(7)))).status === 507, 'total cap holds without the counter file');
  delete env.MAX_TOTAL_BYTES;
  store.set('meta/usage.json', { body: Buffer.from('broken') });
  ok((await up(gz(bundle(7)))).status === 200 && usage().count === 6, 'damaged counter: rebuilt from the bucket');
  env.MAX_DAY_UPLOADS = '1';
  r = await up(gz(bundle(7)));
  ok(r.status === 507 && /today/.test((await r.json()).error), 'cap on the number of uploads a day');
  delete env.MAX_DAY_UPLOADS;
  store.clear();
  for (const [k, v] of before) store.set(k, v);

  // ---- daily cron: scans older than KEEP_DAYS go, the total is recounted from the bucket
  const oldKey = 'inbox/2026-01-01/0123456789abcdef.json.gz';
  store.set(oldKey, { body: Buffer.alloc(1000), meta: {}, uploaded: new Date(Date.now() - 100 * 86400 * 1000) });
  store.get('meta/usage.json').body = Buffer.from(JSON.stringify({ ...usage(), total: 123456789 }));   // drifted
  const waits = [];
  await W.scheduled({ scheduledTime: Date.now() }, env, { waitUntil: p => waits.push(p) });
  await Promise.all(waits);
  ok(!store.has(oldKey) && inboxKeys().length === 3, 'cron: expired scan deleted, recent ones kept');
  ok(usage().total === stored && usage().count === 3 && usage().counted, 'cron: total recounted ' + JSON.stringify(usage()) + ' ' + stored);

  // a garbage upload that is gzip (stored by the Worker, refused by inbox.js)
  await up(zlib.gzipSync(Buffer.from('{"format":"nope"}')));

  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'inbox-test-'));
  const samples = path.join(tmp, 'samples'), dir = path.join(tmp, 'dl');
  fs.mkdirSync(samples);
  fs.writeFileSync(path.join(samples, I.PREFIX + 'ffffffffffffffff.json'), '{}');   // deleted on the collector since
  const fetchFn = (url, init) => W.fetch(new Request(url, init), env);
  const logs = [];
  const sum = await I.run({ base: 'https://c.example/', token: 'tok', dir, samples, fetchFn, log: m => logs.push(m) });
  ok(sum.shared === 4 && sum.downloaded === 4 && sum.used === 3 && sum.bad === 1 && sum.removed === 1, 'inbox: 3 used, 1 skipped, 1 removed');
  const files = fs.readdirSync(samples).sort();
  ok(files.length === 3 && files.every(f => f.startsWith(I.PREFIX)), 'samples written');
  const one = JSON.parse(fs.readFileSync(path.join(samples, I.PREFIX + ids[0] + '.json'), 'utf8'));
  ok(!('user' in one) && one.games[0].files[0].data_b64, 'written scan has saves and no user id');
  const again = await I.run({ base: 'https://c.example', token: 'tok', dir, samples, fetchFn, log: () => {} });
  ok(again.downloaded === 0 && again.used === 3, 'second run uses the downloads');
  ok((await call('/object?key=' + [...store.keys()].find(k => k.includes(ids[2])), { method: 'DELETE', headers: { authorization: 'Bearer tok' } })).status === 200, 'delete');
  const third = await I.run({ base: 'https://c.example', token: 'tok', dir, samples, fetchFn, log: () => {} });
  ok(third.removed === 1 && !fs.existsSync(path.join(samples, I.PREFIX + ids[2] + '.json')) && !fs.existsSync(path.join(dir, ids[2] + '.json.gz')),
    'deleted scan removed from samples/ and the downloads');

  // ---- draft.js merges the scans of one game (the least advanced is the "new game" hint)
  fs.writeFileSync(path.join(samples, 'scan_bundle.json'), JSON.stringify(bundle(1000)));   // the owner's own scan
  process.env.PC2SWITCH_ROOT = tmp;
  const D = require('../draft.js');
  const g = D.collect().get('0100AAAA00000000');
  ok(g && g.files.length === 6, 'draft.js: the 3 scans of one game add up (' + (g && g.files.length) + ' files)');
  ok(g && g.from === 'scan_bundle.json + 2 shared scans', 'draft.js: source label without shared ids (' + (g && g.from) + ')');

  fs.rmSync(tmp, { recursive: true, force: true });
  console.log(fails ? fails + ' FAILED' : 'ALL PASSED');
  process.exit(fails ? 1 : 0);
})().catch(e => { console.log('FAIL', e.stack); process.exit(1); });
