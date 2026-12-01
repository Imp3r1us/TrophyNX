# Translating TrophyNX

TrophyNX speaks English, French and Spanish. Every text the app and the live module show (menus, buttons, popups,
messages) lives in a **language file**: nothing is written in the code, so adding or fixing a language means editing
one JSON file. No programming needed.

Players pick the language in **right stick > Settings > Language**. *Auto* follows the console's language when TrophyNX
has a file for it, and English otherwise. The live module (popups) follows the same choice, within about ten seconds.

## Where the files are

| File | What |
|---|---|
| `romfs/lang/en.json` | the reference: every key, in English. Also the fallback for any key a language lacks |
| `romfs/lang/fr.json`, `romfs/lang/es.json` | French, Spanish |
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

1. Copy `romfs/lang/en.json` to `romfs/lang/<code>.json` (two letters: `de`, `it`, `pt`...).
2. Translate every value. Do not change the keys (the part before the colon).
3. Set `lang.name` to the language's **own name** ("Deutsch", "Italiano"): it is what the Language row shows.
4. Set `lang.plural` (see Plurals below).
5. Run the checks (below), then open a pull request. The app lists every `romfs/lang/*.json` by itself, and the live
   module packs them all at build time (`sysmodule/pack_lang.py`): no code change is needed.

The console's language is only used for *Auto* when the code matches one the console reports. Today that is
`en`, `fr` and `es`; for another language, players pick it in Settings (a code to add in `source/i18n.cpp`,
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

If your language needs more forms, ask in an issue: the table is small and can grow.

## Length

The screen is 1280x720 and the footer holds up to nine buttons: a long text is cut with "..." (or may overlap its
neighbour in the footer). Keep button labels (`hint.*`) as short as English; if a label does not fit, abbreviate it.
The popup cards are narrow too (`pop.label.*`, uppercase, a few words).

## What is not translated

- **Game achievement lists** (`romfs/games/*.json`: names and descriptions of the achievements of each game) stay in
  English. The same goes for the Save Lab web page, the Tesla overlay and the diagnostic text (the X debug view and
  `log.txt`, `live_log.txt`).
- The **play-time achievements** (`romfs/universal.json`: "Press Start", "Collector"...) *are* translated, with keys
  `univ.<achievement id>.name` and `.desc`. English keeps the text of `universal.json` itself, so a key for a new
  achievement must also exist in `en.json` with the **same text** as `universal.json` (the check enforces it).

### How the game lists could be translated later

Each achievement has `"name"` and `"desc"`. The same mechanism can serve them: a language file
`romfs/lang/games/<code>/<TITLEID>.json` mapping `"<achievement id>": {"name": "...", "desc": "..."}`, loaded with the
list and applied by the id after the list is read (as `localizeUniversal()` in `include/universal_i18n.h` does for the
play-time sets), with the list's English text as fallback. Lists are generated from Steam for many games and updated
without a release (`builds` branch), so translations would be separate files per game and language, and a missing id
keeps its English text. Nothing of this exists yet.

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
other scripts are not supported by the app's font yet.

## For developers

```cpp
#include "i18n.h"
TR("hint.open")                                   // const char*
i18n::fmt("profile.achievements", {{"unlocked", "3"}, {"total", "10"}})   // std::string
i18n::plural("game.launches", n)                  // picks .one / .other, fills {n}
```

`TR()` returns English when the language lacks the key, and the key itself when English lacks it too. Add the new key to
**all three** files (the test fails if `fr` or `es` miss one) and keep texts out of the code. The live module embeds the keys
starting with `pop.`, `mod.`, `univ.` and `lang.` (`sysmodule/pack_lang.py`): a text the module shows must use one of
these prefixes. The module re-reads the chosen language (`prefs.json`, key `"language"`) every ten seconds.
