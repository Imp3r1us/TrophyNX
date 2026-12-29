// The game's own achievement table, when its data files hold it as JSON text: what each achievement asks for, in the game's
// ids (mission 10019920, 100 of the items of group 1), and where a save has those ids. Reads Unity bundles (UnityFS, stored
// or LZ4) and loose files. Tables in Unity's binary form are not read: the file that holds the names is only reported.
'use strict';
const fs = require('fs'), path = require('path');
const { lz4 } = require('./nso.js');

const MAX = 1 << 30;

// A UnityFS bundle, unpacked in one piece. null: not a bundle. Throws on what it can't read (LZMA).
function unpack(b) {
  if (b.length < 64 || b.toString('latin1', 0, 8) !== 'UnityFS\0') return null;
  let p = 8;
  const version = b.readUInt32BE(p); p += 4;
  for (let i = 0; i < 2; i++) { p = b.indexOf(0, p) + 1; if (!p) throw new Error('damaged bundle'); }
  p += 8;
  const packed = b.readUInt32BE(p), size = b.readUInt32BE(p + 4), flags = b.readUInt32BE(p + 8); p += 12;
  if (version >= 7) p = (p + 15) & ~15;
  const open = (s, n, kind, out, at) => {
    if (kind === 0) { if (s.length !== n) throw new Error('damaged bundle'); s.copy(out, at); } else if (kind === 2 || kind === 3) lz4(s, out, at, n); else throw new Error('LZMA bundle');
  };
  if (size > 1 << 26) throw new Error('damaged bundle');
  const at = flags & 0x80 ? b.length - packed : p, info = Buffer.alloc(size);
  open(b.subarray(at, at + packed), size, flags & 63, info, 0);
  if (!(flags & 0x80)) p += packed;
  if (flags & 0x200) p = (p + 15) & ~15;
  const n = info.readUInt32BE(16), blocks = [];
  let total = 0;
  for (let i = 0; i < n; i++) { const q = 20 + 10 * i; blocks.push([info.readUInt32BE(q), info.readUInt32BE(q + 4), info.readUInt16BE(q + 8) & 63]); total += blocks[i][0]; }
  if (total > MAX) throw new Error('bundle too large');
  const out = Buffer.alloc(total);
  let o = 0;
  for (const [u, c, kind] of blocks) { open(b.subarray(p, p + c), u, kind, out, o); p += c; o += u; }
  return out;
}

// The JSON value that starts at `at` (a [ or a {): {value, end}, or null.
function jsonAt(b, at) {
  let depth = 0;
  for (let i = at; i < b.length; i++) {
    const c = b[i];
    if (c === 0x22) { for (i++; i < b.length && b[i] !== 0x22; i++) if (b[i] === 0x5C) i++; } else if (c === 0x5B || c === 0x7B) depth++;
    else if (c === 0x5D || c === 0x7D) { if (--depth === 0) { try { return { value: JSON.parse(b.toString('utf8', at, i + 1)), end: i + 1 }; } catch (e) { return null; } } } else if (c < 9) return null;   // left the text
  }
  return null;
}
const isObj = v => !!v && typeof v === 'object' && !Array.isArray(v);
const rowsOf = v => { const l = Array.isArray(v) ? v : isObj(v) ? Object.values(v) : []; return l.length >= 2 && l.every(isObj) ? l : null; };

// Every JSON table of a file: [{name, rows}]. The name is the last word before it, or the key that holds it.
function tables(b) {
  const out = [], add = (name, v) => { const r = rowsOf(v); if (r) out.push({ name, rows: r }); else if (isObj(v)) for (const [k, x] of Object.entries(v)) if (rowsOf(x)) out.push({ name: k, rows: rowsOf(x) }); };
  for (let i = 0; i < b.length; i++) {
    if (b[i] !== 0x5B && b[i] !== 0x7B) continue;
    let k = i + 1;
    while (k < b.length && (b[k] === 32 || b[k] === 9 || b[k] === 10 || b[k] === 13)) k++;
    if (b[k] !== 0x22 && !(b[i] === 0x5B && b[k] === 0x7B)) continue;
    const j = jsonAt(b, i);
    if (!j) continue;
    add((/([A-Za-z_][A-Za-z0-9_]*)[^A-Za-z0-9_]*$/.exec(b.toString('latin1', Math.max(0, i - 80), i)) || [])[1] || '', j.value);
    i = j.end - 1;
  }
  return out;
}

// Files that can hold it, the likeliest first: named like data, then the smallest.
function candidates(dir) {
  const l = [];
  const walk = (d, depth) => { if (depth < 14) for (const e of fs.readdirSync(d, { withFileTypes: true })) { const p = path.join(d, e.name); if (e.name[0] === '.') continue; if (e.isDirectory()) walk(p, depth + 1); else if (e.isFile() && !/\.(ress|resource|mp4|webm|bank|wem|bnk|nso|npdm|dll|so|nro|nca|nsp)$|^main|global-metadata/i.test(e.name)) l.push({ p, size: fs.statSync(p).size, first: /data|table|text|json|config|master|achiev|troph/i.test(e.name) ? 0 : 1 }); } };
  walk(dir, 0);
  return l.filter(f => f.size > 64 && f.size < MAX).sort((a, b) => a.first - b.first || a.size - b.size);
}

