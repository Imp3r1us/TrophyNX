#!/usr/bin/env node
// What can be read of a Unity game's achievements, from its own files: how it saves, whether its achievements were taken
// out, the tests still in its code, and a draft list to check. Runs on a PC, sends nothing, changes no game file.
//
//   node tools/gamescan/scan.js <game folder> [--save <file or folder>] [--steam <list>] [--out <folder>] [--title-id <ID>] [--name <name>]
//
//   <game folder>  holds the game's `main` (exefs) and `global-metadata.dat` (romfs/Data/Managed/Metadata), at any depth
//   --save         a save of the game (a JKSV backup): the draft is matched with it, and tried on it
//   --steam        its Steam achievements: JSON of data/pc2switch/steam, or the text of scout/tools/fetch_steam.py. Found by
//                  itself when the game is in data/pc2switch/catalog.json and its list was fetched
//   --out          where the report (<ID>.md) and the draft (<ID>.json) go. Default: gamescan-out/ (git-ignored)
//
// Never commit the report or the game's files: they come from the game. A checked list goes to romfs/games.
'use strict';
const fs = require('fs'), path = require('path');
const { loadNso } = require('./nso.js'), { loadMetadata, link } = require('./il2cpp.js'), { analyze } = require('./analyze.js');
const M = require('../pc2switch/match.js'), E = require('../savelab/engine.js'), D = require('../pc2switch/draft.js');

const ROOT = path.resolve(__dirname, '..', '..');
const readJson = p => { try { return JSON.parse(fs.readFileSync(p, 'utf8')); } catch (e) { return null; } };

function parseArgs(argv) {
  const o = { _: [] };
  for (let i = 0; i < argv.length; i++) {
    const m = /^--(save|steam|out|title-id|name)$/.exec(argv[i]);
    if (m) { if (i + 1 >= argv.length) throw new Error(argv[i] + ' needs a value'); o[m[1]] = argv[++i]; } else if (argv[i] === '--help' || argv[i] === '-h') o.help = true;
    else if (argv[i].startsWith('--')) throw new Error('unknown option ' + argv[i]); else o._.push(argv[i]);
  }
  return o;
}

// The largest main (an update's comes with the same folder) and the metadata, anywhere under dir.
function findGame(dir) {
  const mains = [], metas = [];
  const walk = (d, depth) => {
    if (depth > 8) return;
    for (const e of fs.readdirSync(d, { withFileTypes: true })) {
      const p = path.join(d, e.name);
      if (e.isDirectory()) walk(p, depth + 1);
      else if (e.name === 'global-metadata.dat') metas.push(p);
      else if (/^main(_copy)?(\.nso)?$/.test(e.name)) { const f = fs.openSync(p, 'r'), b = Buffer.alloc(4); fs.readSync(f, b, 0, 4, 0); fs.closeSync(f); if (b.toString('latin1') === 'NSO0') mains.push(p); }
    }
  };
  walk(dir, 0);
  if (!mains.length) throw new Error('no "main" (exefs) found in ' + dir);
  if (!metas.length) throw new Error('no global-metadata.dat found in ' + dir + ': only Unity (il2cpp) games can be scanned. For the others, see docs/custom-achievements.md');
  if (mains.length > 1 || metas.length > 1) throw new Error('several games or versions in ' + dir + ':\n  ' + mains.concat(metas).join('\n  ') + '\nGive the folder of one version.');
  return { main: mains[0], meta: metas[0] };
}

