// node tools/test/test_batch.js — tools/batch.js against stub tools in a temporary repository (offline, fast).
const fs = require('fs'), os = require('os'), path = require('path'), { spawnSync } = require('child_process');
const B = require('../batch.js');
let fails = 0;
delete process.env.SHARE_URL; delete process.env.SHARE_TOKEN;   // the plan depends on them (inbox step)
const ok = (c, m) => { if (!c) { fails++; console.log('FAIL', m); } else console.log('ok  ', m); };

// ---- the plan (no process started)
const names = (o) => B.plan(o, 'DB').map(s => s.name).join(',');
ok(names({}) === 'tests,catalog,memory,draft,bulk,savelab', 'default plan: whole pipeline in order, no harvest');
ok(names({ harvest: true }) === 'tests,catalog,memory,harvest,draft,bulk,savelab', 'harvest sits between memory and draft');
ok(names({ 'skip-tests': true, 'skip-memory': true }) === 'catalog,draft,bulk,savelab', 'skips');
const cmd = (o, n) => B.plan(o, 'DB').find(s => s.name === n).run[0].args.slice(1).join(' ');
ok(cmd({}, 'catalog') === '--max-schemas 3000', 'catalog default');
ok(cmd({ 'max-schemas': '50', cache: 'c' }, 'catalog') === '--max-schemas 50 --cache c', '--max-schemas / --cache go to catalog.js');
ok(cmd({}, 'bulk') === '--engines', 'bulk: --engines by default, no --install');
ok(cmd({ install: true }, 'bulk') === '--engines --install', '--install goes to bulk.js as --install (not --engines)');
ok(cmd({ 'no-engines': true, 'min-sure': '2', 'with-maybe': true }, 'bulk') === '--min-sure 2 --with-maybe', 'bulk options');
ok(cmd({ harvest: true, 'harvest-top': '7', 'harvest-minutes': '5' }, 'harvest') === '--top 7 --max-minutes 5', 'harvest options');
ok(B.plan({ harvest: true }, 'DB').find(s => s.name === 'harvest').required === false, 'harvest is optional');
ok(B.plan({}, 'DB').every(s => s.required), 'every other step is required');
let threw = 0;
for (const a of [['--nope'], ['x'], ['--max-schemas'], ['--max-schemas', 'abc']]) { try { B.parseArgs(a); } catch (e) { threw++; } }
ok(threw === 4, 'bad options are refused');
const env = { STEAM_API_KEY: 's', GITHUB_TOKEN: 'g', SEARCH_TOKEN: 't' };
const keep = { ...process.env }; Object.assign(process.env, env);
ok(B.envFor('harvest').GITHUB_TOKEN === 'g' && B.envFor('harvest').STEAM_API_KEY === 's', 'harvest gets its tokens');
ok(!B.envFor('bulk').GITHUB_TOKEN && !B.envFor('draft').STEAM_API_KEY && B.envFor('catalog').STEAM_API_KEY === 's', 'tokens are not handed to the other steps');
for (const k of Object.keys(env)) { if (keep[k] === undefined) delete process.env[k]; else process.env[k] = keep[k]; }

// ---- shared scans (inbox.js): only with the collector's address and token, optional, the token goes nowhere else
const shareKeep = { SHARE_URL: process.env.SHARE_URL, SHARE_TOKEN: process.env.SHARE_TOKEN };
process.env.SHARE_URL = 'https://collector.example'; process.env.SHARE_TOKEN = 'k';
ok(names({}) === 'tests,catalog,memory,inbox,draft,bulk,savelab', 'inbox runs before draft when configured');
ok(B.plan({}, 'DB').find(s => s.name === 'inbox').required === false, 'inbox is optional');
ok(names({ 'skip-inbox': true }) === 'tests,catalog,memory,draft,bulk,savelab', '--skip-inbox');
ok(B.envFor('inbox').SHARE_TOKEN === 'k' && !B.envFor('draft').SHARE_TOKEN && !B.envFor('tests').SHARE_TOKEN && !B.envFor('harvest').SHARE_TOKEN, 'share token only for inbox');
delete process.env.SHARE_TOKEN;
ok(!names({}).includes('inbox'), 'no inbox without a token');
for (const [k, v] of Object.entries(shareKeep)) { if (v === undefined) delete process.env[k]; else process.env[k] = v; }

