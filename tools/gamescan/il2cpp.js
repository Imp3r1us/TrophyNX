// A Unity (il2cpp) game's classes: names, fields with their types and offsets, methods with their code addresses, enums,
// text literals, and the types generic methods are used with (JsonUtility.FromJson<GameSave>). Reads global-metadata.dat
// v24.2 - v31 (same record layouts as scout/source/il2cpp.cpp) and the registration tables of main.
'use strict';

const T_VALUETYPE = 0x11, T_CLASS = 0x12, T_ARRAY = 0x14, T_GENERIC = 0x15, T_SZARRAY = 0x1d;
const PRIM = { 1: 'void', 2: 'bool', 3: 'char', 4: 'sbyte', 5: 'byte', 6: 'short', 7: 'ushort', 8: 'int', 9: 'uint', 10: 'long', 11: 'ulong', 12: 'float', 13: 'double', 14: 'string', 0x18: 'intptr', 0x19: 'uintptr', 0x1c: 'object' };

function compressed(m, at, unsigned) {
  const b = m[at];
  let u;
  if (!(b & 0x80)) u = b;
  else if ((b & 0xC0) === 0x80) u = ((b & 0x3F) << 8) | m[at + 1];
  else if ((b & 0xE0) === 0xC0) u = (((b & 0x1F) << 24) | (m[at + 1] << 16) | (m[at + 2] << 8) | m[at + 3]) >>> 0;
  else if (b === 0xF0) u = m.readUInt32LE(at + 1);
  else return b === 0xFE ? 0x7FFFFFFF : -0x80000000;
  if (unsigned) return u;
  return u & 1 ? -((u >>> 1) + 1) : u >>> 1;
}

