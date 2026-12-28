// TrophyNX scan collector (Cloudflare Worker + R2). README.md in this folder says how to deploy it.
//
//   POST   /upload               the app's "Share this scan" (gzipped scan_bundle.json, user id already removed)
//                                -> {"ok":true,"id":"..."}  stored as inbox/<date>/<id>.json.gz in the R2 bucket
//   GET    /list?cursor=...      \
//   GET    /object?key=...        > only with "Authorization: Bearer <INBOX_TOKEN>" (tools/pc2switch/inbox.js)
//   DELETE /object?key=...       /
//   cron (once a day)            deletes scans older than KEEP_DAYS and recounts what is stored
//
// Cost guard: R2 is the only part that can bill. Uploads are refused, before anything is written, once the bucket
// holds MAX_TOTAL_BYTES, or MAX_DAY_BYTES or MAX_DAY_UPLOADS were accepted today (wrangler.toml [vars]); the defaults
// stay inside R2's free 10 GB and 1 million writes a month. The running total lives in meta/usage.json. An upload's
// size is added there BEFORE it is stored, with a conditional write (only if nobody changed the file since it was
// read), so uploads at the same moment can't pass the cap together. When the counter can't be read or written, the
// upload is refused. The daily cron recounts the total from the bucket itself.
//
// Nothing is published from here and no IP address or account is stored. The body is stored as it is: the
// pipeline checks every scan before using it (inbox.js), so a bad upload costs nothing but storage.

const MAX_BYTES = 32 * 1024 * 1024;   // the app sends at most ~17 MB of saves, less once gzipped
const ID_RE = /^[0-9a-f]{16}$/;
const USAGE_KEY = 'meta/usage.json';
const GB = 1000 * 1000 * 1000;

function limits(env) {
  const n = (v, d) => Number.isFinite(Number(v)) && Number(v) > 0 ? Number(v) : d;
  return { total: n(env.MAX_TOTAL_BYTES, 8 * GB), day: n(env.MAX_DAY_BYTES, 1 * GB), dayUploads: n(env.MAX_DAY_UPLOADS, 5000), keepDays: n(env.KEEP_DAYS, 90) };
}

function json(obj, status = 200) {
  return new Response(JSON.stringify(obj), { status, headers: { 'content-type': 'application/json' } });
}

function sameToken(a, b) {   // constant time
  if (typeof a !== 'string' || typeof b !== 'string' || !b || a.length !== b.length) return false;
  let d = 0;
  for (let i = 0; i < a.length; i++) d |= a.charCodeAt(i) ^ b.charCodeAt(i);
  return d === 0;
}

function newId() {
  const b = new Uint8Array(8);
  crypto.getRandomValues(b);
  return [...b].map(x => x.toString(16).padStart(2, '0')).join('');
}

const today = () => new Date().toISOString().slice(0, 10);

// What the bucket really holds. Scans uploaded before `cutoff` are listed in `old` instead of being counted.
async function recount(env, cutoff = 0) {
  let cursor, total = 0, count = 0;
  const old = [];
  do {
    const r = await env.INBOX.list({ prefix: 'inbox/', cursor });
    for (const o of r.objects) {
      if (new Date(o.uploaded).getTime() < cutoff) old.push(o.key);
      else { total += o.size; count++; }
    }
    cursor = r.truncated ? r.cursor : undefined;
  } while (cursor);
  return { total, count, old };
}

// The counter and its etag (null = no such file). A missing or damaged counter is rebuilt from the bucket, never taken as 0.
async function readUsage(env) {
  const o = await env.INBOX.get(USAGE_KEY);
  let u = null;
  if (o) { try { u = JSON.parse(await o.text()); } catch (e) { u = null; } }
  const d = today(), num = v => Number(v) > 0 ? Number(v) : 0;
  if (!u || typeof u !== 'object' || !Number.isFinite(u.total) || u.total < 0) {
    const r = await recount(env);
    u = { total: r.total, count: r.count, day: d, day_bytes: num(u && u.day_bytes) };
  }
  const same = u.day === d;
  return {
    etag: o ? o.etag : null,
    usage: { total: num(u.total), day: d, day_bytes: same ? num(u.day_bytes) : 0, day_uploads: same ? num(u.day_uploads) : 0,
      count: num(u.count), counted: u.counted || '' },
  };
}

// Reads the counter, lets change(usage) edit it, and writes it only if nobody else did in between (else starts again).
// change returns a Response to stop without writing. -> null when written, that Response, or 'busy'.
async function updateUsage(env, change) {
  for (let i = 0; i < 4; i++) {
    if (i) await new Promise(r => setTimeout(r, 150 * i + Math.random() * 250));
    const { usage, etag } = await readUsage(env);
    const stop = await change(usage);
    if (stop) return stop;
    try {
      const done = await env.INBOX.put(USAGE_KEY, JSON.stringify(usage), {
        httpMetadata: { contentType: 'application/json' },
        onlyIf: etag ? { etagMatches: etag } : { etagDoesNotMatch: '*' },
      });
      if (done) return null;
    } catch (e) { /* R2 takes about one write a second to one key: try again */ }
  }
  return 'busy';
}

function overCap(u, len, lim) {
  if (u.total + len > lim.total) return json({ ok: false, error: 'the collector is full, try again in a few days' }, 507);
  if (u.day_bytes + len > lim.day || u.day_uploads + 1 > lim.dayUploads)
    return json({ ok: false, error: 'the collector is full for today, try again tomorrow' }, 507);
  return null;
}

