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

## A console other than Switch: `fetch_apollo.py`

Many of these games are also on PC, PlayStation or Xbox, often with the same engine and the same save file. A save from
another console can still verify or help build a Switch list, or fill in for a Switch save nobody has shared yet.

`node tools/triage/fetch_apollo.py ./ps4cache --platform PS4 --per-title 2` downloads from the
[Apollo Save Tool's public online database](https://github.com/bucanero/apollo-saves) (PS1, PS2, PS3, PS4, PSP, PSV, DC; one
GitHub API call lists the whole repository, no token needed), into the same `<id>/x<n>/...` shape `classify.js` reads — point it
at the output the same way. Folders are named by the console's own title id (`CUSA01234` on PS4, a product code on the others),
not a Switch title id, and each folder's `saves.txt` (saved as `notes.json`) describes what the save file has done, not the
game's name — look inside the save itself, or the console's own game-id lists, to tell which Switch game a hit belongs to. A
first PS4 pass found most titles encrypted by the game itself on top of the console's own encryption (`strong`/`ecb`, same
meaning as in `classify.js`'s report); the readable minority is still worth checking, and overlapped with at least one game
TrophyNX already reads (Five Nights at Freddy's, by its file names).

This does not read a console's own save encryption: Apollo's database already stores the save decrypted (that is the tool's own
purpose, so the save can be moved to a signed-in console). No PlayStation key, account, or jailbroken console is used or needed
here — only the files that public database already serves.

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
