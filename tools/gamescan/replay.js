// Replays one method of a Unity game without running it: walks its ARM64 code with some parameters known (an achievement
// number), follows both sides of every test whose answer isn't known, and notes what it reads and calls. That is enough to
// answer "what does achievement 12 test?": fields of the game's own classes, calls with their numbers, comparisons.
// It is a reading aid, not an emulator: an instruction it doesn't know makes its result unknown, never a guess.
'use strict';

const sx = (v, bits) => (v << (32 - bits)) >> (32 - bits);
const isNum = v => !!v && v.n !== undefined;
const num = n => ({ n });
const COND = [ 'eq', 'ne', 'cs', 'cc', 'mi', 'pl', 'vs', 'vc', 'hi', 'ls', 'ge', 'lt', 'gt', 'le', 'al', 'al'];
function condHolds(c, a, b) {
  const ua = a < 0 ? a + 4294967296 : a, ub = b < 0 ? b + 4294967296 : b;
  switch (COND[c]) {
    case 'eq': return a === b; case 'ne': return a !== b; case 'cs': return ua >= ub; case 'cc': return ua < ub;
    case 'hi': return ua > ub; case 'ls': return ua <= ub; case 'ge': return a >= b; case 'lt': return a < b;
    case 'gt': return a > b; case 'le': return a <= b; case 'mi': return a - b < 0; case 'pl': return a - b >= 0;
    case 'al': return true; default: return null;
  }
}

class Code {
  constructor(game) {
    this.g = game;
    const { md, img } = game;
    this.byAddr = new Map();
    for (const m of md.methods) if (m.addr) { const l = this.byAddr.get(m.addr); if (l) l.push(m); else this.byAddr.set(m.addr, [m]); }
    this.starts = [...this.byAddr.keys()].sort((a, b) => a - b);
    this.textEnd = img.text.mem + img.text.size;
    this.callers = null;
  }
  endOf(addr) {   // first method that starts after this one
    let lo = 0, hi = this.starts.length;
    while (lo < hi) { const k = (lo + hi) >> 1; if (this.starts[k] <= addr) lo = k + 1; else hi = k; }
    return lo < this.starts.length ? this.starts[lo] : this.textEnd;
  }
  ownerOf(pc) { let lo = 0, hi = this.starts.length; while (lo < hi) { const k = (lo + hi) >> 1; if (this.starts[k] <= pc) lo = k + 1; else hi = k; } return lo ? this.byAddr.get(this.starts[lo - 1])[0] : null; }
  // every direct call or jump to a method: Map(target -> [address of the call])
  callMap() {
    if (this.callers) return this.callers;
    const { mem, text } = this.g.img, out = new Map();
    for (let a = text.mem; a < this.textEnd; a += 4) {
      if ((mem[a + 3] & 0x7C) !== 0x14) continue;
      const w = mem.readInt32LE(a), t = a + 4 * sx(w & 0x3FFFFFF, 26);
      if (this.byAddr.has(t)) { const l = out.get(t); if (l) l.push(a); else out.set(t, [a]); }
    }
    return (this.callers = out);
  }
  // true when the method does nothing (compiled out on this platform)
  isEmpty(m) { return !!m.addr && this.g.img.u32(m.addr) === 0xD65F03C0; }

