// Xbox 360 adapter: reads the achievement table of an XDBF/SPA file (the title data every 360 game ships). Format as
// documented by Free60 and implemented by Xenia (BSD): independent implementation, big-endian throughout.
//   header 24 B: 'XDBF', version, entry capacity, entries used, free-space capacity, free-space used
//   entries 18 B: section u16, id u64, offset u32, size u32 (offsets are relative to the end of the free-space table)
//   section 1 id 0x58414348 'XACH' = achievements, section 3 = string tables (id = language), section 1 id 0x58535443 'XSTC' = default language
// It lists WHAT the achievements are (id, title, description, gamerscore, flags). It does not say how the game unlocks them.
// Not read here: the XEX container (compressed and encrypted: extract the SPA from your own game with a tool), STFS
// profile/save containers, images. Truncated or inconsistent files throw an Error naming the problem.
'use strict';
const IR = require('../ir.js');

const LANG = { 1: 'en', 2: 'ja', 3: 'de', 4: 'fr', 5: 'es', 6: 'it', 7: 'ko' };
const ID_XACH = 0x58414348, ID_XSTC = 0x58535443;

// string table block: header 14 B ('XSTR', version, size, count u16), then {id u16, length u16, bytes}
function readStrings(u8, dv, off, need) {
  need(off, 14, 'string table');
  if (dv.getUint32(off) !== 0x58535452) throw new Error('XDBF: bad string table magic');
  const count = dv.getUint16(off + 12), t = {};
  let p = off + 14;
  for (let i = 0; i < count; i++) {
    need(p, 4, 'string entry'); const id = dv.getUint16(p), len = dv.getUint16(p + 2); p += 4;
    need(p, len, 'string'); t[id] = new TextDecoder('utf-8').decode(u8.subarray(p, p + len)); p += len;
  }
  return t;
}
// achievement table block: header 14 B ('XACH', version, size, count u16), entries of 0x24 B
function readAchievements(dv, off, need, strings) {
  need(off, 14, 'achievement table');
  if (dv.getUint32(off) !== 0x58414348) throw new Error('XDBF: bad achievement table magic');
  const count = dv.getUint16(off + 12), achs = [];
  need(off + 14, count * 0x24, 'achievement entries');
  for (let i = 0; i < count; i++) {
    const o = off + 14 + i * 0x24;
    const a = { id: dv.getUint16(o), labelId: dv.getUint16(o + 2), descriptionId: dv.getUint16(o + 4), unachievedId: dv.getUint16(o + 6),
      imageId: dv.getUint32(o + 8), gamerscore: dv.getUint16(o + 12), flags: dv.getUint32(o + 16) };
    a.localized = {};
    for (const [lang, t] of Object.entries(strings)) {
      if (t[a.labelId] === undefined && t[a.descriptionId] === undefined) continue;
      a.localized[LANG[lang] || (/^\d+$/.test(lang) ? 'lang' + lang : lang)] = { title: t[a.labelId] || '', description: t[a.descriptionId] || '', lockedDescription: t[a.unachievedId] || '' };
    }
    achs.push(a);
  }
  return achs;
}
const viewOf = buf => { const u8 = buf instanceof Uint8Array ? buf : new Uint8Array(buf); return { u8, dv: new DataView(u8.buffer, u8.byteOffset, u8.byteLength) }; };
const needOf = u8 => (off, n, what) => { if (off < 0 || off + n > u8.length) throw new Error('truncated XDBF (' + what + ')'); };

