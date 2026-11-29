// Xbox 360 XEX2 executables: identification, resource table, and extraction of the title-data resource (the XDBF with the
// achievements) WHEN THE FILE IS READABLE AS IT IS. Layout from Xenia (xex2_info.h, BSD-3) and Xenia Manager (BSD-3): independent code.
//
//   header (big-endian): 'XEX2', module flags, PE data offset, reserved, security offset, optional-header count, then {id u32, value u32}.
//   id low byte 0 or 1 = the value is the data; 0xFF = value is an offset to a block whose first u32 is its size; other n = offset to n*4 bytes.
//     0x000002FF resource info   [size u32] then {name[8], address u32, size u32}...   (the name is the title id in hex for the title data)
//     0x000003FF file format     [size u32] encryption u16 (0 none, 1 normal), compression u16 (0 none, 1 basic, 2 normal/LZX, 3 delta)
//                                basic compression: {data size u32, zero size u32} pairs
//     0x00040006 execution info  media id, version, base version, TITLE ID (+12)...      0x00010201 image base address
//
// What this does NOT do, on purpose: retail XEX files are AES-encrypted (key unwrapped with a console key) and LZX-compressed. Every known extractor
// (Xenia, Xenia Manager) decrypts them with built-in keys. This tool does not: it reports the step that is unavailable, so the title data can be extracted
// with a tool of the user's choice (see tools/discovery/README.md) and read with --xdbf. Unencrypted images (encryption 0) with no or basic compression are read.
'use strict';
const Xdbf = require('./xdbf.js');

const MAX_IMAGE = 256 * 1024 * 1024;   // same bound as Xenia Manager
const ENC = { 0: 'none', 1: 'normal (AES)' }, COMP = { 0: 'none', 1: 'basic', 2: 'normal (LZX)', 3: 'delta' };

// -> { ok, error?, info }. Never throws. info: { titleId, flags, peOffset, imageBase, encryption, compression, resources:[{name,address,size}] }
function inspect(buf) {
  const u8 = buf instanceof Uint8Array ? buf : new Uint8Array(buf);
  const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
  const fail = error => ({ ok: false, error, info: null });
  if (u8.length < 0x18) return fail('too small to be an XEX2 file');
  const magic = String.fromCharCode(u8[0], u8[1], u8[2], u8[3]);
  if (magic === 'XEX1') return fail('XEX1 (older format) is not supported');
  if (magic !== 'XEX2') return fail('not an XEX2 file (magic "' + magic.replace(/[^\x20-\x7e]/g, '?') + '")');
  const info = { flags: dv.getUint32(4), peOffset: dv.getUint32(8), securityOffset: dv.getUint32(16), titleId: '', imageBase: 0, encryption: null, compression: null, resources: [], fileFormatOffset: 0 };
  const count = dv.getUint32(20);
  if (count > 256 || 0x18 + count * 8 > u8.length) return fail('optional header table is outside the file');
  const need = (off, n) => off >= 0 && off + n <= u8.length;
  for (let i = 0; i < count; i++) {
    const id = dv.getUint32(0x18 + i * 8), v = dv.getUint32(0x1c + i * 8), size = id & 0xff;
    if (id === 0x10201) info.imageBase = v;
    else if (id === 0x2ff) {
      if (!need(v, 4)) return fail('resource table is outside the file');
      const total = dv.getUint32(v);
      if (total < 4 || !need(v, total) || (total - 4) % 16) return fail('resource table has an impossible size (' + total + ')');
      for (let o = v + 4; o + 16 <= v + total; o += 16)
        info.resources.push({ name: String.fromCharCode(...u8.subarray(o, o + 8)).replace(/\0+$/, ''), address: dv.getUint32(o + 8), size: dv.getUint32(o + 12) });
    } else if (id === 0x3ff) {
      if (!need(v, 8)) return fail('file format block is outside the file');
      info.encryption = dv.getUint16(v + 4); info.compression = dv.getUint16(v + 6); info.fileFormatOffset = v;
    } else if (id === 0x40006) {
      if (!need(v, 16)) return fail('execution info is outside the file');
      info.titleId = dv.getUint32(v + 12).toString(16).toUpperCase().padStart(8, '0');
    } else if (size > 1 && size !== 0xff && !need(v, size * 4)) return fail('optional header 0x' + id.toString(16) + ' is outside the file');
  }
  if (info.encryption === null) return fail('no file format block: not a usable XEX2 file');
  return { ok: true, info };
}

