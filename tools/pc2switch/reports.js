#!/usr/bin/env node
// "Does this work?" answers -> GitHub. Reads the answers players sent from a game's page (source/report.cpp) on the collector
// (tools/share-worker/), counts them in one issue ("Player reports"), and opens a pull request per game that players
// confirmed: it marks the list as tested. Merging it is the owner's decision; closing it means no, and it isn't proposed again.
//
//   SHARE_URL=... SHARE_TOKEN=... GH_TOKEN=... GITHUB_REPOSITORY=owner/repo node tools/pc2switch/reports.js [--dry-run]
//
// Anyone can send an answer, so nothing in it is trusted or shown: names come from our own lists, ids must be in them.
// An answer names the exact list it is about (hash of its file). It counts while that list still reads the save the same way.
'use strict';
const fs = require('fs'), path = require('path'), zlib = require('zlib'), { execFileSync } = require('child_process');

const ROOT = path.join(__dirname, '..', '..');
const MAX_GZ = 64 * 1024, MAX_JSON = 1024 * 1024;   // an answer is a few KB: bigger uploads are saves
const NEEDED = 2;                                   // "yes" answers for one version of a game, without any "no"
const TITLE = 'Player reports: does this work?', LABEL = 'player-reports';
const TID_RE = /^01[0-9A-F]{14}$/, HEX_RE = /^[0-9a-f]{16}$/;

// The app's hash of a list (loadGameDefs in rules.cpp): FNV-1a of the file and a final 0 byte.
function listHash(buf) {
  let h = 1469598103934665603n;
  const step = c => { h = ((h ^ BigInt(c)) * 1099511628211n) & 0xffffffffffffffffn; };
  for (const c of buf) step(c);
  step(0);
  return h.toString(16).padStart(16, '0');
}

// What decides which achievements unlock: a change of name, text or support status keeps the answers.
function behaviour(def) {
  const d = { ...def };
  for (const k of ['name', 'support', 'min_app', 'close_scan', 'close_scan_note', 'live_save', 'steam_app']) delete d[k];
  for (const k of Object.keys(d)) if (k.startsWith('_')) delete d[k];
  d.achievements = (def.achievements || []).map(a => ({ id: a.id, rule: a.rule }));
  return JSON.stringify(d);
}

const ACH = a => /flag|count|sum|any|all/.test((a.rule || {}).type || '');

// The lists: tid -> {def, file, hashes: every version of the file that behaves like the current one}
function loadList(root, tid, git) {
  const rel = 'romfs/games/' + tid + '.json', file = path.join(root, rel);
  if (!TID_RE.test(tid) || !fs.existsSync(file)) return null;
  const buf = fs.readFileSync(file), def = JSON.parse(buf.toString('utf8')), now = behaviour(def), hashes = new Set([listHash(buf)]);
  for (const c of git(['log', '-n', '40', '--format=%H', '--', rel]).toString().split('\n').filter(Boolean)) {
    try {
      const old = git(['show', c + ':' + rel]);
      if (behaviour(JSON.parse(old.toString('utf8'))) === now) hashes.add(listHash(old));
    } catch (e) { /* not in that commit, or not valid JSON then */ }
  }
  return { tid, def, file, rel, hashes };
}

// One upload -> an answer, or null when it is something else or makes no sense.
function parse(gz, lists) {
  let b;
  try { b = JSON.parse(zlib.gunzipSync(gz, { maxOutputLength: MAX_JSON }).toString('utf8')); } catch (e) { return null; }
  if (!b || typeof b !== 'object' || b.format !== 'trophynx-report') return null;
  const tid = String(b.title_id || ''), l = lists(tid);
  if (!l || !l.def.reader || !HEX_RE.test(b.key) || !HEX_RE.test(b.list) || typeof b.works !== 'boolean') return null;
  if (!Number.isInteger(b.game_version) || b.game_version < 0 || b.game_version > 0xffffffff) return null;
  const known = new Set(l.def.achievements.filter(ACH).map(a => a.id));
  const ids = v => Array.isArray(v) ? [...new Set(v.filter(x => known.has(x)))] : [];
  const r = { tid, key: b.key, version: b.game_version, works: b.works, current: l.hashes.has(b.list),
    display: typeof b.game_display === 'string' && /^[0-9A-Za-z][0-9A-Za-z._-]{0,15}$/.test(b.game_display) ? b.game_display : '',
    unlocked: ids(b.unlocked), wrong: ids(b.wrong), missing: ids(b.missing), save: HEX_RE.test(b.save) ? b.save : '' };
  if (r.works ? !r.unlocked.length : !r.wrong.length && !r.missing.length && r.current) return null;
  return r;
}

