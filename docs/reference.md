# Definition reference

The compact reference of a game definition: its format, every reader, path syntax and rule type. The step-by-step
guide is [Making your own achievement list](custom-achievements.md).
Back to the [README](../README.md).

## Adding a game (JSON)

> **Step-by-step guide:** [Making your own achievement list](custom-achievements.md) — using a draft from
> GitHub, finding a game's title ID and save files, play-time lists for any game, save-based rules, testing.

Achievement sets are plain JSON, so you can add or tweak them without recompiling.
Drop a file in `sdmc:/switch/TrophyNX/games/` named after the title ID:

```json
{
  "title_id": "01007EF00011E000",
  "name": "The Legend of Zelda: Breath of the Wild",
  "reader": "gamedata_hash",
  "save_files": ["0/game_data.sav", "1/game_data.sav"],
  "achievements": [
    { "id": "beast_ruta", "name": "Calm Waters", "desc": "Free Divine Beast Vah Ruta", "points": 25,
      "rule": { "type": "flag", "name": "Clear_RemainsWater" } },
    { "id": "shrine_30", "name": "Pilgrim", "desc": "Complete 30 shrines", "points": 25,
      "rule": { "type": "count", "pattern": "Clear_Dungeon%03d", "from": 0, "to": 119, "target": 30 } }
  ]
}
```

## Readers

