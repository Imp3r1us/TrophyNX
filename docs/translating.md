# Translating TrophyNX

TrophyNX speaks English, French, Spanish and Brazilian Portuguese. Every text the app and the live module show (menus, buttons, popups,
messages) lives in a **language file**: nothing is written in the code, so adding or fixing a language means editing
one JSON file. No programming needed.

Players pick the language in **Settings > Popups, sound and language > Language**. *Auto* follows the console's language when TrophyNX
has a file for it, and English otherwise. The live module (popups) follows the same choice, within about ten seconds.

## Where the files are

| File | What |
|---|---|
| `romfs/lang/en.json` | the reference: every key, in English. Also the fallback for any key a language lacks |
| `romfs/lang/fr.json`, `es.json`, `pt.json` | French, Spanish, Brazilian Portuguese |
| `switch/TrophyNX/lang/<code>.json` on the SD card | a file here wins over the built-in one with the same code, and adds languages that are not built in. Use it to try a translation on the console without a new build |

A language file is a flat JSON object, `"key": "text"`, saved as UTF-8:

```json
{
  "lang.name": "Français",
  "lang.plural": "n01",
  "hint.open": "Ouvrir",
  "profile.achievements": "{unlocked} / {total} succès"
}
```

## Adding a language

1. Copy `romfs/lang/en.json` to `romfs/lang/<code>.json` (two letters: `de`, `it`, `nl`...).
2. Translate every value. Do not change the keys (the part before the colon).
3. Set `lang.name` to the language's **own name** ("Deutsch", "Italiano"): it is what the Language row shows.
4. Set `lang.plural` (see Plurals below).
5. Run the checks (below), then open a pull request. The app lists every `romfs/lang/*.json` by itself, and the live
   module packs them all at build time (`sysmodule/pack_lang.py`): no code change is needed.

The console's language is only used for *Auto* when the code matches one the console reports. Today that is
`en`, `fr`, `es`, `pt` and `ru` (as soon as there is a `ru.json`); for another language, players pick it in Settings (a code to add in `source/i18n.cpp`,
`systemLanguage()`, makes *Auto* pick it).

## Keys

Keys are lower-case words separated by dots, from the area to the text: `hint.*` (button labels in the footer),
`status.*`, `set.row.*` / `set.help.*` / `set.val.*` (Settings rows, their help line and values), `update.*`,
`upd.err.*`, `lists.*`, `cap.*` (save captures), `toast.*` (short messages at the bottom), `popup.*` (the list of
new unlocks), `pop.*` (the in-game popup cards, also used by the live module), `mod.*` (live-module-only texts),
`live.*` (live module status), `date.*`, `univ.*` (the play-time achievements, see below).

## Placeholders

`{name}` is replaced by a value at run time: `"{unlocked} / {total} achievements"`. Keep every placeholder of the
English text, spelled the same, and put them where your grammar needs them. You may reorder them. A text may not
add a placeholder that English does not have. The host test fails otherwise.

Spaces matter in a few texts (`"All  {n}"` has two, `"{games} games  ·  {played} played"` uses `·` as a separator):
keep that layout.

## Plurals

A count that changes the sentence has two keys, `<key>.one` and `<key>.other` (`game.launches.one`:
`"{n} launch"`, `game.launches.other`: `"{n} launches"`). `{n}` is the number. `lang.plural` says when the singular is used:

- `"n1"`: only for 1 (English, Spanish, German...)
- `"n01"`: for 0 and 1 (French, Portuguese...)
- `"slavic"`: Russian and Ukrainian, which have more forms. Add these keys, which English doesn't have:
  - `<key>.one`: 1, 21, 31, 101... (`"{n} игра"`)
  - `<key>.few`: 2-4, 22-24... (`"{n} игры"`)
  - `<key>.other`: the rest, 0, 5-20, 25... (`"{n} игр"`)
  - `<key>.one21`: only when your `.one` has no `{n}` (`date.ago.one` "yesterday", `popup.title.one`): the text for 21, 31...

If your language needs more forms, ask in an issue: the table is small and can grow.

## Length

The screen is 1280x720 and the footer holds up to nine buttons: a long text is cut with "..." (or may overlap its
neighbour in the footer). Keep button labels (`hint.*`) as short as English; if a label does not fit, abbreviate it.
The popup cards are narrow too (`pop.label.*`, uppercase, a few words).

## What is not translated

- The **achievement lists** (`romfs/games/*.json`) themselves stay in English: the translations of a game's names and
  descriptions are separate files (see "Translating a game's achievements"). The Save Lab web page, the Tesla overlay and the diagnostic text (the X debug view and
  `log.txt`, `live_log.txt`).
