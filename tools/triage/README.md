# Save triage: from a pile of saves to draft lists

For turning a big archive of saves (for example [Viren070/NX_Saves](https://github.com/Viren070/NX_Saves), ~850 zips) into
achievement lists. Nothing here is installed into `romfs/games`: it finds what is readable and drafts candidates for a person to check.

```
index.md ──fetch_archive.py──> cache/<TITLEID>/x0/...  ──classify.js──> report.md (readable / encrypted / binary, per game)
                                      │
steam_list.js <appid> > list.txt ─────┴──autodraft.js──> draft.json (candidate rules, each with its score and sample value)
```

1. `python tools/triage/fetch_archive.py index.md ./cache --per-title 1 --cap 25` downloads the zips (8 at a time), skips games that
   already have a list, unpacks safely, deletes the zips. About 500 titles take a few minutes. Keep the cache out of git.
2. `node tools/triage/classify.js ./cache --out report.md` runs the Save Lab's `identify()` on every file. *readable* = a tree
   reader exists (json, gvas, nrbf, xml, gamemaker, lua ...), *encrypted* = repeated 16-byte blocks (ECB) or flat bytes (a game
   key is needed), *binary* = only fixed offsets: those games need before / after saves.
3. For a readable game: `node tools/triage/steam_list.js <appid> > list.txt`, then
   `node tools/triage/autodraft.js ./cache/<TITLEID>/x0 --steam list.txt --title-id <TITLEID> --name "Game" --out draft.json`.

`autodraft.js` matches the words of each Steam achievement (id and title) against the words of the save's own keys, flags and list
entries, and picks the best path. It is a *suggestion*: on Enter the Gungeon about two thirds of its picks were right and the rest
needed a human (a counter that only looked similar, a flag for another achievement). A counter is only matched to an achievement
whose description names a number. Always check a candidate on a second save, and use the Save Lab to confirm. What no script can
know: how a game counts something (is "50 times" a total or per character?), units (seconds or minutes), and hidden achievements.
Start from the games where the report says *readable*, then use the draft as a head start, not as the answer.

## No achievement list anywhere: `auto_candidates.js`

Some games have no achievement list to match against on any platform (Deltarune on Steam, for example). For those, the only
automatic starting point is the save itself: `node tools/triage/auto_candidates.js snap1 snap2 [snap3...] --title-id <ID> --name
"Game" --out drafts/structural/<ID>.json`, giving 2 or more snapshots of the SAME save, oldest first (each one a single save
file, or a directory of one snapshot's files for a game that splits its save across several). It calls the Save Lab's own
"auto-generate achievements" code (`engine.js`'s `diffByml` / `autoAchievements`, the same thing the in-browser tool runs on
loaded captures) on save files instead: a flag that goes from unset to set becomes a milestone, a counter that only rises
becomes a few "reach N" milestones.

There is no real name or target here, only guesses built from the save's own field names and whatever this save happened to
reach (every achievement is marked `"_draft": "guess"`) — more of a starting point than `autodraft.js`'s already-named
candidates. Tried on 3 real Undertale saves at different points (Undertale has no achievements on Steam at all): it correctly
picked out 5 new story flags (meeting Sans, meeting Papyrus, Toriel's true kill flag...) as milestones and proposed "reach N"
targets for Kills, Love and Room, all from nothing but 3 plain save files. The more snapshots, and the more spread out their
progress, the cleaner the result; a directory snapshot should hold only that save's own files — a stray unrelated file sitting
next to them gets read too and adds noise.
