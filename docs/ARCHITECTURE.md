# TrophyNX architecture

How the pieces of TrophyNX fit together: what runs where, what each part reads and writes, and where to look in the
code. For players, see the [README](../README.md). To change the code, see [CONTRIBUTING.md](CONTRIBUTING.md) and
[CLAUDE.md](../CLAUDE.md).

## The big picture

TrophyNX turns what a Switch already records (play statistics, the play log, the album, game saves and, for some
games, live memory) into achievements. Three programs run on the console. They share most of their code and talk to
each other only through files on the SD card.

```mermaid
flowchart LR
    subgraph console["Nintendo Switch (Atmosphère)"]
        app["<b>TrophyNX.nro</b><br/>the app<br/>source/"]
        mod["<b>sys-trophynx</b><br/>live module<br/>sysmodule/"]
        ovl["<b>TrophyNX.ovl</b><br/>Tesla overlay<br/>overlay/"]
        sd[("SD card<br/>sdmc:/switch/TrophyNX/")]
        hos["Horizon services<br/>pdm, ns, fs, account,<br/>caps, pm, dmnt:cht, vi"]
    end
    gh["GitHub<br/>releases + builds branch"]
    lab["Save Lab<br/>(web page)"]

    app -- "reads stats, play log,<br/>album, saves" --> hos
    mod -- "watches the running game,<br/>reads saves, draws popups" --> hos
    app <-- "unlocks, settings, lists,<br/>overlay snapshots, keys" --> sd
    mod <-- "unlocks, live progress,<br/>captures, logs" --> sd
    ovl -- "reads" --> sd
    app -- "updates, new lists" --> gh
    app -- "Wi-Fi share<br/>(save captures)" --> lab
```

| Program | Code | Runs | Job |
|---|---|---|---|
| App, `TrophyNX.nro` | `source/`, `include/` | when the player opens it | Reads every game, evaluates every achievement, shows the library, edits settings, installs updates and new lists, shares save captures over Wi-Fi |
| Live module, `sys-trophynx` (`0x420000000000AC01`) | `sysmodule/` | always, from boot | Unlocks during play: a scan when a game closes, the live save watch, play-time rules, memory rules, BotW flags. Draws the popups |
| Tesla overlay, `TrophyNX.ovl` | `overlay/` | when the player opens it in game | Shows the running game's achievements and progress, without the app |