- The **play-time achievements** (`romfs/universal.json`: "Press Start", "Collector"...) *are* translated, with keys
  `univ.<achievement id>.name` and `.desc`. English keeps the text of `universal.json` itself, so a key for a new
  achievement must also exist in `en.json` with the **same text** as `universal.json` (the check enforces it).

## Translating a game's achievements

The names and descriptions of a game's achievements are translated by **one small file per game and language**:

```
romfs/lang/games/<code>/<TITLEID>.json        e.g. romfs/lang/games/es/01007EF00011E000.json (Breath of the Wild, Spanish)
```

```json
{
  "shrine_1": { "name": "Explorador de mazmorras", "desc": "Completa tu primer santuario" },
  "korok_10": { "name": "Yahaha!", "desc": "Encuentra 10 semillas de Kolog" }
}
```

The key is the achievement's `id` from `romfs/games/<TITLEID>.json`. Only `name` and `desc` are read: rules and points
always come from the list, so a translation can never change how or when an achievement unlocks. An id that is missing,
or a text left out, shows the English one, so a partial translation is fine. The files are read by the app and packed
into the live module like the language files, so popups follow too. A file in `switch/TrophyNX/lang/games/<code>/`
on the SD card wins over the built-in one (to try it without a new build).

**The easy way** (no Git needed): open an issue ("Translation") and paste or attach the list translated, or send a pull request.
With a PC and Python 3:

```sh
python3 tools/release/game_lang.py template 01007EF00011E000 es    # the file, filled with the English texts: translate the values
python3 tools/release/game_lang.py import my_translated_list.json es   # or: turn a whole translated list into that file
python3 tools/release/game_lang.py check                            # validates every file, shows what is still English
```

`import` takes a copy of the game's list (`romfs/games/<TITLEID>.json`) whose `name` and `desc` you translated, and keeps
only those texts. Achievements you added or changed in the rules are ignored (use an achievement-list issue for those).
The title id of a game is the name of its list file. Keep the style of the game's own translation (official item
and place names) where there is one.

### Names downloaded from Steam

When the app isn't in English, it also downloads names and descriptions from the game's public Steam achievement page in
the chosen language (`source/ach_names.cpp`). That covers the achievements with a `"steam"` name in a list that has
`"steam_app"` (the game's number on Steam), and the ones Scout found when their names came from Steam.

- **When:** as soon as a language is chosen in Settings, then at start-up, at most once a day, for games that have no names
  yet. A game is asked again after a month, or when its list changed. Holding **B** skips the rest.
- **What is sent:** the game's Steam number, to steamcommunity.com. In English nothing is downloaded.
- **Where:** `switch/TrophyNX/lang/steam/<code>/<TITLEID>.txt`, which the live module reads for its popups. Translation files
  (above), built in or on the SD card, win over it.
- **English stays** when Steam doesn't have the game in that language, or when fewer than half of the achievements are
  found on the page. A description Steam hides stays in English too.
- A new language needs its Steam name in `steamLanguage()`; the common ones are there.

## Checking your file

From the repository root (a PC with `g++` and Python 3):

```sh
g++ -std=gnu++17 -fno-exceptions -Iinclude host/test/test_i18n.cpp source/i18n.cpp source/fileutil.cpp -x c source/cJSON.c -o /tmp/test_i18n
/tmp/test_i18n
python3 tools/release/check_lang.py
```

`test_i18n` checks that every language has exactly the keys of English and the same placeholders, and that the plural
pairs are complete. `check_lang.py` checks that every key the code uses exists, and that no English text is unused.

To see it on the console, put your file in `switch/TrophyNX/lang/<code>.json` and choose the language in Settings.
The font is the console's system font, which covers the Latin alphabets with accents (é è à ç ñ ¿ ¡ ü ß...);
it should show Cyrillic too, but nobody has checked that on a console yet. Other scripts are not supported by the app's font.

## For developers

```cpp
#include "i18n.h"
TR("hint.open")                                   // const char*
i18n::fmt("profile.achievements", {{"unlocked", "3"}, {"total", "10"}})   // std::string
i18n::plural("game.launches", n)                  // picks .one / .other, fills {n}
```

`TR()` returns English when the language lacks the key, and the key itself when English lacks it too. Add the new key to
**all** the language files (the test fails if one misses it) and keep texts out of the code. The live module embeds the keys
starting with `pop.`, `mod.`, `univ.` and `lang.` (`sysmodule/pack_lang.py`): a text the module shows must use one of
these prefixes. The module re-reads the chosen language (`prefs.json`, key `"language"`) every ten seconds.
