// What a Unity game's code says about its achievements and its save. Everything here is evidence for a person (or a
// draft marked "to check"), never a finished rule.
'use strict';
const { Code, clean } = require('./replay.js'), { records } = require('./records.js');

// Libraries: their classes are never the game's save or achievements.
const LIB_IMAGE = /^(mscorlib|netstandard|System|Mono\.|Unity\.|UnityEngine|UnityEditor|Newtonsoft|Rewired|Sirenix|DOTween|MessagePack|protobuf|Google|Firebase|Facebook|AWSSDK|com\.unity|nunit|Photon|spine|FMOD|Wwise|AK\.|LitJson|UniTask|UniRx|I2|JetBrains)/i;
const LIB_NS = /^(UnityEngine|Unity|System|Mono|Microsoft|Newtonsoft|Rewired|Sirenix|DG\.|TMPro|MessagePack|ProtoBuf|Google|Firebase|Steamworks|Photon|ExitGames|Spine|FMOD|LitJson|Cysharp|UniRx|I2\.|PlayFab|BrainCloud|Epic\.|Galaxy|nn|PixelCrushers|Internal|ParadoxNotion|HutongGames|Pathfinding|JetBrains|BestHTTP|Zenject|AmplifyShader|ES3|Fungus|Yarn|Ink)(\.|$)/;
const ACH = /achie?v|troph(y|ies|ee)|[ck]leaed_?achieve/i;
const SAVE = /save|savedata|gamedata|gamestate|progress|profile|userdata|playerdata|slotdata|persist/i;
const NOT_SAVE_CLASS = /manager|controller|menu|panel|button|window|screen|view|loader|handler|service|system$|util|helper|config|settings?$|option|editor|event|request|response|icon|dialog|popup|exception|callback|provider|listener|ui$/i;

const isGame = t => !LIB_IMAGE.test(t.image) && !LIB_NS.test(t.ns) && !/^<|^__|PrivateImplementation/.test(t.name);

const WRITERS = [
  ['json', 'Unity JSON (JsonUtility)', /^UnityEngine\.JsonUtility\.(ToJson|FromJson)/],
  ['json', 'Newtonsoft JSON', /^Newtonsoft\.Json\.JsonConvert\.(Serialize|Deserialize)Object/],
  ['json', 'LitJson', /LitJson\.JsonMapper\.(ToJson|ToObject)/],
  ['es3', 'Easy Save 3', /^ES3\.(Save|Load|Serialize)/],
  ['nrbf', '.NET BinaryFormatter', /BinaryFormatter\.(Serialize|Deserialize)$/],
  ['nrbf', 'Odin Serializer', /Sirenix\.Serialization\.SerializationUtility\.(Serialize|Deserialize)Value/],
  ['', 'MessagePack', /^MessagePack\.(LZ4)?MessagePackSerializer\.(Serialize|Deserialize)/],
  ['', 'Protocol Buffers', /ProtoBuf\.Serializer\.(Serialize|Deserialize)/],
  ['xml', 'XML', /XmlSerializer\.(Serialize|Deserialize)$/],
  ['', 'PlayerPrefs', /^UnityEngine\.PlayerPrefs\.Set/],
];