| reader | Format | Flag names hashed with |
|---|---|---|
| `gamedata_hash` | BotW `game_data.sav`: u32 hash / u32 value pairs from 0x0C | CRC32 |
| `totk_progress` | TotK `progress.sav`: magic `01020304`, pairs from 0x28 to `MetaData.SaveTypeHash` | Murmur3 |
| `binary_le` | little-endian integers at fixed offsets; optional `file_size` / `magic` checks; `other_versions` for the save of another game version ([how](custom-achievements.md#a-save-that-changed-with-a-game-update)) | — (rules use `offset`/`offsets`, `size`, `max`, optional `mask` (`"0x0004"`: the value counts as 1 when any of these bits is set, else 0, for bit flags), optional `needs`: `{ "offset": "0x1C", "size": 4, "min": 405 }` keeps the rule locked unless the value there is ≥ `min`, e.g. a table long enough to hold this entry); `equals: N` makes each value count as 1 only when it is exactly N (after `mask`): one rule per class or mode id; `bits: true` adds up the set bits of each value (chests opened, reports found); `masks`: one mask per offset, same order as `offsets`; `ranges` (needs `"min_app": "0.50.0"`): values in a row, `[[start, count], [start, count, stride]]` (`stride` in bytes, `size` when left out; 65536 values at most), added to those of `offsets`: `"ranges": [["0x157", 24], ["0x170", 15]]` with `count` for a table of thousands of flags; `find` (needs `"min_app": "0.53.0"`): a text of 2 to 128 characters to look for in the file, as a whole word (no letter, digit or `_` right before or after); offsets are then counted from the end of that text, for saves made of "name, value" records whose place changes: `"find": "Achievements_3", "offset": 0, "size": 4`. Without an offset, the rule is met when the text is there. Three options of `find` (need `"min_app": "0.59.0"`): `"utf16": true` looks for the text in UTF-16, for .NET / Unity binary saves (plain ASCII text only), and `"item": 3` takes the value of an entry (from 0) in the list written as text right after it, blank entries being 0: `uAchievementUnlocked: [ , , , 1, ]`, and `"json_path"` reads the JSON list or object right after it (64 KB at most) with the paths of the `json` reader, `each_min` / `each_below` included: `"type": "count", "find": "character_id\":\"character_bull\",\"zones_difficulty_info", "json_path": "[zone_id=1]/max_difficulty_beaten/difficulty_value", "each_min": 0`; `file`: only that save file counts. Game-level `slots` reads a file holding many save slots: `{ "<save file>": { "base", "stride", "count", "magic", "check": { "offset", "size", "min", "max" } } }`, each slot at `base + i × stride` read like a file of its own (offsets relative to the slot), the best slot counts — Kingdom Hearts HD 1.5+2.5 ReMIX `KHFM.png`) |
| `byml` | Nintendo BYML tree (`YB`/`BY`) at offset 0 or 0x10 — Super Mario Odyssey `File*.bin` | — (rules use `path`/`paths`, optional `equals`) |
| `json` | plain-text JSON (optional BOM, trailing NULs ignored) — Unity games such as Hollow Knight `user1.dat` | — (same `path`/`paths` syntax as `byml`) |
| `gvas` | Unreal Engine 4 / 5 (up to 5.3) SaveGame `.sav` (magic `GVAS`) — property names become keys | — (same `path`/`paths` syntax) |
| `nrbf` | .NET BinaryFormatter stream (Unity games) — class fields become keys; byte arrays holding JSON text (Blasphemous) or Odin Serializer data (BALL x PIT) are decoded | — (same `path`/`paths` syntax) |
| `rpgmaker` | RPG Maker MV / MZ save (`.rpgsave` LZString base64, `.rmmzsave` zlib, or plain JSON) — JsonEx markers removed: `switches/_data[12]`, `variables/_data[5]`, `party/_gold`, `party/_items/7`, `actors/_data[1]/_level`, `_header/encoding` | — (same `path`/`paths` syntax) |
| `gamemaker` | GameMaker text save: INI → `Section/key` (also a base64-wrapped INI), other text → `lines[n]`; numbers parsed, `ds_list_write` / `ds_map_write` hex decoded into lists / objects | — (same `path`/`paths` syntax) |
| `es3` | Easy Save 3 (Unity asset) with encryption on: 16-byte IV + AES-128-CBC, key = PBKDF2-SHA1(password, IV, 100), JSON inside (gzip accepted) — Heavenly Bodies `slot_0`. Needs `"key_file"`: the password is the game's ES3 setting, never shipped; the app reads it from the installed game's `resources.assets` by itself (or a dump in the keys folder / nxdumptool output) | — (same `path`/`paths` syntax as `json`) |
| `sgb` | Supergiant Games save (Hades `Profile*.sav`: `SGB1` header + LZ4 + luabins) — the saved Lua globals (`GameState`, `CurrentRun`, `TextLinesRecord`, `CodexStatus`...), number keys written `1`, `2`...; `_header/runs` etc. | — (same `path`/`paths` syntax) |

**`byml` / `json` paths** select values in the tree, segments separated by `/`:
`CoinNum`, `GameProgressData/UnlockWorldNum`, `WorldInfo[3]/ScenarioNo` (index), `ShineData[*]/IsGet` (every element),
`ShineData[UniqueId=205]/IsGet` (elements whose field matches), `HackDictionary[=Wanwan]` (list contains), `ItemCap[*]`,
`GameState/QuestStatus[*]` (`[*]` on an object: every value of it).
Not in `byml`: `Items[Key.Name=Ticket]` (nested field in a selector), `m_Entries[@m_Keys=Level_3]` (the element at the
index where the sibling list `m_Keys` holds `Level_3`: parallel key / value lists), and a path that goes on past a
string reads that string as a save of its own when it is JSON text or base64 .NET BinaryFormatter data
(`m_itemList[key=stats]/value/seenendcards[*]`); text values inside it read as numbers / booleans like `json`.
A game with one save file per character (Diablo II: Resurrected) can use wildcards in `save_files`: `"*.d2s"` matches every `.d2s` in the save, in any folder (`*` also crosses `/`, so `Name/Name.d2s` and `name.d2s` both match). `?` is one character, `[a-z]` / `[!0-9]` a set; case matters. Every match is read like a listed file, and each rule takes the best value over all of them. A list that uses wildcards needs `"min_app": "0.24.0"`.

With several `save_files`, `"file": "<one of them>"` limits a rule to that file (Katana ZERO: line 0 of each file means
something else). `flag` takes the largest matched value, `count` counts matched values that are true / non-zero / non-empty
(or equal to `equals`, e.g. `"equals": false`), `sum` adds them. Strings count as 1 when non-empty.
For `json`, `true`/`false` read as 1/0, so `{ "type": "flag", "path": "playerData/killedHollowKnight" }` works as-is.
`gvas` and `nrbf` saves are decoded into the same kind of tree (`source/formats/`, identical to the Save Lab's
`tools/savelab/formats.js`): arrays, sets, `List<T>` and `HashSet<T>` are lists; Unreal maps and `Dictionary<K,V>`
are lists of `{Key, Value}`, so `Unlocks[Key=Ending_A]/Value`; `<Coins>k__BackingField` reads as `Coins`; .NET enums
are numbers, Unreal enums names (`Books[=E_Books::Book1]`); GUIDs are 32 hex digits, dates are ticks; a value that
cannot be decoded is `null`. Unlike `json`, text stays text (`"12"` is not 12). Unreal 5.4+ saves (new property tags with complete type names) are read too.
`"xor_key": "..."` (any tree reader) undoes a repeating-key XOR before parsing — SIGNALIS stores `lstr.replika` as
JSON XORed with a fixed phrase. The Save Lab finds known keys and recovers unknown ones from the text.

```json
{ "id": "moon_100", "name": "Moon Gatherer", "points": 25,
  "rule": { "type": "count", "path": "ShineData[*]/IsGet", "target": 100 } }
```

## Rule types

| type | Meaning | Fields |
|---|---|---|
| `flag` | one value ≥ target | `name` or `hash` (`"0x1234abcd"`), `target`, optional `float`, `equals` |
| `count` | how many listed flags are set | `names` / `pattern`+`from`+`to`, `target`, optional `equals` (e.g. `"Clear"`) |
| `sum` | sum of listed values | `names`, `target` |
| `playtime_hours` | hours played (system log) | `target` |
| `launches` | number of launches | `target` |
| `days_played` | different days the game was played (system play log, this user) | `target` |
| `streak_days` | most days in a row the game was played | `target` |
| `comeback_days` | longest break (in days) before playing the game again | `target` |
| `weekend_days` | different Saturdays and Sundays the game was played | `target` |
| `weekdays_covered` | how many of the 7 days of the week the game was played on (0 to 7) | `target` |
| `span_days` | days between the first and the last time the game was played | `target` |
| `screenshots`, `videos` | captures of the game in the album (console + SD card) | `target` |
| `games_played`, `total_hours`, `unlocked_total` | global only (`universal.json`) | `target` |
| `days_total`, `streak_total`, `captures_total` | global only: days with any game, most days in a row, all album captures | `target` |
| `games_one_day` | global only: most different games played on one day | `target` |

Display options: `divisor` (e.g. `4` shows quarter-hearts as hearts), `show_progress`, and `"hidden": true` on the achievement to hide its description until it unlocks.
Medal, from the points when the achievement has no `"tier"`: ≤10 bronze, ≤25 silver, ≤50 gold, above that platinum
(the same in the app, the popups and the overlay since 0.35.1).
