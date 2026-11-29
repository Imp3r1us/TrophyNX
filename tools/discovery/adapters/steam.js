// Steam adapter: achievement lists already fetched by tools/pc2switch/catalog.js (data/pc2switch/steam/<appid>.json), or a
// raw Steam schema ({game:{availableGameStats:{achievements}}}). Offline: no network, no credentials. Steam gives names,
// descriptions and the hidden flag, NOT how the game decides to unlock them: every record starts as metadata-only.
'use strict';
const path = require('path');
const IR = require('../ir.js');

// list: {appid, name, achievements:[{name,displayName,description,hidden,icon?}]} or the raw schema (then appid is required).
function fromSteamList(list, { appid, catalog, ref }) {
  let name = list && list.name, achs = list && list.achievements;
  if (list && list.game && list.game.availableGameStats) { name = list.game.gameName; achs = list.game.availableGameStats.achievements; }
  if (!Array.isArray(achs)) throw new Error('not a Steam achievement list');
  appid = appid || list.appid;
  if (!appid) throw new Error('Steam list without an app id');
  const rows = [];
  for (const a of achs) {
    if (!a || !a.name) continue;   // malformed entry: skipped, the rest of the list is kept
    rows.push({ id: a.name, title: a.displayName || a.name, description: a.description || '', hidden: a.hidden, icon: a.icon ? 'steam:' + a.icon : null,
      localized: { en: { title: a.displayName || '', description: a.description || '' } }, source: { adapter: 'steam', ref } });
  }
  // Switch candidates: every catalogue game matched to this app. Several = ambiguous (editions, bundles): none is assigned.
  const cands = ((catalog && catalog.games) || []).filter(g => +g.appid === +appid)
    .map(g => ({ id: g.id, how: g.how, confidence: g.how === 'exact' ? 0.9 : g.how === 'normalized' ? 0.8 : g.how === 'main-title' ? 0.6 : 0.3,
      rationale: 'catalogue title match (' + g.how + '): Switch "' + g.name + '" = Steam "' + g.steam + '"' }));
  return IR.normGame({ platform: 'steam', game_id: String(appid), name: name || '', adapter: 'steam', source: { adapter: 'steam', ref },
    switch: { candidates: cands }, achievements: rows });
}

function fromFile(file, opts) {
  const warn = opts.warn || (() => {});
  const list = IR.readJson(file, null, warn);
  if (!list) return null;
  const id = path.basename(file).replace(/\.json$/i, '');
  try { return fromSteamList(list, { appid: /^\d+$/.test(id) ? +id : undefined, catalog: opts.catalog, ref: 'data/pc2switch/steam/' + path.basename(file) }); }
  catch (e) { warn(file + ': ' + e.message); return null; }
}
module.exports = { fromSteamList, fromFile };
