// node tools/pc2switch/test/test_names.js : names shared by players (names.js) with a made-up collector, a real git repository in a
// temporary folder and a fake GitHub.
const fs = require('fs'), os = require('os'), path = require('path'), zlib = require('zlib'), { execFileSync } = require('child_process');
const N = require('../names.js'), { sanitize } = require('../inbox.js');
let fails = 0;
const ok = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };

(async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'names-')), origin = root + '-origin.git', A = '0100AAAA00000000', B = '0100BBBB00000000';
  const git = args => execFileSync('git', args, { cwd: root, stdio: ['pipe', 'pipe', 'pipe'] });
  execFileSync('git', ['init', '-q', '--bare', origin]);
  git(['init', '-q', '-b', 'main']); git(['config', 'user.name', 't']); git(['config', 'user.email', 't@example.com']); git(['config', 'commit.gpgsign', 'false']); git(['remote', 'add', 'origin', origin]);
  fs.mkdirSync(path.join(root, 'data/pc2switch/steam'), { recursive: true });
  fs.writeFileSync(path.join(root, 'data/pc2switch/catalog.json'), JSON.stringify({ games: [{ id: A, name: 'Game | @A', appid: 10 }, { id: B, name: 'Game B', appid: 20 }] }));
  fs.writeFileSync(path.join(root, 'data/pc2switch/steam/10.json'), JSON.stringify({ achievements: [['Chef!', 'Cook'], ['Dishwasher', 'Wash 300 plates'], ['Hot Pot', ''], ['Twin', 'a'], ['Twin', 'b'], ['Last', 'z']].map(([displayName, description]) => ({ displayName, description })) }));
  git(['add', '-A']); git(['commit', '-q', '-m', '1']);

  let uploads = [], n = 0, steamCalls = 0;
  const key = i => String(i).padStart(16, '0');
  const send = (player, names, o) => { n++; const gz = zlib.gzipSync(JSON.stringify({ format: 'trophynx-names', version: 1, title_id: A, key: key(player), names, ...o }));
    uploads.push({ key: `inbox/x/${key(n)}.json.gz`, size: gz.length, uploaded: new Date(Date.UTC(2026, 11, 25, 0, n)).toISOString(), gz }); };
  const fetchFn = async (url, o) => {
    const u = new URL(url);
    if (u.host === 'api.steampowered.com') { steamCalls++; ok(!o.headers.authorization, 'Steam never gets the collector\'s token'); return { ok: true, json: async () => ({ response: { achievements: [{ internal_name: 'x', localized_name: 'From Steam', localized_desc: 'd' }] } }) }; }
    if (u.pathname === '/list') return { ok: true, json: async () => ({ objects: uploads.map(({ gz, ...x }) => x), cursor: null }) };
    return { ok: true, arrayBuffer: async () => uploads.find(x => x.key === u.searchParams.get('key')).gz };
  };
  const pulls = [];
  let writes = 0;
  const gh = (args, input) => {
    const p = args[1].replace('repos/o/r/', ''), d = input ? JSON.parse(input) : null, js = x => Buffer.from(JSON.stringify(x));
    if (!d) { const h = /head=o:([^&]+)/.exec(p)[1]; return js(pulls.filter(x => x.head.ref === h)); }
    writes++;
    if (p === 'pulls') { const x = { number: 10 + pulls.length, state: 'open', merged_at: null, title: d.title, body: d.body, head: { ref: d.head }, base: { sha: git(['rev-parse', 'HEAD']).toString().trim() } }; pulls.push(x); return js(x); }
    const x = pulls.find(y => y.number === Number(p.split('/')[1]));
    Object.assign(x, d);
    return js(x);
  };
  const go = () => { writes = 0; return N.run({ base: 'https://c', token: 'tok', root, repo: 'o/r', gh, git, fetchFn, log: () => {} }); };
  const file = t => JSON.parse(execFileSync('git', ['show', `names/${t}:data/scout_names/${t}.json`], { cwd: origin }).toString());

  await go();
  ok(!writes, 'nothing sent: nothing done');
  send(1, { achievement_0: 'CHEF', achievement_1: 'Dishwasher', achievement_2: 'Hot Pot', achievement_4: 'Twin', achievement_5: 'Buy at http://bad.example', achievement_10: 'Last' });
  send(1, { achievement_0: 'CHEF', achievement_1: 'Dishwasher', achievement_2: 'Hot Pot', achievement_4: 'Twin', achievement_5: 'Buy at http://bad.example', achievement_10: 'Last' });
  await go();
  ok(!writes, 'one player, even twice, is not enough');
  send(2, { achievement_0: 'Chef!', achievement_1: 'Hot Pot', achievement_4: 'Twin', achievement_5: 'Buy at http://bad.example', achievement_10: 'Last', 'x|y': 'Chef!' });
  await go();
  ok(writes === 1 && pulls.length === 1 && pulls[0].head.ref === 'names/' + A, 'two players agree: a pull request');
  const f = file(A);
  ok(JSON.stringify(f.names) === '{"achievement_0":{"name":"Chef!","desc":"Cook"},"achievement_10":{"name":"Last","desc":"z"}}', 'only the names both gave, with Steam\'s text');
  ok(!/bad\.example|Twin/.test(pulls[0].body) && pulls[0].body.includes('Game \\| \\@A') && /2 more have different answers/.test(pulls[0].body), 'no text of a player in it; disputed ones are counted');
  await go();
  ok(!writes, 'nothing new: left alone');
  send(2, { achievement_0: 'Chef!', achievement_1: 'Dishwasher', achievement_2: 'Hot Pot', achievement_10: 'Last' });
  await go();
  ok(writes === 1 && pulls.length === 1 && Object.keys(file(A).names).length === 4, 'a player corrects a name: the same pull request grows');
  pulls[0].state = 'closed';
  await go();
  ok(!writes, 'refused: not proposed again');
  pulls[0].merged_at = 'x';
  git(['fetch', '-q', 'origin']); git(['merge', '-q', 'origin/names/' + A]);
  uploads = uploads.slice(0, 0);
  send(3, { achievement_0: 'Last', achievement_3: 'Chef!' }); send(4, { achievement_0: 'Last', achievement_3: 'Chef!' });
  await go();
  ok(!writes, 'merged names are not changed by later answers, nor given twice');
  send(5, { a: 'From Steam' }, { title_id: B }); send(6, { a: 'from steam' }, { title_id: B }); send(7, { a: 'x' }, { title_id: '0100CCCC00000000' });
  await go();
  ok(steamCalls === 1 && file(B).names.a.name === 'From Steam', 'a list that isn\'t in the repository comes from Steam');
  ok(N.parse(Buffer.from('x')) === null && N.parse(zlib.gzipSync('{"format":"trophynx-names","title_id":"../x"}')) === null, 'anything else is ignored');
  ok(sanitize({ format: 'trophynx-names' }) === null, 'and the save drafts leave names out');
  fs.rmSync(root, { recursive: true }); fs.rmSync(origin, { recursive: true });
  console.log(fails ? fails + ' FAILED' : 'ALL PASSED');
  process.exit(fails ? 1 : 0);
})();
