// node tools/pc2switch/test/test_reports.js : "Does this work?" answers (reports.js) with a made-up collector, a real git
// repository in a temporary folder and a fake GitHub.
const fs = require('fs'), os = require('os'), path = require('path'), zlib = require('zlib'), { execFileSync } = require('child_process');
const R = require('../reports.js');
let fails = 0;
const ok = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };

(async () => {
  // the hash of the app: host/test/test_report.cpp checks the same value
  ok(R.listHash(Buffer.from('{"title_id":"0100000000ABC000","name":"Géant","reader":"json","save_files":["s"],"achievements":[{"id":"boss","name":"B","rule":{"type":"flag","path":"b"}},{"id":"c","name":"C","rule":{"type":"flag","path":"c"}},{"id":"t","name":"T","rule":{"type":"launches","target":2}}]}')) === 'b46c2023cede4b9c', 'the hash of a list is the app\'s');

  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'reports-')), origin = root + '-origin.git', A = '0100AAAA00000000', B = '0100BBBB00000000';
  const git = args => execFileSync('git', args, { cwd: root, stdio: ['pipe', 'pipe', 'pipe'] });
  execFileSync('git', ['init', '-q', '--bare', origin]);
  git(['init', '-q', '-b', 'main']); git(['config', 'user.name', 't']); git(['config', 'user.email', 't@example.com']); git(['config', 'commit.gpgsign', 'false']); git(['remote', 'add', 'origin', origin]);
  fs.mkdirSync(path.join(root, 'romfs/games'), { recursive: true }); fs.mkdirSync(path.join(root, 'docs')); fs.writeFileSync(path.join(root, 'docs/games.md'), 'x\n');
  const file = t => path.join(root, 'romfs/games', t + '.json');
  const def = (t, name, target) => JSON.stringify({ title_id: t, name, reader: 'json', save_files: ['s'], achievements: [
    { id: 'boss', name: 'Boss | @all', desc: 'x', rule: { type: 'flag', path: 'boss', target } }, { id: 'coins', name: 'Coins', desc: 'y', rule: { type: 'flag', path: 'c', target: 5 } },
    { id: 't_hours_2', name: 'Two hours', desc: 'z', rule: { type: 'playtime_hours', target: 2 } }] }, null, 1);
  const commit = m => { git(['add', '-A']); git(['commit', '-q', '-m', m]); };
  fs.writeFileSync(file(A), def(A, 'Game A', 2)); fs.writeFileSync(file(B), def(B, 'Game B', 1)); commit('1');
  const wrongRules = R.listHash(fs.readFileSync(file(A)));
  fs.writeFileSync(file(A), def(A, 'Game A!', 1)); commit('2');
  const sameRules = R.listHash(fs.readFileSync(file(A)));
  fs.writeFileSync(file(A), def(A, 'Game A', 1)); commit('3');
  const hashA = R.listHash(fs.readFileSync(file(A))), hashB = R.listHash(fs.readFileSync(file(B)));

  let uploads = [], n = 0;
  const key = i => String(i).padStart(16, '0');
  const send = (o, raw) => { n++; const gz = raw || zlib.gzipSync(JSON.stringify({ format: 'trophynx-report', version: 1, app_version: '0.57.0', title_id: A, key: key(1), game_version: 65536, game_display: '1.0.1', list: hashA, works: true, unlocked: ['boss'], wrong: [], missing: [], ...o }));
    uploads.push({ key: `inbox/2026-12-25/${key(n)}.json.gz`, size: gz.length, uploaded: new Date(Date.UTC(2026, 11, 25, 0, n)).toISOString(), gz }); };
  let opened = 0;
  const fetchFn = async (url, o) => {
    if (o.headers.authorization !== 'Bearer tok') return { ok: false, status: 401 };
    const u = new URL(url);
    if (u.pathname === '/list') { const at = Number(u.searchParams.get('cursor') || 0), page = uploads.slice(at, at + 2).map(({ gz, ...x }) => x); return { ok: true, json: async () => ({ objects: page, cursor: at + 2 < uploads.length ? String(at + 2) : null }) }; }
    opened++;
    return { ok: true, arrayBuffer: async () => uploads.find(x => x.key === u.searchParams.get('key')).gz };
  };
  const bot = { type: 'Bot' }, hub = { issues: [], pulls: [], calls: [] };
  const gh = (args, input) => {
    const p = args[1].replace('repos/o/r/', ''), m = args[3] || 'GET', d = input ? JSON.parse(input) : null;
    if (m !== 'GET') hub.calls.push(m + ' ' + p);
    const js = x => Buffer.from(JSON.stringify(x));
    if (m === 'GET' && p.startsWith('issues?')) return js(hub.issues);
    if (m === 'GET' && p.startsWith('pulls?state=open')) return js(hub.pulls.filter(x => x.state === 'open'));
    if (m === 'GET') { const h = /head=o:([^&]+)/.exec(p)[1]; return js(hub.pulls.filter(x => x.head.ref === h)); }
    if (p === 'labels') return js({});
    if (p === 'issues') { hub.issues.push({ number: 7, user: bot, ...d }); return js(hub.issues[0]); }
    if (p === 'pulls') { const x = { number: 10 + hub.pulls.length, state: 'open', merged_at: null, user: bot, title: d.title, body: d.body, head: { ref: d.head }, base: { sha: git(['rev-parse', 'HEAD']).toString().trim() } }; hub.pulls.push(x); return js(x); }
    const x = [...hub.issues, ...hub.pulls].find(y => y.number === Number(p.split('/')[1]));
    Object.assign(x, d);
    return js(x);
  };
  const ran = [];
  const go = () => { hub.calls = []; opened = 0; return R.run({ base: 'https://c', token: 'tok', root, repo: 'o/r', gh, git, python: a => ran.push(a[0]), fetchFn, today: '2026-12-25', log: () => {} }); };

  await go();
  ok(!hub.calls.length, 'no answer: no issue');

  send({}); send({ key: key(1) });                       // the same player twice
  send({ key: key(2), list: wrongRules });               // about rules that changed since
  send({ key: key(3), title_id: '0100CCCC00000000' });   // no such list
  send({ key: 'zz' }); send({ key: key(4), unlocked: ['nope'] }); send({ key: key(5), unlocked: ['t_hours_2'] });
  send({ key: key(6), list: '0123456789abcdef' });       // the player's own list
  send({}, Buffer.from('not gzip')); send({}, Buffer.alloc(70 * 1024));
  send({}, zlib.gzipSync(Buffer.alloc(5 * 1024 * 1024)));   // small, huge once unpacked
  send({}, zlib.gzipSync(JSON.stringify({ format: 'trophynx-scan', games: [] })));
  let t = await go();
  ok(t.games.length === 1 && t.games[0].yes === 1 && t.games[0].no === 0 && !t.games[0].confirmed && t.old === 2, 'one player counts once; other rules, lists and junk are left out');
  ok(opened === uploads.length - 1, 'saves are not downloaded (by size)');
  ok(hub.issues.length === 1 && hub.issues[0].body.includes('| Game A | 1.0.1 | 1 | 0 | needs one more "yes" |') && !hub.pulls.length, 'the issue, no pull request yet');
  await go();
  ok(!hub.calls.length, 'nothing new: nothing written');

  send({ key: key(7), list: sameRules, game_display: '`@x|' });   // another name, same rules
  t = await go();
  ok(t.games[0].confirmed && hub.pulls.length === 1 && hub.pulls[0].title === 'Tested: Game A 1.0.1' && hub.pulls[0].body.includes('#7'), 'two players: a pull request');
  const pushed = JSON.parse(execFileSync('git', ['show', `tested/${A}:romfs/games/${A}.json`], { cwd: origin }));
  ok(pushed.support.status === 'tested' && pushed.support.tested[0].version === '1.0.1' && /issue #7: 2 players/.test(pushed.support.tested[0].evidence) && pushed.support.tested[0].date === '2026-12-25', 'it marks the list as tested, with its evidence');
  ok(R.behaviour(pushed) === R.behaviour(JSON.parse(fs.readFileSync(file(A)))) && !git(['status', '--porcelain']).toString(), 'the rules are the same, the folder is left clean');
  ok(ran.join() === 'tools/release/games_table.py,tools/release/check_support.py', 'the games table is made again and the status checked');

  await go();
  ok(!hub.calls.length, 'the pull request is left alone while nothing changes');

  send({ key: key(8), works: false, unlocked: ['boss'], wrong: ['boss', 'evil <b>'], missing: ['coins'], save: key(99) });
  await go();
  ok(hub.pulls[0].title === 'On hold: Tested: Game A 1.0.1' && hub.pulls[0].body.startsWith('**On hold'), 'a "no" puts the open pull request on hold');
  ok(hub.issues[0].body.includes('- unlocked too early: Boss \\| \\@all (`boss`), 1 player(s)') && hub.issues[0].body.includes('should be unlocked: Coins') && hub.issues[0].body.includes(key(99)) && !hub.issues[0].body.includes('evil'), 'what is wrong, in our own words only');
  await go();
  ok(hub.calls.length === 0, 'on hold once');

  send({ key: key(8) });   // that player changes their mind
  await go();
  ok(hub.pulls.length === 1 && hub.pulls[0].title === 'Tested: Game A 1.0.1' && !hub.pulls[0].body.includes('On hold'), 'a new answer replaces the old one: no longer on hold');
  hub.pulls[0].state = 'closed';
  await go();
  ok(hub.pulls.length === 1, 'closed by the owner: not proposed again');
  send({ key: key(1), game_version: 131072, game_display: '1.0.2' }); send({ key: key(2), game_version: 131072, game_display: '1.0.2' });
  await go();
  ok(hub.pulls.length === 2 && hub.pulls[1].title.endsWith('1.0.2'), 'another version of the game is a new proposal');

  for (const k of [1, 2]) send({ key: key(k), title_id: B, list: hashB });
  fs.writeFileSync(file(B), R.setSupport(fs.readFileSync(file(B), 'utf8'), { status: 'tested', tested: [{ version: '1.0.1', evidence: 'issue #1' }] })); commit('4');
  await go();
  ok(hub.pulls.length === 2 && hub.issues[0].body.includes('| Game B | 1.0.1 | 2 | 0 | tested |'), 'already on record: nothing to propose, and the answers stay valid');

  let same = true;
  const games = path.join(__dirname, '../../../romfs/games');
  for (const f of fs.readdirSync(games).filter(f => f.endsWith('.json'))) {   // every real list can be marked without touching the rest
    const s = fs.readFileSync(path.join(games, f), 'utf8'), out = R.setSupport(s, { status: 'tested', limits: 'a "}" b', tested: [] });
    same = same && R.behaviour(JSON.parse(out)) === R.behaviour(JSON.parse(s)) && Math.abs(out.split('\n').length - s.split('\n').length) < 14;
  }
  ok(same, 'every list of the repository can be marked');
  fs.rmSync(root, { recursive: true }); fs.rmSync(origin, { recursive: true });
  console.log(fails ? fails + ' FAILED' : 'ALL PASSED');
  process.exit(fails ? 1 : 0);
})();