// Answers in the order they arrived -> [{tid, version, display, yes, no, wrong, missing, saves, confirmed}], and the ones left out.
function tally(answers) {
  const last = new Map();
  for (const a of answers) last.set(a.tid + ' ' + a.version + ' ' + a.key, a);   // a new answer replaces the player's old one
  const games = new Map();
  let old = 0;
  for (const a of last.values()) {
    if (!a.current) { old++; continue; }
    const k = a.tid + ' ' + a.version;
    if (!games.has(k)) games.set(k, { tid: a.tid, version: a.version, names: {}, yes: 0, no: 0, wrong: {}, missing: {}, saves: [] });
    const g = games.get(k);
    if (a.display) g.names[a.display] = (g.names[a.display] || 0) + 1;
    g[a.works ? 'yes' : 'no']++;
    if (a.works) continue;
    for (const f of ['wrong', 'missing']) for (const id of a[f]) g[f][id] = (g[f][id] || 0) + 1;
    if (a.save) g.saves.push(a.save);
  }
  const out = [...games.values()].map(g => ({ ...g, display: Object.keys(g.names).sort((a, b) => g.names[b] - g.names[a] || (a < b ? -1 : 1))[0] || '',
    confirmed: g.version > 0 || Object.keys(g.names).length ? g.yes >= NEEDED && !g.no : false }));
  return { games: out.sort((a, b) => a.tid < b.tid ? -1 : a.tid > b.tid ? 1 : a.version - b.version), old };
}

const md = s => String(s).replace(/[\r\n]+/g, ' ').replace(/[\\`*_[\]<>|#@]/g, '\\$&');
const versionName = g => g.display || (g.version ? 'v' + g.version : 'not known');

function issueBody(t, lists) {
  const names = g => lists(g.tid).def.name, title = (g, id) => (lists(g.tid).def.achievements.find(a => a.id === id) || {}).name || id;
  const by = (a, b) => names(a).localeCompare(names(b), 'en') || a.version - b.version;
  const tested = g => ((lists(g.tid).def.support || {}).tested || []).some(x => x.version && x.version === g.display);
  const state = g => tested(g) ? 'tested' : g.no ? 'to look at' : g.confirmed ? 'pull request to merge' : 'needs one more "yes"';
  const out = ['Answers to **Does this work?**, on each game\'s page in the app. Updated every day by the *Player reports* workflow; edits here are overwritten.', '',
    `A game gets a pull request that marks its list as tested after ${NEEDED} "yes" for the same version and no "no". Merge it to accept, close it to refuse. Answers are anonymous and kept for 90 days, so check anything that looks odd.`, '',
    '| Game | Version | Yes | No | State |', '|---|---|---|---|---|'];
  const games = [...t.games].sort(by);
  for (const g of games) out.push(`| ${md(names(g))} | ${md(versionName(g))} | ${g.yes} | ${g.no} | ${state(g)} |`);
  const bad = games.filter(g => g.no);
  if (bad.length) out.push('', '## What players say is wrong');
  for (const g of bad) {
    out.push('', `**${md(names(g))}** ${md(versionName(g))} (\`${g.tid}\`)`);
    for (const [f, label] of [['wrong', 'unlocked too early'], ['missing', 'should be unlocked']])
      for (const [id, n] of Object.entries(g[f]).sort((a, b) => b[1] - a[1])) out.push(`- ${label}: ${md(title(g, id))} (\`${id.replace(/`/g, '')}\`), ${n} player(s)`);
    if (g.saves.length) out.push('- saves on the collector: ' + g.saves.map(s => '`' + s + '`').join(', '));
  }
  if (t.old) out.push('', `${t.old} answer(s) about another version of a list are not counted.`);
  return out.join('\n') + '\n';
}