  // params: values for the method's own parameters ([{n: 5}] or undefined). Returns the events, in code order.
  run(m, params = [], maxSteps = 6000) {
    const g = this.g, img = g.img, md = g.md, events = [], done = new Set(), end = this.endOf(m.addr);
    const regs = new Array(32).fill(undefined);
    let r = 0;
    if (!m.isStatic) regs[r++] = { obj: m.type, path: 'this' };
    for (let k = 0; k < m.paramCount && r < 8; k++, r++) {
      const p = md.param(m.paramStart + k), t = g.typeOf(p.type);
      regs[r] = params[k] || this.typed(t, p.name);
    }
    const stack = [{ pc: m.addr, regs, cmp: null }];
    const note = e => { events.push(e); };
    let steps = 0;
    while (stack.length && steps < maxSteps) {
      let { pc, regs: R, cmp } = stack.pop();
      R = R.slice();
      const get = i => i === 31 ? num(0) : R[i];
      const set = (i, v) => { if (i !== 31) R[i] = v; };
      while (steps++ < maxSteps) {
        if (pc < m.addr || pc >= end || done.has(pc)) break;
        done.add(pc);
        const w = img.u32(pc), rd = w & 31, rn = (w >>> 5) & 31, rm = (w >>> 16) & 31, sf = w >>> 31;
        const fork = (to, extra) => { stack.push(Object.assign({ pc: to, regs: R.slice(), cmp }, extra)); };
        let next = pc + 4;
        if ((w & 0x7C000000) === 0x14000000) {                                   // b, bl
          const to = pc + 4 * sx(w & 0x3FFFFFF, 26);
          if (sf) { const ret = this.call(to, R, note, pc); for (let i = 0; i < 19; i++) R[i] = undefined; R[0] = ret; cmp = null; } else if (to >= m.addr && to < end && !(this.byAddr.has(to) && to !== m.addr)) next = to; else { this.call(to, R, note, pc); break; }
        } else if (w === 0xD65F03C0) break;                                      // ret
        else if (((w & 0xFFFFFC1F) >>> 0) === 0xD61F0000) {                              // br: a jump table, when its target is known
          const v = R[rn];
          if (!isNum(v)) break;
          next = v.n;
        } else if (((w & 0xFFFFFC1F) >>> 0) === 0xD63F0000) { for (let i = 0; i < 19; i++) R[i] = undefined; cmp = null; }   // blr
        else if (((w & 0xFF000010) >>> 0) === 0x54000000) {                              // b.cond
          const to = pc + 4 * sx((w >>> 5) & 0x7FFFF, 19), c = w & 15;
          const known = cmp && isNum(cmp.a) && isNum(cmp.b) ? condHolds(c, cmp.a.n, cmp.b.n) : null;
          if (cmp && known === null) this.compare(cmp, COND[c], note, pc);
          if (known === null) fork(to); else if (known) next = to;
        } else if ((w & 0x7E000000) === 0x34000000) {                            // cbz, cbnz
          const to = pc + 4 * sx((w >>> 5) & 0x7FFFF, 19), v = get(rd), nz = !!(w & 0x1000000);
          if (isNum(v)) { if ((v.n !== 0) === nz) next = to; } else if (v && v.klass !== undefined) { if (nz) next = to; } else { this.compare({ a: v, b: num(0) }, nz ? 'ne' : 'eq', note, pc); fork(to); }
        } else if ((w & 0x7E000000) === 0x36000000) {                            // tbz, tbnz
          const to = pc + 4 * sx((w >>> 5) & 0x3FFF, 14), v = get(rd), bit = (w >>> 19) & 31, nz = !!(w & 0x1000000);
          if (isNum(v)) { if (!!(Math.floor(v.n / 2 ** bit) & 1) === nz) next = to; } else { this.compare({ a: v, b: num(0) }, nz ? 'ne' : 'eq', note, pc); fork(to); }
        } else if (((w & 0x9F000000) >>> 0) === 0x90000000) set(rd, num(Math.floor(pc / 4096) * 4096 + 4096 * sx((((w >>> 5) & 0x7FFFF) << 2) | ((w >>> 29) & 3), 21)));   // adrp
        else if (((w & 0x9F000000) >>> 0) === 0x10000000) set(rd, num(pc + sx((((w >>> 5) & 0x7FFFF) << 2) | ((w >>> 29) & 3), 21)));   // adr
        else if ((w & 0x1F800000) === 0x11000000) {                              // add, sub, cmp with a number
          const imm = ((w >>> 10) & 0xFFF) * (w & 0x400000 ? 4096 : 1), sub = !!(w & 0x40000000), flags = !!(w & 0x20000000), a = rn === 31 ? undefined : R[rn];
          if (flags) cmp = { a, b: num(sub ? imm : -imm) };
          if (rd !== 31) set(rd, this.add(a, num(sub ? -imm : imm), sf));
        } else if ((w & 0x1F800000) === 0x12800000) {                            // movn, movz, movk
          const op = (w >>> 29) & 3, sh = 16 * ((w >>> 21) & 3), v = ((w >>> 5) & 0xFFFF) * 2 ** sh;
          if (op === 2) set(rd, sh < 48 ? num(v) : undefined);
          else if (op === 0) set(rd, num(-v - 1));
          else { const o = R[rd]; set(rd, isNum(o) && o.n >= 0 && sh < 48 ? num(o.n - Math.floor(o.n / 2 ** sh) % 65536 * 2 ** sh + v) : undefined); }
        } else if ((w & 0x1F200000) === 0x0B000000) {                            // add, sub, cmp with a register (shifted)
          const sh = (w >>> 10) & 63, sub = !!(w & 0x40000000), flags = !!(w & 0x20000000), a = get(rn);
          let b = get(rm);
          if (isNum(b) && ((w >>> 22) & 3) === 0) b = num(b.n * 2 ** sh); else if (sh) b = undefined;
          if (flags) cmp = { a, b };
          if (rd !== 31) set(rd, isNum(b) && sub ? this.add(a, num(-b.n), sf) : sub ? undefined : this.add(a, b, sf));
        } else if ((w & 0x1FE00000) === 0x0B200000) {                            // add with a widened register: list items
          const sh = (w >>> 10) & 7, b = get(rm);
          set(rd, this.add(rn === 31 ? undefined : R[rn], isNum(b) ? num(b.n * 2 ** sh) : undefined, sf));
        } else if ((w & 0x7FE0FFE0) === 0x2A0003E0) set(rd, get(rm));            // mov register
        else if ((w & 0x7F800000) === 0x32000000 && rn === 31) set(rd, undefined);
        else if ((w & 0x7F800000) === 0x72000000 && rd === 31) cmp = { a: get(rn), b: num(0) };   // tst
        else if ((w & 0x7F800000) === 0x12000000 || (w & 0x7F800000) === 0x13000000 || (w & 0x7F800000) === 0x53000000) {
          const v = get(rn);   // and / sign, zero extension: keeps what the value stands for
          set(rd, isNum(v) && !((w & 0x7F800000) === 0x53000000 && ((w >>> 16) & 63)) && v.n >= 0 && v.n < 128 ? v : isNum(v) ? undefined : v);
        } else if ((w & 0x3B000000) === 0x39000000 || (w & 0x3B200C00) === 0x38000000 || (w & 0x3B200C00) === 0x38000400 || (w & 0x3B200C00) === 0x38000C00 || (w & 0x3B200C00) === 0x38200800) {
          const size = 1 << (w >>> 30), opc = (w >>> 22) & 3, fp = !!(w & 0x4000000);   // ldr, str and their short forms
          if (opc && !fp) {
            if (rn === 31) set(rd, undefined);
            else {
              const reg = (w & 0x3B200C00) === 0x38200800, scaled = (w & 0x3B000000) === 0x39000000;
              let base = R[rn], off = 0;
              if (reg) { const x = get(rm); base = isNum(x) ? this.add(base, num(x.n * (w & 0x1000 ? size : 1)), 1) : this.add(base, undefined, 1); } else if (scaled) off = ((w >>> 10) & 0xFFF) * size; else off = sx((w >>> 12) & 0x1FF, 9);
              const kind = (w >>> 10) & 3;
              if (!scaled && !reg && kind === 1) { const v = this.load(base, 0, size, opc, note, pc); set(rn, this.add(base, num(off), 1)); set(rd, v); } else { if (!scaled && !reg && kind === 3) { set(rn, this.add(base, num(off), 1)); } set(rd, this.load(base, off, size, opc, note, pc)); }
            }
          }
        } else if ((w & 0x3B000000) === 0x18000000) set(rd, undefined);
        else if ((w & 0x3A000000) === 0x28000000) { if ((w & 0x4400000) === 0x400000) { set(rd, undefined); set((w >>> 10) & 31, undefined); } }   // ldp
        else if ((w & 0x7F200C00) === 0x1A000400 || (w & 0x1FE00000) === 0x1A800000) {   // csel, cset...
          if (cmp) {
            const c = (w >>> 12) & 15, known = isNum(cmp.a) && isNum(cmp.b) ? condHolds(c, cmp.a.n, cmp.b.n) : null, inc = !!(w & 0x400);
            if (known === null) this.compare(cmp, COND[inc && rn === 31 && rm === 31 ? c ^ 1 : c], note, pc);
            const b = get(rm);
            set(rd, known === null ? undefined : known ? get(rn) : inc ? (isNum(b) ? num(b.n + 1) : undefined) : b);
          } else set(rd, undefined);
        } else if ((w & 0x1C000000) !== 0x0C000000 || !(w & 0x4000000)) { if ((w & 0x0E000000) !== 0x0E000000 && (w & 0x1F000000) !== 0x1E000000 && (w >>> 24) !== 0xD5) set(rd, undefined); }
        pc = next;
      }
    }
    events.sort((a, b) => a.pc - b.pc);
    events.complete = steps < maxSteps;
    return events;
  }