function loadMetadata(m) {
  if (m.length < 0x100 || m.readUInt32LE(0) !== 0xFAB11BAF) throw new Error('global-metadata.dat is not Unity metadata (encrypted by the game?)');
  const version = m.readUInt32LE(4);
  if (version < 24 || version > 31) throw new Error('Unity metadata version ' + version + ' is not supported yet (24 to 31 are)');
  const u32 = o => m.readUInt32LE(o), s32 = o => m.readInt32LE(o), u16 = o => m.readUInt16LE(o);
  const table = at => { const t = { off: u32(at), size: u32(at + 4) }; if (t.off + t.size > m.length) throw new Error('metadata tables out of range'); return t; };
  const strs = table(24), meth = table(48), fdv = table(64), fdata = table(72), par = table(88), fld = table(96), td = table(160), im = table(168);
  const cache = new Map();
  const str = i => {
    if (i >= strs.size) return '';
    let s = cache.get(i);
    if (s === undefined) { const a = strs.off + i; s = m.toString('utf8', a, m.indexOf(0, a)); cache.set(i, s); }
    return s;
  };
  const L = version >= 27 ? { rec: 88, byval: 8, parent: 16, fs: 32, ms: 36, mc: 64, fc: 68 } : { rec: 92, byval: 8, parent: 20, fs: 36, ms: 40, mc: 68, fc: 72 };
  if (!td.size || td.size % L.rec || fld.size % 12 || par.size % 12 || fdv.size % 12) throw new Error('unexpected Unity metadata layout (v' + version + ', older than 24.2?)');
  const types = [];
  for (let o = td.off; o < td.off + td.size; o += L.rec) {
    const ns = str(u32(o + 4)), name = str(u32(o));
    types.push({ i: types.length, name, ns, full: ns ? ns + '.' + name : name, byval: s32(o + L.byval), parent: s32(o + L.parent), declaring: s32(o + L.byval + (version >= 27 ? 4 : 8)),
      fieldStart: s32(o + L.fs), fieldCount: u16(o + L.fc), methodStart: s32(o + L.ms), methodCount: u16(o + L.mc), image: '' });
  }
  const M = version >= 31 && meth.size % 36 === 0 && (u32(meth.off + 24) >>> 24) === 6 ? { rec: 36, ps: 16, token: 24, flags: 28, pc: 34, ret: 8 } : { rec: 32, ps: 12, token: 20, flags: 24, pc: 30, ret: 8 };
  if (meth.size % M.rec) throw new Error('unexpected Unity metadata layout (methods)');
  const methods = [];
  for (let o = meth.off; o < meth.off + meth.size; o += M.rec) {
    methods.push({ i: methods.length, name: str(u32(o)), type: s32(o + 4), ret: s32(o + M.ret), token: u32(o + M.token), isStatic: !!(u16(o + M.flags) & 0x10), paramStart: s32(o + M.ps), paramCount: u16(o + M.pc), addr: 0 });
    if ((methods[methods.length - 1].token >>> 24) !== 6) throw new Error('unexpected Unity metadata layout (method tokens)');
  }
  const param = i => ({ name: str(u32(par.off + 12 * i)), type: s32(par.off + 12 * i + 8) });
  const field = i => ({ i, name: str(u32(fld.off + 12 * i)), type: s32(fld.off + 12 * i + 4) });
  const defaults = new Map();
  for (let o = fdv.off; o < fdv.off + fdv.size; o += 12) defaults.set(s32(o), { type: s32(o + 4), data: s32(o + 8) });
  const irec = im.size % 40 === 0 ? 40 : 32, images = [];
  for (let o = im.off; o < im.off + im.size; o += irec) {
    const g = { name: str(u32(o)), start: s32(o + 8), count: u32(o + 12) };
    images.push(g);
    for (let k = g.start; k < g.start + g.count && k < types.length; k++) types[k].image = g.name;
  }
  const lit = { off: u32(8), size: u32(12) }, litData = u32(16);
  const literal = i => i >= 0 && i * 8 < lit.size ? m.toString('utf8', litData + u32(lit.off + 8 * i + 4), litData + u32(lit.off + 8 * i + 4) + u32(lit.off + 8 * i)) : '';
  const pairs = [];
  if (version < 27) { const p = table(192); for (let o = p.off; o + 8 <= p.off + p.size; o += 8) pairs.push([u32(o), u32(o + 4)]); }
  const constant = (fi, prim) => {
    const d = defaults.get(fi);
    if (!d || d.data < 0) return null;
    const a = fdata.off + d.data;
    switch (prim) {
      case 'sbyte': return m.readInt8(a); case 'byte': return m[a]; case 'short': return m.readInt16LE(a); case 'ushort': return m.readUInt16LE(a);
      case 'int': return version >= 29 ? compressed(m, a) : m.readInt32LE(a);
      case 'uint': return version >= 29 ? compressed(m, a, true) : m.readUInt32LE(a);
      default: return null;
    }
  };
  // the text of a const string field
  const text = fi => {
    const d = defaults.get(fi);
    if (!d || d.data < 0) return '';
    const a = fdata.off + d.data, n = version >= 29 ? compressed(m, a) : m.readInt32LE(a), b = m[a];
    const from = a + (version < 29 ? 4 : !(b & 0x80) ? 1 : (b & 0xC0) === 0x80 ? 2 : (b & 0xE0) === 0xC0 ? 4 : 5);
    return n > 0 && n < 4096 && from + n <= m.length ? m.toString('utf8', from, from + n) : '';
  };
  return { version, types, methods, images, param, field, literal, literalCount: lit.size / 8, pairs, constant, text };
}