// ---- discovery step (only when asked for)
ok(names({ discover: true }) === 'tests,catalog,memory,discover,draft,bulk,savelab', 'discover sits before draft and is off by default');
ok(names({ harvest: true, 'scan-dir': ['a'] }) === 'tests,catalog,memory,harvest,discover,draft,bulk,savelab', 'discover after harvest');
const dargs = o => B.plan(B.parseArgs(o), 'DB').find(s => s.name === 'discover').run[0].args.slice(1);
ok(dargs(['--discover', '--discover-max', '5', '--refresh-discovery']).join(' ') === '--steam --max 5 --refresh', '--discover options reach discover.js');
ok(JSON.stringify(dargs(['--scan-dir', 'a b', '--scan-dir', 'c', '--xdbf', 'f=1', '--xex', 'g.xex'])) === JSON.stringify(['--xdbf', 'f=1', '--xex', 'g.xex', '--scan-dir', 'a b', '--scan-dir', 'c']), 'repeatable options keep their values (spaces too)');
ok(dargs(['--game', 'g', '--achievement', 'A', '--unlocked-at', '2', '--run', 'x;y', '--run', 'z', '--control', '1', '--endian', 'big']).join(' ') === '--run x;y --run z --control 1 --game g --achievement A --unlocked-at 2 --endian big', 'snapshot options reach discover.js');
ok(B.plan(B.parseArgs(['--discover']), 'DB').find(s => s.name === 'discover').required === true, 'a requested discovery step is required');
ok(!B.envFor('discover').GITHUB_TOKEN && !B.envFor('discover').STEAM_API_KEY, 'discovery gets no tokens');

// ---- real runs against stub tools. Every stub records its arguments and exits with 3 when STUB_FAIL names it.
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'batch-test-'));
const stub = "const fs=require('fs'),path=require('path');" +
  "fs.appendFileSync(process.env.STUB_LOG,JSON.stringify({name:path.basename(process.argv[1]),a:process.argv.slice(2),cwd:process.cwd(),tok:process.env.GITHUB_TOKEN||'',steam:process.env.STEAM_API_KEY||''})+'\\n');" +
  "if(process.env.STUB_FAIL===path.basename(process.argv[1]))process.exit(3);";
function fresh() {
  const root = path.join(tmp, 'r' + Math.random().toString(36).slice(2));
  const files = ['pc2switch/test/test_pc2switch.js', 'pc2switch/test/test_inbox.js', 'cheats2memory/test/test_import.js', 'savelab/test/test_engine.js', 'savelab/test/test_formats.js', 'discovery/test/test_discovery.js', 'test/test_batch.js', 'gamescan/test/test_gamescan.js',
    'discovery/discover.js', 'pc2switch/catalog.js', 'pc2switch/harvest.js', 'pc2switch/draft.js', 'pc2switch/bulk.js', 'cheats2memory/import.js', 'savelab/build.py'];
  for (const f of files) { const p = path.join(root, 'tools', f); fs.mkdirSync(path.dirname(p), { recursive: true }); fs.writeFileSync(p, stub); }
  fs.mkdirSync(path.join(root, 'drafts', 'memory'), { recursive: true });
  fs.writeFileSync(path.join(root, 'drafts', 'memory', 'old.json'), '{}');
  fs.mkdirSync(path.join(root, 'romfs', 'games'), { recursive: true });
  fs.writeFileSync(path.join(root, 'romfs', 'games', 'HAND.json'), 'hand-made');
  fs.mkdirSync(path.join(root, 'db', 'cheats'), { recursive: true });
  return { root, db: path.join(root, 'db'), log: path.join(root, 'calls.log') };
}
function run(r, args, extra = {}) {
  const res = spawnSync(process.execPath, [path.join(__dirname, '..', 'batch.js'), ...args, '--cheats-db', r.db], {
    env: { ...process.env, BATCH_ROOT: r.root, STUB_LOG: r.log, PYTHON: process.execPath, GITHUB_TOKEN: 'tok', STEAM_API_KEY: 'key', ...extra }, encoding: 'utf8' });
  const calls = fs.existsSync(r.log) ? fs.readFileSync(r.log, 'utf8').trim().split('\n').filter(Boolean).map(l => JSON.parse(l)) : [];
  return { ...res, calls, out: (res.stdout || '') + (res.stderr || '') };
}
const ns = x => x.calls.map(c => c.name).join(',');
const call = (x, n) => x.calls.find(c => c.name === n);

let r = fresh(), x = run(r, []);
ok(x.status === 0, 'default run succeeds: ' + x.status);
ok(ns(x) === 'test_pc2switch.js,test_inbox.js,test_import.js,test_engine.js,test_formats.js,test_discovery.js,test_batch.js,test_gamescan.js,catalog.js,import.js,draft.js,bulk.js,build.py', 'default run: tests, catalog, memory, draft, bulk, Save Lab, in order: ' + ns(x));
ok(x.out.includes('batch summary') && !x.out.includes('FAILED'), 'summary printed');
ok(fs.realpathSync(x.calls[0].cwd) === fs.realpathSync(r.root), 'tools run from the repository root');
ok(!fs.existsSync(path.join(r.root, 'drafts', 'memory', 'old.json')), 'drafts/memory is regenerated');
ok(fs.readFileSync(path.join(r.root, 'romfs', 'games', 'HAND.json'), 'utf8') === 'hand-made', 'hand-made definitions untouched');
ok(call(x, 'bulk.js').a.join(' ') === '--engines', 'default bulk args: ' + call(x, "bulk.js").a);
ok(call(x, 'catalog.js').steam === 'key' && !call(x, 'bulk.js').steam && !call(x, 'bulk.js').tok, 'secrets reach only the steps that use them');

