#!/usr/bin/env node
// "Share my names" -> GitHub. Some games give Scout only numbers ("Achievement 12"); players say in the app which achievement
// each one is, and can share it (source/report.cpp, collector: tools/share-worker/). This opens a pull request per game with
// the names that two players agree on: data/scout_names/<TID>.json. Merged, tools/release/make_lists.py publishes them with the
// lists, and every app and live module shows them. Closing the pull request means no: the same names aren't proposed again.
//
//   SHARE_URL=... SHARE_TOKEN=... GH_TOKEN=... GITHUB_REPOSITORY=owner/repo node tools/pc2switch/names.js [--dry-run]
//
// Anyone can send names, so their text is only compared: what is written comes from the game's Steam list (the Steam game is
// the one of data/pc2switch/catalog.json).
'use strict';
const fs = require('fs'), path = require('path'), zlib = require('zlib'), crypto = require('crypto'), { execFileSync } = require('child_process');
const { fetchAnswers, md, MAX_JSON } = require('./reports.js');

const ROOT = path.join(__dirname, '..', '..');
const NEEDED = 2;   // players who gave the same name, and nobody another one
const TID_RE = /^01[0-9A-F]{14}$/, HEX_RE = /^[0-9a-f]{16}$/, ID_RE = /^[a-z0-9_]{1,80}$/;
const fold = s => String(s).normalize('NFKD').replace(/[^\p{L}\p{N}]+/gu, '').toLowerCase();

// One upload -> {tid, key, names: [[id, folded name]]}, or null when it is something else.
function parse(gz) {
  let b;
  try { b = JSON.parse(zlib.gunzipSync(gz, { maxOutputLength: MAX_JSON }).toString('utf8')); } catch (e) { return null; }
  if (!b || typeof b !== 'object' || b.format !== 'trophynx-names' || !TID_RE.test(b.title_id) || !HEX_RE.test(b.key)) return null;
  if (!b.names || typeof b.names !== 'object' || Array.isArray(b.names)) return null;
  const names = Object.entries(b.names).slice(0, 1000).filter(([id, n]) => ID_RE.test(id) && typeof n === 'string' && n.length <= 200 && fold(n)).map(([id, n]) => [id, fold(n)]);
  return { tid: b.title_id, key: b.key, names };
}

// The names of one game that players agree on. steam: [{displayName, description}].
// -> {names: {id: {name, desc, players}}, disputed: how many ids or names have different answers}
function agree(answers, steam) {
  const last = new Map(), known = new Map();
  for (const a of answers) last.set(a.key, a);   // new names replace the player's old ones
  for (const s of steam) { const k = fold(s.displayName || ''); if (k) known.set(k, known.has(k) ? null : s); }   // two with one name: can't tell
  const votes = new Map(), ids = new Map();   // id -> name -> players; name -> the ids it was given to
  for (const a of last.values()) for (const [id, n] of a.names) {
    if (!known.get(n)) continue;
    if (!votes.has(id)) votes.set(id, new Map());
    votes.get(id).set(n, (votes.get(id).get(n) || 0) + 1);
    if (!ids.has(n)) ids.set(n, new Set());
    ids.get(n).add(id);
  }
  const names = {};
  let disputed = 0;
  for (const id of [...votes.keys()].sort((a, b) => a.localeCompare(b, 'en', { numeric: true }))) {
    const v = [...votes.get(id)];
    if (v.length > 1 || ids.get(v[0][0]).size > 1) { disputed++; continue; }
    if (v[0][1] >= NEEDED) { const s = known.get(v[0][0]); names[id] = { name: s.displayName, desc: s.description || '', players: v[0][1] }; }
  }
  return { names, disputed };
}

// The Steam list of a game: the reviewed copy in data/pc2switch/steam, else Steam's public endpoint (the one catalog.js uses).
async function steamList(root, app, fetchFn) {
  const file = path.join(root, 'data/pc2switch/steam', app + '.json');
  if (fs.existsSync(file)) return JSON.parse(fs.readFileSync(file, 'utf8')).achievements;
  const r = await fetchFn(`https://api.steampowered.com/IPlayerService/GetGameAchievements/v1/?appid=${app}&language=english`, { headers: {} });
  if (!r.ok) throw new Error('Steam: HTTP ' + r.status);
  return (((await r.json()).response || {}).achievements || []).map(a => ({ displayName: a.localized_name || '', description: a.localized_desc || '' }));
}