  typed(t, path) {
    if (!t) return undefined;
    if (t.kind === 'class') return { obj: t.td, path };
    if (t.kind === 'list') return t.array ? { arr: t.elem, off: 0, path } : { list: t, path };
    if (t.kind === 'dict' || t.kind === 'string') return { val: true, path };
    return { val: true, path };
  }
  add(a, b, wide) {
    if (isNum(a) && isNum(b)) { const n = a.n + b.n; return num(wide ? n : n | 0); }
    if (isNum(a) && a.n === 0 && b) return b;
    if (a && a.arr) return Object.assign({}, a, { off: isNum(b) && a.off !== null ? a.off + b.n : null });
    if (b && b.arr) return Object.assign({}, b, { off: isNum(a) && b.off !== null ? b.off + a.n : null });
    if (a && a.stat !== undefined && isNum(b)) return Object.assign({}, a, { off: (a.off || 0) + b.n });
    if (a && a.obj !== undefined && isNum(b)) return Object.assign({}, a, { off: (a.off || 0) + b.n });
    return undefined;
  }
  fieldAt(td, off, isStatic) {
    for (let t = td, k = 0; t >= 0 && k < 12; t = isStatic ? -1 : this.g.parentOf(t), k++) for (const f of this.g.fields(t)) if (f.isStatic === isStatic && !f.isConst && f.offset === off) return { f, td: t };
    return null;
  }
  load(base, off, size, opc, note, pc) {
    const g = this.g, img = g.img;
    if (!base) return undefined;
    if (isNum(base)) {
      const a = base.n + off;
      if (size === 8) {
        const u = g.usage(a);
        if (u) {
          if (u.kind === 1) { const t = g.typeOf(u.index); return t.td !== undefined ? { klass: t.td } : undefined; }
          if (u.kind === 5) return { lit: g.md.literal(u.index) };
          if (u.kind === 6) return { spec: u.index };
          return undefined;
        }
        const v = img.u64(a);
        return v > 0 && v < img.mem.length + 0x8000000 ? num(v) : undefined;
      }
      if (!(a >= img.ro.mem && a < img.ro.mem + img.ro.size)) return undefined;   // constants and jump tables only
      const v = size === 1 ? img.u8(a) : size === 2 ? img.u16(a) : img.u32(a);
      return num(opc >= 2 ? sx(v, 8 * size) : v);
    }
    if (base.klass !== undefined) return off === 0xB8 ? { stat: base.klass } : undefined;
    if (base.boxed) return off === 0x10 ? base.boxed : undefined;
    if (base.stat !== undefined || base.obj !== undefined) {
      const isStatic = base.stat !== undefined, td = isStatic ? base.stat : base.obj;
      const hit = this.fieldAt(td, (base.off || 0) + off, isStatic);
      if (!hit) return undefined;
      const path = (isStatic ? g.md.types[hit.td].full : base.path) + '.' + clean(hit.f.name);
      note({ pc, kind: 'read', path, cls: g.md.types[hit.td].full, field: clean(hit.f.name), type: hit.f.type });
      return this.typed(hit.f.type, path);
    }
    if (base.list) return off === 0x10 ? { arr: base.list.elem, off: 0, path: base.path } : off === 0x18 ? { val: true, path: base.path + '.Count' } : undefined;
    if (base.arr) {
      const o = base.off === null ? null : base.off + off - 0x20;
      if (o !== null && base.off === 0 && off < 0x20) return off === 0x18 ? { val: true, path: base.path + '.Length' } : undefined;
      const k = o === null ? '*' : Math.floor(o / size), path = base.path + '[' + k + ']';
      note({ pc, kind: 'item', path });
      return this.typed(base.arr, path);
    }
    return undefined;
  }
  call(to, R, note, pc) {
    const g = this.g, ms = this.byAddr.get(to);
    let m = ms && ms[0], ret = null, args = null;
    if (!m || ms.length > 1) for (let i = 0; i < 8; i++) if (R[i] && R[i].spec !== undefined) {   // shared generic code: which one is in a register
      const s = g.spec(R[i].spec);
      if (!s) continue;
      if (!m || ms.includes(s.method)) { m = s.method; const t = g.typeOf(m.ret); ret = t.kind === 'var' ? (t.ofClass ? s.classArgs[0] : s.methodArgs[0]) : t; args = s.classArgs.concat(s.methodArgs); break; }
    }
    if (!m) return undefined;
    const name = g.sig(m);
    if (name === 'System.Enum.ToObject') return isNum(R[1]) ? { boxed: R[1] } : undefined;
    const values = [], first = m.isStatic ? 0 : 1;
    for (let k = 0; k < m.paramCount && first + k < 8; k++) values.push(R[first + k]);
    note({ pc, kind: 'call', method: m, name, generic: args && args.length ? '<' + args.map(a => a.name).join(', ') + '>' : '', args: values.map(show), nums: values.map(v => isNum(v) ? v.n : v && v.boxed ? v.boxed.n : null) });
    const t = ret || g.typeOf(m.ret), short = name.split('.').slice(-2).join('.');
    return this.typed(t, args && args.length ? args[0].name : short + '(' + values.map(show).join(', ') + ')');
  }
  compare(cmp, cond, note, pc) {
    const a = cmp.a, b = cmp.b;
    const side = isNum(b) ? a : isNum(a) ? b : null;
    if (side && side.path && side.val) note({ pc, kind: 'test', path: side.path, cond, value: isNum(b) ? b.n : a.n });
  }
}
function clean(n) { const m = /^<(.+)>k__BackingField$/.exec(n); return m ? m[1] : n; }
function show(v) { return !v ? '?' : isNum(v) ? String(v.n) : v.boxed ? show(v.boxed) : v.lit !== undefined ? JSON.stringify(v.lit) : v.path || '?'; }

module.exports = { Code, clean };
