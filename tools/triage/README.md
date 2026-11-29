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