async function upload(request, env) {
  const version = request.headers.get('x-trophynx-version') || '';
  if (!/^\d+\.\d+\.\d+$/.test(version)) return json({ ok: false, error: 'not sent by TrophyNX' }, 400);
  const len = Number(request.headers.get('content-length') || 0);
  if (!len) return json({ ok: false, error: 'empty upload' }, 411);
  if (len > MAX_BYTES) return json({ ok: false, error: 'scan too large' }, 413);
  if (env.LIMITER) {   // optional rate limit binding (wrangler.toml), keyed by IP only for the moment of the check
    const ip = request.headers.get('cf-connecting-ip') || 'unknown';
    const { success } = await env.LIMITER.limit({ key: ip });
    if (!success) return json({ ok: false, error: 'too many uploads, try again later' }, 429);
  }
  const lim = limits(env);
  const early = overCap((await readUsage(env)).usage, len, lim);   // before the body is read
  if (early) return early;
  const body = await request.arrayBuffer();
  const head = new Uint8Array(body, 0, Math.min(2, body.byteLength));
  if (body.byteLength > MAX_BYTES || body.byteLength > len || head[0] !== 0x1f || head[1] !== 0x8b)
    return json({ ok: false, error: 'not a gzipped scan' }, 400);
  const size = body.byteLength;
  const refused = await updateUsage(env, u => {   // reserve the space first; if storing fails, the cron gives it back
    const full = overCap(u, size, lim);
    if (full) return full;
    u.total += size;
    u.day_bytes += size;
    u.day_uploads += 1;
    u.count += 1;
  });
  if (refused === 'busy') return json({ ok: false, error: 'too many uploads, try again later' }, 429);   // the app retries
  if (refused) return refused;
  const id = newId();
  const key = `inbox/${today()}/${id}.json.gz`;
  await env.INBOX.put(key, body, {
    httpMetadata: { contentType: 'application/gzip' },
    customMetadata: { app_version: version },
  });
  return json({ ok: true, id });
}

// Daily: delete scans older than keepDays, then recount the bucket (the counter's source of truth).
async function sweep(env, now = Date.now()) {
  const cutoff = now - limits(env).keepDays * 86400 * 1000;
  const { old } = await recount(env, cutoff);   // list everything first: deleting while paging could skip keys
  for (let i = 0; i < old.length; i += 1000) await env.INBOX.delete(old.slice(i, i + 1000));   // R2: 1000 keys a call
  // Recounted again whenever an upload came in meanwhile. Still busy: the old, higher total stays until tomorrow.
  await updateUsage(env, async u => {
    const r = await recount(env);
    Object.assign(u, { total: r.total, count: r.count, counted: new Date(now).toISOString() });
  });
}

async function admin(request, env, url) {
  const auth = request.headers.get('authorization') || '';
  if (!sameToken(auth.replace(/^Bearer /, ''), env.INBOX_TOKEN)) return json({ ok: false, error: 'unauthorized' }, 401);
  if (url.pathname === '/list' && request.method === 'GET') {
    const r = await env.INBOX.list({ prefix: 'inbox/', cursor: url.searchParams.get('cursor') || undefined, include: ['customMetadata'] });
    const lim = limits(env), u = (await readUsage(env)).usage;
    return json({
      ok: true,
      objects: r.objects.map(o => ({ key: o.key, size: o.size, uploaded: o.uploaded, app_version: (o.customMetadata || {}).app_version || '' })),
      cursor: r.truncated ? r.cursor : null,
      usage: { total: u.total, max_total: lim.total, day_bytes: u.day_bytes, max_day: lim.day, day_uploads: u.day_uploads, max_day_uploads: lim.dayUploads, keep_days: lim.keepDays, count: u.count, counted: u.counted },
    });
  }
  const key = url.searchParams.get('key') || '';
  const m = key.match(/^inbox\/\d{4}-\d{2}-\d{2}\/([0-9a-f]+)\.json\.gz$/);
  if (url.pathname !== '/object' || !m || !ID_RE.test(m[1])) return json({ ok: false, error: 'not found' }, 404);
  if (request.method === 'GET') {
    const o = await env.INBOX.get(key);
    if (!o) return json({ ok: false, error: 'not found' }, 404);
    return new Response(o.body, { headers: { 'content-type': 'application/gzip' } });
  }
  if (request.method === 'DELETE') {
    const o = await env.INBOX.head(key);
    await env.INBOX.delete(key);
    if (o) await updateUsage(env, u => {
      u.total = Math.max(0, u.total - o.size);
      u.count = Math.max(0, u.count - 1);
    });
    return json({ ok: true });
  }
  return json({ ok: false, error: 'method not allowed' }, 405);
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === '/upload') {
      if (request.method !== 'POST') return json({ ok: false, error: 'method not allowed' }, 405);
      return upload(request, env);
    }
    if (url.pathname === '/list' || url.pathname === '/object') return admin(request, env, url);
    if (url.pathname === '/') return new Response('TrophyNX scan collector\n');
    return json({ ok: false, error: 'not found' }, 404);
  },
  async scheduled(event, env, ctx) {
    ctx.waitUntil(sweep(env, event.scheduledTime || Date.now()));
  },
};
