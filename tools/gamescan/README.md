# Game scan: what a Unity game's own code says about its achievements

Many Switch ports lost their achievements but kept the code around them. This PC tool reads a **Unity (il2cpp)** game's
own files and writes, in a few seconds:

- a **report**: the class it saves, whether its unlock functions were emptied, the achievement tests still in the code and
  what each one looks at;
- the **progress the game never records**: a port can keep its achievement record in the save and drop the calls that filled it.
  A rule on such an entry would stay locked for ever;
- the **game's own achievement table**, when its data files hold it as text: what each achievement asks for, in the game's ids,
  and with a save, where the save has those ids;
- a **draft list**, when something in the game fits Steam's achievements;
- with a save, what each achievement of the draft, and of the app's own list for that game, gives on it.

It saves time on the search. **It does not replace checking**: nothing it writes was tried in the game.

```sh
node tools/gamescan/scan.js <game folder> [--save <file or folder>] [--steam <list>] [--out <folder>] [--title-id <ID>] [--name <name>]
```

The folder holds the game's `main` (exefs) and `global-metadata.dat` (romfs, `Data/Managed/Metadata`), at any depth. Give the
whole romfs to have the achievement table searched too. Use your own dump. The Steam list is found by itself when the game is in `data/pc2switch/`; else make one with
`python scout/tools/fetch_steam.py <appid>`. The tool never goes online.

Reports go to `gamescan-out/` (git-ignored). **Never commit them, the game's files or a save.** Once checked, a list goes to
`romfs/games/` like any other ([custom-achievements.md](../../docs/custom-achievements.md)).

## The levels

| Level | Means |
|---|---|
| sure | the given save holds it: under its Steam name, or in a field whose name matches |
| to check | the code points to something: a test that names what it reads, an id, the game's own record |
| not recorded | the game's record has a place for it, but no direct call in the code ever fills it. Use what the game asks (last columns) to find it elsewhere in the save. The draft marks it with `_warning` |
| not found | nothing |

Without `--save` nothing is ever "sure".

## How often it is right

Measured on 2026-12-22 on ten dumps, without a save unless noted:

| Game | Result |
|---|---|
| We Love Katamari REROLL+ | Right save class. Finds the test function and tells its 35 achievements apart. 26 of the 27 "clear these stages" ones match the list made by hand. For the 27th the game itself has two tests that disagree, and the report shows both. For totals ("100 things") it shows the target, not how things are counted. No draft rule: the save is a binary format of its own (the given save confirmed that) |
| DAVE THE DIVER | Right save class. Of 56 achievements, 51 drafted from the game's own record, 48 with the rule of the real list (the other 3 use a different one there) |
| SIGNALIS | Right save class, emptied unlock function and 13 ids found. No link with Steam's names (`ACH_1`...): no draft |
| COCOON, Nine Sols, Ultimate Chicken Horse | Report only: classes and functions to look at, no draft. Save class not checked |
| THEATRHYTHM FINAL BAR LINE | Report only (not on Steam, no list given) |
| 3 others | Refused: Unity metadata v39 (Unity 6) or older than v24.2 |

So: a real head start on 3 games of 10. The rules for DAVE THE DIVER and for reading Katamari's tests were written with these
games in hand, so expect less on a new one. Matching achievements with field names alone was tried and dropped (on
DAVE THE DIVER, none of its 10 rules was the real one).

### Progress never recorded (2026-12-29)

Built on DAVE THE DIVER, where players reported achievements that never unlock. On its 56 achievements the scan marks 27 as not
recorded. 24 of them are the ones found by hand; the 3 others (jungle DLC missions) are recorded by a second path the scan does not
see. **So "not recorded" is a lead, not a proof.** With a player's save, it also shows the finished mission behind one of them and
adds up the counters of an item group. COCOON, SIGNALIS, Nine Sols, Ultimate Chicken Horse and THEATRHYTHM have no record of this
kind: nothing is claimed for them. No second game with the problem was at hand, and the table search was only tried on this one.

What it can't see: calls through interfaces, events or tables of functions, keys that are not constant texts or enum members,
tables in Unity's binary form (the report names the file), LZMA bundles.

## How it works

| File | What |
|---|---|
| `nso.js` | `main` in memory, pointers in place |
| `il2cpp.js` | classes, fields with their offsets, methods with their address, texts (metadata v24.2 to v31) |
| `replay.js` | walks one method with a known achievement number, following both sides of every unknown test, and notes calls, fields and comparisons. It runs nothing |
| `analyze.js` | save classes, serializers, unlock functions, tests, ids |
| `records.js` | who writes the game's achievement record, under which keys, and the declared keys nobody writes |
| `assets.js` | Unity bundles, the achievement table in them, where a save has what it asks |
| `scan.js` | the command, the draft (with `tools/pc2switch` and the Save Lab engine), the report |

Tests: `node tools/gamescan/test/test_gamescan.js` (hand-made data; `GAMESCAN_CORPUS=<folder of <TITLEID> dumps>` adds a
real game).
