#!/usr/bin/env node
// Writes a Steam achievement list as "internal_name | title | description" lines (public endpoint, no key).
//   node tools/triage/steam_list.js <appid> > list.txt        (then: autodraft.js <saves> --steam list.txt)
const appid = process.argv[2];
if (!appid) { console.error('usage: steam_list.js <appid>'); process.exit(2); }
fetch('https://api.steampowered.com/IPlayerService/GetGameAchievements/v1/?appid=' + appid + '&language=english').then(r => r.json()).then(j => {
  const a = (j.response || {}).achievements || [];
  if (!a.length) { console.error('no achievements listed for app ' + appid); process.exit(1); }
  console.log(a.map(x => [x.internal_name, x.localized_name, x.localized_desc || ''].join(' | ')).join('\n'));
});
