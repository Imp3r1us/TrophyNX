// Reads a Switch game's code file (exefs/main, NSO) into one memory image, pointers in place. Offsets are those of the
// loaded module ("main+0x..."). Same steps as scout/source/hook.cpp loadImage.
'use strict';

// LZ4 block, straight into dst[at .. at + size).
function lz4(src, dst, at, size) {
  let i = 0, o = at;
  const end = at + size;
  while (i < src.length) {
    const token = src[i++];
    let n = token >> 4;
    if (n === 15) { let b; do { b = src[i++]; n += b; } while (b === 255); }
    if (i + n > src.length || o + n > end) throw new Error('main: damaged compressed data');
    src.copy(dst, o, i, i + n); i += n; o += n;
    if (i >= src.length) break;
    const back = src[i] | (src[i + 1] << 8); i += 2;
    let m = token & 15;
    if (m === 15) { let b; do { b = src[i++]; m += b; } while (b === 255); }
    m += 4;
    if (!back || o - back < at || o + m > end) throw new Error('main: damaged compressed data');
    if (back >= m) { dst.copy(dst, o, o - back, o - back + m); o += m; } else for (; m > 0; m--, o++) dst[o] = dst[o - back];
  }
  if (o !== end) throw new Error('main: damaged compressed data');
}

function loadNso(file) {
  if (file.length < 0x100 || file.toString('latin1', 0, 4) !== 'NSO0') throw new Error('main is not an NSO file');
  const u = o => file.readUInt32LE(o);
  const flags = u(0x0C);
  const segs = [0x10, 0x20, 0x30].map((o, i) => ({ file: u(o), mem: u(o + 4), size: u(o + 8), packed: u(0x60 + 4 * i), lz4: !!(flags & (1 << i)) }));
  const mem = Buffer.alloc(segs[2].mem + segs[2].size);
  for (const s of segs) {
    const raw = file.subarray(s.file, s.file + (s.lz4 ? s.packed : s.size));
    if (s.file + raw.length > file.length || s.mem + s.size > mem.length) throw new Error('main: segment out of range');
    if (s.lz4) lz4(raw, mem, s.mem, s.size); else raw.copy(mem, s.mem);
  }
  const img = {
    mem, text: segs[0], ro: segs[1], data: segs[2], buildId: file.toString('hex', 0x40, 0x60).replace(/(00)+$/, '').toUpperCase(),
    u8: a => a >= 0 && a < mem.length ? mem[a] : 0,
    u16: a => a >= 0 && a + 2 <= mem.length ? mem.readUInt16LE(a) : 0,
    u32: a => a >= 0 && a + 4 <= mem.length ? mem.readUInt32LE(a) : 0,
    // addresses and counts only: past 2^53 a value is no pointer, NaN says so
    u64: a => { if (!(a >= 0) || a + 8 > mem.length) return 0; const h = mem.readUInt32LE(a + 4); return h > 0x1FFFFF ? NaN : h * 4294967296 + mem.readUInt32LE(a); },
  };
  relocate(img);
  return img;
}

function relocate(img) {
  const { mem, u32, u64 } = img;
  const mod0 = u32(4);
  if (mod0 + 16 > mem.length || mem.toString('latin1', mod0, mod0 + 4) !== 'MOD0') throw new Error('no MOD0 header in main');
  const dyn = mod0 + (u32(mod0 + 4) | 0), tag = {};
  if (u32(dyn) && u32(dyn) < 0x40 && u32(dyn + 4) && u32(dyn + 4) < 0x1000000) throw new Error('main is 32-bit code: only 64-bit games can be read');
  for (let o = dyn; o + 16 <= mem.length; o += 16) { const t = u64(o); if (t === 0) break; tag[t] = u64(o + 8); }
  const slots = [];   // [slot, target] of every pointer
  if (tag[0x24] && tag[0x23]) {
    let where = 0;
    for (let o = tag[0x24]; o < tag[0x24] + tag[0x23]; o += 8) {
      const lo = u32(o), hi = u32(o + 4);
      if (!(lo & 1)) { where = hi * 4294967296 + lo; slots.push([where, u64(where)]); where += 8; continue; }
      for (let i = 0; i < 63; i++) if (((i + 1 < 32 ? lo >>> (i + 1) : hi >>> (i + 1 - 32)) & 1)) slots.push([where + 8 * i, u64(where + 8 * i)]);
      where += 63 * 8;
    }
  }
  const symtab = tag[6] || 0;
  const apply = (at, size) => {
    for (let o = at; at && o + 24 <= at + size && o + 24 <= mem.length; o += 24) {
      const slot = u64(o), type = u32(o + 8), add = u64(o + 16);
      let v = NaN;
      if (type === 0x403) v = add;
      else if (type === 0x101 || type === 0x401 || type === 0x402) {
        const s = symtab + u32(o + 12) * 24;
        if (symtab && u32(s + 4) >>> 16) v = u64(s + 8) + (type === 0x101 ? add : 0);
      }
      if (!(v > 0) || slot + 8 > mem.length) continue;
      mem.writeUInt32LE(v % 4294967296, slot); mem.writeUInt32LE(Math.floor(v / 4294967296), slot + 4);
      slots.push([slot, v]);
    }
  };
  apply(tag[7], tag[8] || 0); apply(tag[0x17], tag[2] || 0);
  if (!slots.length) throw new Error('no pointers found in main');
  img.slots = slots;
}

module.exports = { loadNso, lz4 };