async function run({ base, token, root = ROOT, repo, gh, git, fetchFn = fetch, dry = false, log = console.log }) {
  const byGame = new Map();
  for (const a of await fetchAnswers({ base, token, read: parse, what: 'names', fetchFn, log })) byGame.set(a.tid, [...(byGame.get(a.tid) || []), a]);
  if (!byGame.size) return;
  const catalog = new Map(JSON.parse(fs.readFileSync(path.join(root, 'data/pc2switch/catalog.json'), 'utf8')).games.map(g => [g.id, g]));
  const api = (p, method, data) => JSON.parse(gh(['api', `repos/${repo}/${p}`, ...(method ? ['-X', method, '--input', '-'] : [])], data && JSON.stringify(data)).toString() || 'null');
  const owner = repo.split('/')[0], start = dry ? '' : git(['rev-parse', 'HEAD']).toString().trim();
  for (const [tid, answers] of byGame) {
    const game = catalog.get(tid);
    if (!game || !Number.isInteger(game.appid)) { log(`names: ${tid}: its Steam game isn't known`); continue; }
    if (new Set(answers.map(a => a.key)).size < NEEDED) { log(`names: ${tid}: one player so far`); continue; }
    let steam;
    try { steam = await steamList(root, game.appid, fetchFn); } catch (e) { log(`names: ${tid}: ${e.message}`); continue; }
    const rel = `data/scout_names/${tid}.json`, file = path.join(root, rel), { names, disputed } = agree(answers, steam);
    const old = fs.existsSync(file) ? JSON.parse(fs.readFileSync(file, 'utf8')).names : {};   // merged ones stay: answers are deleted after 90 days
    const given = new Set(Object.values(old).map(n => fold(n.name)));
    const add = Object.entries(names).filter(([id, n]) => !old[id] && !given.has(fold(n.name)));
    log(`names: ${tid}: ${add.length} new, ${disputed} disputed`);
    if (!add.length || dry) continue;
    const all = { ...old };
    for (const [id, n] of add) all[id] = { name: n.name, desc: n.desc };
    const text = JSON.stringify({ name: game.name, steam_app: game.appid, names: all }, null, 1) + '\n';
    const mark = `<!-- names ${tid} ${crypto.createHash('sha256').update(text).digest('hex').slice(0, 16)} -->`, branch = 'names/' + tid;
    const before = api(`pulls?state=all&head=${owner}:${branch}&per_page=100`);
    if (before.some(p => p.state === 'closed' && !p.merged_at && (p.body || '').includes(mark))) { log(`names: ${tid} was refused before`); continue; }
    const title = `Names: ${game.name} (${add.length})`;
    const body = [`Scout only finds numbers in **${md(game.name)}**. Players named these in the app, and at least ${NEEDED} agree on each, with no other answer:`, '',
      '| Scout | Name | Description | Players |', '|---|---|---|---|', ...add.map(([id, n]) => `| \`${id}\` | ${md(n.name)} | ${md(n.desc)} | ${n.players} |`), '',
      ...(disputed ? [`${disputed} more have different answers and are left out.`, ''] : []),
      'Merging gives these names to everybody at the next update of the lists, without a release. Answers are anonymous, so check anything that looks odd. Close this pull request to refuse: the same names won\'t be proposed again.', '', mark, ''].join('\n');
    const open = before.find(p => p.state === 'open');
    if (open && (open.body || '').replace(/\r\n/g, '\n').trim() === body.trim() && (open.base || {}).sha === start) continue;   // up to date
    git(['checkout', '-q', '-B', branch, start]);
    try {
      fs.mkdirSync(path.dirname(file), { recursive: true });
      fs.writeFileSync(file, text);
      git(['add', rel]);
      git(['commit', '-q', '-m', title]);
      git(['push', '-q', '-f', 'origin', branch]);
    } finally {
      git(['checkout', '-q', '-f', '--detach', start]);
    }
    if (open) api('pulls/' + open.number, 'PATCH', { title, body });
    else api('pulls', 'POST', { title, body, head: branch, base: 'main' });
    log(`names: ${tid}: pull request`);
  }
}

async function main(argv) {
  const base = process.env.SHARE_URL || '', token = process.env.SHARE_TOKEN || '', repo = process.env.GITHUB_REPOSITORY || '', dry = argv.includes('--dry-run');
  if (!base || !token) { console.log('names: SHARE_URL / SHARE_TOKEN not set, nothing to read'); return 0; }
  if (!dry && !repo) throw new Error('GITHUB_REPOSITORY not set');
  const env = { ...process.env };
  delete env.SHARE_TOKEN;   // the collector's token goes to no other program
  const exec = cmd => (args, input) => execFileSync(cmd, args, { cwd: ROOT, env, input, maxBuffer: 64 * 1024 * 1024, stdio: ['pipe', 'pipe', 'inherit'] });
  await run({ base, token, repo, dry, gh: exec('gh'), git: exec('git') });
  return 0;
}

if (require.main === module) main(process.argv.slice(2)).then(c => process.exit(c), e => { console.error('names: ' + e.message); process.exit(1); });
module.exports = { parse, agree, run };
