# Contributing to TrophyNX

Thanks for helping. Most help needs no code: saves, ideas and tests are what makes a game supported. This page
covers every kind of contribution, from an issue to a pull request. How the code fits together is in
[ARCHITECTURE.md](ARCHITECTURE.md).

## Without writing code

| You can… | How |
|---|---|
| share saves of a game you'd like supported | a [Save batch issue](https://github.com/Imp3r1us/TrophyNX/issues/new?template=save-batch.yml): saves at a few known moments, the game version, what you did in between ([details in the README](../README.md#1-share-batches-of-saves-most-useful)) |
| suggest achievements | an [Achievement idea issue](https://github.com/Imp3r1us/TrophyNX/issues/new?template=achievement-idea.yml): things the save remembers (items, bosses, collectibles, counters) |
| confirm that a list works | a [List works / tested issue](https://github.com/Imp3r1us/TrophyNX/issues/new?template=tested.yml) with the game version and what unlocked. That is the evidence that marks a list Tested |
| report a bug | a [Bug report](https://github.com/Imp3r1us/TrophyNX/issues/new?template=bug.yml) with `sdmc:/switch/TrophyNX/log.txt` (and `live_log.txt` for anything during play) |
| write a list | the [Save Lab](https://imp3r1us.github.io/TrophyNX/) compares saves and drafts the achievements. Its 🌐 Share button sends the list as a pull request to `drafts/community/` |
| translate | [translating.md](translating.md) |

Saves can hold your in-game name or console nickname: share only what you're fine making public.

## Setting up

| For | You need |
|---|---|
| the app and the live module | [devkitPro](https://devkitpro.org/wiki/Getting_Started) with `switch-dev` (or the `devkitpro/devkita64` Docker image), and libnx built from source when the packaged one is older than the code needs |
| the overlay | the same, plus libtesla in `overlay/libtesla` (pinned commit at the top of `overlay/Makefile`) |
| host tests and the PC build | `g++` (C++17), `python3`, `zlib` (Linux, WSL or Docker) |
| the Save Lab and the Node tools | Node.js 20 or newer, then `npm install` |

```sh
make -j3                                            # app: TrophyNX.nro
sh sysmodule/make_data.sh && make -C sysmodule -j3  # live module: make_data.sh first (it writes games_bin.h)
make -C overlay                                     # overlay: TrophyNX.ovl
bash host/test/run_tests.sh                         # every host test (or: run_tests.sh <name>..., --list)
npm test                                            # Save Lab and Node tools
make -f Makefile.host && ACH_HOST_ROOT=host ACH_SCRIPT="A,DOWN" ./host/achievements_host
                                                    # the app on a PC: buttons from ACH_SCRIPT, frames in host/out/
```

Limit parallel jobs (`-j3`): the build can use a lot of memory under WSL.

## Making a change

1. **Branch from `main`**, and open a pull request. Nobody pushes to `main` directly: the owner merges.
2. **Keep the change focused.** One subject per pull request. A refactor that moves code doesn't also change it.
3. **Run the tests** your change touches (below). CI runs all of them on every pull request.
4. **Describe in the pull request** what changed, why, and how you checked it, including what you couldn't check
   (for example "not tried on a console").

### Rules the code depends on

- **No exceptions**: the app and the module are built with `-fno-exceptions`. No `try` / `catch`.
- **No Switch calls in shared code.** The rule engine, readers, renderer and data formats go through
  `include/platform.h` (app) or the module's own layer, so they build and run on a PC.
- **App and module share code by `#include`** (`sysmodule/source/shared_*.cpp`). A change in a shared file
  changes both, and the module has a much smaller heap: test with the streaming / low-memory tests too.
- **Paths on the SD card** come from `include/tnx_paths.h`, not string literals.
- **Every user-facing text** is a key in `romfs/lang/en.json`, `fr.json` **and** `es.json` (`TR("key")`).
  Game lists and log lines stay in English.
- **Line endings**: Git stores LF. Keep each file's style, and don't reformat lines you didn't change.
- **Style**: 4 spaces (tabs in Makefiles), see `.editorconfig`. Follow the code around you: short functions where
  possible, comments that say *why*.
- **Doc comments** in headers use Doxygen's `///` before a declaration and `///<` after a member, and each header
  opens with `/// @file`. `doxygen Doxyfile` builds the code reference in `build/doxygen/html/` (not committed).
- **Third-party files** (cJSON, stb, dmntcht) are listed in [`VENDORED.md`](../VENDORED.md): never edit them in
  place, replace them with a new upstream version.

### Never commit

- **Passwords or keys of encrypted saves.** They live only on the player's SD card (`keys/`). Test fixtures use
  dummy passwords.
- **Real players' saves** without their consent. Test fixtures are synthetic, or shared for that purpose in an
  issue.
- **A list marked `tested`** without a player's confirmation on record
  ([custom-achievements.md](custom-achievements.md#9-support-status-mark-a-list-as-tested)).

## Regenerating built-in lists and checking the twins

- `tools/make_totk_json.py` regenerates the TotK set from the save editor's completion lists.
- `tools/make_binary_sets.py "<Ultimate Smasher.py>" romfs/games` regenerates the Smash Ultimate and MK8D sets.
- `tools/make_playtime_sets.py romfs/games` regenerates the themed play-log sets (edit the table to rename or retune
  them).
- `test_formats --dump DIR`, then `CPP_DUMP=DIR node tools/savelab/test/test_formats.js`, checks that the app and the
  Save Lab decode GVAS / NRBF saves into exactly the same tree.
- `host/test/gen_saves.py` makes the synthetic saves `test_stream` uses to check that the module's low-memory reading
  gives the app's values.
- The updater can be tried on a PC: `ACH_UPDATE_DIR=<dir>` replaces GitHub in the host build
  ([updates.md](updates.md)).

## What to run

| You changed | Run |
|---|---|
| anything in C++ | `bash host/test/run_tests.sh` (all of it, about 45 tests) and the Switch builds |
| a save reader (`source/formats/`, `save_formats.cpp`) | `run_tests.sh formats stream sgb …`, the same change in `tools/savelab/formats.js`, `npm test`, then `npm run build:savelab` and commit `tools/savelab/index.html` |
| a reader's or the list parser's handling of broken files | `run_tests.sh fuzz_seeds`; CI's `fuzz` job fuzzes them for two minutes ([host/fuzz/fuzz_readers.cpp](../host/fuzz/fuzz_readers.cpp) says how to run it longer or replay a crash) |
| the rule engine (`rules.cpp`, `memrules.cpp`) | `run_tests.sh`: the engine also runs in the module (`test_stream`, `test_livepopups`) |
| a screen (`source/ui/`) | the PC build with an `ACH_SCRIPT` that reaches the screen, and look at the frames |
| a language file | `run_tests.sh lang_files` |
| a game list (`romfs/games/`) | `run_tests.sh lists support_files`, and test it with real saves in the Save Lab |
| the live module | its host tests (`run_tests.sh guard stream livepopups flagscan`), then on a console: logs in `live_log.txt` |

## Adding things

- **A game list**: [custom-achievements.md](custom-achievements.md). A list that needs an engine change not yet
  released gets `"min_app": "<next version>"`, so players on the current release don't receive it.
- **A save reader**: a C++ file in `source/formats/` (also listed in `sysmodule/source/shared_save_formats.cpp`) and
  a line in `evaluateSave`, its JavaScript twin in `tools/savelab/formats.js` (`TREE_FORMATS` in `engine.js`), and
  tests on both sides that produce the same tree.
- **A rule type**: `RuleType` in `include/achievements.h`, its parsing and evaluation in `source/rules.cpp`, the
  same in `tools/savelab/engine.js`, and the docs ([custom-achievements.md](custom-achievements.md)).
- **A setting**: `include/prefs.h` or `include/popup_config.h` (read by the app and the module), its row in
  `source/ui/ui_settings.cpp`, its texts in every language file.

## Versions and releases

- The app's version is `APP_VERSION` in **both** `include/version.h` and `Makefile`. The module's is
  `MODULE_VERSION` in `sysmodule/source/main.cpp`.
- Each version needs its `## X.Y.Z (date)` section in `CHANGELOG.md`, written for players. The format is at the top
  of that file, and CI checks it.
- A push to `main` with a new version publishes the GitHub release that the in-app updater installs. Any push to
  `main` publishes a test build and the lists on the `builds` branch.
- A released version never changes: a follow-up gets the next patch version.

## License

By contributing, you agree that your contribution is published under the project's license, the
[GNU GPL, version 2 or later](../LICENSE) (the live module is distributed under
GPL v2 only, because of Atmosphère's `dmntcht` client).