None of them calls another. **The SD card is the interface**, and every file on it is documented in a header (see
[Files on the SD card](#files-on-the-sd-card)).

## One rule engine, three builds

The rule engine and the save readers are plain C++ with no Switch calls. The same source files are built four
ways:

```mermaid
flowchart TB
    subgraph shared["Shared code (source/, include/)"]
        rules["rules.cpp<br/>definitions + evaluation"]
        formats["save_formats.cpp + formats/*.cpp<br/>save readers → tree"]
        trees["json_doc, byml, saveimage, rawfat,<br/>memrules, popup_draw, i18n, …"]
    end
    app["App<br/>platform_switch.cpp"]
    host["Host build and tests<br/>platform_host.cpp, host/test/"]
    mod["Live module<br/>sysmodule/source/shared_*.cpp"]
    ovl["Overlay<br/>overlay/source/shared_*.cpp"]
    shared --> app
    shared --> host
    shared --> mod
    shared -- "overlay_data, cJSON" --> ovl
```

- **`include/platform.h`** is the line between portable code and the console. `platform_switch.cpp` implements it
  with libnx. `platform_host.cpp` implements it on a PC: fake games, saves read from a folder, frames written as PNG
  files. That is how the UI and the whole scan run in tests.
- **The live module doesn't link the app's objects.** Each `sysmodule/source/shared_<name>.cpp` holds one line,
  `#include "../../source/<name>.cpp"`, so a change in `rules.cpp` changes the app and the module together.
- **The Save Lab** (`tools/savelab/`) is the web twin. `formats.js` and `engine.js` mirror the C++ readers and rules
  and must build the same trees. Both have tests on the same fixtures.

## From a save to an unlock

A game's achievements come from a **definition** (`romfs/games/<TITLEID>.json`, see
[custom-achievements.md](custom-achievements.md)) and from the play-time sets that every game gets
(`romfs/universal.json`). A definition names a **reader** and the save files. Each achievement has a **rule**.

```mermaid
flowchart LR
    def["Definition<br/>romfs/games/TID.json<br/>+ lists/ + games/ on SD"] --> parse["rules.cpp<br/>parseGameDef"]
    save["Save files<br/>(SaveSource)"] --> reader
    parse --> reader{"reader"}
    reader -- "gamedata_hash,<br/>totk_progress" --> hash["GamedataSave<br/>hash → value"]
    reader -- "binary_le" --> bin["fixed offsets<br/>(slots, masks, needs)"]
    reader -- "json, byml, gvas, es3, nrbf,<br/>lua, xml, sgb, rpgmaker, …" --> tree["save_formats<br/>→ JSON tree<br/>(path queries)"]
    hash --> eval["evaluateSave<br/>value vs target"]
    bin --> eval
    tree --> eval
    stats["Play stats, play log,<br/>album (platform.h)"] --> eval
    eval --> store[("unlocks/USER.json<br/>TITLEID/achId → time")]
```

- **`SaveSource`** (`rules.h`) hides where the bytes come from: a mounted save in the app; a raw NAND save image
  read sector by sector in the module (`rawfat.h`, `saveimage.h`), while the game holds its save locked; or a folder
  on the SD card for ports that keep their saves there.
- **Tree readers** decode a format into a cJSON tree (`save_formats.h`, one file per format in `source/formats/`), then
  query it with the JSON reader's path language (`a/b[0]`, `list[=value]`). The module passes the set of paths its
  rules can reach (`tree_paths.h`), so readers build only those branches and stay within its small heap.
- **Encrypted saves** (Easy Save 3, THEATRHYTHM, AES-ECB) need a password that never ships with TrophyNX. It is
  looked for on the SD card (`keys/`), then in the installed game (`gamefile.h`), then in a dump. See
  [encrypted-saves.md](encrypted-saves.md).
- **The unlock store** is the only truth about what is unlocked and when. The app and the module both write it
  (`store.h`, `store_file.h` in the module, `achievements.cpp` in the app). Unlocks are never removed, except by
  the player's re-lock.

## The app

`source/main.cpp` runs the start-up and the main loop. The screens are in `source/ui/`:

```mermaid
flowchart TB
    start["start-up<br/>plat::init, fonts, language,<br/>legacy folder migration"] --> lists["new lists?<br/>(once a day, online)"]
    lists --> build["buildLibrary<br/>(achievements.cpp)"]
    build --> cache["prepareModuleCache<br/>(popup icons + sounds)"]
    cache --> loop{{"main loop<br/>poll buttons → update UI state → drawAll"}}
    loop --> lib["ui_rail + ui_library / ui_menu<br/>sections (ui_classic: the old look)"]
    loop --> game["ui_game / ui_classic<br/>a game's page"]
    loop --> panels["panels: ui_scout, ui_settings, ui_update,<br/>ui_captures, ui_dialogs"]
```

- **`buildLibrary`** (`achievements.cpp`) lists the games, loads the definitions in order (built-in, then `lists/`,
  then the player's `games/`, so the player's own lists win), reads each save and the play statistics, evaluates
  everything, saves new unlocks and writes the overlay snapshots. To start fast it reuses the last result of a save
  whose commit id, play time and list did not change (`startcache.h`); anything it can't tell is read, and **Rescan**
  (`rescanLibrary`) reads every save. A reader change needs a new `APP_VERSION`, which empties this cache.
- **The UI** is a small software renderer (`render.h`: shapes, TrueType text, icons) that draws into the 1280×720
  frame buffer. All the state is in `struct UI` (`source/ui/ui.h`). Each frame redraws the whole screen from that
  state, only when something changed.
  - `theme.h` has every colour, size, radius and duration; `ui_widgets.cpp` the shared parts (pills, bars, dialogs,
    footer, buttons). A screen uses those, never its own values. The classic look keeps the `C_*` colours of `ui.h`.
  - `ui_nav.cpp` says what each button does, in one table at the top, and handles the sections and the game page.
    **+** is never used.
  - Icons are scaled once, then kept (`ui_icons.cpp`, the least used go first); a list only draws the rows on screen.
- **Touch** (`touch.h`): while drawing, the screens record what a finger can tap (`addHit`: button hints, cards,
  rows, tabs, lists that scroll; a dialog calls `modalHits` first, so what is under it can't be tapped). The main
  loop turns the touch state into taps and drags (`touch::update`): a tap selects, or on the selected item / a hint
  adds the matching button to that frame's buttons, so touch goes through the same code as the buttons.
- **Texts** come from `romfs/lang/<code>.json` through `TR("key")` (`i18n.h`). English is the fallback. See
  [translating.md](translating.md).
- **Updates** (`update.h`) install the latest GitHub release, or every build of `main` on the "builds" channel.
  Every file is checked against a SHA-256 hash and a list of allowed paths.

**Scout** ([player guide](scout.md)) is compiled into the app from `scout/source/`. The app reaches it only through
`include/scoutlink.h`; its screens are `ui_scout.cpp` and `ui_scouttools.cpp`, and it keeps its files in
`sdmc:/switch/TrophyScout/`.

## The live module

A background module shares a small memory budget with Nintendo's own modules. Most of the module's design comes
from that: it holds about 220 KB while idle and takes more only for a moment (`heap.h`). It also steps back after a
2001-0132 crash (`guard.h`).

```mermaid
sequenceDiagram
    participant G as Running game
    participant M as sys-trophynx (main loop, ~1 s)
    participant SD as SD card
    participant P as Popup thread
    Note over M: boot: crash guard, quiet window (30 s)
    G->>M: game starts (pmdmnt)
    M->>SD: load definition (romfs list / lists/ / games/)
    loop while the game runs
        M->>G: memory rules: read values (dmnt:cht, read-only)
        M->>M: live save: has the save image changed? (NAND header hash)
        M->>M: play time / launches (every minute)
        M->>SD: unlock → unlocks/USER.json, overlay/TID.live.json
        M->>P: popup request
        P-->>G: card drawn on its own layer (or Ultrahand toast)
    end
    G->>M: game closes
    M->>SD: save capture (if the player records this game)
    M->>M: scan on close (the save is no longer locked)
    M->>SD: unlocks + popups
```

| Part | Files | What it does |
|---|---|---|
| Main loop | `main.cpp` (`LiveModule`) | One tick a second: health and safe mode, the overlay's switch, scan on close, game start / end, then the running game's live parts |
| Scan on close | `closescan.cpp` | When a game closes, reads its save with the app's rule engine |
| Live save | `livesave.cpp`, `saveprobe.cpp` | Notices each commit of the running game's save in NAND and reads it again |
| Play log | `playlog.cpp` | "Play 10 hours", "Launch 25 times" while playing |
| Memory rules | `source/memrules.cpp` (`mem::Watcher`) | Values in the game's memory, per build id, 3 checks in a row |
| Hook reports | `hookport.cpp`, `mem::hookMatch` | The named port `tnx:hook`: a TrophyScout unlock hook (an exefs patch) sends its bit there the moment the game unlocks; the matching memory achievement unlocks at once (the memory rule stays the fallback) |
| Script hooks | `include/scripthook.h`, `LiveModule::scriptTick` | Every 20 s outside the quiet window, only when `switch/TrophyScout/scripts/` has notes: a changed script made for another version of its game is deleted (an old script can crash the game) and a notice shown. The app makes them (`include/scriptinstall.h`) and does the same check when it loads the library |
| Stale patches | `include/patchcheck.h`, `LiveModule::stalePatchCheck` | When the memory rules attach: TrophyScout patches for the game but none for the running build = a notice popup (`POPUP_NOTICE`) once per build, listed in `<data>/stale_patches.txt` for the app's game page |
| BotW flags | `flagscan.cpp` | Breath of the Wild's game flags, read from its memory |
| Popups | `popup.cpp`, `blocklinear.cpp`, `sound.cpp`, `source/popup_draw.cpp` | Draws the card on its own display layer and plays the unlock sound |
| Memory | `heap.cpp`, `pool_alloc.cpp`, `stackmark.cpp` | A fixed pool plus a heap region taken on demand |
| Safety | `guard.cpp`, `service_guard.h` | Safe mode when system resources are low, deferral after a crash |

The module's texts are the app's `pop.`, `mod.`, `univ.` and `lang.` keys, embedded at build time
(`sysmodule/pack_lang.py`). The built-in lists are packed into `games_bin.h` (`sysmodule/make_data.sh`).

## Files on the SD card

All under `sdmc:/switch/TrophyNX/` (`TNX_DATA_DIR` in `include/tnx_paths.h`). Each format is described in the
header named here.

| Path | Written by | Read by | Format |
|---|---|---|---|
| `unlocks/<user>.json` | app, module | app, module, overlay | `store.h`, `achievements.h` |
| `games/<TITLEID>.json` | player | app, module | [custom-achievements.md](custom-achievements.md) |
| `lists/`, `lists_index.json` | app (download) | app, module | `lists.h` |
| `popup.json`, `prefs.json` | app (Settings) | app, module | `popup_config.h`, `prefs.h` |
| `overlay/<TID>.json`, `.live.json`, `.memtest.json` | app / module | overlay | `overlay_data.h` |
| `cache/` (popup icons and sounds) | app | module | `popup_cache.h` |
| `cache/*.txt` (results of unchanged saves, game names, play log, overlay hashes) | app | app | `startcache.h`; safe to delete |
| `captures/` | module | app (Wi-Fi share) | `captures.h` |
| `reports.json` (answers to "Does this work?") | app | app | `report.h` |
| `names_sent.json` (names shared with "Share my names") | app | app | `report.h` |
| `lists_index.json` (its `scout_names`: names from other players) | app | app, module | `lists.h`, `prefs.h` |
| `keys/<name>.txt` | player, app, Save Lab | app, module | [encrypted-saves.md](encrypted-saves.md) |
| `log.txt`, `live_log.txt`, `startup_log.txt` | app / module | player, bug reports | text |
| `module_paused.txt`, `late_start.flag` | module / app | module, app | `guard.h` |

## Outside the console

```mermaid
flowchart LR
    push["push to main"] --> ci["build.yml<br/>tools, host tests,<br/>Switch builds"]
    ci -- "new version" --> rel["GitHub release<br/>(in-app updater)"]
    ci --> builds["builds branch<br/>test builds +<br/>lists.json / lists_bundle.json"]
    builds --> appdl["app: new lists<br/>without an update"]
    push --> pages["pages.yml<br/>Save Lab website"]
    issue["issue with a shared list"] --> share["share-list.yml<br/>drafts/community/"]
    steam["Steam achievement data"] --> pc2["pc2switch.yml<br/>drafts"]
    answers["Does this work?<br/>(answers from the app)"] --> reports["reports.yml<br/>issue + tested/ pull requests"]
    names["Share my names<br/>(from the app)"] --> njob["reports.yml<br/>names/ pull requests"]
    njob -- "merged: data/scout_names" --> builds
    logs["Send logs<br/>(from the app)"] --> ljob["player-logs.yml, by hand<br/>branch player-logs, encrypted for its reader"]
```

| Tool | Folder | Job |
|---|---|---|
| Save Lab | `tools/savelab/` | Web page that reads a save in the browser, tries rules, makes key files (`python build.py` → `index.html`) |
| Triage | `tools/triage/` | Saves archive → what is readable → draft lists |
| PC → Switch | `tools/pc2switch/` | Drafts lists from Steam achievement data |
| Game scan | `tools/gamescan/` | Reads a Unity game's code on the PC: save class, removed unlocks, achievement tests → report + draft |
| Discovery | `tools/discovery/` | Drafts lists for PC / Xbox 360 ports: achievement metadata plus evidence found in saves, as unverified candidates |
| Release checks | `tools/release/` | Changelog, language files, support status, lists bundle |

## Where to start reading

| To… | Read |
|---|---|
| understand a definition | `include/achievements.h` (`Rule`, `Game`), then `source/rules.cpp` (`parseGameDef`, `evaluateSave`) |
| add a save reader | `include/save_formats.h`, `source/formats/internal.h`, one existing file in `source/formats/`, its twin in `tools/savelab/formats.js` |
| change a screen | `source/ui/ui.h`, then the screen's `source/ui/ui_*.cpp` |
| change how a game is analyzed or hooked | [scout/CLAUDE.md](../scout/CLAUDE.md); the app calls it through `include/scoutlink.h` |
| change what happens during play | `sysmodule/source/main.cpp`: `LiveModule::run()` is the loop, one method per step (`healthTick`, `closeScanTick`, `gameStarted`, `memoryTick`, `botwFindFlags`…), then the part in the table above |
| run something on a PC | `host/test/run_tests.sh` (tests), `Makefile.host` (the app, frames as PNG) |
