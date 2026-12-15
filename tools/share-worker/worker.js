// TrophyNX scan collector (Cloudflare Worker + R2). README.md in this folder says how to deploy it.
//
//   POST   /upload               the app's "Share this scan" (gzipped scan_bundle.json, user id already removed)
//                                -> {"ok":true,"id":"..."}  stored as inbox/<date>/<id>.json.gz in the R2 bucket
//   GET    /list?cursor=...      \
//   GET    /object?key=...        > only with "Authorization: Bearer <INBOX_TOKEN>" (tools/pc2switch/inbox.js)
//   DELETE /object?key=...       /
//
// Nothing is published from here and no IP address or account is stored. The body is stored as it is: the
// pipeline checks every scan before using it (inbox.js), so a bad upload costs nothing but storage.

const MAX_BYTES = 32 * 1024 * 1024;   // the app sends at most ~17 MB of saves, less once gzipped
const ID_RE = /^[0-9a-f]{16}$/;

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
  const body = await request.arrayBuffer();
  const head = new Uint8Array(body, 0, Math.min(2, body.byteLength));
  if (body.byteLength > MAX_BYTES || head[0] !== 0x1f || head[1] !== 0x8b) return json({ ok: false, error: 'not a gzipped scan' }, 400);
  const id = newId();
  const key = `inbox/${new Date().toISOString().slice(0, 10)}/${id}.json.gz`;
  await env.INBOX.put(key, body, {
    httpMetadata: { contentType: 'application/gzip' },
    customMetadata: { app_version: version },
  });
  return json({ ok: true, id });
}

async function admin(request, env, url) {
  const auth = request.headers.get('authorization') || '';
  if (!sameToken(auth.replace(/^Bearer /, ''), env.INBOX_TOKEN)) return json({ ok: false, error: 'unauthorized' }, 401);
  if (url.pathname === '/list' && request.method === 'GET') {
    const r = await env.INBOX.list({ prefix: 'inbox/', cursor: url.searchParams.get('cursor') || undefined, include: ['customMetadata'] });
    return json({
      ok: true,
      objects: r.objects.map(o => ({ key: o.key, size: o.size, uploaded: o.uploaded, app_version: (o.customMetadata || {}).app_version || '' })),
      cursor: r.truncated ? r.cursor : null,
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
    await env.INBOX.delete(key);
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
};
