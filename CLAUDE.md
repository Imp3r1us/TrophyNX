# TrophyNX: notes for coding agents

TrophyNX is a Nintendo Switch homebrew achievements app (Atmosphère). It reads play statistics and game saves and
turns them into achievements, with popups while you play. Player docs: `README.md`, `docs/`. How the parts fit together: `docs/ARCHITECTURE.md`; how to contribute: `docs/CONTRIBUTING.md`. This file covers what you
need to change the code safely.

## Layout

| Path | What |
|---|---|
| `source/`, `include/` | the app (`TrophyNX.nro`). `rules.cpp` evaluates achievements, `formats/` holds the save readers (one file per format, shared helpers in `formats/internal.h` and `save_formats.cpp`), `achievements.cpp` builds the library, `main.cpp` is the main loop (start-up, buttons) and `ui/` the screens (`ui/ui.h`: the UI state, theme and shared helpers; one `ui_<screen>.cpp` each), `platform_switch.cpp` / `platform_host.cpp` are the platform layers |
| `sysmodule/` | live module **sys-trophynx** (`atmosphere/contents/420000000000AC01/exefs.nsp`). It reuses the app's code through `source/shared_*.cpp` wrappers (`shared_rules.cpp` → `../../source/rules.cpp`), so a change in `rules.cpp` changes both. Save-based achievements unlock live from here, not only when the app is opened |
| `source/ports.cpp` | Xbox 360 / PS Vita / PS3 ports: at each start the app makes a list from the files the port writes, in `ports/` of the data folder; the live module reads it like any list (`docs/ports.md`, `host/test/test_ports.cpp`) |
| `overlay/` | Tesla overlay (`TrophyNX.ovl`) |
| `scout/` | Scout (formerly the TrophyScout app): the engine that reads a game's code and builds its unlock hook, its tests, PC tools and docs. **Edit it here**; read `scout/CLAUDE.md` first. The app reaches it only through `include/scoutlink.h` (`source/scoutlink_switch.cpp`, `scoutlink_tools.cpp`; `scoutlink_host.cpp` is the PC stand-in). Screens: `source/ui/ui_scout.cpp`, `ui_scouttools.cpp`; state per game: `source/hookstate.cpp`; merging and hiding: `layerHookDef`, `dropScoutAchievements` in `rules.cpp` (`host/test/test_scout.cpp`) |
| `include/tnx_paths.h` | SD card folders and files that the app, the module and the overlay share (data folder, module id and files, crash-guard files, other tools' folders, GitHub repo). Use these names, never a new `"sdmc:/..."` literal for them |
| `romfs/lang/<code>.json` | every user-facing text, one flat JSON file per language (en, fr, es, pt): `TR("key")` / `i18n::fmt` / `i18n::plural` from `include/i18n.h`. English is the fallback. The module embeds the `pop.`, `mod.`, `univ.`, `lang.` keys (`sysmodule/pack_lang.py`). New texts go in **all** language files (`host/test/test_i18n.cpp`, `tools/release/check_lang.py`); see `docs/translating.md`. Achievement names in the player's language are downloaded from Steam (`source/ach_names.cpp`, a list's `"steam_app"`). Game lists and debug/log text stay English |
| `romfs/games/<TITLEID>.json` | built-in achievement lists (one per game). `romfs/universal.json` holds the play-time sets for every game |
| `tools/savelab/` | **Save Lab** web tool (https://imp3r1us.github.io/TrophyNX/): `engine.js`, `formats.js` (JS twins of the C++ readers), `app.html` → `python3 build.py` → `index.html` (**commit the rebuilt index.html**). Tests: `node test/test_engine.js`, `node test/test_formats.js` |
| `tools/gamescan/` | `node tools/gamescan/scan.js <game folder>`: reads a Unity game's code (save class, removed unlocks, achievement tests) into a report and a draft list. Its output is never "sure" without a save (README there) |
| `host/test/*.cpp` | host unit tests (plain g++). `host/test/run_tests.sh` builds and runs them all (`run_tests.sh lua xml` for some, `--list` for the names); CI runs the same script. A new test gets its line there. `tools/cxx.sh` compiles for it and for Scout's tests: in parallel, shared sources once per set of flags |
| `tools/triage/` | saves archive → what is readable → draft lists (`fetch_archive.py`, `classify.js`, `autodraft.js`, README inside) |
| `drafts/` | candidate lists (`drafts/community/` comes from the issue-sharing bot) |
| `tools/release/changelog.py` | checks `CHANGELOG.md` against the version |

## Achievement definitions

A game JSON has `title_id`, `name`, `reader`, `save_files` and `achievements[]`, each with a `rule`. Readers (see
`docs/reference.md`'s reader table and `docs/custom-achievements.md`) include `json`, `gamemaker` (lines), `binary_le` (fixed
offsets: `mask` for bit flags, `needs` to check the table size, best value across all `save_files` = save slots),
`es3` (Easy Save 3, encrypted), `theatrhythm`, `byml`, `gamedata_hash` / `totk_progress` (Zelda), `gvas`, `nrbf`, `fez`, `mhrise`, `rpgmaker`, `sgb`, `deltarune`, `drifter`, `lua`, `xml`. A definition can also say `"unwrap"` (gzip / zlib / raw deflate layers) before a tree reader. Tree readers use
`path` (`a/b[0]`, `list[=value]`). Lists generated from Steam carry each achievement's `"steam"` name.

Optional `"support"` block (`status`, `tested[]` with required `evidence`, `limits`, `ref`): what the app shows as
Tested / Unverified / In progress; `romfs/support.json` holds requested games without a list. Never mark a list
`tested` without a player's confirmation on record (`docs/custom-achievements.md#9-support-status-mark-a-list-as-tested`,
checked by `tools/release/check_support.py` and `host/test/test_support.cpp`).