// {file, name, tables, rows: Map(Steam name -> row), read, unread}, or null rows when no table was found.
function findTable(dir, names, opts = {}) {
  const probe = names.filter(n => n.length >= 5).map(n => Buffer.from(n)), out = { rows: null, seenIn: [], read: 0, unread: 0, stopped: false }, start = Date.now();
  if (probe.length < 3) return out;
  for (const f of candidates(dir)) {
    if (Date.now() - start > (opts.maxMs || 240000)) { out.stopped = true; break; }
    let b;
    try { const raw = fs.readFileSync(f.p); b = unpack(raw) || raw; if (b.toString('latin1', 0, 400).includes('# appid:')) continue; /* a list of fetch_steam.py */ } catch (e) { out.unread++; continue; }
    out.read++;
    if ([probe[0], probe[1], probe[probe.length - 1]].filter(n => b.includes(n)).length < 2) continue;
    if (probe.filter(n => b.includes(n)).length < probe.length * 0.6) continue;
    const all = tables(b), hit = tableOf(all, names);
    if (hit) return Object.assign(out, hit, { file: path.relative(dir, f.p).replace(/\\/g, '/'), tables: all });
    out.seenIn.push(path.relative(dir, f.p).replace(/\\/g, '/'));
  }
  return out;
}
function tableOf(all, names) {
  const want = new Set(names);
  let best = null;
  for (const t of all) for (const id of Object.keys(t.rows[0])) {
    const rows = new Map(t.rows.filter(r => want.has(r[id])).map(r => [r[id], r]));
    if (rows.size >= names.length * 0.6 && rows.size > (best ? best.rows.size : 0)) best = { name: t.name, idColumn: id, rows };
  }
  return best;
}

// What the table says of each achievement: the columns that differ, without names, pictures and other stores' numbers.
const DRESS = /name|desc|icon|image|sprite|title|hidden|steam|epic|gdk|xbox|psn|trophy|platform|order|sort/i;
const isId = v => /^\d{5,}$/.test(String(v)) || (typeof v === 'string' && /^[A-Za-z][\w-]{5,}$/.test(v) && /[\d_]/.test(v));
function conditions(t) {
  const rows = [...t.rows], cols = [...new Set(rows.flatMap(([, r]) => Object.keys(r)))];
  const own = (c, n, r) => r[c] !== undefined && r[c] !== '' && n.endsWith(String(r[c])) && String(r[c]).length >= 3;
  const keep = cols.filter(c => !DRESS.test(c) && c !== t.idColumn && new Set(rows.map(([, r]) => JSON.stringify(r[c]))).size > 1 && rows.filter(([n, r]) => own(c, n, r)).length < rows.length * 0.8);
  const kind = keep.filter(c => rows.every(([, r]) => typeof r[c] === 'string')).map(c => [c, new Set(rows.map(([, r]) => r[c])).size]).filter(([c, n]) => n <= Math.max(3, rows.length * 0.7)).sort((a, b) => (/type|kind|cond/i.test(b[0]) - /type|kind|cond/i.test(a[0])) || a[1] - b[1]).map(x => x[0])[0] || '';
  const count = keep.find(c => /value|count|goal|need|amount|required|progress/i.test(c) && rows.every(([, r]) => typeof r[c] === 'number')) || '';
  return new Map(rows.map(([n, r]) => {
    const parts = keep.filter(c => r[c] !== 0 && r[c] !== '' && r[c] !== null && r[c] !== undefined && !(Array.isArray(r[c]) && !r[c].length)).map(c => [c, r[c]]);
    const ids = parts.filter(([c]) => c !== kind && c !== count).flatMap(([, v]) => Array.isArray(v) ? v : [v]).filter(isId).map(String);
    const group = parts.map(([c, v]) => groupOf(t.tables || [], c, v)).find(Boolean) || null;
    return [n, { kind: kind ? r[kind] : '', target: count ? r[count] : 0, parts, ids, group }];
  }));
}
// GroupTID 1 -> the row numbered 1 of the one table named like a group, and its list of ids
function groupOf(all, column, value) {
  const stem = column.replace(/_?t?ids?$/i, '').toLowerCase();
  if (stem.length < 4 || stem === column.toLowerCase() || !Number.isInteger(value)) return null;
  const hits = [];
  for (const t of all) if (t.name.toLowerCase().includes(stem)) for (const r of t.rows) {
    const id = Object.values(r).find(Number.isInteger), list = Object.values(r).find(v => Array.isArray(v) && v.length >= 2 && v.every(Number.isInteger));
    if (id === value && list) hits.push({ table: t.name, ids: list.map(String) });
  }
  return hits.length === 1 ? hits[0] : null;
}

// Where a save has the ids of a condition: [{where, value}]. An entry that only repeats its own id says nothing. A group's counters (Item_1014001, Item_1014002...) are added up.
function inSave(flat, c) {
  const out = [], groups = new Map();
  const ids = new Set(c.ids), group = new Set(c.group ? c.group.ids : []);
  for (const [p, v] of flat) {
    const segs = p.split(/[/[\]]+/).filter(Boolean);
    const at = segs.findIndex(s => ids.has(s) || ids.has(s.replace(/^.*[_=]/, '')));
    if ((at >= 0 ? !ids.has(String(v)) : ids.has(String(v))) && !(v !== null && typeof v === 'object')) out.push({ where: p, value: v });
    const k = group.size && typeof v === 'number' && !group.has(String(v)) ? segs.findIndex(s => group.has(s.replace(/^.*_/, ''))) : -1;
    if (k >= 0) { const name = p.replace(segs[k], segs[k].replace(/\d+$/, '<id>')), h = groups.get(name) || { where: name, value: 0, of: group.size, found: 0 }; h.value += v; h.found++; groups.set(name, h); }
  }
  return [...groups.values()].sort((a, b) => b.found - a.found).slice(0, 3).concat(out.slice(0, 40));
}

module.exports = { unpack, tables, findTable, tableOf, conditions, inSave };
