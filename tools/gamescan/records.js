// Which achievement progress the game really writes in its own record. A game can keep its record class on Switch and drop
// the calls that fed it: the record is in the save, but some of its entries never move (DAVE THE DIVER, "MissionClear").
//
// A writer is a function that puts an entry in a dictionary or list of an achievement class, under a key it is given
// (AddCount(key, count, tid)). Its callers show which keys are written. The class that declares those keys as constants, or
// the enum they come from, shows the ones nobody writes. Only direct calls are seen, so this is a lead, never a proof.
'use strict';
const { clean } = require('./replay.js');

const PUT = /^System\.Collections\.Generic\.(Dictionary`2\.(set_Item|Add|TryAdd)|(List|HashSet)`1\.Add)$/;
const word = (text, name) => new RegExp('(^|[^\\w.])' + name.replace(/[^\w]/g, '\\$&') + '($|[^\\w.])').test(text || '');
// "Boss_" + id -> Boss_ : the fixed text a key is made of
const literalOf = a => { const m = /^(?:String\.(?:Concat|Format)\()?("(?:[^"\\]|\\.)*")/.exec(a || ''); try { return m ? JSON.parse(m[1]) : null; } catch (e) { return null; } };

function records(g, code, { isGame, ACH }) {
  const { md } = g, calls = code.callMap(), out = [];
  const keyParams = m => { const l = []; for (let p = 0; p < m.paramCount; p++) { const x = md.param(m.paramStart + p), t = g.typeOf(x.type); if (t.kind === 'string' || t.kind === 'enum') l.push({ at: p, name: x.name, type: t }); } return l; };
  for (const t of md.types) {
    if (!isGame(t)) continue;
    const fields = g.fields(t.i).filter(f => (f.type.kind === 'dict' || f.type.kind === 'list') && /^(prim|string|enum)$/.test((f.type.elem || {}).kind) && (ACH.test(t.name) || ACH.test(f.name)));
    if (!fields.length) continue;
    const writers = [];
    for (let k = 0; k < t.methodCount; k++) {
      const m = md.methods[t.methodStart + k], params = m.addr ? keyParams(m) : [];
      if (!params.length || /^\./.test(m.name)) continue;
      const events = code.run(m, [], 4000), read = fields.filter(f => events.some(e => e.kind === 'read' && e.field === clean(f.name)));
      const key = read.length && params.find(p => events.some(e => e.kind === 'call' && PUT.test(e.name) && word(e.args[0], p.name)));
      if (key) writers.push({ m, at: key.at, type: key.type, field: clean(read[0].name) });
    }
    if (writers.length) out.push(Object.assign({ cls: t.full, writers }, keysOf(g, code, calls, writers)));
  }
  for (const r of out) Object.assign(r, declared(g, r, isGame));
  return out.filter(r => r.keys.size).sort((a, b) => b.unwritten.length - a.unwritten.length || b.keys.size - a.keys.size);
}

// The keys given to the writers, by the functions that call them. A caller that passes its own parameter on is a writer too.
function keysOf(g, code, calls, writers) {
  const keys = new Map(), unknown = new Map(), todo = writers.slice(), had = new Set(todo.map(w => w.m.addr + ':' + w.at));
  for (let n = 0; todo.length && n < 60; n++) {
    const w = todo.shift(), owners = new Set((calls.get(w.m.addr) || []).map(a => code.ownerOf(a)).filter(Boolean));
    for (const o of owners) {
      let seen = false;
      for (const e of code.run(o)) {
        if (e.kind !== 'call' || e.method.addr !== w.m.addr) continue;
        seen = true;
        const num = e.nums[w.at], arg = e.args[w.at], text = literalOf(arg);
        const key = w.type.kind === 'enum' ? (num === null || num === undefined ? null : num) : text;
        if (key !== null) { if (!keys.has(key)) keys.set(key, new Set()); keys.get(key).add(g.sig(o)); continue; }
        let through = false;
        for (let p = 0; p < o.paramCount; p++) if (g.md.param(o.paramStart + p).name === arg) { through = true; if (!had.has(o.addr + ':' + p)) { had.add(o.addr + ':' + p); todo.push({ m: o, at: p, type: w.type }); } }
        if (!through) unknown.set(g.sig(o), o);
      }
      if (!seen) unknown.set(g.sig(o), o);   // the replay did not reach the call
    }
  }
  // a call whose key wasn't followed: the texts its function names could be that key
  const maybe = new Set();
  for (const o of unknown.values()) for (const x of textsIn(g, code, o)) maybe.add(x);
  return { keys, unknown: [...unknown.keys()], maybe };
}

// Every text literal a method's code points at (adrp + ldr), whatever the path that leads there.
function textsIn(g, code, m) {
  const out = new Set(), page = new Map(), end = code.endOf(m.addr);
  for (let pc = m.addr; pc < end; pc += 4) {
    const w = g.img.u32(pc);
    if (((w & 0x9F000000) >>> 0) === 0x90000000) page.set(w & 31, Math.floor(pc / 4096) * 4096 + 4096 * ((((((w >>> 5) & 0x7FFFF) << 2) | ((w >>> 29) & 3)) << 11) >> 11));
    else if (((w & 0xFFC00000) >>> 0) === 0xF9400000 && page.has((w >>> 5) & 31)) { const u = g.usage(page.get((w >>> 5) & 31) + 8 * ((w >>> 10) & 0xFFF)); if (u && u.kind === 5) out.add(g.md.literal(u.index)); }
  }
  return out;
}

// What the keys could have been: the enum's members, or the constants of the class that declares most of them.
function declared(g, r, isGame) {
  const none = { from: '', all: [], unwritten: [] }, en = r.writers.find(w => w.type.kind === 'enum');
  if (en) {
    const all = g.members(en.type.td);
    return r.keys.size < 3 ? none : { from: en.type.name, all: all.map(m => m.name), unwritten: all.filter(m => !r.keys.has(m.value) && !/^(none|max|count|length|invalid|end|total)$/i.test(m.name)).map(m => m.name) };
  }
  const written = [...r.keys.keys()], given = v => written.some(k => k === v || k.startsWith(v + '_'));
  let best = null;
  for (const t of g.md.types) {
    if (!isGame(t) || t.fieldCount < 4) continue;
    const texts = g.fields(t.i).filter(f => f.isConst && f.type.kind === 'string').map(f => g.md.text(f.i)).filter(Boolean);
    const hits = texts.filter(given).length;
    if (hits >= 3 && hits >= texts.length * 0.25 && (!best || hits > best.hits || (hits === best.hits && texts.length < best.texts.length))) best = { t, texts, hits };
  }
  return best ? { from: best.t.full, all: best.texts, unwritten: [...new Set(best.texts)].filter(v => !given(v) && !r.maybe.has(v)) } : none;
}

module.exports = { records, keysOf, declared, textsIn, literalOf };
