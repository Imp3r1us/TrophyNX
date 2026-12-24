# Making your own achievement list

This guide shows how to add achievements for a game TrophyNX doesn't support yet, or change the ones it has.
You don't need to compile anything: an achievement list is a JSON text file on the SD card.

- [1. How it works in 30 seconds](#1-how-it-works-in-30-seconds)
- [2. Use a ready-made draft from GitHub](#2-use-a-ready-made-draft-from-github)
- [3. Find your game's title ID and save files](#3-find-your-games-title-id-and-save-files)
- [4. Easiest list: play time and launches (works for every game)](#4-easiest-list-play-time-and-launches-works-for-every-game)
- [5. Save-based achievements](#5-save-based-achievements)
- [6. Test it](#6-test-it)
- [7. Troubleshooting](#7-troubleshooting)
- [8. Share it](#8-share-it)
- [9. Support status: mark a list as tested](#9-support-status-mark-a-list-as-tested)

## 1. How it works in 30 seconds

- TrophyNX loads its built-in lists, then every `.json` file in `sdmc:/switch/TrophyNX/games/`.
- One file = one game. The game is chosen by the `"title_id"` **inside** the file (naming the file
  `<TITLEID>.json` just keeps things tidy).
- If your file has the same title ID as a built-in list, **your file replaces it completely**
  (it doesn't merge). Delete your file to get the built-in list back.
- Each achievement has a **rule**: either play statistics (hours, launches; work for any game) or a value read
  from the game's save (needs a save *reader* that understands that game's format).
- TrophyNX only ever **reads** saves. Your progress is never at risk.

## 2. Use a ready-made draft from GitHub

Two places to look:

- [`drafts/community/`](../drafts/community): lists shared by players (see section 8), with the game version they were
  made on and whether they were tested on a console.
- [`drafts/`](../drafts): lists generated automatically from Steam achievements (see
  [`drafts/README.md`](../drafts/README.md) for the full table of games and verdicts).
- [`drafts/memory/`](../drafts/memory/README.md): live money / level achievements made from cheat codes for about
  300 games (section 5b). **Not checked on a console**: test before you trust them.

1. Open the game's `drafts/<TITLEID>.json` on GitHub, press **Raw**, save the file.
2. Copy it to `sdmc:/switch/TrophyNX/games/` (create the `games` folder if it isn't there).
3. Close the game completely (HOME → X → Close), open TrophyNX (**Settings > Rescan** if it was already open).

The matching `drafts/<TITLEID>.md` says how sure each rule is: **sure** rules were checked on a real save,
**maybe** rules point at the right place but nobody has unlocked them yet to confirm. Fields starting with `_`
(`_draft`, `_api`, `_generated`…) are notes for humans and are ignored by the app.

## 3. Find your game's title ID and save files

Run **Settings > Compatibility scan**. It writes `sdmc:/switch/TrophyNX/scan_report.txt`, one
block per game:

```
010026300BA4A000  Slay the Spire  ->  draftable (json)
    preferences/STSAchievements  1532 bytes  json
    preferences/STSPlayer  2210 bytes  json
```

- The 16-character code is the **title ID**.
- The indented lines are the **save files**, with their path inside the save. That path is exactly what goes in
  `"save_files"`.
- The verdict tells you what is possible today:

| Verdict | Meaning | What you can do |
|---|---|---|
| `supported` | a list with a save reader already exists | tweak it (section 5) |
| `draftable` | the save is JSON, BYML, Unreal (GVAS) or .NET (NRBF): TrophyNX can read it | save-based achievements (section 5) |
| `text` | XML, INI or another text format with no reader yet | play time only (section 4) for now |
| `binary` | a custom binary format | possible with fixed offsets (`binary_le`), but it takes detective work in the Save Lab |
| `encrypted` / `compressed` | not readable as-is | play time only (section 4) for now |
| `no-save` | no save data for this user | — |

You can also look at the files yourself: back up the save with [JKSV](https://github.com/J-D-K/JKSV)
(it lands in `sdmc:/JKSV/<game>/<backup name>/`) and copy that folder to your PC or phone (SD reader, ftpd, or
JKSV's WebDAV/Drive upload). The inside of a JKSV backup folder is the save root, so
`sdmc:/JKSV/Slay the Spire/backup1/preferences/STSAchievements` is `preferences/STSAchievements`.

## 4. Easiest list: play time and launches (works for every game)

No save reading needed, so this works even for games with encrypted or unknown saves. Save as
`sdmc:/switch/TrophyNX/games/<TITLEID>.json`:

```json
{
  "title_id": "0100535012974000",
  "name": "Hades",
  "achievements": [
    { "id": "first_escape_try", "name": "Down Below", "desc": "Launch Hades 10 times", "points": 10,
      "rule": { "type": "launches", "target": 10 } },
    { "id": "h10", "name": "Regular of the House", "desc": "Play for 10 hours", "points": 10,
      "rule": { "type": "playtime_hours", "target": 10 } },
    { "id": "h50", "name": "Many Escapes", "desc": "Play for 50 hours", "points": 25,
      "rule": { "type": "playtime_hours", "target": 50 } },
    { "id": "h100", "name": "Prince of the Underworld", "desc": "Play for 100 hours", "points": 50,
      "rule": { "type": "playtime_hours", "target": 100 } }
  ]
}
```

Replace the title ID with the one from your `scan_report.txt` (section 3), and the names with your own.

Fields of an achievement:

| Field | Required | Notes |
|---|---|---|
| `id` | yes | unique within the game, letters/digits/underscores. Unlocks are stored under it: **don't rename it later** or the achievement re-locks |
| `name` | yes | shown in the list and the popup |
| `desc` | no | description |
| `points` | no | ≤10 bronze, ≤25 silver, ≤50 gold, above that platinum (or force it with `"tier": "gold"`) |
| `hidden` | no | `true` hides the description until unlocked (endings, spoilers) |
| `rule` | yes | see below |

You can mix play-time rules and save rules in the same file.

## 5. Save-based achievements

Add a `reader` and `save_files` to the file, then rules that point at values in the save.

```json
{
  "title_id": "0100633007D48000",
  "name": "Hollow Knight",
  "reader": "json",
  "save_files": ["user1.dat", "user2.dat", "user3.dat", "user4.dat"],
  "achievements": [
    { "id": "hornet", "name": "Protector", "desc": "Defeat Hornet in Greenpath", "points": 10,
      "rule": { "type": "flag", "path": "playerData/hornet1Defeated" } },
    { "id": "grubs_23", "name": "Grubfriend", "desc": "Rescue 23 grubs", "points": 25,
      "rule": { "type": "flag", "path": "playerData/grubsCollected", "target": 23 } }
  ]
}
```

When several save files are listed (slots), **the best one counts**.

### Pick the reader

| Save looks like | `reader` |
|---|---|
| readable text starting with `{` or `[` | `json` |
| starts with the bytes `GVAS` (Unreal Engine 4 / 5 up to 5.3) | `gvas` |
| .NET BinaryFormatter (many Unity games; the Save Lab detects it). A `byte[]` inside that holds JSON text or Odin Serializer data (BALL x PIT) is read as a tree too | `nrbf` |
| starts with `SGB1` (Supergiant Games: Hades) | `sgb` |
| DELTARUNE `deltarune.sav` (JSON of the game's text files) | `deltarune` |
| Balatro `profile.jkr` / `meta.jkr` (a Lua table `return {["key"]=...}`, raw DEFLATE compressed) | `lua` |
| XML saves (Ittle Dew `global.ittlesave`, `save1.ittlesave`): attributes become fields, every child tag a list, so `<p k="Name" v="1"/>` is `Progress[0]/p[k=Name]/v` | `xml` |
| The Drifter `Save<n>.sav` (.NET streams, then a gzip block; list them with `"save_files": ["Save*.sav"]`) | `drifter` (tree: `Global/m_chapter`, `Global/m_deathCount`, …) |
| FEZ `SaveSlot<n>` (list them with `"save_files": ["SaveSlot*"]`) | `fez` (tree: `achievements[=Achievement_02]`, `cubes`, `anti_cubes`, `artifacts`, `level`) |
| Monster Hunter Rise `data00<n>Slot.bin`, one per hunter (list them with `"save_files": ["data00*Slot.bin"]`) | `mhrise` (tree: `awards[0]` … `awards[99]`, 1 for each Guild Card award earned) |
| RPG Maker MV / MZ `fileN.rpgsave` / `fileN.rmmzsave` (LZString base64 or zlib) | `rpgmaker` |
| GameMaker text save: INI (`[Section]` / `key="value"`, also base64), or one value per line | `gamemaker` |
| THEATRHYTHM FINAL BAR LINE `backup.inf` / `musicBackup.inf` (encrypted MessagePack) | `theatrhythm` + `"key_file": "theatrhythm.txt"` |
| Unity Easy Save 3 with encryption (random-looking file, size = 16 + a multiple of 16; Heavenly Bodies) | `es3` + `"key_file": "<game>.txt"` |
| Nintendo BYML (`YB` / `BY` at the start or at 0x10) | `byml` |
| anything else with values at fixed positions | `binary_le` (see [the reference](reference.md#readers)) |

**RPG Maker MV / MZ paths**: `switches/_data[12]` (switch 12 on), `variables/_data[5]` (variable 5),
`selfSwitches/_data/1,4,A` (map 1, event 4, self switch A), `party/_gold`, `party/_items/7` (how many of item 7),
`party/_weapons/2`, `actors/_data[1]/_level`, `system/_battleCount`, `system/_winCount`, `system/_saveCount`.
The engine's class markers are removed, so the paths follow the game's own field names.

**GameMaker paths**: an INI file reads as `Section/key` (`Progress/Level`); quoted numbers such as `"12.000000"` are
numbers. Other text files read line by line: `lines[0]`, `lines[1]`... Values saved with `ds_list_write` /
`ds_map_write` (long hex strings starting with `2F010000` / `91010000`) are decoded: `Progress/Flags/boss_dead`,
`lines[2][4]`.

If the save is JSON scrambled with a repeating key (SIGNALIS does this), the Save Lab recovers the key: add it as
`"xor_key": "..."`.

Encrypted saves whose password is a text of the game itself (THEATRHYTHM FINAL BAR LINE) never ship it: the
definition names a file with `"key_file"`, and the app reads the password from `sdmc:/switch/TrophyNX/keys/<that file>`
(one line). Without it the game shows "password file ... is missing" in its debug log and only the play-time
achievements count. In the Save Lab, paste the password in *Captures → Encrypted saves*; it stays in your browser.
Step by step for beginners: [Getting game files from your Switch](dumping-guide.md). In short, without a PC: dump the game's `global-metadata.dat` (romfs `Data/Managed/Metadata/`) with nxdumptool and
leave it where nxdumptool saves it (`sdmc:/nxdumptool/...`), or copy it to `sdmc:/switch/TrophyNX/keys/`: the app finds the password in it and
writes the key file itself. The Save Lab can do the same (*Find it in global-metadata.dat*). Details:
[tools/theatrhythm/README.md](../tools/theatrhythm/README.md).

**Easy Save 3 games** (`es3`, e.g. Heavenly Bodies) are encrypted with a password stored in the game's own
`resources.assets` (romfs `Data/`). Usually there is **nothing to do**: when the key file is missing, the app reads that
file straight from the installed game, finds the password and writes `sdmc:/switch/TrophyNX/keys/<key_file>` itself
(the game's X page says so). If the system refuses (the log says why), dump `resources.assets` with nxdumptool (or copy
it to `sdmc:/switch/TrophyNX/keys/`) and the app finds it there, or use the Save Lab: *Captures → Encrypted saves →
Unity “Easy Save 3” games*, give a capture and `resources.assets`, download the key file. Simplest for players: the
Save Lab's **🔑 Save password** tab (<https://imp3r1us.github.io/TrophyNX/#key>) does it for any game with a `key_file`
from the game file and one save; see [the beginner guide](dumping-guide.md#encrypted-saves-in-short-theatrhythm-heavenly-bodies). The app tries the installed
game first for THEATRHYTHM too (`global-metadata.dat`).

**AES-encrypted saves with a key in the game's code** (`decrypt`, e.g. Sifu, SHIN MEGAMI TENSEI V Vengeance): the whole
file is AES-ECB (a lot of repeated 16-byte blocks, no readable header). Add `"decrypt": "aes-ecb"`, `"decrypt_skip": <header
bytes dropped after decrypting>` and, when what follows is a bare Unreal property list with no `GVAS` magic (Sifu),
`"decrypt_headerless": true`, plus a `"key_file"` and the usual `reader` for the plain save (`gvas` for Unreal). The key is a
plain string of 16, 24 or 32 characters in the game's own code: when the key file is missing, the app reads the installed
game's ExeFS `main` (or an nxdumptool dump of it copied to `keys/`), tries those strings on the save and writes the key file
itself. The live module only reads saves with the key file the app made. Lists using `decrypt` need `"min_app": "0.30.0"`.
The keys are never shipped (they come from your copy of the game). Check with `host/test/test_aes_save.cpp`.

### Saves on the SD card (ports, recompilations)

Unofficial ports usually write their save to a folder of the SD card, not to the console's save data. Add
`"sd_save_dir": "sdmc:/switch/<port>"` to the definition and put the files relative to that folder in `save_files`.
Every reader works the same way. For the live module to follow the port (popups while you play), start it through
an NSP forwarder and use the forwarder's title ID (`05...`) as `title_id`; a port started from hbmenu or by title takeover
is not recognised. Many Xbox 360, PS Vita and PS3 ports need no list at all: TrophyNX reads the achievements they report,
see [ports.md](ports.md).

### Big-endian saves (Xbox 360 recompilations)

Xbox 360 games store numbers big-endian. For a `binary_le` list add `"endian": "big"` at the top level: every
offset value (and the `slots` check) is then read big-endian. Offsets, sizes and masks work as usual.

### Point at a value (paths)

The save is read as a tree; a path walks it with `/`:

| Path | Selects |
|---|---|
| `playerData/geo` | key `geo` inside `playerData` |
| `WorldInfo[3]/ScenarioNo` | 4th element of a list (counting from 0) |
| `ShineData[*]/IsGet` | `IsGet` of every element of the list |
| `GameState/QuestStatus[*]` | every value of an object (dictionaries, Lua tables) |
| `ShineData[UniqueId=205]/IsGet` | the element whose `UniqueId` is 205 |
| `Unlocks[Key=Ending_A]/Value` | a dictionary entry (Unity `Dictionary` / Unreal `Map` become `{Key, Value}` lists) |
| `HackDictionary[=Wanwan]` | 1 if the list contains `Wanwan` |
| `Items[Key.Name=Ticket]/Value` | the element whose `Key` → `Name` is `Ticket` (a field inside a field) |
| `m_Entries[@m_Keys=Level_3]/v` | the `m_Entries` element at the position where the list next to it, `m_Keys`, holds `Level_3` (saves that keep keys and values in two lists) |
| `List[key=stats]/value/seenendcards[*]` | going on past a text value reads it as a save of its own, when it is JSON text or base64 .NET data (Unity PlayerPrefs) |

### Rule types

| `type` | Unlocks when | Example |
|---|---|---|
| `flag` | the value is ≥ `target` (default 1). `true` counts as 1 | `{ "type": "flag", "path": "playerData/killedMantisLord" }` |
| `flag` + `equals` | the value equals a text, number or boolean | `{ "type": "flag", "path": "state", "equals": "Clear" }` |
| `count` | at least `target` of the matched values are true / non-zero / non-empty | `{ "type": "count", "path": "ShineData[*]/IsGet", "target": 100 }` |
| `sum` | the matched values add up to `target` | `{ "type": "sum", "paths": ["coins/a", "coins/b"], "target": 500 }` |
| `playtime_hours` / `launches` | play statistics | section 4 |
| `weekend_days` / `weekdays_covered` / `span_days` | different weekend days played, how many of the 7 weekdays played, days between the first and last play | `{ "type": "weekdays_covered", "target": 7 }` |
| `days_played` / `streak_days` / `comeback_days` | days played, most days in a row, longest break before coming back (system play log) | `{ "type": "streak_days", "target": 7 }` |
| `screenshots` / `videos` | captures of the game in the album | `{ "type": "screenshots", "target": 10 }` |
| `memory` | a value in the game's memory, while you play | section 5b |
| `any` / `all` | one / every rule of a list of save and memory rules (`"rules"`) | section 5b, "Combine save and memory rules" |

Inside a rule, `"show_progress": false` hides the "37 / 100" counter (shown by default when `target` is above 1),
and `"divisor": 4` divides the shown value (e.g. quarter hearts shown as hearts).

**Differences: `"diff": true`.** With exactly two `paths` that give lists of the same length, each value is the first list's item minus the second's, e.g.
`{ "type": "flag", "paths": ["reigns[*]/end", "reigns[*]/start"], "diff": true, "target": 51 }` is "a reign lasted more than 50 years".
`flag` takes the largest difference, `count` the non-zero ones, `sum` adds them. Needs `"min_app": "0.26.0"` in the list.

**A compression layer around the save: `"unwrap"`.** `"unwrap": "auto"` removes gzip / zlib layers (as many as there are) before the reader looks at the file; `"gzip"`, `"zlib"` and `"deflate"` (raw DEFLATE, no header) name one layer, and a list applies them in order.
`"nrbf_with:<text>"` (needs `"min_app": "0.53.0"`) is for a file made of several .NET streams one after the other: the `nrbf` reader then reads the stream that holds this text, a class name for example (Doki Doki Literature Club Plus).
It is compression, not encryption: a save that is really encrypted needs the game's key (`key_file`, see the encrypted games in the README). The Save Lab tells the two apart and adds `unwrap` to the definition itself.

**Items that pass a test: `"each_min"` / `"each_below"`.** On a path rule, only the matched values that are at least `each_min` and/or under `each_below`
(after `"diff"`) take part. `count` then counts those items: `{ "type": "count", "path": "party[*]/level", "each_min": 50, "target": 3 }` is "3 party members
at level 50 or more". A selector such as `reigns[isDead=true]/end` first keeps the list items you want. Needs `"min_app": "0.27.0"` in the list.

**Wildcards in `save_files`.** One save file per character or profile? `"save_files": ["*.d2s"]` reads every matching file of the save,
in any folder (`*` also crosses `/`, so `Name/Name.d2s` and `name.d2s` both match). `?` is one character, `[a-z]` or `[!0-9]` a set,
case matters. Each rule takes the best value over all the matches. The Save Lab website tests them the same way.

**One file only: `file`.** When `save_files` lists several files, `"file": "KatanaAch.zero"` makes the rule read only
that file (any reader). Use it when the same path means different things in different files.

**Extra conditions: `requires`** (path readers). The achievement only counts in a save file where every condition
also holds. Each condition reads the largest value at its `path` (a missing value counts as 0) and checks
`"min"` (value ≥ min) and/or `"below"` (value < below):

```json
{ "type": "flag", "path": "Checkpoint", "target": 36,
  "requires": [ { "path": "HasDied", "below": 1 }, { "path": "SpeedrunTime", "below": 2700 } ] }
```

This reads as "reached the last checkpoint, never died, in under 45 minutes". The conditions are checked file by file,
so one slot that finished and another that never died don't add up. Things the save doesn't remember (a no-damage
boss fight the game never writes down) still can't be checked.

### A save that changed with a game update

With `binary_le`, `"file_size"` refuses a save of another size: its values may have moved. When you know where they went,
add that size next to it instead of replacing it:

```json
"file_size": 6430816,
"other_versions": [ { "file_size": 4036224, "shift": "-0x1D8FE0" } ]
```

`shift` is what to add to every offset of the list in that file (left out: 0, the file only grew at its end). Rules with
`find` go by their text and don't move. If the values didn't all move by the same distance, one shift can't describe that
version. Keep the newest version in `file_size`: apps before 0.56.0 only read that one. Check each version with a real
save. To find a shift, look for the same values in both saves with the Save Lab.

**Finding the values by themselves: `"anchor"`** (from 0.57.0). When the values sit next to bytes that never change, the
app can find them again in a version nobody has seen yet:

```json
"file_size": 6430816,
"anchor": { "offset": "0x5AB264", "bytes": "?? ?? ?? 00 01 00 00 00", "repeat": 24 }
```

`offset` is where these bytes are in the `file_size` version, `??` is a byte that changes, `repeat` writes the same bytes
several times in a row. In a save of an unknown size (with the right `magic`), the app looks for them in the whole file.
Found exactly once: every offset moves by the same distance. Found nowhere, or twice: the save is refused as before.
At least 8 bytes must be known, and `slots` can't be used with it. Choose a long pattern that covers all the values the
list reads, and check with real saves of two versions that it is there exactly once. It can't tell when a game changed the
order or the meaning of its values. (The example shows the syntax: it hasn't been checked on real saves.)

A player whose save can't be read sees "another version of the game" on the game's page, with **Send this save**.

### Getting saves without JKSV: save captures

TrophyNX can record the saves for you: open the game, **Save captures**, **A** to turn recording on, then play and close
the game (HOME, X) after each step worth comparing. Each close adds a capture. **Save captures → Y** shares them over Wi-Fi:
open the address shown on the screen on your phone, the Save Lab opens with a **From your Switch** panel. See
[Save captures](../README.md#save-captures-record-a-game-share-over-wi-fi).

### The quick way: ⚡ Auto in the Save Lab

Open the [Save Lab](https://imp3r1us.github.io/TrophyNX/), tab **⚡ Auto**: pick the game, give an **early save**
(right after the intro) and your **most advanced save** (JKSV backup files or .zip), press **⚡ Make my achievement list**.
It detects the save format, finds what changed, keeps the changes that look like progress (bosses, items, collections,
counters), takes the game's official Steam achievements when the save matches them, adds play-time achievements and
checks everything like the app does. No AI and nothing uploaded: it all runs in your browser.
Then rename what needs it in tab 5, and **Download** or **🌐 Share**.

If the save is encrypted or in a format TrophyNX can't read yet, it says so and you get a play-time list.

### Find the right field by hand: the Save Lab

The **Save Lab** is a web page that runs in any browser, phones included: open
**https://imp3r1us.github.io/TrophyNX/** (English / French). Your saves stay on your device: nothing is uploaded.
It also works offline: download [`tools/savelab/index.html`](../tools/savelab/index.html) and open it.

1. Back up your save with JKSV at a few moments, naming each backup after what you just did:
   `fresh`, `beat first boss`, `got double jump`… Close the game between captures.
2. Load them in order in the Save Lab (the JKSV `.zip` or the files).
3. **Differences** shows what changed between two captures: the field that flipped right after you beat the boss
   is the one you want. Tick **control** on a capture where you did nothing: whatever still changes is noise
   (timers, RNG).
4. **⚡ Generate achievements** turns the changes into rules, and the **Achievements** tab tests them against your
   captures and exports the JSON.
5. **Known value** finds a number you can see on screen (coins, deaths, percentage) in the save.

For JSON saves, a text editor works too: search for a value you know (e.g. your gold) and copy the path.

## 5b. Live achievements from memory (any game)

Some games can't be read from their save (encrypted, custom binary) but cheat codes already know where their
values live **in memory**. A `memory` rule watches such a value while you play: the background module
(`sys-trophynx`) reads it once a second through Atmosphère's cheat service (read-only, like EdiZon) and unlocks
the achievement with a popup the moment it holds. No save reader is needed.

```json
{ "id": "rich", "name": "Rolling In It", "desc": "Have 100,000 coins", "points": 25,
  "rule": { "type": "memory", "value_type": "u32", "cmp": ">=", "target": 100000, "max": 99999999,
            "builds": { "3CA12DFAAF9C82DA": "[[main+2D21A90]+20]+1C0",
                        "0123456789ABCDEF": ["heap+61C77360", "heap+61C77400"] } } }
```

| Field | Notes |
|---|---|
| `builds` | one entry per **game version**: the start of its build ID (the name of its cheat file, `atmosphere/contents/<title id>/cheats/<build id>.txt`) → an address, or a list of addresses (save slots, characters: **any** of them unlocks it). A version that isn't listed stays locked |
| address | `main`, `heap` or `alias` + a hex offset. `[...]` reads the 64-bit pointer stored there: `[[main+2D21A90]+20]+1C0` follows two pointers, then adds 0x1C0. Same syntax as HomeNX packs |
| `value_type` | `u8` `u16` `u32` `u64` (default `u32`), `s8`…`s64` (signed), `f32` `f64` (decimals). Use the width the cheat code writes, and `f32` when its value is a float (`47C34FF0` = 99999.875): an integer read of a float is huge and would unlock at once |
| `cmp` | `>=` (default), `>`, `<=`, `<`, `==`, `!=`, or `&` (any of the bits of `target`, e.g. `"target": "0x4"`) |
| `target` | the number to compare with |
| `max` | optional: values above it are ignored. A pointer read during a loading screen can give nonsense |

The condition has to hold on **3 checks in a row** before it unlocks, for the same reason.

**Several conditions at once.** Put them in an `all` list: each one has its own `value_type`, `cmp`, `target`,
`max` and `builds`, and **all** of them must hold on the same check (still 3 checks in a row). A version unlocks
only when every condition has an address for it.

**Events, not states.** Add `"change"` to a condition:

| `change` | The condition holds when… | Use it for |
|---|---|---|
| (none) | the value compares as it is now | "have 100,000 coins", "reach level 50" |
| `"becomes"` | the comparison is true **and** it was seen false (3 checks in a row) since the game started | "finish a race in 1st", "beat a boss": a flag or counter that turns on during play. Already true when the game opens (a results screen, a finished save) → nothing |
| `"increase"` | `cmp` / `target` apply to how much the value **rose** since the lowest value seen this session | "earn 500 coins in one sitting". Loading a save with less restarts the count from there |

```json
{ "id": "flawless", "name": "Untouchable", "desc": "Win a race without being hit", "points": 25,
  "rule": { "type": "memory", "all": [
    { "value_type": "u8",  "cmp": "==", "target": 1, "change": "becomes", "builds": { "3CA12DFAAF9C82DA": "[main+3A0B10]+58" } },
    { "value_type": "u8",  "cmp": "==", "target": 1,                      "builds": { "3CA12DFAAF9C82DA": "[main+3A0B10]+5C" } },
    { "value_type": "u32", "cmp": "==", "target": 0, "max": 999,          "builds": { "3CA12DFAAF9C82DA": "[main+3A0B10]+60" } } ] } }
```

(race finished, place, hits taken). Put the `becomes` condition on what marks the moment (the race ends) and plain
conditions on what must be true at that moment. Addresses above are made up: find real ones with a memory search
tool (EdiZon, Breeze) by watching the value change while you play.

**From a cheat code.** `580F0000 XXXXXXXX` loads the pointer at `main+XXXXXXXX`, each `580F1000 YYYYYYYY` reads the
next pointer at `+YYYYYYYY`, `780F0000 ZZZZZZZZ` adds `ZZZZZZZZ`, and the final `6T0F0000 …` writes `T` bytes there:
that's `[[main+XXXXXXXX]+YYYYYYYY]+ZZZZZZZZ` with `value_type` `uT`. A single `04100000 AAAAAAAA …` line writes to
`heap+AAAAAAAA`. [`tools/cheats2memory`](../tools/cheats2memory/README.md) does this for every money / level code
of switch-cheats-db: its drafts are in [`drafts/memory/`](../drafts/memory/README.md).

**Testing one.** Copy the file to `sdmc:/switch/TrophyNX/games/`, start the game and play for a minute.
`sdmc:/switch/TrophyNX/live_log.txt` then shows the game's **build ID** (`memory: <game> build 3CA12D…`), how many
achievements have addresses for that version, and the first value read for each (`  rich = 2500`). Change the value
in game and check that the achievement unlocks at the right moment. Nothing happens for a version that isn't in
`builds`: the log says which build ID to add.

Limits: Atmosphère's cheat service (`dmnt:cht`) must be on, the game is watched only while it runs (progress made
earlier counts as soon as the value is read, except for `becomes` / `increase` conditions), and if you use cheats in the same game the module shares the cheat
service with them (it never turns them off). Addresses can change with a game update: that's why they're per build.

### Combine save and memory rules: `any` / `all`

One achievement can combine several rules, from the save and from memory. `"rules"` lists them: save rules (`flag`,
`count`, `sum`, read with the list's `reader`) and `memory` rules (with their `all` if needed). Up to 16, no `any` /
`all` inside another.

| Type | Unlocks when… | The app (save only) | The live module |
|---|---|---|---|
| `any` | one of the rules holds | unlocks it when one of the save rules is met | also when one of the memory rules holds (3 checks in a row) |
| `all` | every rule holds | unlocks it when every rule is a save rule and all are met; **never** when there is a memory rule | the memory rules hold together (one check, like a memory `all`) while its last read of the save meets every save rule |

```json
{ "id": "boss_or_live", "name": "Giant Slayer", "desc": "Beat the giant",
  "rule": { "type": "any", "rules": [
    { "type": "flag", "path": "bosses/giant", "target": 1 },
    { "type": "memory", "value_type": "u8", "cmp": "==", "target": 1, "change": "becomes",
      "builds": { "3CA12DFAAF9C82DA": "[main+3A0B10]+70" } } ] } },
{ "id": "rich_in_chapter_5", "name": "Tycoon", "desc": "Hold 10,000 coins in chapter 5",
  "rule": { "type": "all", "rules": [
    { "type": "flag", "path": "chapter", "target": 5 },
    { "type": "memory", "value_type": "u32", "cmp": ">=", "target": 10000,
      "builds": { "3CA12DFAAF9C82DA": "[main+3A0B10]+80" } } ] } }
```

- The progress shown is 0 or 1 for `any`, and how many save rules are met for `all` ("2 / 3").
- An `all` with memory rules needs the live module to read the save while the game runs (not `"live_save": false`):
  until its save rules are met on a read, its memory part can't unlock it.
- The debug log shows each save rule on its own line (`<id>.rules[0]`, `<id>.rules[1]`...) and then the result.
- A list that uses `any` / `all` needs `"min_app": "0.40.0"`: older apps would drop those achievements (the Save Lab and
  the list publisher refuse it without).

### Script hooks: switch a game's own achievements back on

Some games keep readable scripts (Lua...) in their files, with their achievements switched off on Switch. A built-in list
(`romfs/games/<TITLEID>.json`) can hold a recipe for Scout to change such a script on the player's console:

```json
"script_hook": {
  "file": "globals.lua",
  "edits": [{ "find": "self.F_NO_ACHIEVEMENTS = true", "put": "self.F_NO_ACHIEVEMENTS = false" }],
  "achievements": [{ "id": "royale", "name": "Royale", "desc": "Play a Royal Flush", "points": 20,
                     "rule": { "type": "flag", "path": "ACHIEVEMENTS_EARNED/royale" } }]
}
```

- `file`: its path in the game's romfs, up to 4 MB. Each `find` must be in it exactly once, or nothing is installed. Keep it short:
  never put more of the game's script in a recipe than the text to change.
- `achievements`: those that only work with the change, with rules on the save. They use the list's `reader` and `save_files`, so
  add the file they are read from there. They are only in the player's list while the hook is installed. What can be read from the
  save without it belongs in the normal `achievements`.
- To find what to change: Scout's analysis report lists the switches it sees in readable scripts (`Achievements OFF: /globals.lua:79 ...`),
  and how often the text is in the file when it isn't once. On a PC, `scout/tools/batch.sh` does the same on an extracted game.
  Read the script before writing a recipe: check that the switch is used, and where the game keeps what it unlocks.
- Recipes are read from the built-in and downloaded lists only, not from the player's own lists. Apps before 0.47.0 ignore them.

## 6. Test it

1. Copy the file to `sdmc:/switch/TrophyNX/games/`.
2. **Close the game** (a suspended game keeps its save locked).
3. Open TrophyNX, **Settings > Rescan**.
4. Open the game and its **debug log**: it shows, for each achievement, the value read from the save
   (`grubs_23: 12 / 23 [not yet]`), and any file that couldn't be opened or read.

The background module picks up your file too: from then on, achievements also unlock with a popup a few seconds
after you close the game.

To test an achievement again, re-lock it in its details (**A**), then **Settings > Rescan**.

## 7. Troubleshooting

| Symptom | Cause / fix |
|---|---|
| `definition_errors.txt` appears in `sdmc:/switch/TrophyNX/` | your JSON has a mistake (missing comma or quote, wrong field). The file says which one. A JSON validator such as jsonlint.com helps |
| the game still shows the old list | the `"title_id"` inside the file doesn't match (16 hex characters, check `scan_report.txt`) |
| X shows `not present` for the save files | the path in `save_files` is wrong: copy it from `scan_report.txt`, case matters |
| X shows `NOT RECOGNISED` or a parse error | wrong `reader` for this format, or the save is compressed / encrypted |
| a value is always 0 | wrong path: check spelling and case, or the field only appears later in the game |
| everything unlocked at once | the rule is too loose (e.g. `count` on a list that is always filled): use `equals`, or a higher `target` |

## 8. Share it

Lists merged into the repository reach every player within a day, without a new TrophyNX version: the app downloads
them by itself (see [Updates and achievement lists](updates.md)). A list that relies on a reader or rule option newer than the
released app must say which version it needs, so older apps skip it instead of misreading it:
`"min_app": "0.22.0"` at the top of the list.

Got a list working? Share it so everyone gets it:

- **From the Save Lab:** tab 5 → **🌐 Share with everyone**. It opens a pre-filled page on GitHub (free account needed).
- **By hand:** open a [Share an achievement list](https://github.com/Imp3r1us/TrophyNX/issues/new?template=achievement-list.yml)
  issue and paste your JSON.

A bot checks the list within a minute (same checks as the app) and replies on the issue: what to fix, or a link to the
pull request that adds it to [`drafts/community/`](../drafts/community). Edit the issue to fix it, the bot checks again.
Once the maintainer merges it, anyone can install it. Only the list is public: **your save files are never sent**.

Stuck on a game? Open a
[Save batch issue](https://github.com/Imp3r1us/TrophyNX/issues/new?template=save-batch.yml) with a few labelled
JKSV backups from **the same game version**, and say what you did between them.

**Names in other languages:** `"steam_app": <number>` next to `"name"` is the game's number on Steam (in its store page's
address). With each achievement's `"steam"` (its id on Steam, or its English name there), players who don't use TrophyNX in
English get Steam's names and descriptions in their language
([how it works](translating.md#names-downloaded-from-steam)).

## 9. Support status: mark a list as tested

Every game shows how far its support goes, on its library card and under its name on the game page (the debug log has
the full details). The app only claims what the repository can back up:

| Shown | Card | When |
|---|---|---|
| Supported and tested | Tested | the list reads the save **and** a player confirmed it unlocks correctly (evidence below) |
| Supported, not verified yet | Unverified | the list reads the save, nobody has confirmed it yet. **The default** for every save-based list |
| Support in progress | In progress | someone is working on it (`"status": "in_progress"`), e.g. the save can't be read yet |
| Requested | Requested | no list yet, an issue asks for it (`romfs/support.json`) |
| Play-time set only / No list yet | (none) | a themed play-time set, or a game nobody has asked for yet |

### The `support` block

A list says it in an optional `support` block (older apps ignore it, so it needs no `min_app`; the live module never
reads it):

```json
"support": {
  "status": "tested",
  "tested": [
    { "version": "1.0.2", "evidence": "issue #36: a player confirmed the 9 achievements their save showed", "date": "2026-11-27" }
  ],
  "limits": "The DLC levels are not read",
  "ref": "issue #36"
}
```

| Key | |
|---|---|
| `status` | `tested`, `needs_testing` or `in_progress`. Leave the block out for an unverified list |
| `tested` | one entry per confirmation. `evidence` is **required**: a link or reference anyone can check. `version` (the game version, shown in the HOME menu under *Options*) and `date` (YYYY-MM-DD) when known. The app shows "game version not recorded" without a version |
| `limits` | known compatibility limits: achievements that can't be read, a game version whose offsets moved, a password to provide... one short sentence |
| `ref` | where the work is tracked (`issue #35`) |

`"status": "tested"` without a confirmation that cites its evidence is shown as **not verified** (and X says why).
A play-time set (`"reader": ""`) can't be tested: there is no save to verify.

### From the save, or with a hook

The card and page also say where the achievements come from: **Save** (the list has a `reader`) or **Needs a hook** (no
reader, but the game is in `"hooks"` of `romfs/support.json`). There, `"status": "works"` needs its `evidence`: the hook
unlocked something on a real console. After a change, run `python3 tools/release/games_table.py`: it writes
[games.md](games.md).

### What counts as evidence

- A player (not the list's author alone) reports on a GitHub issue or pull request that the achievements their save
  shows unlocked in the app or the live module, and none that shouldn't. Say which ones, and the game version.
- Or two players answer **Yes, all correct** to *Does this work?* in the app, for the same version of the game and the same
  rules, and nobody answers no. The *Player reports* workflow (`tools/pc2switch/reports.js`) counts them in an issue and opens
  the pull request; the owner checks it and merges.
- Or a maintainer's test on a console with a real save of that game version, written in the pull request (which save,
  which version, what unlocked). The Save Lab or a sample save from the internet alone is not enough: it shows the
  rules match a save, not that the app reads the game's real save on a console.

A confirmation is for **one game version**. When a game update moves the data, add a new entry for the new version
(or set `in_progress` and write the problem in `limits` until the list is fixed). Never write a version nobody tested.

To confirm a list yourself, open a
[List works / tested issue](https://github.com/Imp3r1us/TrophyNX/issues/new?template=tested.yml).

### Requested games (no list yet)

`romfs/support.json` holds the games that don't have a list yet:

```json
{ "games": { "010062B01525C000": { "name": "Persona 4 Golden", "status": "requested", "ref": "issue #132" } } }
```

Only add a game with its issue in `ref` and a title ID taken from the issue or the game itself (never guessed).
When the game gets a list, move its status into the list's own `support` block and remove it from this file.
Players can add their own entries in `sdmc:/switch/TrophyNX/support.json` (same format). This file comes with app
updates, not with the list downloads.

`python3 tools/release/check_support.py` checks all of this (CI runs it).