To add a reader: a C++ reader in `source/formats/<name>.cpp` (also listed in `sysmodule/source/shared_save_formats.cpp`) plus a line in `evaluateSave`, its JS twin in `formats.js`
(`TREE_FORMATS` in `engine.js`), and tests. Both must produce the same tree.

## Encrypted saves: never ship passwords

Games such as THEATRHYTHM and Heavenly Bodies use `"key_file": "<name>.txt"`. The password lives only on the player's SD
card, in `sdmc:/switch/TrophyNX/keys/`. It never goes in the repo, a commit, an issue or a PR (test fixtures use DUMMY
passwords). The app and the live module find it, in this order:
1. the key file;
2. the installed game (`openGameFile` in `source/gamefile_switch.cpp`, shared with the module: with its update, by
   program id, then the base program NCA through ncm). The file is read in pieces (`es3FindPasswordIn`,
   `theatrhythmFindPasswordIn`), so the module can search a file of any size. The app is refused on some setups
   (Heavenly Bodies, issue #33: 2002-3001 / 2002-6000); the module has full file system access and searches Easy Save 3
   games once per boot, when the game's save is read;
3. a dumped game file in `keys/` or `sdmc:/nxdumptool/`.

Players can also make the key file with the Save Lab's 🔑 tab (`…/TrophyNX/#key`). When no password is found, the game status is `SaveStatus::NeedsKey`.

## "Does this work?" answers

`source/report.cpp` + `source/ui/ui_report.cpp` send a player's answer to the collector of the shared saves; every day
`tools/pc2switch/reports.js` (`reports.yml`) counts them in the *Player reports* issue and opens a `tested/<TITLEID>` pull
request for a confirmed list. "Share my names" (what players linked Scout's numbered achievements to) goes the same way: `tools/pc2switch/names.js` opens a `names/<TITLEID>` pull
request with `data/scout_names/<TITLEID>.json`, which `make_lists.py` publishes in `lists.json`. An answer names the list by the hash of its file (`GameDef::listHash`, `listHash()` in
`reports.js`: keep both the same). Anyone can send one: never show or trust its text.

**Send logs** (`collectLogs` in `source/report.cpp`) goes the same way, but stays private: `player-logs.yml` (run by hand) gives them
encrypted for the reader's key (`tools/pc2switch/logs.js`, steps in `tools/share-worker/README.md`). Never commit or publish them.

## Achievement lists without a release

Every push to main publishes `romfs/games` as `lists.json` + `lists_bundle.json` on the `builds` branch
(`tools/release/make_lists.py`); the app downloads newer ones into `sdmc:/switch/TrophyNX/lists/` (`source/lists.cpp`),
the live module reads that folder too. When a list needs an engine change that isn't released yet (new reader, rule
option, path syntax), give it `"min_app": "<the version that will ship the change>"`, or players on the current release
get it and misread it.

## Versions and releases

- App: `APP_VERSION` in **both** `include/version.h` and `Makefile`. Live module: `MODULE_VERSION` in
  `sysmodule/source/main.cpp`.
- Every version needs a `## X.Y.Z (date)` section in `CHANGELOG.md`, written for players. Its first line is the
  update's title. The format is at the top of the file.
- Push to main with a new version → CI makes the GitHub release that the in-app updater installs. Any push to main →
  test build on the `builds` branch (the updater's "builds" channel: **don't delete that branch**).
- A version that was already released never changes: bump the patch version for follow-ups.

## Building and testing (Windows dev machine, no local g++)

Use Docker with `devkitpro/devkita64`, and build libnx from source (the image's copy can be older than what the code needs):

```sh
# inside the container, on a copy of the repo with CRLF stripped from sources/Makefiles
apt-get install -y g++ python3 zlib1g-dev fonts-dejavu-core
bash host/test/run_tests.sh                 # every host test (or: run_tests.sh theatrhythm)
git clone --depth 1 https://github.com/switchbrew/libnx /libnx && make -C /libnx install
make -j3                                    # TrophyNX.nro
sh sysmodule/make_data.sh && make -C sysmodule -j3   # make_data.sh first, or games_bin.h is missing
```

- The app is built with **`-fno-exceptions`**: no `try`/`catch` in app code.
- Limit the jobs (`-j3`, `docker run -m 6g`): WSL easily eats 15 GB of RAM.
- Git stores the text files with LF; a Windows checkout (`core.autocrlf`) shows them as CRLF. Keep each file's line
  endings when editing. Save fixtures (`*.zero`, `tools/savelab/test/fixtures/**`) keep their exact bytes (`.gitattributes`).

## Trying it on the console

- **Install:** DBI's MTP mode over USB. From Windows, use the Shell COM API (`Shell.Application`, `NameSpace(17)` → the
  "Switch" device → `1: SD Card`). `CopyHere(path, 4+16+1024)` replaces files; check the size afterwards, because the
  first copy sometimes silently doesn't replace.
  - App: `switch/TrophyNX.nro`.
  - Live module: `atmosphere/contents/420000000000AC01/exefs.nsp`, then restart the console.
- **Logs:** the game page's **Debug log** shows its log; the files are in `switch/TrophyNX/` (`log.txt`, `live_log.txt`, …).

## Git

- Never push to `main`: work on a branch and open a PR. The owner merges.
- `hook-experiment` is an old branch (PR #46, closed): Scout replaced its Unity hook. Its "Send logs" isn't in `main`.
- The owner's main checkout may hold uncommitted work: never clean, reset or stash it. Use a separate worktree.
