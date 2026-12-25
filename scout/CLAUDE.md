# Scout: working notes for Claude

Scout is TrophyNX's part that reads a game's code (`main`) and files and builds **unlock hooks** (IPS32 exefs patches
that make the game's own unlock function set a bit TrophyNX reads). Formerly the separate TrophyScout app; all of it
lives and is edited here. The root `CLAUDE.md` applies too. TrophyNX analyzes installed games only. SD data stays in
`sdmc:/switch/TrophyScout/` (patch folders keep the `TrophyScout_<TID>` name), so earlier work is kept.

Paths below are relative to `scout/` unless they start with `../`.

## Read only what the task needs

| Need | Read |
|---|---|
| Project history, pipeline, constraints, results | `docs/AI_BRIEF.md` |
| One hook finder's internals and per-game status | `docs/HOOK_FINDERS.md`: **one `###` section** (grep its heading), never the whole file |
| How hooks work, events files, recording | `docs/HOOKS.md` |
| An engine/backend Scout doesn't cover yet: achievement APIs, id sources, hook strategy | `docs/ENGINE_ACHIEVEMENT_DATABASE.md`: **one engine's section** (grep its heading), never the whole file |
| PC batch pipeline (`pc/`, `scout_batch`), report schema | `docs/BATCH.md` |
| What players see: buttons, steps, troubleshooting | `../docs/scout.md` |
| What still needs a real console | `docs/console-test-checklist.md` |

Prefer `grep -n` + a ranged read over whole files: `source/hook.cpp` alone is ~6,900 lines (~90k tokens).
For broad "where is X / how does Y work" questions, use the `code-locator` agent (`.claude/agents/`).

## Commands (from the repo root)

- Host tests (~2.5 min): `docker run --rm -v "$PWD":/src -w /src/scout devkitpro/devkita64 sh tests/run.sh`
  (CI job `scout`; `OUT=<dir>` keeps outputs). On a Linux with g++, python3 and zlib: `cd scout && sh tests/run.sh`.
  Without devkitA64 the libnx end-to-end test is skipped; `pip install unicorn` enables the hook-code emulator checks.
- Console build: the app's own `make -j3` (the root Makefile compiles `scout/source`).
- The Scout tab on a PC: `Makefile.host`; `ACH_RUNNING_GAME=<TITLEID>` fakes the running game, `ACH_KEYBOARD=<text>`
  the keyboard. App side tests: `../host/test/test_scout.cpp`.
- Hooks on a real dump: `tests/hook_cli.cpp` (`hook_cli <main_copy.nso> <metadata|-|record|gamemaker|native|events=FILE> <out> <TID> [name] [list.txt]`).
- Corpus regression (owner's local dumps only, never in git): `cd scout && sh tests/corpus.sh <corpus>` vs
  `tests/corpus_baseline.txt`.

## Source map

Console-only (libnx, not in the host tests): the `*_switch.cpp` files, `scout_engine.cpp`, `game_selector.cpp`,
`tnxport.cpp`. The rest of `source/` builds with the host g++ and is covered by `tests/`.

| Area | Files |
|---|---|
| One game's whole analysis, choice of finder, list naming (`analyzeGame`, `nameByNumber`, `psnListFor`, `nativeInstead`, `recordingInstead`); no UI | `scout_engine.cpp` |
| NSO decompress / relocations | `nso.cpp` |
| NCA decrypt, BKTR update patch, compressed RomFS | `nca.cpp`, `keys.cpp`, `romfs.cpp` |
| Strings / ids / engine detection | `scanner.cpp`, `analyzer.cpp`, `engines.cpp` |
| Achievement code in readable scripts (Lua, JS, Ren'Py...): switches, unlock functions; reports only | `scriptscan.cpp` |
| Names of numbered achievements, from the code around the unlocks | `deduce.cpp` |
| Unity metadata (v23-v107) | `il2cpp.cpp` |
| GameMaker bytecode (game.win) | `gmvm.cpp` |
| External lists (Steam, TrueTrophies, `lists/<TID>.txt`) | `reflist.cpp`, `steam.cpp`, `truetrophies.cpp`, `maps_builtin.h` |
| TrophyNX JSON (keeps key order) | `json.cpp` |
| Live game check (`Report`, no UI), memory search, its pages without UI (`update(keys)` / `view()`, `toolview.h`) | `livecheck.cpp`, `memsearch.cpp`, `memscreen.cpp` |
| Events files and recording switch; cheat service (`tests/fake_dmnt.cpp`: a made-up game on a PC) | `eventsfile.cpp`, `dmnt.h`, `dmnt_switch.cpp` |
| SD folders | `sdpaths.cpp` |
| Finder evidence records / observations | `discovery.cpp`, `observe.cpp` |
| PC batch pipeline, list fetchers | `pc/` (stages in `pc/stages.cpp`), `tools/`, `maps/` |
| App side: the only door to the engine; console; PC stand-in; tools | `../include/scoutlink.h`, `../source/scoutlink_switch.cpp`, `scoutlink_host.cpp`, `scoutlink_tools.cpp` |
| App side: screens, per-game state | `../source/ui/ui_scout.cpp`, `ui_scouttools.cpp`, `../source/hookstate.cpp` |

`source/hook.cpp`, by function (grep the name): image `loadImage`, `findModule`, `findGlobalTable` · Unreal
`unrealReflection`, `ueAchievementEnums`, `ueRangeSites` · cave code `appendReport`, `appendMoved`, `pcRelative`,
`planRam` · Unity `make`, `literalArgs`, `addReenable`, `addResync`, `setsFlagByParam`, `spareRoom` · patch room
`codeRegions`, `placeHooks` · events/recording `parseEvents`, `makeEvents`, `eventScore`, `makeRecord`,
`recordedNote` · GameMaker `makeGameMaker`, `gmVmRunner`, `makeGameMakerVM` · native `makeNative`, `sonyTrophy`, `logTextUnlocks`, `magesUnlock`,
`listBuiltInARow`, `demangleFirst` · other platforms' APIs (second search, only when the usual rules find nothing)
`thenPlatforms`, `platformProgressName`, `appendPercentGuard`, `eosCaveCode` · Level-5 32-bit `makeLevel5`, `level5Function`, `verifyLevel5` (rules and A32 cave in `level5.cpp`) ·
TrophyNX list `mergeList`, `unmergeList`, `writeFiles`, `install`, `uninstall` · `hook.txt` `infoText`, `parseInfo` ·
checks `verify`, `verifyImage`, `codeFacts` · update signatures `signHooks`, `retarget`.

An events line whose note ends `@main+0xADDR BUILD16` (made by Tools > Chosen events) hooks that address in that
exact build and the function's name in any other.

## Rules (from the owner; see `docs/AI_BRIEF.md` §6)

- Keys: never print, log or commit key values (`prod.keys`, `title.keys`); names and counts only.
- Never commit game files or dumps: `switch-output/`, `lists/`, `*.nso` stay out of git.
- Pushing needs the owner's explicit yes; never push to `main`.
- Hook changes are judged on the whole corpus table, not one game; `hook::verify` must pass on every patch.
- Cave code may only use x9-x15 at function entry (no stack); mid-function hooks keep x8-x17 and NZCV. The kernel
  zeroes x8-x17 after every `svc`.
- "Tested in-game" only when the owner confirmed it on a console; otherwise say "PC only".

## When adding a feature

1. Code + a host test in `tests/` (wire new files into `tests/run.sh`).
2. Versions are TrophyNX's: `APP_VERSION` in `../include/version.h` and `../Makefile`, and a `../CHANGELOG.md` section.
3. Docs: a `###` section in `docs/HOOK_FINDERS.md` (and the index line in `AI_BRIEF.md` §3) for a finder; a short
   paragraph in `docs/HOOKS.md`; `../docs/scout.md` if buttons or steps changed; a line in
   `docs/console-test-checklist.md` for what needs the console. New UI texts go in every `../romfs/lang/*.json`.
   The `doc-keeper` agent does this from a diff.

## Agents (`.claude/agents/`, written for a session at the repo root)

`code-locator` (where / how, with `file:line`), `test-runner` (tests, pass/fail only), `hook-reviewer` (hook, cave and
patch diffs against the rules above), `doc-keeper` (updates the docs after a change).
