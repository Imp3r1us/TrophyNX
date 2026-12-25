#!/usr/bin/env node
// Shared scans -> samples/. Downloads every scan players shared from the app (ZR, then "Share") from the collector
// (tools/share-worker/), checks it, keeps only the fields draft.js and bulk.js read, and writes it as
// samples/scan_bundle-shared-<id>.json (git-ignored: shared saves are never committed or published).
//
//   SHARE_URL=https://trophynx-share.<account>.workers.dev SHARE_TOKEN=... node tools/pc2switch/inbox.js [--dir DIR]
//
// Downloads are kept in --dir (default: <temp>/trophynx-inbox), so a local run fetches each scan once. Never point it
// at .pc2switch-cache: the workflow saves that folder in the Actions cache, which pull requests from forks can read.
// A scan removed from the collector (a player asked for its deletion) is removed from samples/ and from --dir.
'use strict';
const fs = require('fs'), os = require('os'), path = require('path'), zlib = require('zlib');

const ROOT = path.join(__dirname, '..', '..');
const SAMPLES = path.join(ROOT, 'samples');
const PREFIX = 'scan_bundle-shared-';
const MAX_JSON = 64 * 1024 * 1024;   // a bundle is < 25 MB; anything bigger is not one
const MAX_GAMES = 5000, MAX_FILES = 500;
const TID_RE = /^01[0-9A-F]{14}$/, B64_RE = /^[A-Za-z0-9+/]*={0,2}$/, ID_RE = /^[0-9a-f]{16}$/;

const str = (v, max) => typeof v === 'string' ? v.slice(0, max) : '';
// Formats draft.js and bulk.js can use. Shared backups also hold binary and encrypted saves: they stay in the collector
// (the save database, for Save Lab work), and only these reach samples/, so a run's memory does not grow with them.
const USABLE = new Set(['json', 'json-xor', 'byml', 'gvas', 'nrbf', 'sgb', 'deltarune', 'drifter', 'fez', 'rpgmaker', 'gamemaker', 'xml', 'text']);

// A shared scan -> the bundle samples/ gets, or throws with the reason. Only known fields are kept: no "user".
function sanitize(b) {
  if (b && (b.format === 'trophynx-report' || b.format === 'trophynx-names' || b.format === 'trophynx-logs')) return null;   // reports.js, names.js, logs.js
  if (!b || typeof b !== 'object' || b.format !== 'trophynx-scan') throw new Error('not a TrophyNX scan');
  if (!Array.isArray(b.games) || b.games.length > MAX_GAMES) throw new Error('no game list');
  const games = [];
  for (const g of b.games) {
    const tid = String((g && g.title_id) || '').toUpperCase();
    if (!TID_RE.test(tid)) continue;
    const files = [];
    for (const f of Array.isArray(g.files) ? g.files.slice(0, MAX_FILES) : []) {
      if (!f || typeof f.path !== 'string' || !f.path || f.path.length > 512) continue;
      const out = { path: f.path, format: str(f.format, 32), size: Number.isFinite(f.size) ? f.size : 0 };
      if (typeof f.data_b64 === 'string' && f.data_b64.length && USABLE.has(out.format) && B64_RE.test(f.data_b64)) out.data_b64 = f.data_b64;
      files.push(out);
    }
    games.push({ title_id: tid, name: str(g.name, 200), reader: str(g.reader, 64), verdict: str(g.verdict, 32), files,
      ...(g.unreadable === true ? { unreadable: true } : {}), ...(Number.isInteger(g.game_version) ? { game_version: g.game_version } : {}) });
  }
  if (!games.length) throw new Error('no game');
  return { format: 'trophynx-scan', version: 1, app_version: str(b.app_version, 32), generated: Number.isFinite(b.generated) ? b.generated : 0, games };
}

// gzip bytes -> sanitized bundle (throws on anything else)
function readShared(gz) {
  const raw = zlib.gunzipSync(gz, { maxOutputLength: MAX_JSON });
  return sanitize(JSON.parse(raw.toString('utf8')));
}

// The collector refuses uploads past its caps (tools/share-worker/wrangler.toml): say so before players hit them.
function usageWarning(u) {
  if (!u || !(u.max_total > 0)) return '';
  const gb = n => (n / 1e9).toFixed(2) + ' GB', pct = Math.round(u.total / u.max_total * 100);
  if (u.total >= u.max_total * 0.8)
    return `the collector holds ${gb(u.total)} of its ${gb(u.max_total)} cap (${pct} %): new shares are refused at 100 %. ` +
      `Raise MAX_TOTAL_BYTES or lower KEEP_DAYS in tools/share-worker/wrangler.toml (R2 is free up to 10 GB).`;
  return '';
}

