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
