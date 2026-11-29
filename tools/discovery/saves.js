// Read-only access to save files for the discovery tools: nothing here opens a file for writing. A snapshot is a file or a
// folder (explicit path, no guessing); every file is read once, hashed (SHA-256) and recognised by signature or parser.
'use strict';
const fs = require('fs'), path = require('path');
const IR = require('./ir.js');
const D = require('../pc2switch/draft.js');

const MAX_FILES = 200, MAX_BYTES = 16 * 1024 * 1024;

function listFiles(root, notes, rel = '', depth = 0, out = []) {
  let names;
  try { names = fs.readdirSync(path.join(root, rel)).sort(); } catch (e) { notes.push(path.join(root, rel) + ': cannot read the folder (' + e.code + ')'); return out; }
  for (const n of names) {
    const r = rel ? rel + '/' + n : n, p = path.join(root, r);
    let st;
    try { st = fs.statSync(p); } catch (e) { notes.push(r + ': cannot stat'); continue; }
    if (st.isDirectory()) { if (depth < 6) listFiles(root, notes, r, depth + 1, out); }
    else out.push({ rel: r, size: st.size });
  }
  return out;
}

// -> { path, files: Map(rel -> {rel,size,sha256,data}), notes[] }. A single file is keyed by its own name.
function readSnapshot(p) {
  const notes = [], files = new Map();
  let st;
  try { st = fs.statSync(p); } catch (e) { return { path: p, files, notes: [p + ': not found'] }; }
  const list = st.isDirectory() ? listFiles(p, notes) : [{ rel: path.basename(p), size: st.size, single: true }];
  for (const f of list) {
    if (files.size >= MAX_FILES) { notes.push('more than ' + MAX_FILES + ' files: the rest was not read'); break; }
    if (f.size > MAX_BYTES) { notes.push(f.rel + ': ' + f.size + ' bytes, over the ' + MAX_BYTES + ' byte limit, not read'); continue; }
    let data;
    try { data = fs.readFileSync(f.single ? p : path.join(p, f.rel)); } catch (e) { notes.push(f.rel + ': cannot read (' + e.code + ')'); continue; }
    files.set(f.rel, { rel: f.rel, size: data.length, sha256: IR.sha256(data), data: new Uint8Array(data.buffer, data.byteOffset, data.length) });
  }
  return { path: p, files, notes };
}

const entropy = u8 => {
  if (!u8.length) return 0;
  const c = new Array(256).fill(0);
  for (const b of u8) c[b]++;
  let h = 0;
  for (const n of c) if (n) { const p = n / u8.length; h -= p * Math.log2(p); }
  return +h.toFixed(2);
};

// Recognition by signature first, then by the parsers the app already has. Anything else is "binary" with a diagnostic.
function recognize(u8) {
  if (u8.length < 16) return { format: 'too-small', note: 'fewer than 16 bytes' };
  const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
  if (u8[0] === 0x4d && u8[1] === 0x43 && u8[2] === 0x30 && u8[3] === 0x32) {   // 'MC02': Xbox 360 EA profile save (Need for Speed Most Wanted)
    if (dv.getUint32(4) === u8.length) return { format: 'ea-mc02', endian: 'big', reader: 'binary_le', magic: 'MC02', note: 'size field (big-endian u32 at 4) equals the file size' };
    return { format: 'ea-mc02-damaged', endian: 'big', note: 'MC02 header, but its size field (' + dv.getUint32(4) + ') is not the file size (' + u8.length + '): truncated or not this layout' };
  }
  const t = D.treeOf({ data: u8 });
  if (t) return { format: 'tree', reader: t.reader, tree: t.tree, xorKey: t.xorKey };
  const h = entropy(u8);
  return { format: h > 7.5 ? 'encrypted-or-compressed' : 'binary', entropy: h, note: h > 7.5 ? 'entropy ' + h + ' bits/byte: probably encrypted or compressed, not analysed' : 'unknown binary layout' };
}

module.exports = { readSnapshot, recognize, entropy, MAX_FILES, MAX_BYTES };