// Builds the loaded image when the file can be read without a key and without LZX. -> { data } or { status, diagnostic }
function image(buf, info) {
  const u8 = buf instanceof Uint8Array ? buf : new Uint8Array(buf);
  const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
  if (info.encryption !== 0)
    return { status: 'encrypted', diagnostic: 'the image is encrypted (' + (ENC[info.encryption] || 'type ' + info.encryption) + '): reading the title data would need the console keys, which this tool does not use' };
  if (info.compression === 0) {
    if (info.peOffset > u8.length) return { status: 'invalid', diagnostic: 'PE data offset is outside the file' };
    return { data: u8.subarray(info.peOffset) };
  }
  if (info.compression === 1) {   // basic: {data size, zero size} pairs, the zeros are not stored
    const f = info.fileFormatOffset, total = dv.getUint32(f);
    const parts = []; let p = info.peOffset, size = 0;
    for (let o = f + 8; o + 8 <= f + total; o += 8) {
      const d = dv.getUint32(o), z = dv.getUint32(o + 4);
      if (d === 0 && z === 0) continue;
      size += d + z;
      if (size > MAX_IMAGE || p + d > u8.length) return { status: 'invalid', diagnostic: 'basic compression blocks do not fit the file or the size limit' };
      parts.push(u8.subarray(p, p + d), new Uint8Array(z)); p += d;
    }
    const out = new Uint8Array(size); let q = 0;
    for (const part of parts) { out.set(part, q); q += part.length; }
    return { data: out };
  }
  return { status: 'compressed', diagnostic: 'the image uses ' + (COMP[info.compression] || 'type ' + info.compression) + ' compression, which is not read here' };
}

// Full path: identify -> resource table -> extract -> XDBF. Each failure says which step could not be done.
// -> { status: 'ok'|'invalid'|'no-resource'|'encrypted'|'compressed', step, diagnostic, info, titleId, xdbf? }
function extract(buf) {
  const r = inspect(buf);
  if (!r.ok) return { status: 'invalid', step: 'identification', diagnostic: r.error, info: null };
  const info = r.info;
  const titleId = info.titleId;
  const res = info.resources.find(x => x.name.toUpperCase() === titleId) || info.resources.find(x => /^[0-9A-F]{8}$/i.test(x.name));
  const out = { info, titleId: titleId || (res ? res.name.toUpperCase() : '') };
  if (!res) return { ...out, status: 'no-resource', step: 'resource table', diagnostic: 'the resource table has no title-data resource (' + info.resources.length + ' resource(s))' };
  out.resource = res;
  const img = image(buf, info);
  if (!img.data) return { ...out, status: img.status, step: 'extraction', diagnostic: img.diagnostic + '. Title-data resource: "' + res.name + '", ' + res.size + ' bytes at 0x' + res.address.toString(16).toUpperCase() + '.' };
  const off = res.address - info.imageBase;
  if (!info.imageBase || off < 0 || off + res.size > img.data.length) return { ...out, status: 'invalid', step: 'extraction', diagnostic: 'the resource lies outside the image' };
  const data = img.data.subarray(off, off + res.size);
  try { Xdbf.parse(data); } catch (e) { return { ...out, status: 'invalid', step: 'XDBF parsing', diagnostic: e.message }; }
  return { ...out, status: 'ok', step: 'done', diagnostic: '', xdbf: data };
}
module.exports = { inspect, extract, image };