// [{name, displayName, description}] from Steam JSON, or "ID | name | description" lines (fetch_steam.py)
function readSteam(file) {
  const text = fs.readFileSync(file, 'utf8');
  if (/^\s*[{[]/.test(text)) { const j = JSON.parse(text); return { appid: j.appid || '', name: j.name || '', achievements: Array.isArray(j) ? j : j.achievements }; }
  const out = { appid: (/^# appid: (\d+)/m.exec(text) || [])[1] || '', name: (/^# title: (.+)/m.exec(text) || [])[1] || '', achievements: [] };
  for (const l of text.split(/\r?\n/)) { if (!l.trim() || l[0] === '#') continue; const [n, d, x, h] = l.split('|').map(s => s.trim()); if (n && d) out.achievements.push({ name: n, displayName: d, description: x || '', hidden: h === 'hidden' ? 1 : 0 }); }
  return out;
}
function steamFor(tid) {
  const c = readJson(path.join(ROOT, 'data', 'pc2switch', 'catalog.json'));
  const hit = c && Object.values(c).filter(Array.isArray).flat().find(e => e && e.id === tid && e.appid);
  if (!hit) return null;
  const f = path.join(ROOT, 'data', 'pc2switch', 'steam', hit.appid + '.json');
  return fs.existsSync(f) ? Object.assign(readSteam(f), { appid: hit.appid, name: hit.name }) : { appid: hit.appid, name: hit.name, achievements: null };
}

// Steam achievement -> the game's own id. Same text, else same number when every id ends with its own, else none.
function mapIds(achievements, ids) {
  const norm = s => String(s).toLowerCase().replace(/[^a-z0-9]/g, ''), out = new Map();
  const byName = new Map(ids.map(i => [norm(i.name), i]));
  for (const a of achievements) if (byName.has(norm(a.name))) out.set(a.name, byName.get(norm(a.name)));
  if (out.size >= achievements.length * 0.5) return { map: out, how: 'same names' };
  const tail = s => { const m = /(\d+)$/.exec(s); return m ? +m[1] : null; };
  const a = achievements.map(x => tail(x.name)), b = new Map();
  for (const i of ids) { const t = tail(i.name); if (t !== null) b.set(t, i); }
  if (a.every(x => x !== null) && new Set(a).size === a.length && a.filter(x => b.has(x)).length >= a.length * 0.9) { const m = new Map(); achievements.forEach((x, k) => { if (b.has(a[k])) m.set(x.name, b.get(a[k])); }); return { map: m, how: 'same numbers: check two or three of them' }; }
  return { map: out, how: out.size ? 'same names (some only)' : '' };
}

// The game's own record of earned achievements, when the save class has one that Steam's ids fit: a dictionary by number
// (ids ending with 4 digits or more: Achievement_14130001), or a dictionary / list of texts. (Matching achievements with field
// NAMES alone was tried and dropped: on DAVE THE DIVER, none of the 10 rules was the real one. That needs a save.)
const tailId = s => (/(\d{4,})$/.exec(s) || [])[1];
function recordOf(classes, achievements) {
  const nums = achievements.filter(a => tailId(a.name)).length >= achievements.length * 0.5;
  for (const c of classes) for (const f of c.earned) {
    if (/reward|unseen|notif|claimed|tick|time|new/i.test(f.name) || /[*]/.test(f.path)) continue;
    if (f.kind === 'dict' && f.elem === 'bool' && /^(int|uint|long)$/.test(f.key) && nums) return { cls: c.name, field: f, ruleFor: a => tailId(a.name) ? { type: 'flag', path: f.path + '/' + tailId(a.name), target: 1 } : null };
    if (f.kind === 'dict' && f.elem === 'bool' && f.key === 'string' && !nums) return { cls: c.name, field: f, ruleFor: a => ({ type: 'flag', path: f.path + '/' + a.name, target: 1 }) };
    if (f.kind === 'list' && f.elem === 'string' && !nums) return { cls: c.name, field: f, ruleFor: a => ({ type: 'flag', path: f.path + '[=' + a.name + ']', target: 1 }) };
  }
  return null;
}

function scan(o) {
  const files = findGame(o.dir);
  const g = link(loadMetadata(fs.readFileSync(files.meta)), loadNso(fs.readFileSync(files.main)));
  const tid = (o['title-id'] || (/01[0-9A-Fa-f]{14}/.exec(path.resolve(o.dir)) || [''])[0]).toUpperCase();
  let steam = o.steam ? readSteam(o.steam) : tid ? steamFor(tid) : null;
  const wanted = steam && !steam.achievements ? steam.appid : '';
  if (wanted) steam = null;
  const a = analyze(g, { count: steam ? steam.achievements.length : 0 });
  const name = o.name || (steam && steam.name) || tid || path.basename(path.resolve(o.dir));
  const best = a.saves.find(s => !s.partOf) || null;

  let trees = [], raw = [];
  if (o.save) {
    raw = fs.statSync(o.save).isDirectory() ? D.walk(o.save) : [{ path: path.basename(o.save), data: new Uint8Array(fs.readFileSync(o.save)) }];
    raw = raw.filter(f => !/\.nx_save_meta\.bin$/.test(f.path));
    for (const f of raw) { const t = D.treeOf(f); if (t) trees.push(Object.assign(t, { path: f.path, flat: E.flattenByml(t.tree) })); }
  }
  const d = steam ? draftFor(a, steam, trees, raw, { tid, name }) : { drafts: [], def: null, tried: null };
  // the list the app ships for this game, tried on the save
  const shipped = raw.length && tid ? readJson(path.join(ROOT, 'romfs', 'games', tid + '.json')) : null;
  const builtIn = shipped ? E.evaluate(shipped, raw).results.map((r, k) => ({ a: shipped.achievements[k], r })).filter(x => !x.r.skip) : [];
  return Object.assign({ files, tid, name, steam, wanted, a, best, trees, raw, builtIn }, d);
}

// Steam's achievements against what the code says and, when given, the save. Fills a.record and a.idMap.
function draftFor(a, steam, trees, raw, { tid, name }) {
  const drafts = [];
  let def = null, tried = null;
  const list = steam.achievements;
  const own = a.enums.map(e => ({ e, m: mapIds(list, e.members) })).sort((x, y) => y.m.map.size - x.m.map.size)[0];
  const texts = a.ids.map(i => ({ i, m: mapIds(list, i.texts.map(t => ({ name: t }))) })).sort((x, y) => y.m.map.size - x.m.map.size)[0];
  let base;
  if (trees.length) { const r = D.draftGame({ tid, name, c: { appid: steam.appid }, steam, trees, from: 'the given save', def: null }); def = r.def; base = M.selfTracked(list, trees) || { drafts: M.draftRules(list, trees[0].flat) }; base = base.drafts; tried = E.evaluate(def, raw).results; } else {
    const rec = recordOf(a.saves.filter(c => !c.partOf).slice(0, 3), list);
    a.record = rec;
    base = list.map(x => { const rule = rec && rec.ruleFor(x); return { api: x.name, title: x.displayName || x.name, desc: x.description || '', hidden: !!x.hidden, percent: x.percent, confidence: rule ? 'maybe' : 'unmatched', rule: rule || null }; });
  }
  const tests = a.tests.filter(t => t.conditions);
  for (const d of base) {
    const r = Object.assign({}, d, { proof: [] });
    for (const t of tests) {
      const m = t.enum && own && own.e.td === t.enum.td ? own.m.map.get(d.api) : t.enum ? mapIds(list, t.enum.members).map.get(d.api) : null;
      const c = m && t.conditions.find(x => x.id === m.name);
      if (c && c.parts.length) { r.proof = c.parts; r.test = t.method; break; }
    }
    const txt = texts && texts.m.map.get(d.api);
    if (txt) r.ownId = txt.name;
    const usable = d.confidence === 'maybe' || d.confidence === 'sure';
    r.level = trees.length && d.confidence === 'sure' ? 'sure' : r.proof.length || r.ownId || usable ? 'to check' : 'not found';
    if (!usable) r.rule = null;
    drafts.push(r);
  }
  if (!def) {
    def = M.buildDefinition({ title_id: tid, name, reader: (a.writers[0] || {}).reader || '', save_files: [], appid: steam.appid }, base, { includeMaybe: true });
    def._draft_note = 'Made from the game code only, without a save: add save_files, and check the paths, a saved name can differ from the name in the code (m_Data -> Data). Scan again with --save.';
  }
  def._generated = 'gamescan (review before use)';
  a.idMap = own && own.m.map.size ? { name: own.e.name, how: own.m.how, count: own.m.map.size } : null;
  return { drafts, def, tried };
}

// ------------------------------------------------------------------ report
const esc = s => String(s == null ? '' : s).replace(/\|/g, '\\|').replace(/\r?\n/g, ' ');
const code = s => '`' + String(s).replace(/`/g, "'") + '`';
const some = (l, n, f = x => x) => l.slice(0, n).map(f).join(', ') + (l.length > n ? ' and ' + (l.length - n) + ' more' : '');
const ruleText = r => !r ? '' : (r.paths ? r.type + ' of ' + r.paths.length + ' (' + r.paths[0] + ' ...)' : r.path) + ' >= ' + r.target;

function report(s) {
  s.others = s.a.saves.filter(c => !c.partOf && c !== s.best).slice(0, 3);
  const { a, best } = s, L = [], unlock = a.unlocks.filter(u => u.enum || u.sent.length || u.empty), empty = unlock.filter(u => u.empty);
  const n = k => s.drafts.filter(d => d.level === k).length;
  L.push('# ' + s.name + ': achievement scan', '', `Game code ${a.buildId.slice(0, 16)}, Unity metadata v${a.unity}, ${a.types} classes.`, '');
  L.push('## In short', '');
  L.push('- **Save class, most likely:** ' + (best ? code(best.name) + ' (' + best.fields.length + ' fields, ' + best.why.join('; ') + ')' + (s.others.length ? '. Else ' + some(s.others, 3, c => code(c.name)) : '') : 'none recognised'));
  L.push('- **Save format:** ' + (a.writers.length ? 'the game uses ' + some(a.writers, 4, w => w.label) + '. Which one writes the save is for the save itself to confirm' : 'its own: no known library is called') + (s.trees.length ? '. The given save reads as ' + code(s.trees[0].reader) : s.raw.length ? '. **The given save is in none of the formats the app reads**' : ''));
  const rec = a.saves.filter(c => !c.partOf).slice(0, 5).flatMap(c => c.earned.filter(f => /list|dict|bool|\[\]/.test(f.kind)).map(f => c.name + ': ' + f.path + ' (' + f.type + ')'));
  L.push('- **Its own record of earned achievements:** ' + (rec.length ? '**likely**: ' + some(rec, 5, code) : 'none seen in the save classes') + (a.ids.length ? '. Ids in the code: ' + a.ids.slice(0, 3).map(i => i.texts.length + ' starting with ' + code(i.prefix)).join(', ') : ''));
  if (a.record) L.push('- **The draft uses** ' + code(a.record.cls + ': ' + a.record.field.path) + ': check with a save that it holds the Steam ids');
  L.push('- **Unlock functions:** ' + (empty.length ? '**' + empty.length + ' emptied**: ' + some(empty, 3, u => code(u.method) + (u.callers.length ? ' (still called from ' + u.callers.length + ' places)' : ' (no direct call)')) : unlock.length ? 'present: ' + some(unlock, 3, u => code(u.method)) + '. Scout may hook them' : 'none recognised'));
  L.push('- **Tests of achievements still in the code:** ' + (a.tests.length ? '**yes**: ' + some(a.tests, 3, t => code(t.method) + ' tells ' + t.told + ' cases apart') : 'none found'));
  if (s.steam) L.push(`- **Draft:** ${n('sure')} sure, ${n('to check')} to check, ${n('not found')} not found, of ${s.drafts.length} Steam achievements` + (a.idMap ? `. Steam's ids and ${code(a.idMap.name)} go together (${a.idMap.how})` : ''));
  else L.push('- **Draft:** none, the Steam list is missing' + (s.wanted ? '. Fetch it with `python scout/tools/fetch_steam.py ' + s.wanted + '`, then give it with `--steam`' : '. Give one with `--steam`'));
  L.push('');
  if (s.drafts.length) {
    L.push('## Achievements', '', '"sure": the name matches and the given save has it. "to check": something points to it, read it before use. Nothing here was tried on a console.', '');
    L.push('| | Achievement | Rule in the draft | What the code tests | ' + (s.tried ? 'On this save |' : '|').replace(/\|$/, '') + '|', '|---|---|---|---|' + (s.tried ? '---|' : ''));
    const got = new Map((s.def ? s.def.achievements : []).map((x, k) => [x._api, s.tried && s.tried[k]]));
    for (const d of s.drafts.slice().sort((x, y) => ['sure', 'to check', 'not found'].indexOf(x.level) - ['sure', 'to check', 'not found'].indexOf(y.level))) {
      const t = got.get(d.api);
      L.push(`| ${d.level} | **${esc(d.title)}**: ${esc(d.desc)} (${esc(d.api)}) | ${d.rule ? esc(code(ruleText(d.rule))) + (d.note ? '<br>' + esc(d.note) : '') : ''}${d.ownId ? ' id ' + code(d.ownId) : ''} | ${some(d.proof, 8, p => esc(code(p.text)) + (p.fields.length && !p.text.startsWith(p.fields[0]) ? ' (reads ' + esc(p.fields.map(code).join(', ')) + ')' : ''))} |` + (s.tried ? ` ${t ? t.value + (t.met ? ' **earned**' : '') : ''} |` : ''));
    }
    L.push('');
  }
  for (const t of a.tests.slice(0, 4)) if (!s.drafts.some(d => d.test === t.method)) {
    L.push('## Test ' + code(t.method), '', '| Id | What it looks at |', '|---|---|', ...t.conditions.filter(c => c.parts.length).slice(0, 200).map(c => `| ${esc(c.id)} | ${some(c.parts, 8, p => esc(code(p.text)))} |`), '');
  }
  if (unlock.some(u => u.sent.length)) {
    L.push('## Unlocks sent by the code', '', '| Function | Id | Sent from |', '|---|---|---|');
    for (const u of unlock.slice(0, 8)) for (const x of u.sent.slice(0, 120)) { const m = u.enum && u.enum.members.find(e => e.value === x.id); L.push(`| ${esc(code(u.method))} | ${esc(m ? m.name : x.id)} | ${esc(code(x.from))} |`); }
    L.push('');
  }
  if (s.builtIn.length) L.push('## The app\'s own list on this save', '', s.builtIn.filter(x => x.r.met).length + ' of ' + s.builtIn.length + ' earned.', '', '| Achievement | Value | Target | |', '|---|---|---|---|', ...s.builtIn.map(x => `| ${esc(x.a.name)} | ${x.r.value} | ${x.r.target} | ${x.r.met ? '**earned**' : ''} |`), '');
  if (a.ids.length) L.push('## Ids in the code', '', ...a.ids.slice(0, 5).map(i => '- ' + code(i.prefix) + ' (' + i.texts.length + '): ' + some(i.texts, 120, code)), '');
  L.push('## Save classes', '');
  for (const c of a.saves.filter(x => !x.partOf).slice(0, 5)) {
    L.push('### ' + code(c.name) + ' (score ' + c.score + ')', '', c.why.join('; ') + '.', '', '<details><summary>' + c.fields.length + ' fields</summary>', '', '```', ...c.fields.slice(0, 600).map(f => f.path + ': ' + f.type), ...(c.fields.length > 600 ? ['... ' + (c.fields.length - 600) + ' more'] : []), '```', '', '</details>', '');
  }
  return L.join('\n');
}

function main(argv) {
  const o = parseArgs(argv);
  if (o.help || o._.length !== 1) { console.log(fs.readFileSync(__filename, 'utf8').split('\n').slice(1, 17).map(l => l.replace(/^\/\/ ?/, '')).join('\n')); return o.help ? 0 : 2; }
  if (!fs.existsSync(o._[0])) throw new Error('folder not found: ' + o._[0]);
  for (const k of ['save', 'steam']) if (o[k] && !fs.existsSync(o[k])) throw new Error('--' + k + ': not found: ' + o[k]);
  const s = scan(Object.assign(o, { dir: o._[0] }));
  const out = o.out || path.join(ROOT, 'gamescan-out'), id = s.tid || s.a.buildId.slice(0, 16);
  fs.mkdirSync(out, { recursive: true });
  const text = report(s);
  fs.writeFileSync(path.join(out, id + '.md'), text);
  if (s.def && s.def.achievements.length) fs.writeFileSync(path.join(out, id + '.json'), JSON.stringify(s.def, null, 1) + '\n');
  console.log(text.split('\n').slice(0, text.split('\n').findIndex((l, i) => i > 5 && l.startsWith('## '))).join('\n').trim());
  console.log('\nReport: ' + path.join(out, id + '.md') + (s.def && s.def.achievements.length ? '\nDraft:  ' + path.join(out, id + '.json') : ''));
  return 0;
}
if (require.main === module) { try { process.exitCode = main(process.argv.slice(2)); } catch (e) { console.error('gamescan: ' + e.message); process.exitCode = 1; } }
module.exports = { scan, report, mapIds, readSteam, findGame, parseArgs, recordOf, draftFor };