async function api(base, token, p, fetchFn) {
  const r = await fetchFn(base.replace(/\/+$/, '') + p, { headers: { authorization: 'Bearer ' + token } });
  if (!r.ok) throw new Error(p.split('?')[0] + ': HTTP ' + r.status);
  return r;
}

async function run({ base, token, dir, samples = SAMPLES, fetchFn = fetch, log = console.log }) {
  fs.mkdirSync(dir, { recursive: true });
  fs.mkdirSync(samples, { recursive: true });
  const objects = [];
  let cursor = null, usage = null;
  do {
    const r = await (await api(base, token, '/list' + (cursor ? '?cursor=' + encodeURIComponent(cursor) : ''), fetchFn)).json();
    objects.push(...(r.objects || []));
    if (!usage && r.usage) usage = r.usage;
    cursor = r.cursor || null;
  } while (cursor);
  const warning = usageWarning(usage);
  if (warning) log((process.env.GITHUB_ACTIONS ? '::warning::' : '') + 'inbox: ' + warning);

  const keep = new Set(), sum = { shared: 0, downloaded: 0, used: 0, games: 0, bad: 0, removed: 0, unreadable: 0 };
  for (const o of objects) {
    const m = /\/([0-9a-f]+)\.json\.gz$/.exec(o.key || '');
    if (!m || !ID_RE.test(m[1])) continue;
    const id = m[1];
    sum.shared++;
    keep.add(id);
    const gzPath = path.join(dir, id + '.json.gz');
    if (!fs.existsSync(gzPath)) {
      const r = await api(base, token, '/object?key=' + encodeURIComponent(o.key), fetchFn);
      fs.writeFileSync(gzPath, Buffer.from(await r.arrayBuffer()));
      sum.downloaded++;
    }
    const out = path.join(samples, PREFIX + id + '.json');
    try {
      const b = readShared(fs.readFileSync(gzPath));
      if (!b) { sum.shared--; continue; }
      fs.writeFileSync(out, JSON.stringify(b));
      sum.used++;
      sum.games += b.games.length;
      // "Send this save" on a game's page: our list can't read it, most often because of another game version
      for (const g of b.games) if (g.unreadable) {
        sum.unreadable++;
        const files = g.files.slice(0, 5).map(f => f.path + ' (' + f.size + ' bytes)').join(', ');
        log((process.env.GITHUB_ACTIONS ? '::notice::' : '') + ('inbox: ' + id + ': the list of ' + g.name + ' [' + g.title_id + '] can\'t read this save, game version ' + (g.game_version ?? '?') + ': ' + files).replace(/[\r\n]+/g, ' '));
      }
    } catch (e) {
      sum.bad++;
      log('inbox: ' + id + ' skipped (' + e.message + ')');
      fs.rmSync(out, { force: true });
    }
  }
  // deleted on the collector -> gone here too
  for (const f of fs.readdirSync(samples)) {
    const m = f.startsWith(PREFIX) && /^scan_bundle-shared-([0-9a-f]+)\.json$/.exec(f);
    if (m && !keep.has(m[1])) { fs.rmSync(path.join(samples, f)); sum.removed++; }
  }
  for (const f of fs.readdirSync(dir)) {
    const m = /^([0-9a-f]+)\.json\.gz$/.exec(f);
    if (m && !keep.has(m[1])) fs.rmSync(path.join(dir, f));
  }
  log(`inbox: ${sum.shared} shared scan(s), ${sum.downloaded} new, ${sum.used} used (${sum.games} games), ${sum.bad} skipped, ${sum.removed} removed`);
  sum.warning = warning;
  return sum;
}

async function main(argv) {
  const di = argv.indexOf('--dir');
  const dir = path.resolve(di >= 0 && argv[di + 1] ? argv[di + 1] : path.join(os.tmpdir(), 'trophynx-inbox'));
  const base = process.env.SHARE_URL || '', token = process.env.SHARE_TOKEN || '';
  if (!base || !token) { console.log('inbox: SHARE_URL / SHARE_TOKEN not set, nothing to download'); return 0; }
  await run({ base, token, dir });
  return 0;
}

if (require.main === module) main(process.argv.slice(2)).then(c => process.exit(c), e => { console.error('inbox: ' + e.message); process.exit(1); });
module.exports = { sanitize, readShared, run, usageWarning, PREFIX };