r = fresh(); x = run(r, ['--skip-tests', '--install', '--max-schemas', '5', '--harvest', '--harvest-top', '9']);
const h = call(x, 'harvest.js');
ok(x.status === 0 && h && h.a.join(' ') === '--top 9 --max-minutes 50' && h.tok === 'tok' && h.steam === 'key', 'harvest runs with its token and options');
ok(call(x, 'bulk.js').a.join(' ') === '--engines --install', '--install reaches bulk.js');
ok(call(x, 'catalog.js').a.join(' ') === '--max-schemas 5', '--max-schemas reaches catalog.js');
ok(ns(x) === 'catalog.js,import.js,harvest.js,draft.js,bulk.js,build.py', 'order with harvest: ' + ns(x));

r = fresh(); x = run(r, ['--skip-tests', '--harvest'], { STUB_FAIL: 'harvest.js' });
ok(x.status === 0 && call(x, 'bulk.js') && call(x, 'build.py') && /optional step "harvest" failed/.test(x.out), 'harvest failure is reported and the batch goes on');

for (const fail of ['catalog.js', 'import.js', 'draft.js', 'bulk.js', 'build.py', 'test_formats.js']) {
  r = fresh(); x = run(r, ['--harvest'], { STUB_FAIL: fail });
  ok(x.status === 1 && x.calls[x.calls.length - 1].name === fail && /step ".*" failed/.test(x.out), fail + ' failing stops the batch with exit code 1');
}
r = fresh(); fs.rmSync(path.join(r.db, 'cheats'), { recursive: true });
x = run(r, ['--skip-tests']);
ok(x.status === 1 && fs.existsSync(path.join(r.root, 'drafts', 'memory', 'old.json')), 'no cheats: failure, and drafts/memory is kept');
r = fresh(); run(r, []); fs.writeFileSync(r.log, ''); x = run(r, []);
ok(x.status === 0 && fs.readFileSync(path.join(r.root, 'romfs', 'games', 'HAND.json'), 'utf8') === 'hand-made', 'second run: succeeds, nothing hand-made touched');
r = fresh(); x = run(r, ['--dry-run']);
ok(x.status === 0 && x.calls.length === 0 && /bulk\.js --engines/.test(x.out), '--dry-run prints and runs nothing');
r = fresh(); x = run(r, ['--skip-tests', '--discover', '--scan-dir', path.join(r.root, 'a folder')]);
ok(x.status === 0 && call(x, 'discover.js') && call(x, 'discover.js').a.join('|') === '--steam|--scan-dir|' + path.join(r.root, 'a folder') && ns(x).indexOf('discover.js') < ns(x).indexOf('draft.js'), 'discover runs before draft with its arguments');
r = fresh(); x = run(r, ['--skip-tests', '--discover'], { STUB_FAIL: 'discover.js' });
ok(x.status === 1 && !call(x, 'draft.js'), 'a failing discovery step stops the batch');
r = fresh(); x = run(r, ['--skip-tests']);
ok(!call(x, 'discover.js'), 'no discovery without a discovery option (backward compatible)');
r = fresh(); x = run(r, ['--bogus']);
ok(x.status === 2, 'unknown option: exit code 2');

// ---- the workflow calls the same orchestrator and keeps its other features
const wf = fs.readFileSync(path.join(__dirname, '..', '..', '.github', 'workflows', 'pc2switch.yml'), 'utf8');
ok(wf.includes('node tools/batch.js'), 'workflow runs tools/batch.js');
ok(!/tools\/(pc2switch\/(catalog|draft|bulk|harvest)|cheats2memory\/import)\.js/.test(wf.replace(/^\s*#.*$/gm, '')), 'workflow no longer repeats the pipeline steps');
for (const k of ['workflow_dispatch', 'schedule', 'branches: [main]', 'actions/cache/restore', 'actions/cache/save', 'if: always()', 'gh pr create', 'concurrency', 'SEARCH_TOKEN', 'STEAM_API_KEY', 'timeout-minutes', 'max_schemas', 'harvest_top', 'install'])
  ok(wf.includes(k), 'workflow keeps: ' + k);

fs.rmSync(tmp, { recursive: true, force: true });
console.log(fails ? fails + ' FAILED' : 'ALL PASSED');
process.exit(fails ? 1 : 0);