function analyze(g, opts = {}) {
  const { md } = g, code = new Code(g), calls = code.callMap();
  const game = md.types.filter(isGame), inGame = new Set(game.map(t => t.i));
  const out = { buildId: g.img.buildId, unity: md.version, types: md.types.length };

  // ---- how the game writes data: who in the game's own code calls each serializer
  const used = new Map();
  const addUse = (reader, label, who) => { const u = used.get(label) || { reader, label, callers: new Set(), withTypes: new Set() }; if (who) u.callers.add(who); used.set(label, u); return u; };
  for (const m of md.methods) {
    const name = g.sig(m), w = m.addr && WRITERS.find(x => x[2].test(name));
    if (!w) continue;
    for (const at of calls.get(m.addr) || []) { const o = code.ownerOf(at); if (o && inGame.has(o.type)) addUse(w[0], w[1], g.sig(o)); }
  }
  // the exact classes it (de)serializes: generic methods keep theirs in main
  const roots = new Map();
  const root = (td, points, why) => { const t = md.types[td]; if (!t || !inGame.has(td) || g.isEnum(td)) return; const r = roots.get(td) || { td, name: t.full, score: 0, why: new Set() }; if (!r.why.has(why)) { r.score += points; r.why.add(why); } roots.set(td, r); };
  for (const x of g.generics) {
    const name = g.sig(x.method), w = WRITERS.find(y => y[2].test(name));
    const own = inGame.has(x.method.type) && !/asset|resource|bundle|memory|pool|addressable|spline/i.test(md.types[x.method.type].full) && /^(de)?seriali[sz]e|^(from|to)(json|bytes|binary)|^(load|save|read|write)/i.test(x.method.name);
    if (!w && !own) continue;
    for (const a of x.args()) {
      const c = a.kind === 'list' || a.kind === 'dict' ? a.elem : a;
      if (!c || c.td === undefined || (c.kind !== 'class' && c.kind !== 'struct')) continue;
      if (w && inGame.has(c.td)) addUse(w[0], w[1]).withTypes.add(c.name);
      root(c.td, 4, 'used with ' + name.split('.').slice(-2).join('.'));
    }
  }
  const scripts = new Map();
  const isScript = td => { let v = scripts.get(td); if (v === undefined) scripts.set(td, v = scriptOf(td)); return v; };
  const scriptOf = td => { for (let t = td, k = 0; t >= 0 && k < 10; t = g.parentOf(t), k++) if (/^UnityEngine\.(MonoBehaviour|ScriptableObject|Component)$/.test(md.types[t].full)) return true; return false; };
  for (const t of game) {
    if (t.fieldCount < 1 || g.isEnum(t.i)) continue;
    if (SAVE.test(t.name) && !NOT_SAVE_CLASS.test(t.name)) root(t.i, 2, 'named like a save');
  }

  // ---- fields of each candidate, as the paths a saved file would have
  const saved = td => {
    const fs = [];
    for (let t = td, k = 0; t >= 0 && k < 8; t = g.parentOf(t), k++) { if (!inGame.has(t)) break; fs.unshift(...g.fields(t).filter(f => !f.isStatic && !f.isConst && !f.notSaved)); }
    return fs;
  };
  const tree = td => {
    const rows = [];
    const walk = (id, base, seen, depth) => {
      for (const f of saved(id)) {
        if (rows.length >= 4000) return;
        const path = base + clean(f.name).replace(/[/[\]]/g, '_');
        leaf(f.type, path, seen, depth, clean(f.name), md.types[id].full);
      }
    };
    const leaf = (t, path, seen, depth, name, cls) => {
      if ((t.kind === 'class' || t.kind === 'struct') && inGame.has(t.td) && !isScript(t.td)) {
        rows.push({ path, name, cls, kind: 'object', type: t.name });
        if (!seen.has(t.td) && depth < 5) walk(t.td, path + '/', new Set(seen).add(t.td), depth + 1);
      } else if (t.kind === 'list' || t.kind === 'dict') {
        rows.push({ path, name, cls, kind: t.kind, type: t.name, key: t.key ? t.key.kind === 'enum' ? 'enum' : t.key.name : '', elem: t.elem ? t.elem.name : '' });
        const e = t.elem;
        if (e && (e.kind === 'class' || e.kind === 'struct') && inGame.has(e.td) && !isScript(e.td) && !seen.has(e.td) && depth < 5) walk(e.td, path + (t.kind === 'list' ? '[*]/' : '/*/'), new Set(seen).add(e.td), depth + 1);
      } else if (t.kind === 'prim' || t.kind === 'enum' || t.kind === 'string') rows.push({ path, name, cls, kind: t.kind === 'prim' ? t.name : t.kind, type: t.name });
    };
    walk(td, '', new Set([td]), 0);
    return rows;
  };
  const classes = [];
  for (const r of roots.values()) {
    const fields = tree(r.td);
    if (!fields.length) continue;
    if (SAVE.test(r.name) && !r.why.has('named like a save')) r.score += 1;
    if (NOT_SAVE_CLASS.test(md.types[r.td].name)) r.score -= 3;
    if (!SAVE.test(r.name)) r.score -= 2;
    if (/region|network|server|message|web|analytics|telemetry|metric|device|mixpanel|kpi|commerce|leaderboard/i.test(r.name)) r.score -= 3;
    if (isScript(r.td)) { if (!SAVE.test(r.name)) continue; r.score -= 2; r.why.add('a scene object: rarely the save itself'); }
    r.score += Math.min(3, Math.log10(1 + fields.length) * 1.5);
    const earned = fields.filter(f => ACH.test(f.name));
    if (earned.length) r.score += 1.5;
    classes.push({ td: r.td, name: r.name, score: +r.score.toFixed(1), why: [...r.why], fields, earned });
  }
  // a class held by another candidate is part of it, not a save of its own
  const held = new Map();
  for (const c of classes) for (const f of c.fields) for (const d of classes) if (d !== c && (f.type === d.name || f.type.includes('<' + d.name) || f.type.includes(', ' + d.name + '>') || f.type === d.name + '[]') && d.fields.length < c.fields.length) held.set(d, (held.get(d) || new Set()).add(c));
  for (const c of classes) c.partOf = held.has(c) ? [...held.get(c)].sort((a, b) => b.score - a.score)[0].name : '';
  for (const c of classes) if (!c.partOf) for (const d of classes) if (d.partOf === c.name && d.why.some(w => /named like/.test(w))) c.score = +(c.score + 0.3).toFixed(1);
  classes.sort((a, b) => (a.partOf ? 1 : 0) - (b.partOf ? 1 : 0) || b.score - a.score);
  out.saves = classes.slice(0, opts.maxClasses || 60);
  out.writers = [...used.values()].filter(u => u.callers.size || u.withTypes.size).map(u => ({ reader: u.reader, label: u.label, callers: [...u.callers], withTypes: [...u.withTypes] })).sort((a, b) => b.callers.length + b.withTypes.length - a.callers.length - a.withTypes.length);

  // ---- achievements: enums, texts that look like ids, unlock functions, tests
  const enums = game.filter(t => g.isEnum(t.i)).map(t => ({ td: t.i, name: t.full, members: g.members(t.i) }))
    .filter(e => e.members.length >= 3 && (ACH.test(e.name) || e.members.filter(m => ACH.test(m.name)).length >= Math.max(3, e.members.length * 0.6)))
    .filter(e => !/state|status|result|mode|error|category/i.test(e.name.split('.').pop())).sort((a, b) => b.members.length - a.members.length);
  out.enums = enums;
  const enumOf = new Map(enums.map(e => [e.td, e]));
  const groups = new Map();
  for (let i = 0; i < md.literalCount; i++) {
    const s = md.literal(i), m = /^((?:ach|achievement|achieve|trophy|troph)s?[_\-.:/]?)([A-Za-z0-9_\-]{1,48})$/i.exec(s);
    if (!m || !/[_\-.:/]$|^[A-Z]/.test(m[1])) continue;
    const k = m[1].toLowerCase().replace(/[^a-z]+$/, '_'); if (!groups.has(k)) groups.set(k, new Set()); groups.get(k).add(s);
  }
  out.ids = [...groups].filter(([, v]) => v.size >= 3).map(([prefix, v]) => ({ prefix, texts: [...v] })).sort((a, b) => b.texts.length - a.texts.length);

  out.unlocks = []; out.tests = [];
  for (const t of game) for (let k = 0; k < t.methodCount; k++) {
    const m = md.methods[t.methodStart + k];
    if (!m.addr || /^\.|^get_|^set_|^add_|^remove_|^<|^op_/.test(m.name)) continue;
    const params = []; for (let p = 0; p < m.paramCount; p++) { const x = md.param(m.paramStart + p); params.push({ name: x.name, type: g.typeOf(x.type) }); }
    const at = params.findIndex(p => p.type.td !== undefined && enumOf.has(p.type.td));
    const about = ACH.test(m.name) || ACH.test(t.name);
    if (at < 0 && !about) continue;
    const idAt = at >= 0 ? at : params.findIndex(p => /^(int|uint|short|byte|string)$/.test(p.type.name) && !/count|value|progress|amount/i.test(p.name));
    if (idAt < 0) continue;
    const ret = g.typeOf(m.ret), callers = [...new Set((calls.get(m.addr) || []).map(a => code.ownerOf(a)).filter(Boolean))];
    const entry = { method: g.sig(m) + '(' + params.map(p => p.name).join(', ') + ')', addr: m.addr, empty: code.isEmpty(m) && /unlock|award|grant|earn|achieve|trophy/i.test(m.name) && !/cell|ui|view|panel|item$/i.test(t.name), callers: callers.map(g.sig), m, at: idAt, enum: at >= 0 ? enumOf.get(params[at].type.td) : null };
    if (ret.name === 'bool' && !entry.empty && /check|is|can|has|one|judge|condition|achieved|clear|complete|earned|test/i.test(m.name)) out.tests.push(entry);
    else if (/unlock|award|give|grant|earn|complete|achieve|trophy|report|set|get|open|clear|progress/i.test(m.name) && ret.name !== 'string') out.unlocks.push(entry);
  }
  // progress the game's own record is never given
  out.records = records(g, code, { isGame, ACH });
  // ids given to the unlock functions, by the functions that call them
  for (const u of out.unlocks) {
    u.sent = [];
    const seen = new Set(), list = (calls.get(u.m.addr) || []).map(a => code.ownerOf(a)).filter(o => o && !seen.has(o) && seen.add(o)).slice(0, 80);
    for (const o of list) for (const e of code.run(o, [], 3000)) if (e.kind === 'call' && e.method.addr === u.m.addr) { const n = e.nums[u.at], a = e.args[u.at]; if (n !== null && n !== undefined || /^"/.test(a || '')) u.sent.push({ from: g.sig(o), id: n !== null && n !== undefined ? n : JSON.parse(a) }); }
  }
  out.unlocks.sort((a, b) => b.sent.length - a.sent.length || b.callers.length - a.callers.length);
  // each test, once per achievement
  for (const t of out.tests) {
    // a test that takes a plain number: numbered like the game's own achievement list, else like Steam's (0 to count)
    if (!t.enum && /^(int|uint|short|byte)$/.test(g.typeOf(md.param(t.m.paramStart + t.at).type).name) && enums.length && enums[0].members.length >= 5) t.enum = enums[0];
    const nums = t.enum ? t.enum.members : opts.count ? Array.from({ length: opts.count + 1 }, (_, i) => ({ name: String(i), value: i })) : [];
    if (t.enum === null && !nums.length) continue;
    const runs = new Map();
    for (const e of nums) { const p = []; p[t.at] = { n: e.value }; runs.set(e.value, condition(g, code, code.run(t.m, p))); }
    const seen = new Map();
    for (const c of runs.values()) for (const x of c) seen.set(x.text, (seen.get(x.text) || 0) + 1);
    t.conditions = nums.map(e => ({ id: e.name, value: e.value, parts: runs.get(e.value).filter(x => runs.size < 4 || seen.get(x.text) < runs.size * 0.8) }));
    t.told = new Set(t.conditions.filter(c => c.parts.length).map(c => c.parts.map(p => p.text).join())).size;
  }
  out.tests = out.tests.filter(t => t.told >= 3).sort((a, b) => b.told - a.told);
  // the achievement code names the save: the fields its tests read, the class its functions are given
  const clue = (c, points, why) => { if (c && !c.why.includes(why)) { c.score = +(c.score + points).toFixed(1); c.why.push(why); c.partOf = ''; } };
  const isSave = c => SAVE.test(c.name) || c.why.some(w => /^used with/.test(w));
  for (const t of out.tests) for (const c of t.conditions) for (const p of c.parts) for (const f of p.fields) clue(classes.find(k => isSave(k) && f.startsWith(k.name + '.')), 10, 'read by the achievement tests');
  for (const u of out.unlocks) for (let k = 0; k < u.m.paramCount; k++) { const t = g.typeOf(md.param(u.m.paramStart + k).type); clue(classes.find(c => c.td === t.td && isSave(c)), 3, 'given to an achievement function'); }
  classes.sort((a, b) => (a.partOf ? 1 : 0) - (b.partOf ? 1 : 0) || b.score - a.score);
  out.saves = classes.slice(0, opts.maxClasses || 60);
  return out;
}

// Events of one replay -> short statements: a function of the game asked with numbers (and the saved fields it reads), a
// field compared with a number, a list item looked at.
function condition(g, code, events) {
  const parts = [], had = new Set();
  const put = p => { if (!had.has(p.text)) { had.add(p.text); parts.push(p); } };
  const tested = new Set(events.filter(e => e.kind === 'test').map(e => e.path));
  for (const e of events) {
    if (e.kind === 'call' && e.nums.length && e.nums.every(n => n !== null) && isGame(g.md.types[e.method.type])) {
      const ret = g.typeOf(e.method.ret).name;
      if (ret === 'void' || /^(get_)?Instance$/.test(e.method.name)) continue;
      const fields = [];
      if (ret === 'bool') for (const x of code.run(e.method, e.nums.map(n => ({ n })), 1500)) if (x.kind === 'read' && /^(bool|byte|int|short|uint|sbyte|ushort)$/.test(x.type.name) && !fields.includes(x.path)) fields.push(x.path);
      put({ text: e.method.name + '(' + e.nums.join(', ') + ')', fields: merge(fields.map(text => ({ text, fields: [] }))).map(x => x.text).slice(-3) });
    } else if (e.kind === 'test' && !/\(\d*(, \d+)*\)$/.test(e.path)) put({ text: e.path + ' ' + ({ eq: '==', ne: '!=', gt: '>', ge: '>=', lt: '<', le: '<=', hi: '>', cs: '>=', cc: '<', ls: '<=' }[e.cond] || e.cond) + ' ' + e.value, fields: [e.path] });
    else if (e.kind === 'test' && Math.abs(e.value) > 1) put({ text: e.path + ' compared with ' + e.value, fields: [] });
    else if (e.kind === 'item' && !tested.has(e.path) && /\[\d+\]$/.test(e.path)) put({ text: e.path, fields: [e.path] });
  }
  return merge(parts.filter(p => !parts.some(q => q !== p && q.text.startsWith(p.text + '.'))));
}

// The same statement on several items (save slots): user[0].end, user[1].end -> user[0,1].end
function merge(parts) {
  const out = [], by = new Map();
  for (const p of parts) {
    const m = /^(.*?\[)(\d+)(\].*)$/.exec(p.text), k = m && m[1] + '#' + m[3], had = k && by.get(k);
    if (had) { had.idx.push(m[2]); had.p.text = m[1] + had.idx.join(',') + m[3]; continue; }
    const q = Object.assign({}, p);
    if (k) by.set(k, { idx: [m[2]], p: q });
    out.push(q);
  }
  return out;
}

module.exports = { analyze, merge, isGame };