function parse(buf) {
  const u8 = buf instanceof Uint8Array ? buf : new Uint8Array(buf);
  const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
  const need = (off, n, what) => { if (off < 0 || off + n > u8.length) throw new Error('truncated XDBF (' + what + ')'); };
  need(0, 24, 'header');
  if (dv.getUint32(0) !== 0x58444246) throw new Error('not an XDBF file (magic)');
  const cap = dv.getUint32(8), used = dv.getUint32(12), freeCap = dv.getUint32(16);
  if (used > cap) throw new Error('XDBF: more entries used than the table holds');
  need(24, cap * 18 + freeCap * 8, 'entry tables');
  const base = 24 + cap * 18 + freeCap * 8;
  const entries = [];
  for (let i = 0; i < used; i++) {
    const o = 24 + i * 18;
    entries.push({ section: dv.getUint16(o), id: Number(dv.getBigUint64(o + 2)), offset: dv.getUint32(o + 10), size: dv.getUint32(o + 14) });
  }
  const block = (section, id) => {
    const e = entries.find(x => x.section === section && x.id === id);
    if (!e) return null;
    need(base + e.offset, e.size, 'entry data');
    return { off: base + e.offset, size: e.size };
  };
  const strings = {};
  for (const e of entries.filter(x => x.section === 3)) { const b = block(3, e.id); strings[e.id] = readStrings(u8, dv, b.off, need); }
  let defLang = 1;
  const xstc = block(1, ID_XSTC);
  if (xstc && xstc.size >= 16) defLang = dv.getUint32(xstc.off + 12);
  const xach = block(1, ID_XACH);
  const achs = xach ? readAchievements(dv, xach.off, need, strings) : [];
  return { defaultLanguage: LANG[defLang] || 'lang' + defLang, achievements: achs, languages: Object.keys(strings).map(k => LANG[k] || 'lang' + k) };
}

// An extracted title-data folder (what XeXtractor writes): Bins/58414348.XACH, Bins/58535443.XSTC (optional), Strings/<locale>.xstr.
// Same blocks as inside an XDBF file, one file each; the locale comes from the file name (en-US -> English...).
const LOCALE = { en: 1, ja: 2, de: 3, fr: 4, es: 5, it: 6, ko: 7 };
function parseParts({ xach, xstc, strings }) {
  const a = viewOf(xach), need = needOf(a.u8);
  const tables = {};
  for (const [name, buf] of Object.entries(strings || {})) {
    const lang = LOCALE[name.slice(0, 2).toLowerCase()] || name;   // unknown locale (zh-TW...) keeps its file name
    const v = viewOf(buf);
    tables[lang] = readStrings(v.u8, v.dv, 0, needOf(v.u8));
  }
  let defLang = 1;
  if (xstc) { const v = viewOf(xstc); if (v.u8.length >= 16) defLang = v.dv.getUint32(12); }
  return { defaultLanguage: LANG[defLang] || 'lang' + defLang, achievements: readAchievements(a.dv, 0, need, tables), languages: Object.keys(tables).map(k => LANG[k] || k) };
}
function readFolder(dir) {
  const fs = require('fs'), path = require('path');
  const rd = (...p) => { try { return fs.readFileSync(path.join(dir, ...p)); } catch (e) { return null; } };
  const xach = rd('Bins', '58414348.XACH');
  if (!xach) throw new Error(dir + ': no Bins/58414348.XACH (not an extracted title-data folder)');
  const strings = {};
  let names = [];
  try { names = fs.readdirSync(path.join(dir, 'Strings')).filter(n => /\.xstr$/i.test(n)).sort(); } catch (e) { /* no strings */ }
  for (const n of names) strings[n.replace(/\.xstr$/i, '')] = rd('Strings', n);
  return { xach, xstc: rd('Bins', '58535443.XSTC'), strings };
}

// opts: titleId (8 hex: file name, XEX or the user), name, ref (provenance), switchCandidates [{id,how,confidence,rationale}]
function fromXdbf(buf, opts) {
  const x = opts.parts ? parseParts(opts.parts) : parse(buf);
  if (!opts.titleId || !/^[0-9A-Fa-f]{8}$/.test(opts.titleId)) throw new Error('an Xbox 360 title id (8 hex digits) is needed');
  const rows = x.achievements.map(a => {
    const loc = a.localized[x.defaultLanguage] || a.localized.en || Object.values(a.localized)[0] || { title: '', description: '' };
    return { id: String(a.id), title: loc.title, description: loc.description, hidden: null, points: a.gamerscore, icon: 'xdbf:image:' + a.imageId,
      localized: a.localized, source: { adapter: 'xdbf', ref: opts.ref || '' } };
  });
  return IR.normGame({ platform: 'xbox360', game_id: opts.titleId.toUpperCase(), name: opts.name || '', adapter: 'xdbf', source: { adapter: 'xdbf', ref: opts.ref || '' },
    switch: { candidates: opts.switchCandidates || [] }, achievements: rows });
}
module.exports = { parse, parseParts, readFolder, fromXdbf };