// Writes the top-level "support" of a list and leaves the rest of the text as it is.
function setSupport(text, support) {
  const want = { ...JSON.parse(text), support };
  const eol = text.includes('\r\n') ? '\r\n' : '\n', pad = (text.match(/\n([ \t]+)"/) || [0, ' '])[1];
  const block = '"support": ' + JSON.stringify(support, null, pad).split('\n').join(eol + pad);
  let depth = 0, str = false, at = -1, ach = -1, end = -1;
  for (let i = 0; i < text.length; i++) {
    const c = text[i];
    if (str) { if (c === '\\') i++; else if (c === '"') str = false; continue; }
    if (c === '"') {
      if (depth === 1 && at < 0 && /^"support"\s*:/.test(text.slice(i, i + 30))) at = i;
      if (depth === 1 && ach < 0 && /^"achievements"\s*:/.test(text.slice(i, i + 30))) ach = i;
      str = true;
    } else if (c === '{' || c === '[') depth++;
    else if (c === '}' || c === ']') { depth--; if (at >= 0 && end < 0 && depth === 1 && i > at) end = i + 1; }
  }
  const out = at >= 0 ? text.slice(0, at) + block + text.slice(end) : text.slice(0, ach) + block + ',' + eol + pad + text.slice(ach);
  const sorted = o => JSON.stringify(Object.keys(o).sort().map(k => [k, o[k]]));
  if (sorted(JSON.parse(out)) !== sorted(want)) throw new Error('"support" could not be written');
  return out;
}

function markTested(l, g, issue, date) {
  const old = l.def.support || {};
  const entry = { ...(g.display ? { version: g.display } : {}), evidence: `issue #${issue}: ${g.yes} players confirmed in the app that the achievements their save unlocked are right`, date };
  return setSupport(fs.readFileSync(l.file, 'utf8'), { ...old, status: 'tested', tested: [...(old.tested || []), entry] });
}

// read(gz): one upload -> what is wanted from it, or null (names.js reads its own kind)
async function fetchAnswers({ base, token, read, what = 'reports', fetchFn = fetch, log = console.log }) {
  const api = async p => {
    const r = await fetchFn(base.replace(/\/+$/, '') + p, { headers: { authorization: 'Bearer ' + token } });
    if (!r.ok) throw new Error(p.split('?')[0] + ': HTTP ' + r.status);
    return r;
  };
  const objects = [];
  let cursor = null;
  do {
    const r = await (await api('/list' + (cursor ? '?cursor=' + encodeURIComponent(cursor) : ''))).json();
    objects.push(...(r.objects || []));
    cursor = r.cursor || null;
  } while (cursor);
  const small = objects.filter(o => o.size <= MAX_GZ && /\.json\.gz$/.test(o.key || '')).sort((a, b) => a.uploaded < b.uploaded ? -1 : a.uploaded > b.uploaded ? 1 : 0);
  const answers = [];
  for (const o of small) {
    const a = read(Buffer.from(await (await api('/object?key=' + encodeURIComponent(o.key))).arrayBuffer()));
    if (a) answers.push(a);
  }
  log(`${what}: ${objects.length} upload(s), ${answers.length} answer(s)`);
  return answers;
}

// gh(args, input): runs `gh`, returns its output. git(args): runs git in root.
async function run({ base, token, root = ROOT, repo, gh, git, python, fetchFn, dry = false, today = new Date().toISOString().slice(0, 10), log = console.log }) {
  const cache = new Map();
  const lists = tid => { if (!cache.has(tid)) cache.set(tid, loadList(root, tid, git)); return cache.get(tid); };
  const t = tally(await fetchAnswers({ base, token, read: gz => parse(gz, lists), fetchFn, log }));
  const body = issueBody(t, lists);
  if (dry) { log(body); return t; }
  const api = (p, method, data) => JSON.parse(gh(['api', `repos/${repo}/${p}`, ...(method ? ['-X', method, '--input', '-'] : [])], data && JSON.stringify(data)).toString() || 'null');

  let issue = api(`issues?labels=${LABEL}&state=all&per_page=100`).find(i => !i.pull_request && i.title === TITLE && i.user.type === 'Bot');
  if (!issue && !t.games.length) { log('reports: nothing to show yet'); return t; }
  if (!issue) {
    try { api('labels', 'POST', { name: LABEL, color: '2dd4bf', description: 'Answers to "Does this work?"' }); } catch (e) { /* it exists */ }
    issue = api('issues', 'POST', { title: TITLE, body, labels: [LABEL] });
  } else if ((issue.body || '').replace(/\r\n/g, '\n').trim() !== body.trim()) api('issues/' + issue.number, 'PATCH', { body });

  // one pull request per game: its newest confirmed version that isn't on record yet
  const wanted = new Map();
  for (const g of t.games) {
    const l = lists(g.tid), known = (l.def.support || {}).tested || [];
    if (g.confirmed && !known.some(x => (x.version || '') === g.display)) wanted.set(g.tid, g);
  }
  const owner = repo.split('/')[0], start = git(['rev-parse', 'HEAD']).toString().trim();
  const pulls = tid => api(`pulls?state=all&head=${owner}:tested/${tid}&per_page=100`);
  for (const p of api('pulls?state=open&per_page=100').filter(p => /^tested\/01[0-9A-F]{14}$/.test(p.head.ref) && p.user.type === 'Bot')) {
    const tid = p.head.ref.slice(7);
    if (!wanted.has(tid) && !p.title.startsWith('On hold: '))
      api('pulls/' + p.number, 'PATCH', { title: 'On hold: ' + p.title, body: `**On hold: the answers no longer agree (see #${issue.number}). Don't merge.**\n\n` + (p.body || '') });
  }
  for (const [tid, g] of wanted) {
    const l = lists(tid), mark = `<!-- report ${tid} v${g.version} ${listHash(Buffer.from(behaviour(l.def)))} -->`, before = pulls(tid);
    if (before.some(p => p.state === 'closed' && !p.merged_at && (p.body || '').includes(mark))) { log(`reports: ${tid} was refused before`); continue; }
    const branch = 'tested/' + tid, title = `Tested: ${l.def.name} ${versionName(g)}`;
    const text = `${g.yes} players answered "Yes, all correct" for **${md(l.def.name)}** ${md(versionName(g))}, and nobody said no: see #${issue.number}.\n\nMerging marks the list as tested in the app and in docs/games.md. Close this pull request if you don't agree: it won't be proposed again for this version and this list.\n\n${mark}\n`;
    const open = before.find(p => p.state === 'open');
    if (open && open.title === title && (open.body || '').replace(/\r\n/g, '\n').trim() === text.trim() && (open.base || {}).sha === start) continue;   // up to date
    const original = fs.readFileSync(l.file);
    git(['checkout', '-q', '-B', branch, start]);
    try {
      fs.writeFileSync(l.file, markTested(l, g, issue.number, today));
      python(['tools/release/games_table.py']);
      python(['tools/release/check_support.py']);
      git(['add', l.rel, 'docs/games.md']);
      git(['commit', '-q', '-m', title]);
      git(['push', '-q', '-f', 'origin', branch]);
    } finally {
      git(['checkout', '-q', '-f', '--detach', start]);
      fs.writeFileSync(l.file, original);
    }
    if (open) api('pulls/' + open.number, 'PATCH', { title, body: text });
    else api('pulls', 'POST', { title, body: text, head: branch, base: 'main' });
    log(`reports: ${title}`);
  }
  return t;
}

async function main(argv) {
  const base = process.env.SHARE_URL || '', token = process.env.SHARE_TOKEN || '', repo = process.env.GITHUB_REPOSITORY || '', dry = argv.includes('--dry-run');
  if (!base || !token) { console.log('reports: SHARE_URL / SHARE_TOKEN not set, nothing to read'); return 0; }
  if (!dry && !repo) throw new Error('GITHUB_REPOSITORY not set');
  const env = { ...process.env };
  delete env.SHARE_TOKEN;   // the collector's token goes to no other program
  const exec = cmd => (args, input) => execFileSync(cmd, args, { cwd: ROOT, env, input, maxBuffer: 64 * 1024 * 1024, stdio: ['pipe', 'pipe', 'inherit'] });
  await run({ base, token, repo, dry, gh: exec('gh'), git: exec('git'), python: exec(process.env.PYTHON || 'python3') });
  return 0;
}

if (require.main === module) main(process.argv.slice(2)).then(c => process.exit(c), e => { console.error('reports: ' + e.message); process.exit(1); });
module.exports = { listHash, behaviour, parse, tally, issueBody, setSupport, run, fetchAnswers, md, MAX_JSON, TITLE };
