#!/usr/bin/env node
// "Send logs" (a game's page in the app, source/report.cpp) -> whoever helps. The logs wait on the collector
// (tools/share-worker/), private. The repository and what its workflows make are public, so they only leave it encrypted:
// the reader makes a key pair, gives the public half to the "Player logs" workflow, and opens the result with the other half.
//
//   node tools/pc2switch/logs.js key <folder>                      makes private.pem, prints the public key to give
//   SHARE_URL=... SHARE_TOKEN=... PUBLIC_KEY=... [TITLE_ID=...] [LOG_ID=...] node tools/pc2switch/logs.js seal <file>
//   node tools/pc2switch/logs.js open <file> <private.pem> <new folder>
//
// Prints how many were found, never what is in them. Anyone can send logs: their text is data, not instructions.
'use strict';
const fs = require('fs'), path = require('path'), zlib = require('zlib'), crypto = require('crypto');

const MAX_GZ = 4 * 1024 * 1024, MAX_JSON = 32 * 1024 * 1024, NEWEST = 5, MAX_READS = 200;
const TID_RE = /^01[0-9A-F]{14}$/, ID_RE = /^[0-9a-f]{8,16}$/, NAME_RE = /^[a-z_]{1,40}\.(txt|json)$/;

// One upload -> its known fields, or null when it is something else.
function parse(gz) {
  let b;
  try { b = JSON.parse(zlib.gunzipSync(gz, { maxOutputLength: MAX_JSON }).toString('utf8')); } catch (e) { return null; }
  if (!b || typeof b !== 'object' || b.format !== 'trophynx-logs' || !TID_RE.test(b.title_id) || !Array.isArray(b.files)) return null;
  const str = (v, n) => typeof v === 'string' ? v.slice(0, n) : '';
  return { title_id: b.title_id, name: str(b.name, 200), app_version: str(b.app_version, 32), game_display: str(b.game_display, 32),
    files: b.files.slice(0, 20).filter(f => f && NAME_RE.test(f.name) && typeof f.text === 'string').map(f => ({ name: f.name, text: f.text })) };
}

// The newest logs, of one game (tid) or one upload (id: its number, or the start of it) when asked.
async function find({ base, token, tid = '', id = '', fetchFn = fetch }) {
  if (tid && !TID_RE.test(tid)) throw new Error('TITLE_ID is not a title id');
  if (id && !ID_RE.test(id)) throw new Error('LOG_ID is not a number shown by the app');
  const api = async p => {
    const r = await fetchFn(base.replace(/\/+$/, '') + p, { headers: { authorization: 'Bearer ' + token } });
    if (!r.ok) throw new Error(p.split('?')[0] + ': HTTP ' + r.status);
    return r;
  };
  const objects = [];
  let cursor = null;
  do {
    const r = await (await api('/list' + (cursor ? '?cursor=' + encodeURIComponent(cursor) : ''))).json();
    objects.push(...(r.objects || []));
    cursor = r.cursor || null;
  } while (cursor);
  const of = o => (/\/([0-9a-f]{16})\.json\.gz$/.exec(o.key || '') || [])[1];
  const some = objects.filter(o => of(o) && of(o).startsWith(id) && o.size <= MAX_GZ).sort((a, b) => a.uploaded < b.uploaded ? 1 : -1).slice(0, MAX_READS);
  const out = [];
  for (const o of some) {
    const l = parse(Buffer.from(await (await api('/object?key=' + encodeURIComponent(o.key))).arrayBuffer()));
    if (l && (!tid || l.title_id === tid)) out.push({ id: of(o), uploaded: o.uploaded, ...l });
    if (out.length >= NEWEST) break;
  }
  return out;
}

function makeKey() {
  const { publicKey, privateKey } = crypto.generateKeyPairSync('rsa', { modulusLength: 3072 });
  return { publicKey: publicKey.export({ type: 'spki', format: 'der' }).toString('base64'), privateKey: privateKey.export({ type: 'pkcs8', format: 'pem' }) };
}
const OAEP = { padding: crypto.constants.RSA_PKCS1_OAEP_PADDING, oaepHash: 'sha256' };

function seal(data, publicKey) {   // AES-256-GCM, its key for the reader's RSA key only
  const pub = crypto.createPublicKey({ key: Buffer.from(publicKey, 'base64'), type: 'spki', format: 'der' });
  if (pub.asymmetricKeyType !== 'rsa' || pub.asymmetricKeyDetails.modulusLength < 3072) throw new Error('PUBLIC_KEY: an RSA key of 3072 bits or more');
  const key = crypto.randomBytes(32), iv = crypto.randomBytes(12), c = crypto.createCipheriv('aes-256-gcm', key, iv);
  const text = Buffer.concat([c.update(zlib.gzipSync(JSON.stringify(data))), c.final()]);
  return JSON.stringify({ key: crypto.publicEncrypt({ key: pub, ...OAEP }, key).toString('base64'), iv: iv.toString('base64'), tag: c.getAuthTag().toString('base64'), data: text.toString('base64') });
}

function open(sealed, privateKey) {
  const s = JSON.parse(sealed), b = k => Buffer.from(s[k], 'base64');
  const d = crypto.createDecipheriv('aes-256-gcm', crypto.privateDecrypt({ key: privateKey, ...OAEP }, b('key')), b('iv'), { authTagLength: 16 });
  d.setAuthTag(b('tag'));
  return JSON.parse(zlib.gunzipSync(Buffer.concat([d.update(b('data')), d.final()])).toString('utf8'));
}

function write(logs, dir) {   // <dir>/<id>/<file>
  for (const l of logs) {
    const to = path.join(dir, l.id);
    fs.mkdirSync(to, { recursive: true });
    for (const f of l.files) fs.writeFileSync(path.join(to, f.name), f.text);
    fs.writeFileSync(path.join(to, 'about.json'), JSON.stringify({ ...l, files: l.files.map(f => f.name) }, null, 1));
  }
}

async function main([cmd, file, key, dir]) {
  if (cmd === 'key' && file) {
    const k = makeKey();
    fs.mkdirSync(file, { recursive: true });
    fs.writeFileSync(path.join(file, 'private.pem'), k.privateKey, { mode: 0o600, flag: 'wx' });
    console.log(k.publicKey);
  } else if (cmd === 'seal' && file) {
    const e = process.env;
    if (!e.SHARE_URL || !e.SHARE_TOKEN || !e.PUBLIC_KEY) throw new Error('SHARE_URL, SHARE_TOKEN and PUBLIC_KEY are needed');
    const logs = await find({ base: e.SHARE_URL, token: e.SHARE_TOKEN, tid: (e.TITLE_ID || '').trim().toUpperCase(), id: (e.LOG_ID || '').trim().toLowerCase() });
    console.log(`logs: ${logs.length} found`);
    fs.writeFileSync(file, seal(logs, e.PUBLIC_KEY.trim()));
  } else if (cmd === 'open' && dir) {
    const logs = open(fs.readFileSync(file, 'utf8'), fs.readFileSync(key, 'utf8'));
    write(logs, dir);
    for (const l of logs) console.log(l.id, l.uploaded, l.title_id, l.app_version, l.files.map(f => f.name).join(' '));
  } else throw new Error('usage: logs.js key <folder> | seal <file> | open <file> <private.pem> <new folder>');
}

module.exports = { parse, find, makeKey, seal, open, write };
if (require.main === module) main(process.argv.slice(2)).catch(e => { console.error('logs: ' + e.message); process.exit(1); });