// main's tables, joined with the metadata.
function link(md, img) {
  const { u32, u64 } = img, n = md.types.length, lo = img.data.mem, hi = img.mem.length;
  let reg = 0;
  for (let a = lo; a + 32 <= hi; a += 8) {
    if (u32(a) !== n || u32(a + 16) !== n || u32(a + 4) || u32(a + 20)) continue;
    const p = u64(a + 8), q = u64(a + 24);
    if (p > 0 && p < hi && q > 0 && q < hi && u32(a - 32) > 0 && u64(a - 24) < hi) { reg = a - 0x50; break; }
  }
  if (!reg) throw new Error('Unity type tables not found in main: do main and global-metadata.dat come from the same version of the game?');
  const at = o => ({ count: u32(reg + o), ptr: u64(reg + o + 8) });
  const insts = at(0x10), typesT = at(0x30), specs = at(0x40), offsets = at(0x50), usages = at(0x70);

  const memo = new Map();
  function typeAt(p, depth = 0) {   // Il2CppType* -> {kind, name, td, elem, args}
    if (!(p > 0) || depth > 6) return { kind: 'other', name: '?' };
    let t = memo.get(p);
    if (t) return t;
    const bits = u32(p + 8), code = (bits >>> 16) & 0xFF, d = u64(p);
    if (PRIM[code]) t = { kind: code === 14 ? 'string' : 'prim', name: PRIM[code] };
    else if ((code === T_CLASS || code === T_VALUETYPE) && md.types[d]) t = { kind: isEnum(d) ? 'enum' : code === T_CLASS ? 'class' : 'struct', name: md.types[d].full, td: d };
    else if (code === T_SZARRAY) { const e = typeAt(d, depth + 1); t = { kind: 'list', name: e.name + '[]', elem: e, array: true }; }
    else if (code === T_ARRAY) { const e = typeAt(u64(d), depth + 1); t = { kind: 'list', name: e.name + '[,]', elem: e }; }
    else if (code === T_GENERIC) {
      const g = md.version >= 27 ? typeAt(u64(d), depth + 1).td : u32(d), args = instArgs(u64(d + 8), depth + 1), base = md.types[g];
      const name = (base ? base.full.replace(/`\d+$/, '') : '?') + '<' + args.map(x => x.name).join(', ') + '>';
      if (base && args.length === 1 && /(List|HashSet|Queue|Stack|Collection|Reactive\w*Property)`1$/.test(base.name)) t = /Property`1$/.test(base.name) ? args[0] : { kind: 'list', name, elem: args[0], td: g };
      else if (base && args.length === 2 && /Dictionary`2$/.test(base.name)) t = { kind: 'dict', name, key: args[0], elem: args[1], td: g };
      else if (base && /^Nullable`1$/.test(base.name)) t = args[0];
      else t = { kind: 'other', name, td: g };
    } else t = { kind: code === 0x13 || code === 0x1e ? 'var' : 'other', name: '?', ofClass: code === 0x13 };
    t = Object.assign({}, t); memo.set(p, t);
    return t;
  }
  const instArgs = (inst, depth) => { const c = u32(inst), v = u64(inst + 8), out = []; if (inst > 0 && c < 16) for (let i = 0; i < c; i++) out.push(typeAt(u64(v + 8 * i), depth)); return out; };
  const typeOf = i => i >= 0 && i < typesT.count ? typeAt(u64(typesT.ptr + 8 * i)) : { kind: 'other', name: '?' };
  const attrsOf = i => u32(u64(typesT.ptr + 8 * i) + 8) & 0xFFFF;
  const enumMemo = new Map();
  function isEnum(td) { let e = enumMemo.get(td); if (e === undefined) { const t = md.types[td]; e = !!t && t.fieldCount > 0 && md.field(t.fieldStart).name === 'value__'; enumMemo.set(td, e); } return e; }
  const fieldMemo = new Map();
  function fields(td) {
    let f = fieldMemo.get(td);
    if (f) return f;
    const t = md.types[td], table = u64(offsets.ptr + 8 * td);
    f = [];
    for (let k = 0; t && k < t.fieldCount; k++) {
      const x = md.field(t.fieldStart + k), a = attrsOf(x.type);
      f.push({ i: x.i, name: x.name, type: typeOf(x.type), offset: table ? u32(table + 4 * k) : -1, isStatic: !!(a & 0x10), isConst: !!(a & 0x40), notSaved: !!(a & 0x80), isPublic: (a & 7) === 6 });
    }
    fieldMemo.set(td, f);
    return f;
  }
  function members(td) {
    if (!isEnum(td)) return [];
    const fs = fields(td), prim = fs[0].type.name;
    return fs.slice(1).map(f => ({ name: f.name, value: md.constant(f.i, prim) })).filter(e => e.value !== null);
  }
  const parentOf = td => { const t = md.types[td]; const p = t && t.parent >= 0 ? typeOf(t.parent) : null; return p && p.td !== undefined ? p.td : -1; };

  // method addresses: one table per image, found by the image's name
  const byTarget = new Map();
  for (const [slot, v] of img.slots) { const l = byTarget.get(v); if (l) l.push(slot); else byTarget.set(v, [slot]); }
  let withCode = 0;
  for (const g of md.images) {
    const key = Buffer.from(g.name + '\0');
    let mod = 0;
    for (let p = img.mem.indexOf(key, img.ro.mem); p >= 0 && p < img.ro.mem + img.ro.size && !mod; p = img.mem.indexOf(key, p + 1)) {
      if (img.mem[p - 1]) continue;
      for (const s of byTarget.get(p) || []) { const c = u32(s + 8), v = u64(s + 16); if (c && c < 2e6 && v >= lo && v + 8 * c <= hi) { mod = s; break; } }
    }
    if (!mod) continue;
    const count = u32(mod + 8), ptrs = u64(mod + 16);
    for (let t = g.start; t < g.start + g.count; t++) for (let k = 0; k < md.types[t].methodCount; k++) {
      const x = md.methods[md.types[t].methodStart + k], row = x.token & 0xFFFFFF;
      if (row && row <= count) { x.addr = u64(ptrs + 8 * (row - 1)) || 0; if (x.addr) withCode++; }
    }
  }
  if (!withCode) throw new Error('no method addresses found in main');

  // generic methods and the types they are used with
  const generics = [];
  for (let i = 0; i < specs.count; i++) {
    const a = specs.ptr + 12 * i, x = md.methods[u32(a)], mi = u32(a + 8) | 0;
    if (x && mi >= 0 && mi < insts.count) generics.push({ method: x, args: () => instArgs(u64(insts.ptr + 8 * mi), 0) });
  }
  // a generic method as main's code refers to it (metadata slot kind 6): Singleton<SaveMain>.get_Instance
  const spec = i => {
    if (!(i < specs.count)) return null;
    const a = specs.ptr + 12 * i, x = md.methods[u32(a)], ci = u32(a + 4) | 0, mi = u32(a + 8) | 0;
    const get = k => k >= 0 && k < insts.count ? instArgs(u64(insts.ptr + 8 * k), 0) : [];
    return x ? { method: x, classArgs: get(ci), methodArgs: get(mi) } : null;
  };
  // what each metadata slot of main holds: {kind: 1 class, 3 method, 4 field, 5 literal, index}
  const slots = new Map();
  if (md.version < 27) for (const [d, e] of md.pairs) { if (d < usages.count) slots.set(u64(usages.ptr + 8 * d), { kind: e >>> 29, index: e & 0x1FFFFFFF }); }
  const usage = a => {
    if (md.version < 27) return slots.get(a) || null;
    if (img.mem.length < a + 8 || a < lo || u32(a + 4)) return null;
    const v = u32(a), kind = v >>> 29;
    return (v & 1) && kind >= 1 && kind <= 6 ? { kind, index: (v & 0x1FFFFFFF) >>> 1 } : null;
  };
  const sig = x => md.types[x.type].full + '.' + x.name;
  return { md, img, typeOf, fields, members, isEnum, parentOf, generics, spec, usage, sig };
}

module.exports = { loadMetadata, link };
