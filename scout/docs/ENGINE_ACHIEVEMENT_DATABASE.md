# TrophyNX — Engine Achievement Database

*A reference for future Scout finders: how each game engine, framework, and
backend service exposes achievements, where the achievement id list lives in
shipped files, what call Scout would hook, and what it would cost to add.*

- Snapshot date: **2026-12-24**
- Scout coverage verified against GitHub `main` of
  [Imp3r1us/TrophyNX](https://github.com/Imp3r1us/TrophyNX) at commit
  `110b6e19504f19cd835b5156c5676f2cd900219c` (2026-12-24T05:51:14Z,
  merge of PR #199), app **0.53.0**, live module **0.42.0**.
  Local checkouts were *not* trusted for this snapshot; they are older
  branches.
- Engine/backend facts were researched from official documentation where
  possible. Anything not confirmed in a source is marked **UNVERIFIED**.
  Statements about how useful a format would be for Scout are labelled
  *[inference]* when no source states them directly.
- No game is named as an example of an engine unless the TrophyNX codebase
  itself or a cited source verifies it.

---

## 1. Purpose and how to use this document

Scout finds achievement unlocks in game code, extracts achievement id lists
from game files, and builds IPS32 hooks. Every new engine raises the same
three questions, and this document answers them in advance so implementation
starts from facts instead of folklore:

1. **Id-list source** — where does the complete list of achievement ids live
   in the shipped files (script literals, a config mapping, an enum, a
   backend definition that never ships)?
2. **Unlock call** — what function, script command, or event action fires at
   unlock time, with what signature, and what does it look like after a
   Switch port has removed the original platform?
3. **Persistent state** — where does the game itself record that an
   achievement was earned (save file, persistent store), for save readers
   and for retroactive unlocks?

How to use it:

- Before writing a finder, read the engine's entry (§5) and the general
  model (§2). Check the entry's **UNVERIFIED** items against a real game
  from the corpus first; do not code against an unverified signature.
- When an engine lands in Scout, update its row in §4 and its entry in §5:
  change the status, note the finder name, the fixture tests, and whether it
  has been validated on console (PC-verified is not console-validated).
- When a corpus game turns out to use an engine not listed here, add an
  entry using the same field layout before writing code for it.
- Effort estimates: **S** = string/marker additions or a small text parser
  with fixture tests; **M** = a new container/script parser or a new hook
  strategy; **L** = a new bytecode/reflection reader or per-title reverse
  engineering. All estimates assume host-side fixture tests and corpus
  regression, per §7.

---

## 2. The general model

### 2.1 Engines delegate achievements

Almost no engine owns an achievement system. The unlock path is nearly
always one of:

- **Platform SDK directly** — Steamworks (`ISteamUserStats::SetAchievement`),
  Epic EOS (`EOS_Achievements_UnlockAchievements`), Xbox Live
  (`XblAchievementsUpdateAchievementAsync`), GOG Galaxy
  (`galaxy::api::IStats::SetAchievement`), Google Play Games, Apple Game
  Center. Scout's generic finder already covers the important ones (§3).
- **An engine plugin/binding wrapping a platform SDK** — GodotSteam's
  `Steam.setAchievement`, Greenworks' `greenworks.activateAchievement`,
  Defold's `steam.user_stats_set_achievement`, SDKBox Play's
  `unlockAchievement`, Steamworks.NET's `SteamUserStats.SetAchievement`.
  The plugin is what an engine entry in §5 mostly documents: its exact
  names are the strings Scout searches for, and its call sites are where
  the ids sit as literals.
- **A backend service** — AccelByte, brainCloud, Hiro, etc. (§6). Only some
  backends have a true client-side unlock call carrying an achievement id;
  several popular ones are statistics-only, which changes the hook strategy
  completely.
- **The game's own wrapper** — an `UnlockAchievement(id)`-style function in
  game code that fans out to whichever platform the build targets. This is
  what survives a Switch port (see §2.2) and what Scout's generic native
  finder, plain-C inference, and recording hooks already exploit.

The rare exceptions with a native achievement concept are Ren'Py
(`achievement.grant`) and GameMaker (`achievement_post_score` family, plus
per-game scripts) — both already relevant to Scout.

### 2.2 Switch-port reality: the stub wrapper

A Switch build has no Steam, no Google Play, no Game Center. Porting houses
typically remove or stub the platform layer, but the game's own call sites
usually remain, because deleting them everywhere is more work than emptying
the wrapper. Scout already depends on this pattern:

> "A GameMaker game's own achievement script (Katana ZERO 1.0.5:
> `trigger_steam_achievement("ACH_CAT")`, an empty stub on Switch): hooked
> by name, like Unity's." — `scout/source/hook.cpp` on `main`, above
> `makeGameMaker`. `scout/docs/HOOK_FINDERS.md` adds that it was tested
> in-game (3/3 achievements recorded by name) and that
> `steam_set_achievement` itself is an empty stub nothing calls.

Consequences for new engines:

- The hook target on Switch is usually **the game's wrapper or the script
  command**, not the platform SDK function. Engine support therefore means
  recognising the wrapper's name/shape in that engine's scripting layer
  (GDScript function, RPG Maker plugin command, TyranoScript tag, Ren'Py
  `achievement.grant`, …), plus extracting the ids it is called with.
- Conversely, a platform SDK symbol surviving in a Switch binary is strong
  evidence precisely because it should not be there — that is why the
  hard-coded Steam/EOS/Xbox cases in the generic finder rank highly.
- *[inference]* For engines with no official Switch export (Ren'Py, RPG
  Maker MV/MZ, TyranoScript, Construct, GDevelop, Clickteam, Solar2D,
  libGDX, Bevy — see entries), a Switch appearance implies a third-party
  runtime or a rewrite. What survives is unpredictable: script/data files
  often ship near-verbatim (good for id extraction), while the unlock path
  may be a native command table (cf. MAGES. in §3) rather than anything
  resembling the desktop plugin. Treat every such engine as
  "verify in corpus" before promising a hook.

### 2.3 The progress-call guard (existing Scout rule)

Many APIs report *progress* rather than unlock: `ReportProgress(id, 0..100)`,
`WriteAchievementProgress`, Game Center `percentComplete`, Play Games
incremental steps. Scout's standing rule, confirmed in `main`
(`hook.cpp:appendPercentGuard`, `hook.h:Target::percent_register`):

- A progress call is hooked **only** with a percent guard in the cave:
  float/double compared against 100.0, integer compared against 100,
  NaN excluded. Below 100, nothing unlocks.
- A progress call whose percentage parameter cannot be read is **refused**,
  never hooked unguarded ("Refused rather than guessed").
- Finders that cannot guard (enum, numeric-id, GameMaker paths) refuse
  progress-shaped names outright.
- `IncrementAchievement` / `RevealAchievement`-style calls are refused:
  an increment is not an unlock, and a reveal is not an unlock. (On `main`
  the explicit refusal sits in the platform pass; in the first pass those
  names fail anyway for lack of an unlock verb. Net effect is identical
  for the canonical names.)
- A `ReportProgress` with no achievement word and no known platform owner
  is not treated as an achievement call at all — it is probably a loading
  bar.

Every engine/backend entry below notes where its API is progress-shaped, so
the guard requirement is visible before implementation.

### 2.4 False-positive risks

- **API names are not ids.** `setAchievement`, `unlock_achievement`,
  `achievement_post_score` and friends must never be harvested as
  achievement ids. Scout's `kApiWords` filter in `analyzer.cpp` exists for
  this; new engines add new API words to it (e.g. `activateachievement`,
  `claimachievement`, `grant`, `awardachievements`).
- **Dynamic id construction.** Ids built by concatenation, format strings,
  or loops over a table will not appear as literals at call sites. The id
  list then has to come from the table/config, or from recording.
- **Remapped ids.** Ren'Py `register(name, steam="...")`, SDKBox
  name→store-id mapping, and backend `achievementCode`s mean the string in
  code and the string on the platform can differ. TrophyNX ids should be
  the ones the game itself uses; the mapping is documentation, not a
  substitute.
- **Server-side definitions.** AccelByte/EOS incremental achievements and
  brainCloud milestones unlock when a stat crosses a threshold; the client
  may contain no unlock call and possibly no id list at all. Absence of an
  unlock symbol is not proof a game has no achievements.
- **Analytics lookalikes.** Firebase's `unlock_achievement` Analytics event
  (§6) logs an unlock that happened elsewhere; hooking it would double-fire
  and miss games that don't log.
- **Dead code.** Desktop plugin code, editor-only functions, and debug/cheat
  menus (`BPE_UnlockAchievement_Debug`-style names) survive into Switch
  builds. Evidence scoring (called-by-game, reachable, non-debug name)
  matters more than name matching alone.

---

## 3. Current Scout coverage snapshot (2026-12-24, `main` @ `110b6e1`)

Dispatch lives in `scout/source/scout_engine.cpp`: Unity/Unreal via
`hook::make`, GameMaker via `hook::makeGameMaker`, everything else via
`hook::makeNative` (or `hook::makeLevel5`), with a native fallback before
the recording hook.

### 3.1 Deep support (id extraction and/or dedicated hook finder)

| Engine / path | What Scout does today | Evidence on `main` |
|---|---|---|
| Unity il2cpp | Ids from `global-metadata.dat` identifiers + string literals, achievement enums, numbered series; hook on methods taking the enum / `System.String` / id-like `System.Int32` / achievement object; emptied classes re-enabled; resync; dead-stub handling | `engines.cpp:scanGameFiles` step 1, `il2cpp.cpp` (metadata v24–31), `hook.cpp:make` |
| Unity Mono | **Id extraction only**: string scan of `/managed/assembly-csharp*` and serialized assets. **No Mono hook finder** — falls back to `makeNative` | `engines.cpp` steps 2/2b, `scout_engine.cpp` |
| Unreal Engine | Reflection in `main`: UENUM achievement enums, UFUNCTION `{name, exec thunk}` pairs, Blueprint `WriteAchievementProgress` with FName pool + 100% guard, C++ queue sites, name-based unlock (0.52.0). `.pak`/`.utoc` **not** read (Oodle/AES) | `hook.cpp:unrealReflection`, `unrealAchievementEnums`, `engines.cpp` step 5 |
| GameMaker YYC | `gml_` function table in `main`; game's own achievement script hooked by name (stub-wrapper pattern, §2.2) | `hook.cpp:makeGameMaker` |
| GameMaker VM/bytecode | Reads GEN8/SCPT/CODE/FUNC/STRG of `data.win`/`game.win` (bytecode 15–17), finds unlock script + ids pushed before each `call`, hooks runner script entry; ids also from STRG chunk | `gmvm.cpp:findUnlockScript`, `hook.cpp:makeGameMakerVM`, `engines.cpp:gameMakerStrings` |
| MonoGame BRUTE ports | C# method table `{L"Name", …, invoke stub}`; managed UTF-16 string objects; ids read from `main` literals | `hook.cpp:managedMethodNames`, native steps 2b/4 |
| Generic native / platform APIs | Exported C++/C symbols, known ids passed as strings, managed string objects, script command tables `{name, handler}`, ids in `main`, log-text unlocks, emptied unlocks, plain-C unlock inference from actual caller arguments | `hook.cpp:makeNative` / `nativeOnce`, `inferPlain` |
| Sony NP Trophy | `sceNpTrophyUnlockTrophy` stubs (named or stripped-anonymous), UNLOCK thread queue, ids `TROPHY_<n>` — for stripped PlayStation ports | `hook.cpp:sonyTrophy` |
| MAGES. | Script command `0x2F` type 1 found structurally in the command table (visual novels) | `hook.cpp:magesUnlock` |
| RE Engine (Capcom) | TDB reflection, **version 71 only** (`kKnown = 71`, explicit refusal otherwise); hook on the `lsr` that sets the award bit | `hook.cpp:reEngine` / `reEngineHook` |
| Level-5 AArch32 | Built-in rules for **one title only** (`0100E5600D446000`); otherwise native path | `hook.cpp:makeLevel5`, `level5.cpp:builtinRules` |

Platform APIs inside the generic finder, precisely:

- **Hard-coded SDK signatures**: Steam flat API
  `SteamAPI_ISteamUserStats_SetAchievement` (id in x1); Epic
  `EOS_Achievements_UnlockAchievements` (options in x1, each id in the
  array hashed, count > 64 refused); Xbox
  `XblAchievementsUpdateAchievementAsync` (id in x2, percent in w3,
  guarded).
- **GOG Galaxy**: no hard-coded case; arrives via demangled C++ symbols
  (`galaxy::api::IStats::SetAchievement`), recognised by `unlockingName`.
- **Google Play / Game Center / GameCircle**: via guarded progress names
  (`reportprogress`, `updateprogress`, `updateachievement`,
  `writeachievementprogress`, `setachievementprogress`,
  `reportachievementprogress`, `setprogress`), requiring an achievement
  word or a known platform owner.
- **Ubisoft/Uplay, Oculus/Meta Quest, Huawei, Battle.net, Rockstar,
  Kongregate, Newgrounds, RetroAchievements, itch.io** (plus
  xbl/xsapi, googleplay/playgames/gpgs, gamecenter/gamekit, gamecircle,
  amazon): **owner-name recognition only** (`hook.cpp:otherPlatform`,
  `kMore` list). An unlock owned by such a backend is kept only if called
  by game code, at lowered rank, and only in a second pass after the
  first-pass rules find nothing. There are no per-platform SDK signatures
  for these in the code. First-pass owners (`kOther`): steam, xbox, gdk,
  ps3/ps4/ps5, vita, playstation, psn, gog, galaxy, epic, eos, origin,
  stadia, uwp, winplatform, windows, orbis, prospero, sony, scenp.
- **Plain-C inference**: a C function whose name unlocks + achievement word,
  id inferred from what callers actually pass (string literal or constant
  in x0–x3 written since the previous call); ambiguous = discarded.

### 3.2 Detected only (markers, no dedicated finder)

Markers are case-sensitive substrings in `main` strings
(`analyzer.cpp:kEngineMarkers`) plus romfs file names
(`engines.cpp:detectEnginesFromFiles`). None of these has a finder in
`hook.cpp`; they fall back to `makeNative` + the generic readable-script
scanner `scriptscan.cpp` (`.js/.mjs/.ts/.lua/.py/.gd/.hx/.nut/.as/.rb`),
which extracts ids/functions/switches from loose script files.

| Engine | Exact markers on `main` | Beyond the marker |
|---|---|---|
| Godot | `"Godot Engine"`, `"GDScript"`; file `*.pck` | `.pck` string-scanned (256 MB cap); `scriptscan` reads loose `.gd`, and those in `.pck` (formats 1-4) and Seaven Studio's `.hvp`; compiled or encrypted scripts are not read. A hook only through the native finders, refused when the scripts skip it on Switch |
| Ren'Py | `"renpy"`; files `*.rpa`, `*.rpyc` | `scriptscan` reads `.rpy`/`.rpym`/`.py`; `.rpa` counted "archive not opened", `.rpyc` not read |
| RPG Maker | `"RPG Maker"`, `"rpg_core"`; `/data/system.json` under a path containing `www` | `reader_guess = "rpgmaker"`; `scriptscan` reads `.js`, with a `js/plugins.js` special case |
| Cocos2d-x | `"cocos2d"` | Nothing else |
| Clickteam Fusion | `"Clickteam"` | Nothing else |
| Defold | `"Defold"` | Nothing specific (generic Lua via `scriptscan` if loose `.lua`) |
| LÖVE | `"love.graphics"` → "LOVE (Lua)" | `.love` counted as unopened archive; loose `.lua` scanned |
| Haxe (hxcpp) | `"hxcpp"` → "Haxe (hxcpp)" | `scriptscan` reads `.hx` |
| Lua scripting | `"lua_pcall"` | `scriptscan` Lua tokenizer |
| Easy Save 3 | `"ES3Defaults"`, `"ES3Settings"`, `"Easy Save 3"` | `reader_guess = "es3"` (save reading, not a Scout hook) |

For comparison, deep engines' markers in the same tables: Unity `il2cpp` /
`UnityEngine.` / `Unity Technologies` + `/global-metadata.dat`,
`/managed/assembly-csharp.dll`; Unreal `/Script/Engine`,
`/Script/CoreUObject`, `++UE4+`, `++UE5+` + `*.pak`, `*.utoc`; GameMaker
`YoYo Games`, `gml_Script`, `YYGML` + `/data.win`, `/game.win`.

### 3.3 Absent entirely

Case-insensitive grep over all 69 files in `scout/source/` plus
`scout/docs/HOOK_FINDERS.md` and `docs/scout.md` (with variants such as
`c2runtime`, `c3runtime`, `.ink`, `yarnspinner`): **Construct, GDevelop,
TyranoScript, Solar2D/Corona, libGDX, Bevy, Ink, Yarn Spinner, SRPG Studio,
Wolf RPG Editor, KiriKiri, PlayFab, AccelByte, LootLocker, Nakama,
Beamable** — no marker, no finder, no mention. (Only false positives:
`Z_Construct_UFunction_Foo` from Unreal UHT, and "ink" inside
link/sink/linked.)

Absence is nominal, not absolute: a Construct/GDevelop/TyranoScript game
shipping readable JS, or a Solar2D game shipping readable Lua, can
incidentally pass through `scriptscan` and `makeNative`. Nothing recognises
or treats them specifically.

### 3.4 Corrections to older-tree assumptions

Anyone working from an older checkout should note:

1. **Unity Mono has no hook finder** — id extraction by string scan, then
   generic native fallback.
2. **Four deep paths exist that older summaries miss**: Sony NP Trophy,
   MAGES., RE Engine (TDB v71 only), Level-5 AArch32 (one title).
3. **Godot/Ren'Py/RPG Maker/Lua/Haxe are slightly more than detection** —
   `scriptscan` extracts from readable scripts — but still have no hook.
4. **Third-party platforms** (Ubisoft, Oculus, Huawei, …) are owner-name
   recognition in a second pass, not SDK finders.
5. Increment/Reveal refusal has the implementation nuance in §2.3.

---

## 4. Summary: not-yet-deep engines at a glance

Priority assumes Switch catalogue relevance × extraction reliability ÷
effort. It is a planning order, not a promise; §8 lists what to verify in
the corpus before committing to it.

| Engine | Id-list source | Unlock signature to recognise | Effort | Priority |
|---|---|---|---|---|
| Ren'Py | `achievement.grant/register` literals in `.rpy`/`.rpyc` inside `.rpa` | `achievement.grant(name)`, `achievement.progress(name, n)` | M | **P1** |
| Godot | GDScript/C# literals in `.pck` (`.gdc`, `.scn`, assemblies) | `Steam.setAchievement(name)` + `storeStats()`; game wrapper | M–L | **P1** |
| RPG Maker MV/MZ | Event-command parameters in `data/*.json`, plugin JS | `greenworks.activateAchievement(id)`, plugin commands | M | P2 |
| TyranoScript | `[tag]` parameters in `data/scenario/*.ks` | Developer-defined tag → `greenworks.activateAchievement` | S–M | P2 |
| SRPG Studio | Script/plugin JS in `data.dts` | `root.getSteamManager().setAchievement('apiname')` | M | P2 |
| Cocos2d-x / Creator | `sdkbox_config.json` name→id map; JS literals | `sdkbox::PluginSdkboxPlay::unlockAchievement(name)`; `sdkhub.getUserPlugin().unlockAchievement(params)` | S–M | P3 |
| Defold | Lua string constants in `game.arcd` resources | `steam.user_stats_set_achievement(name)` | M | P3 |
| Construct 2/3 | Action parameters in `data.json` / runtime JS | Greenworks "Activate achievement"; Steamworks plugin `unlockAchievement(id)` | S–M | P3 |
| GDevelop | Action parameters in exported JS/JSON | `Steamworks::ClaimAchievement` (action "Claim achievement") | S–M | P3 |
| Clickteam Fusion | Event action parameters inside CCN chunks | Steamworks object actions (exact names UNVERIFIED) | L | P4 |
| Haxe (OpenFL/Kha/Heaps) | `.hl` string table; native literals (hxcpp/HL-C) | `Steam.setAchievement(...)` (SteamWrap) | M | P4 |
| LÖVE | `.lua` literals inside `.love` zip | `Steam.userStats.setAchievement(name)` (luasteam) | S | P4 |
| Solar2D | Lua bytecode constants in `resource.car` | `gpgs.achievements.unlock({achievementId=...})`; `gameNetwork.request("unlockAchievement", ...)` | M | P4 |
| libGDX | Java/Kotlin string constants, asset JSON | `gsClient.unlockAchievement(id)` (gdx-gamesvcs) | M | P4 |
| MonoGame/FNA (non-BRUTE) | .NET IL metadata + user strings | `SteamUserStats.SetAchievement(name)`; `new Achievement(name).Trigger()` | M | P3 |
| Bevy / Rust | Native string literals | `client.user_stats().achievement(name).set()` (steamworks-rs) | S–M | P4 |
| Ink / Yarn / Twine | No ids — knots/variables/commands only | None native; host game unlocks | S (detection) | P4 |
| KiriKiri / NScripter / Artemis / VN Maker / Wolf RPG | Scenario text after archive unpacking | None standard (UNVERIFIED per engine) | M–L each | P4 |
| Proprietary (RE Engine beyond v71, MT Framework, Source, Creation, REDengine, id Tech, Frostbite, Decima, Fox, Dragon, Katana…) | Code literals / proprietary tables / backend only | Platform SDK or game wrapper | L each | Last |

Backend services are summarised separately in §6.1; the cheap win there
(adding backend names as known platform owners) is P1 alongside Ren'Py.

---

## 5. Per-engine entries

Field layout per entry: **Detection** · **Achievement mechanism** ·
**Id-list source** · **Save/persistent state** · **Scout hook strategy** ·
**Effort / Switch relevance** · **Sources**.

### 5.1 Ren'Py — P1

- **Detection**: `game/` folder with `.rpy`/`.rpyc`; `*.rpa` starting
  `RPA-3.0 ` or `RPA-2.0 `; `renpy/` package; strings `achievement.grant`,
  `achievement.register`, `config.steam_appid`; `RENPY RPC2` magic in
  `.rpyc`. Scout today: `"renpy"` marker, `*.rpa`/`*.rpyc` file detection,
  `scriptscan` over loose `.rpy`/`.rpym`/`.py` only.
- **Achievement mechanism**: the only engine here besides GameMaker with a
  native achievement module. Exact API (official docs):
  `achievement.register(name, **kwargs)` (optional; kwargs `steam` =
  Steam-side name if different, `stat_max` = stat value at which it
  unlocks, `stat_modulo`), `achievement.grant(name)`,
  `achievement.has(name)`, `achievement.clear(name)`,
  `achievement.clear_all()`, `achievement.progress(name, complete)`
  (integer units; requires `stat_max`), `achievement.get_progress(name)`,
  `achievement.sync()`, screen action `achievement.Sync()`,
  `achievement.steam_position`, `define config.steam_appid = ...`.
  Low-level `achievement.steam` namespace (only when Steam support is
  installed and initialised; it is *not* bundled by default):
  `grant_achievement(name)`, `clear_achievement(name)`,
  `get_achievement(name)`, `list_achievements()`,
  `indicate_achievement_progress(name, cur, max)`,
  `get_int_stat`/`set_int_stat`, `get_float_stat`/`set_float_stat`,
  `retrieve_stats()`, `store_stats()`; `achievement.steamapi` is a ctypes
  Steamworks binding. Default state store is the persistent file; with
  Steam support it syncs automatically.
- **Id-list source**: string literals passed to
  `grant`/`has`/`progress`/`register`/`clear` in `.rpy` source or `.rpyc`
  compiled scripts, usually inside `.rpa` archives. Formats:
  - `.rpa`: header `RPA-3.0 ` + 16 hex index offset + space + 8 hex XOR
    key; `RPA-2.0 ` has no key; v1 uses a separate `.rpi` index. Index =
    zlib-compressed pickle dict `{path: [(offset, length[, prefix])]}`,
    offset/length XORed with the header key in v3. Obfuscation, not
    encryption. Default name `archive.rpa`.
  - `.rpyc`: magic `RENPY RPC2`, 12-byte slot records, zlib-compressed
    pickle of the Ren'Py AST, MD5 of source appended; legacy files are a
    bare zlib stream. Not Python bytecode. Decompilers exist (unrpyc).
  - Caveats: ids may be built dynamically or held in Python lists/dicts,
    so call-site scanning alone can miss some; `register(..., steam="...")`
    means two names exist — harvest both, key on the local name.
  - **Security note for tooling**: unpickling RPA indexes, `.rpyc`, or saves
    is code execution. A Scout-side parser needs a restricted unpickler
    that only materialises strings/lists/dicts/tuples and known AST node
    shapes, or a hand-written pickle opcode walker that extracts strings
    without constructing objects. *[inference: opcode walker is the safer
    fit for on-console use.]*
- **Save/persistent state**: slots `1-1-LT1.save`, `auto-*.save`,
  `quick-*.save` are ZIPs containing pickled state, screenshot, JSON
  metadata, version, and (7.6+/8.1+) signatures. The `persistent` file
  (no extension) is a zlib-compressed pickle and holds achievement state
  by default — a save reader target for retroactive unlocks, with the same
  unpickling warning.
- **Scout hook strategy**: *[inference]* Two layers. (1) Id extraction:
  RPA reader + restricted `.rpyc` string harvest + existing `scriptscan`
  for loose scripts; rank literals by proximity to
  `grant`/`register`/`progress` names. (2) Live hook: on Switch there is
  no official Ren'Py export (desktop/mobile/web only), so ports run a
  third-party runtime or a rewrite; the hookable point is whatever
  implements `achievement.grant` there — a Python-level function if
  CPython is embedded, a native command otherwise. That cannot be
  designed from docs; it needs a corpus specimen. The id list + persistent
  reader are valuable even before the live hook exists.
- **Effort / Switch relevance**: M for extraction + persistent reader;
  live hook unknown until a specimen is examined. Switch relevance: high
  for visual novels as a class, but per-title runtime variance is the
  risk.
- **Sources**: [Ren'Py achievement docs](https://www.renpy.org/doc/html/achievement.html) ·
  [RPA format](https://reverseengineering.wiki/index.php/Format:Ren%27Py_RPA_archive) ·
  [RPYC format](https://reverseengineering.wiki/index.php/Format:Ren%27Py_RPYC) ·
  [save/load/rollback](https://nightly.renpy.org/doc/save_load_rollback.html) ·
  [security/persistent](https://nightly.renpy.org/doc/security.html)

### 5.2 Godot — P1

- **Detection**: `*.pck` with `GDPC` magic, or an executable ending in the
  GDPC trailer; `project.binary`; `.godot/` paths inside the pack;
  `*.gdc` (`GDSC` magic), `*.gd.remap`, `*.scn`/`*.res` (`RSRC`/`RSCC`),
  `*.gdextension`; strings `Godot Engine`, `GDScript`, `res://`, `user://`,
  `setAchievement`, `storeStats`. Scout today: two string markers, `*.pck`
  detection, blind `.pck` string scan (256 MB cap), loose `.gd` via
  `scriptscan`.
- **Achievement mechanism**: Godot has no built-in achievement system.
  The standard path is **GodotSteam** (GDExtension/module, `Steam`
  singleton). Exact names: `Steam.setAchievement(achievement_name)` → bool
  (in-memory only; `storeStats()` uploads and fires the overlay popup;
  false if the API name doesn't exist in the Steamworks backend),
  `Steam.storeStats()`, `Steam.clearAchievement(name)`,
  `Steam.getAchievement(name)` → `{ret, achieved}`,
  `Steam.getAchievementName(index)` with `getNumAchievements` for
  enumeration, `Steam.getAchievementDisplayAttribute(name, key)`
  (`name`/`desc`/`hidden`), `Steam.getAchievementIcon(name)`,
  `Steam.indicateAchievementProgress(name, current, max)`, stat calls
  `Steam.setStatInt` / `Steam.setStatFloat` / `Steam.getStatInt`
  (parameter lists for the getters **UNVERIFIED** here), init via
  `steamInitEx()` (exact signature **UNVERIFIED** here). Older GodotSteam
  (< 3.26/4.9) required `requestCurrentStats` first; 3.28/4.14+ sync at
  boot.
  Other backends: **EOSG** (unofficial EOS GDExtension) with high-level
  `HAchievements.unlock_achievement_async("first_win")` and low-level
  `achievements_interface_unlock_achievements` /
  `achievements_interface_query_definitions` /
  `achievements_interface_query_player_achievements`; **AccelByte** has an
  official Godot SDK (GDScript, Godot 4.4+, `addons/accelbyte_sdk`,
  `AccelByteSDK`; a native GDExtension wrapper has also been announced) —
  achievements supported, exact Godot unlock function name **UNVERIFIED**
  (see §6); **PlayFab** only via community addon (`Structed/godot-playfab`),
  no official SDK, achievement API name **UNVERIFIED** — and PlayFab has no
  achievements service anyway (§6).
- **Id-list source**: literals in game code inside the `.pck`:
  - `.pck` format: magic `GDPC` (`0x43504447`), pack format version,
    engine version, flags (v2+: directory encrypted / relative file base /
    sparse bundle), file base (v2+), directory offset (v3+, directory
    after file data), reserved words. Directory: file count, then per file
    padded path (`res://...` pre-4.4, relative from 4.4), offset, size,
    MD5, flags (encrypted / removal). Embedded packs append to the
    executable with a trailer (size + `GDPC`). Godot 3 era = format ≤2
    with directory after header; Godot 4.x = v3 directory at end; v4 is
    newer (4.5+ per one source, salt field when encrypted+sparse) — exact
    version↔release mapping beyond that is partially **UNVERIFIED**; read
    fields from the file. Optional AES-256 encryption with the key compiled
    into export templates (`SCRIPT_AES256_ENCRYPTION_KEY`); default export
    encrypts nothing.
  - GDScript: exported `.gdc` is a binary token stream (magic `GDSC`,
    tokenizer version 12–13 for Godot 3, 100 = 4.3, 101 = 4.5; identifier
    table XOR `0xB6`; Variant-encoded constants). Not VM bytecode;
    decompilable to near-source. `.gde` is the encrypted variant;
    `.gd.remap` redirects `res://x.gd` → `x.gdc`. Godot 4.0–4.2 exported
    plain-text `.gd`; binary tokens returned as an export option in 4.3.
  - Scenes/resources: text `.tscn`/`[gd_scene format=3]` and `.tres`;
    binary `.scn`/`.res` (`RSRC`, or `RSCC` block-compressed). Exports
    convert text resources to binary with `.remap` files pointing into
    `.godot/exported/...`. `project.godot` becomes `project.binary`.
    Achievement tables defined as Resources or dictionaries in scenes are
    harvestable from these.
  - C#/.NET: shipped as .NET assemblies; ids in IL strings (same
    extraction problem as Unity Mono / MonoGame, §5.14). Godot 4 C# cannot
    export to web; Android/iOS experimental from 4.2.
  - GDExtension: native libraries described by `.gdextension` (Godot 4;
    replaces Godot 3 GDNative `.gdnlib`). GodotSteam/EOSG ship this way —
    ids live in the calling GDScript/C#, not necessarily in the extension.
- **Save/persistent state**: no mandated format. Saves go to `user://`;
  official tutorial uses JSON lines in `user://savegame.save`;
  alternatives are `ConfigFile` (INI-like, preserves Variant types),
  `FileAccess.store_var/get_var` binary, or custom Resources via
  `ResourceSaver`. Encryption possible (`FileAccess.open_encrypted*`,
  `ConfigFile.save_encrypted_pass` — exact names partially
  **UNVERIFIED**). Per-game save reading only.
- **Switch-port reality**: upstream Godot has no console exports (NDA
  SDKs). **W4 Games** sold **W4 Consoles** middleware/export templates
  (PS5, Xbox Series, Switch; Godot 4.3+); on 2026-12-04 the technology
  was donated to the Godot Foundation with a planned free release to
  platform-authorized developers, rollout during 2027, PS5/Xbox first and
  Switch in progress (secondary reporting; see sources). Whether
  GodotSteam code is stubbed in W4 Switch builds is **UNVERIFIED** — no
  source states it. *[inference]* The `Steam` singleton cannot exist on
  Switch, so either the game's wrapper remains as a stub (hookable, cf.
  §2.2) or achievement calls were ifdef'd out at export (only id
  extraction + recording remain). Which one happens is a corpus question,
  and the single most important thing to verify before designing the hook.
- **Scout hook strategy**: *[inference]* Stage 1 (extraction): real PCK
  directory parser → file inventory → harvest `.gdc` identifier/constant
  tables, `.scn`/`.res` strings, loose `.gd`, C# assembly strings; rank
  literals near `setAchievement`/`unlock_achievement`/`achievement`
  identifiers. This alone beats the current blind 256 MB scan and gives
  correct file attribution. Stage 2 (hook): depends on the stub question
  above — candidates are the game's GDScript wrapper function (needs
  GDScript VM call-site understanding), a native GDExtension-shaped stub,
  or recording-only. Do not commit to stage 2 without a specimen.
- **Effort / Switch relevance**: M for stage 1, M–L overall. Relevance
  growing: Godot's Switch catalogue is expanding and the W4 donation
  lowers the porting barrier further.
- **Sources**: [GodotSteam user stats](https://godotsteam.com/classes/user_stats/) ·
  [GodotSteam stats & achievements tutorial](https://godotsteam.com/tutorials/stats_achievements/) ·
  [PCK format](https://reverseengineering.wiki/index.php/Format:Godot_PCK) ·
  [GDScript binary tokens](https://reverseengineering.wiki/index.php/Format:GDScript_binary_tokens) ·
  [binary resources](https://reverseengineering.wiki/index.php/Format:Godot_binary_resource) ·
  [script encryption key](https://docs.godotengine.org/en/stable/engine_details/development/compiling/compiling_with_script_encryption_key.html) ·
  [GDExtension](https://docs.godotengine.org/en/4.4/tutorials/scripting/gdextension/what_is_gdextension.html) ·
  [saving games](https://docs.godotengine.org/en/4.6/tutorials/io/saving_games.html) ·
  [EOSG](https://github.com/3ddelano/epic-online-services-godot) ·
  [AccelByte Godot SDK](https://docs.accelbyte.io/gaming-services/getting-started/setup-game-sdk/godot-sdk/) ·
  W4 donation reporting: [indietooling](https://indietooling.com/posts/godot-console-exports-w4-donation),
  [reasoncore](https://reasoncore.dev/post/w4-games-donates-its-godot-console-ports-to-the-godot-foundation)

### 5.3 RPG Maker MV/MZ (and older RPG Maker) — P2

- **Detection**: MV — `www/js/rpg_core.js`, `www/index.html`,
  `Game.rpgproject`; MZ — `js/rmmz_core.js` at game root (no `www/`),
  `.rmmzproject`; both — `js/plugins.js` defining `$plugins`,
  `data/System.json`, NW.js `package.json`; strings
  `greenworks.activateAchievement`, `OrangeGreenworks.activateAchievement`,
  `steamworks activateachievement`, `client.achievement.activate`.
  Scout today: `"RPG Maker"` / `"rpg_core"` markers, `/data/system.json`
  under `www`, `reader_guess = "rpgmaker"`, `scriptscan` over `.js` with a
  `plugins.js` case. Note the current file marker requires `www`, so MZ
  layout (root-level `data/`) is not file-detected — a one-line fix.
- **Achievement mechanism**: no native Steam support in MV/MZ (Steamworks
  docs list RPG Maker MV native support as absent, third-party
  Greenworks). Integration is NW.js native modules:
  - **Greenworks** (Greenheart Games): `greenworks.initAPI()`,
    `greenworks.activateAchievement(achievement, success_callback,
    [error_callback])` (internally SetAchievement + StoreStats),
    `greenworks.clearAchievement(...)`, `greenworks.getAchievement(...)`,
    `greenworks.getAchievementNames()`, `greenworks.getNumberOfAchievements()`,
    `greenworks.indicateAchievementProgress(achievement, current, max)`,
    `greenworks.setStat`, `greenworks.getStatInt/getStatFloat`,
    `greenworks.storeStats()`, `greenworks.resetAllStats`. Needs matching
    NW.js version, `greenworks.js`, `lib/greenworks-*.node`, Steam SDK
    library, and `steam_appid.txt` (some guides say `appid.txt` — filename
    varies).
  - **steamworks.js** (Ceifa): `const client = steamworks.init(appId)`,
    `client.achievement.activate('ACHIEVEMENT')` → bool,
    `client.achievement.clear(name)`, `client.localplayer.getName()`.
  - **OrangeGreenworks.js** (Hudell, MV plugin):
    `OrangeGreenworks.activateAchievement('ACHIEVEMENT_NAME')`, plus
    `clearAchievement`, `getAchievement`, `getNumberOfAchievements`,
    `activateGameOverlay('Achievements')`. Ids are string literals in
    event Script Calls.
  - **Steamworks MV** (VisuStella/Yanfly): plugin commands such as
    `steamworks activateachievement THE_BEST_ACHIEVEMENT_EVER` (aliases
    include `giveachivement` [sic], `grantachievement`),
    `steamworks numofachievements 7`; clear-alias list **UNVERIFIED**.
    Wrapper over Greenworks. A VisuStella "Steamworks MZ" equivalent was
    not found — **UNVERIFIED / likely does not exist under that name**;
    MZ games typically hand-roll a Greenworks wrapper, e.g. an event
    Script Call `UnlockAchievement("YourAchieveName")`.
- **Id-list source**: there is no central list. Ids live in event command
  parameters inside `data/MapNNN.json` and `data/CommonEvents.json`
  (Script Call / Plugin Command strings) and in `js/plugins/*.js`.
  Extraction = parse the JSON event lists and plugin files, harvest
  string arguments to the calls above. Layout: MV under `www/`
  (`js/rpg_*.js`, `js/plugins.js`, `js/main.js`, `js/plugins/<name>.js`,
  `data/*.json`, `img/`, `audio/`, `save/`); MZ same idea at root with
  `js/rmmz_*.js`. `js/plugins.js` is a `$plugins` array of
  `{name, status, parameters}`; plugin files carry a `/*:` header
  (`@plugindesc`, `@param`; MZ `@command` registration details
  **UNVERIFIED** here). `data/System.json` holds config including the
  asset `encryptionKey` in cleartext when encryption is on; encrypted
  assets (MV `.rpgmvp/.rpgmvo/.rpgmvm`, MZ `.png_/.ogg_/.m4a_`) only
  obfuscate media — JS/JSON stay readable unless third-party obfuscation
  was applied.
- **Save/persistent state**: MV `www/save/fileN.rpgsave`,
  `global.rpgsave`, `config.rpgsave` = LZString `compressToBase64` of JSON
  (JsonEx `@c`/`@r` keys); browser builds use localStorage. MZ
  `save/fileN.rmmzsave` (`file0` = autosave), `global.rmmzsave` =
  zlib/pako-compressed JSON. Both are save-reader friendly; achievement
  state, if tracked locally at all, would be in switches/variables or
  plugin data.
- **Switch-port reality**: no official MV/MZ Switch export documented;
  console versions need a third-party runtime/port. Whether achievement
  calls survive as stubs is **UNVERIFIED**.
- **Scout hook strategy**: *[inference]* Extraction first (JSON event
  parser + plugin scan; MZ detection fix). Live hook depends on the port
  runtime: if JS ships readable, the wrapper/plugin-command name is the
  recording/hook vocabulary; a native runtime may expose a command table
  like MAGES. Specimen needed.
- **Effort / Switch relevance**: M. Relevance high as a class (large
  Switch RPG/VN catalogue from this toolchain), same per-title runtime
  caveat as Ren'Py.
- **Older RPG Maker**: VX Ace (RGSS3, Ruby 1.9.2) `Data/*.rvdata2`,
  archive `Game.rgss3a`; VX (RGSS2) `.rvdata`/`Game.rgss2a`; XP (RGSS1)
  `.rxdata`/`Game.rgssad`. Data and saves are Ruby Marshal streams;
  `Data/Scripts.rvdata2` is a Marshal array of
  `[id, name, zlib-compressed Ruby source]` — full script source
  recoverable. Saves `Save01.rvdata2` beside `Game.exe`. Steam
  achievements on VX Ace via cyanic's integration (`SteamUserStatsLite`:
  `steam.set_achievement 'YOUR_ACH_ID_HERE'`, `steam.update`,
  `steam.set_stat 'ID', 100`; needs `steam_api.dll` in project root) or
  the older Alistel.dll (`Win32API.new("Alistel.dll",
  "steam_sync_achievement", ...)`). XP-specific named script
  **UNVERIFIED**. Switch relevance low; document for completeness, do not
  prioritise.
- **Sources**: [Greenworks Steam info APIs](https://github-wiki-see.page/m/greenheartgames/greenworks/wiki/Steam-Info-APIs) ·
  [steamworks.js guide](https://steamworks.hagicode.com/guide/getting-started/) ·
  [OrangeGreenworks tutorial](https://forums.rpgmakerweb.com/threads/steam-integration-and-achievements-tutorial-tested-on-mv.175030/) ·
  [Steamworks MV](http://www.yanfly.moe/wiki/Steamworks_MV) ·
  [MZ Greenworks guide](https://forums.rpgmakerweb.com/threads/solved-with-guide-need-help-setting-steam-achievements-for-rmmz-game.171374/) ·
  [Steamworks SDK engine table](https://partner.steamgames.com/doc/sdk/api) ·
  [RPG Maker formats](https://reverseengineering.wiki/index.php?title=Library:RPG_Maker&oldid=6466) ·
  [save formats](https://saveeditorhub.com/guides/rpg-maker-save-files/) ·
  [cyanic's VX Ace integration](https://forums.rpgmakerweb.com/threads/cyanics-steam-achievements-integration.50640/)

### 5.4 TyranoScript / TyranoBuilder — P2

- **Detection**: `tyrano/` + `data/scenario/first.ks` +
  `data/system/Config.tjs`; strings `tyrano.plugin.kag.tag`,
  `greenworks.activateAchievement`. Scout today: absent.
- **Achievement mechanism**: no native achievement/Steam system in
  official feature lists (PC/Mac/browser exports; mobile via third-party
  conversion). Steam is DIY through Greenworks in an NW.js/Electron
  shell: the developer defines a custom tag, e.g.
  `tyrano.plugin.kag.tag.activate_achievement = { pm:{name:""},
  start:function(pm){ greenworks.activateAchievement(pm.name, ...) } }`,
  then writes `[activate_achievement name=...]` in scenario files. The
  tag name is developer-chosen, not standard — Scout must discover it
  from the plugin/tag definitions, not hard-code it.
- **Id-list source**: plaintext scenario files `data/scenario/*.ks`
  (KAG-style `[tag]`, `@command`, `*label`, `#Speaker`), plus
  `data/others/plugin/` JavaScript loaded via `[plugin name=...]`.
  Layout: `index.html`, `tyrano/` (engine JS, `tyrano/plugins/kag/kag.js`,
  save/load/menu HTML), `data/` (`scenario/`, `system/Config.tjs`,
  `bgimage/ fgimage/ bgm/ sound/ video/ image/ others/`). Desktop builds
  may pack everything into Electron `resources/app.asar` or an NW.js
  package — an asar reader may be needed before the `.ks` scan.
- **Save/persistent state**: `.sav` files containing JSON game state
  (`f.*` game variables, `sf.*` system/global, `tf.*` temporary, not
  saved); browser builds use localStorage. Exact `.sav` schema beyond
  "JSON" is **UNVERIFIED**.
- **Switch-port reality**: no official Switch export documented;
  **UNVERIFIED** beyond that.
- **Scout hook strategy**: *[inference]* Detection markers + `.ks` tag
  parameter harvest, with tag-name discovery from `tyrano.plugin.kag.tag.*`
  definitions whose body mentions `activateAchievement`/`achievement`.
  Live hook is runtime-dependent, as with Ren'Py/RPG Maker.
- **Effort / Switch relevance**: S–M for detection + extraction. Relevance
  meaningful for Switch visual novels.
- **Sources**: [TyranoBuilder](https://tyranobuilder.com/) ·
  [Tyrano + Steam tutorial](https://ssshooter.com/en/2020-06-11-tyrano-tutorial-5/) ·
  [Tyrano project layout](https://ssshooter.com/en/2019-09-02-tyrano-tutorial-1/)

### 5.5 Other VN / SRPG engines (brief) — P2–P4

- **SRPG Studio** — P2, the exception with native support: the Steam
  edition takes an APPID in Steam Settings and outputs `steam_appid.txt`
  + `steam_api.dll`; unlock via Execute Script event command
  `root.getSteamManager().setAchievement('apiname')` (exact name
  verified). Files: `game.exe` + `data.dts` (signature `SDTS`, encrypted
  archive containing project data/scripts, `project.dat` payload),
  `runtime.rts`, loose `Script/*.js`, `Plugin/*.js`, project `.srpgs`.
  Save format **UNVERIFIED**. Scout today: absent. Effort M (SDTS reader
  is the work; loose JS is free). Source:
  [Steam announcement](https://store.steampowered.com/news/posts/?feed=steam_community_announcements&appids=857320&enddate=1623048950).
- **KiriKiri / KAG** — no native Steam achievements; native plugins are
  DLL/`.tpm` loaded into the TJS2 VM, so Steam means a custom plugin;
  specific achievement plugin/API **UNVERIFIED**. Files: `.xp3` archives
  (magic `58 50 33 0D 0A 20 0A 1A 8B 67 01`, per-entry zlib, optional
  per-game XOR/plugin encryption, `patch.xp3` overrides) containing
  plaintext `.ks` scenarios and `.tjs` scripts, `startup.tjs`. Save
  format **UNVERIFIED**. Effort M (XP3 reader) for extraction; hook
  unknown. Source: [XP3](https://fileformats.archiveteam.org/wiki/XP3).
- **NScripter / ONScripter** — no native achievements; ONScripter is an
  open-source clone, Steam would require engine modification; standard
  approach **UNVERIFIED**. Files: `0.txt`/`00.txt` (Shift-JIS plaintext)
  or obfuscated `nscript.dat`, assets in `arc.nsa`/`arc.sar`, `ons.ini`.
  Save format **UNVERIFIED**. Source:
  [ONScripter dev](https://kaisernet.org/onscripter/dev/index.htm).
- **Artemis Engine** (iMel/Mikage) — Lua-based; no documented native
  Steam achievement API (**UNVERIFIED**). Files: `.pfs` archives
  (PF8/PF6/PF2, `root.pfs`, numbered overrides `root.pfs.NNN`) containing
  `.ast` Lua-table scenarios, `.txt` scenarios, compiled `ASB` binary
  scenarios. Save format **UNVERIFIED**. Source:
  [Artemis formats](https://runetranslate.com/engines/artemis).
- **Visual Novel Maker** (Degica) — HTML5 engine, NW.js originally,
  Electron from the 2022 update. No documented native Steam achievement
  feature (**UNVERIFIED**); Greenworks/steamworks.js-style DIY is
  plausible but not verified. Package: `Game.exe`, `index.html`,
  `package.json`, `data/`, `resources/`, `Game.vnproject`. Save format
  **UNVERIFIED**. Source:
  [create game package](https://asset.visualnovelmaker.com/help/Create_Game_Package.htm).
- **Wolf RPG Editor (Woditor)** — no documented native Steam achievement
  integration (**UNVERIFIED**; closed DxLib-based `Game.exe`). Files:
  `Data/` (`CommonEvent.dat`, `SysDatabase.dat`, `UserDatabase.dat`,
  `Game.dat`, maps `.mps`) or encrypted `Data.wolf`/`BasicData.wolf`.
  Saves `Save/SaveData01.sav`, custom binary; Pro mode ChaCha20+LZ4.
  Sources: [Wolf RPG formats](https://docs.rhi.zone/reincarnate/targets/wolfrpg.html).

Common thread: for all of §5.5 except SRPG Studio, extraction is an
archive reader + scenario-text scan, and the live hook is a per-port
unknown. Add detection markers cheaply; build parsers only when the corpus
shows the engine (§8).

### 5.6 Cocos2d-x / Cocos Creator — P3

- **Detection**: `sdkbox_config.json`, `.sdkbox_packages.json`,
  `PluginSdkboxPlay` / `SDKBOX_CORE` strings, `com/sdkbox/plugin/...`
  class names, `.jsc` files, `cocos2dVersion()` string, plist atlases.
  Scout today: `"cocos2d"` marker only.
- **Achievement mechanism**:
  - **SDKBox Play (C++)**: `sdkbox::PluginSdkboxPlay::unlockAchievement("achievement1")`.
    The argument is the logical *name* from `sdkbox_config.json`, not the
    store id. Sign-in must be checked by the game first. The JS/Lua
    binding spelling `sdkbox.PluginSdkboxPlay.unlockAchievement(...)` is
    **UNVERIFIED** (related JS names `showAchievements`,
    `loadAchievements`, `getMyScore` are attested; confirm unlock against
    the SDKBox header for the version in hand).
  - **`sdkbox_config.json`**: per-platform (`"android"`, `"ios"`), each
    with `"sdkboxplay"` containing `"leaderboards"`, `"achievements"`,
    `"connect_on_start"`, `"show_achievement_notification"`, optional
    `"cloud_save"`. Each achievement maps a logical `"name"` to a platform
    `"id"` (incremental flag key spelling **UNVERIFIED**). The shipped
    local file is plain JSON; the LiveOps remote replacement is base64 +
    XXTEA with a LiveOps secret.
  - **Cocos SDKHub (Creator, JS)**: `sdkhub.getUserPlugin().unlockAchievement(params)`
    with `params.achievement_id` (backend-generated id string) and
    optional `numSteps` for phased achievements;
    `sdkhub.getUserPlugin().showAchievements(params)`.
  - **Creator built-in Google Play plugin (TypeScript)**:
    `google.play.PlayGamesSdk.initialize()`,
    `google.play.PlayGames.getAchievementsClient().unlock("achievementId")`,
    `.increment("achievementId", 1)`, `.showAchievements()` (reveal
    signature **UNVERIFIED**). Note `increment` is progress-shaped in
    effect — auto-unlock at the required steps — so §2.3 applies: never
    treat an increment call as an unlock.
  - JSB/Lua bindings expose C++ classes to JS/Lua in Cocos2d-x; exact
    binding shape is version-specific (**UNVERIFIED** beyond that).
- **Id-list source**: best case in this whole document — `sdkbox_config.json`
  is a shipped name→id mapping. Otherwise string literals in JS/TS
  bundles, or in encrypted `.jsc` (Creator "Encrypt JS": XXTEA container,
  not SpiderMonkey bytecode; originals backed up outside the package).
- **Save/persistent state**: Cocos2d-x `UserDefault` key-value store,
  XML file on non-mobile platforms (`getXMLFilePath()`); Creator
  `cc.sys.localStorage` (`setItem`/`getItem`/`removeItem`/`clear`),
  complex data JSON-stringified by the developer.
- **Switch-port reality**: no official Cocos Switch target verified
  (**UNVERIFIED**); a Switch appearance implies a custom port of the
  C++/JS runtime *[inference]*.
- **Scout hook strategy**: *[inference]* S-tier first step: detect
  `sdkbox_config.json`, parse the achievements mapping as an id list, add
  `unlockachievement` owner words (`sdkbox`, `sdkhub`) to the generic
  finder. `.jsc` decryption only if a corpus game needs it.
- **Effort / Switch relevance**: S–M. Relevance moderate; the config-file
  win is cheap enough to take regardless.
- **Sources**: [SDKHub Google Play](https://service.cocos.com/document/en/sdkhub-plugins/google-play.html) ·
  [Creator Google Play Games](https://docs.cocos.com/creator/3.8/manual/en/editor/publish/google-play/google-play-game-services.html) ·
  [SDKBox Play forum evidence](https://forum.cocosengine.org/t/liveops-pluginsdkboxplay-achievement-unlocked-popup-not-showing-up/31839) ·
  [sdkbox_config.json discussion](https://forum.cocosengine.org/t/sdkbox-how-to-read-parse-updated-sdkbox-config-json-after-liveops-change/34621) ·
  [UserDefault](https://docs.cocos2d-x.org/api-ref/cplusplus/V3.12/db/d94/classcocos2d_1_1_user_default.html) ·
  [Creator data storage](https://docs.cocos.com/creator/3.1/manual/en/advanced-topics/data-storage.html)

### 5.7 Defold — P3

- **Detection**: `game.arcd`, `game.arci`, `game.project` references,
  Defold engine strings, Lua resource paths. Scout today: `"Defold"`
  marker only.
- **Achievement mechanism**: official `extension-steam`, Lua namespace
  `steam`: `steam.user_stats_set_achievement(name)` → boolean (maps to
  Steamworks `SetAchievement`), `steam.user_stats_get_achievement(name)`,
  `steam.user_stats_store_stats()` → boolean (`StoreStats`),
  `steam.user_stats_reset_all_stats(achievements)`,
  `steam.set_listener(on_steam_event)`. Added as a dependency in
  `game.project`. An older auto-generated extension used the
  `steamworks.*` prefix; current is `steam.*` — search for both.
- **Id-list source**: no achievement manifest; ids are string arguments
  in Lua. Shipped form: assets packed in `game.arcd` with the manifest/
  index in `game.arci`; Custom Resources are included raw and read via
  `sys.load_resource()`. *[inference]* Lua code ships compiled inside
  archive resources, so API-name and id strings should be recoverable
  after unpacking the archive; an `arcd`/`arci` reader is the prerequisite.
- **Save/persistent state**: `sys.get_save_file(app, name)`,
  `sys.save(path, table)`, `sys.load(path)` serialise Lua tables. Defold's
  porting guidelines recommend platform-native per-user save APIs via
  native extensions on consoles, because saves/achievements should belong
  to the controller user — a hint that console builds replace this layer.
- **Switch-port reality**: documented — `switch` is a supported
  bundle-resource platform and console save/achievement guidance exists,
  indicating an official console path via licensed platform extensions
  rather than a public Switch exporter.
- **Scout hook strategy**: *[inference]* Archive reader + Lua constant
  harvest around `user_stats_set_achievement`; hook target on Switch is
  whatever native extension replaced the Steam one — specimen needed.
- **Effort / Switch relevance**: M. Relevance moderate and real (official
  console path), catalogue smaller than Godot/Unity.
- **Sources**: [extension-steam API](https://defold.com/extension-steam/steam_api/) ·
  [extension-steam](https://defold.com/extension-steam/) ·
  [bundling](https://defold.com/manuals/bundling/) ·
  [file access / sys.save](https://defold.com/manuals/file-access/) ·
  [porting guidelines](https://defold.com/manuals/porting-guidelines/)

### 5.8 Construct 2/3 and GDevelop — P3

- **Detection**: Construct — `c2runtime.js` / `c3runtime.js`, `data.json`,
  `package.nw`, NW.js/Chromium files. GDevelop — `gdjs` runtime strings,
  project JSON structure, `Steamworks::ClaimAchievement` type strings.
  Scout today: both absent.
- **Achievement mechanism**:
  - **Construct 3 official Steamworks plugin** (WebView2/WKWebView/CEF
    exports), scripting API: `async unlockAchievement(achievement)` →
    Promise<boolean>, `async clearAchievement(achievement)`,
    `setStat(name, value, type)`, `getStat(name, type)`,
    `showOverlay(optionStr)`.
  - **Construct Greenworks addon (NW.js)**: event-sheet action
    "Activate achievement {0}", conditions "Is available",
    "On achievement activate success/error", "Is overlay enabled";
    underlying JS `greenworks.activateAchievement(achievementId, success, error)`.
  - **Greengrinds addon** (community): actions "Activate achievement {0}",
    "Get achievement {0}", "Clear achievement {0}",
    "Get achievement names", "Get number of achievements".
  - Construct Google Play Games plugin exact action names:
    **UNVERIFIED**.
  - **GDevelop built-in Steamworks extension** (experimental, always
    installed): action "Claim achievement" (parameter: Achievement ID;
    internal JSON type `Steamworks::ClaimAchievement`), "Unclaim
    achievement" (`Steamworks::UnclaimAchievement`), condition
    "Has achievement" (`Steamworks::HasAchievement`). Needs a Steam App
    ID in game properties; PC builds/previews only; native Steamworks
    integration, not documented as Greenworks. GDevelop Google Play Games
    achievement action names: **UNVERIFIED**.
- **Id-list source**: *[inference, grounded in formats]* Construct 2
  HTML5 export ships `index.html`, `c2runtime.js`, `data.json`
  (project/event data; some platforms `data.js`); Construct 3 uses
  `c3runtime.js` + compiled runtime JSON; NW.js exports ship `package.nw`
  (zip) or loose files. GDevelop exports are JS/HTML5 (GDJS runtime with
  WASM bindings), events serialised in project JSON. In both, achievement
  ids are string parameters in JSON/JS data — extraction is a data scan,
  not binary RE.
- **Save/persistent state**: Construct Local Storage plugin — async
  key-value over IndexedDB (`IStorage`: `getItem`/`setItem`/`removeItem`/
  `clear`/`keys`); docs note it produces no easily discoverable files.
  GDevelop storage API names **UNVERIFIED**; localStorage/IndexedDB-backed
  storage expected *[inference]*.
- **Switch-port reality**: no official Switch exporter verified for
  either (**UNVERIFIED**); Switch builds imply a custom JS-runtime
  wrapper/port *[inference]* — which is exactly the situation where data
  files ship readable and the unlock path is a native bridge.
- **Scout hook strategy**: *[inference]* Detection markers + JSON/JS
  parameter harvest (`data.json`, `Steamworks::ClaimAchievement` entries)
  + `scriptscan` vocabulary (`activateachievement`, `claimachievement`,
  `unlockachievement`). Cheap; do it with the other JS engines.
- **Effort / Switch relevance**: S–M each. Relevance moderate (indie
  ports), extraction reliability high if data ships readable.
- **Sources**: [Construct Steamworks plugin](https://www.construct.net/en/make-games/addons/1105/steamworks/documentation) ·
  [Greenworks addon ACEs](https://www.construct.net/en/make-games/addons/84/greenworks-for-nw-js/aces) ·
  [Greengrinds ACEs](https://www.construct.net/en/make-games/addons/244/greengrinds/aces) ·
  [GDevelop Steamworks reference](https://wiki.gdevelop.io/gdevelop5/all-features/steamworks/reference/) ·
  [GDevelop Steamworks](https://wiki.gdevelop.io/gdevelop5/all-features/steamworks/)

### 5.9 Clickteam Fusion 2.5 — P4

- **Detection**: `.ccn`/`.mfa` files, Clickteam runtime strings,
  extension references, INI/array saves beside the game. Scout today:
  `"Clickteam"` marker only.
- **Achievement mechanism**: the **Steamworks object** (ClickStore
  extension, Windows only) talks to Steam for cloud/leaderboards/user
  data; achievements are registered on the Steamworks backend and
  unlocked from events. **Exact action/condition names for unlocking are
  UNVERIFIED** — no official ACE list was retrieved; do not assume a name
  like "Unlock achievement" without the extension's help file. The
  Android runtime has a separate GPG achievements path with
  non-immediate unlock/increment commands.
- **Id-list source**: `.mfa` is editable project source; `.ccn` is
  compiled application data (frames, objects, events, media), chunk-based,
  compressed or not; Windows builds embed pack data in the `.exe` (also
  `.dat`/`.bin` variants). Community parsers describe chunk headers,
  media banks, event condition/action parsing, and CF 2.5 state-chunk
  encryption. *[inference]* Ids are string parameters inside event
  actions in the CCN chunk stream; extraction needs a CCN parser, not
  plain strings, especially with compression/encryption.
- **Save/persistent state**: INI object (plaintext INI, group/item/value);
  Array object (binary number/text arrays, arbitrary extension, Fusion-only
  readable); INI++/Binary/Associative Array variants.
- **Switch-port reality**: no official Fusion Switch exporter verified
  (**UNVERIFIED**); console appearances would be ports/reimplementations
  *[inference]*.
- **Scout hook strategy**: *[inference]* Detection is already there;
  anything deeper waits for a corpus specimen and the Steamworks object's
  real ACE names. A CCN parser is L effort for an uncertain catalogue.
- **Effort / Switch relevance**: L. Relevance low-to-moderate, mostly
  legacy indie catalogue.
- **Sources**: [Fusion Steamworks object notes](https://steamcommunity.com/app/248170/discussions/0/620712999980525251/) ·
  [CCN glossary](https://deepwiki.com/gfktrin/AnacondaDecompiler/6-glossary) ·
  [saving data basics](http://fusion.xable.info/saving-data-basics.php)

### 5.10 Haxe family (OpenFL, Kha, Heaps) — P4

- **Detection**: `.hl` bytecode files, `.ndll` native extensions (e.g.
  `steamwrap.ndll`), `steam_api` library beside the binary, `"hxcpp"`
  string (Scout's current marker), Haxe class-name strings in native
  builds *[inference]*.
- **Achievement mechanism**:
  - **SteamWrap** (OpenFL/NME-oriented): Haxe-facing `Steam.init(appID)`,
    `Steam.setAchievement(...)`, `Steam.clearAchievement()`; native
    bindings `SteamWrap_SetAchievement`, `SteamWrap_GetAchievement`,
    `SteamWrap_ClearAchievement`, `SteamWrap_IndicateAchievementProgress`;
    ships `steamwrap.ndll` beside the Steam library. Exact
    parameter/return types of `Steam.setAchievement` **UNVERIFIED** beyond
    taking an achievement identifier. Valve's SDK page lists Haxe as
    third-party via SteamWrap.
  - **hxsteam**: only a C++-side gist verified
    (`HxSteam_SetAchievement(const char *name)`, `HxSteam_ClearAchievement`,
    `HxSteam_StoreStats`); Haxe-facing API **UNVERIFIED**.
  - **extension-steamworks (OpenFL)**: exact API **UNVERIFIED**. Related
    verified OpenFL extension `extension-googleplaygames`:
    `GooglePlayGames.unlock("achievement-id")`,
    `GooglePlayGames.displayAchievements()`, `GooglePlayGames.init(true)`,
    `GooglePlayGames.login()`.
  - **Kha / Heaps**: no engine-level achievement API verified
    (**UNVERIFIED**); developer-chosen platform bindings *[inference]*.
- **Id-list source**: HashLink bytecode `.hl` is the parseable form
  (typed bytecode with string table; `haxe --hl output.hl`, run by the
  HashLink JIT; Heaps is closely tied to HashLink). HashLink/C emits C
  compiled natively; hxcpp generates C++ compiled natively (OpenFL/Lime
  path) — both reduce to native string scanning *[inference]*.
- **Save/persistent state**: no single family-wide system verified;
  OpenFL historically mirrors Flash SharedObject concepts, Heaps/Kha
  leave persistence to the game — exact APIs **UNVERIFIED**.
- **Switch-port reality**: no official public Switch target verified for
  OpenFL/Kha/Heaps (**UNVERIFIED**); C++/HL-C output makes custom console
  ports feasible *[inference]*.
- **Scout hook strategy**: *[inference]* Add `SteamWrap_` / `HxSteam_`
  owner words to the generic finder (native builds), and treat `.hl`
  string-table harvest as the extraction path if a specimen appears.
  `scriptscan` already reads loose `.hx`.
- **Effort / Switch relevance**: M (mostly `.hl` reader). Relevance
  moderate; Haxe has a real indie console footprint via porting, but
  per-title variance is high.
- **Sources**: [SteamWrap](https://github.com/larsiusprime/SteamWrap) ·
  [Steamworks SDK engine table](https://partner.steamgames.com/doc/sdk/api) ·
  [hxsteam gist](https://gist.github.com/jonongjs/57666f3900839cf734d4) ·
  [extension-googleplaygames](https://raw.githubusercontent.com/HaxeExtension/extension-googleplaygames/master/README.md) ·
  [HashLink/C compilation](https://haxe.org/manual/target-hl-c-compilation.html)

### 5.11 LÖVE (Love2D) — P4

- **Detection**: `.love` file, `main.lua`/`conf.lua` at archive root,
  `love.*` API strings, fused executable with appended zip. Scout today:
  `"love.graphics"` marker; `.love` counted as unopened archive.
- **Achievement mechanism**: **luasteam** mirrors Steamworks interfaces:
  `Steam.userStats.setAchievement('ach_name')` → boolean (in-memory only;
  `Steam.userStats.storeStats()` uploads and fires the overlay),
  `Steam.userStats.getAchievement(name)`, `Steam.userStats.storeStats()`,
  `Steam.userStats.requestCurrentStats()`. Newer luasteam also exposes
  auto-generated PascalCase interfaces (e.g.
  `Steam.GameServerStats.SetUserAchievement(steamIDUser, pchName)`), so
  exact casing depends on luasteam version — search case-insensitively
  for `setachievement` near `userstats`.
- **Id-list source**: `.love` is a ZIP with `main.lua` at the root; fused
  builds append the zip to the executable. Lua source normally ships
  plain inside the archive *[inference: bytecode possible but not
  required]*, so ids are directly greppable once the archive is opened.
- **Save/persistent state**: `love.filesystem` is sandboxed to the game's
  save directory (identity from `conf.lua` `t.identity` or
  `love.filesystem.setIdentity`); `write`/`read`/`getSaveDirectory()`/
  `getIdentity()` are the relevant calls. Format is game-defined.
- **Switch-port reality**: no official LÖVE Switch target verified
  (**UNVERIFIED**).
- **Scout hook strategy**: *[inference]* S-tier: open `.love` as zip, run
  existing Lua `scriptscan` over contents, add `luasteam`/`userstats`
  vocabulary. Live hook depends on the port.
- **Effort / Switch relevance**: S for extraction. Relevance low-moderate.
- **Sources**: [luasteam user stats](https://luasteam.readthedocs.io/en/v2.0.0fix/user_stats.html) ·
  [luasteam auto interfaces](https://luasteam.readthedocs.io/en/latest/auto/gameserverstats.html) ·
  [love.filesystem](https://www.typeerror.org/docs/love/love.filesystem)

### 5.12 Solar2D (ex-Corona) — P4

- **Detection**: `resource.car`, `libcorona.so`,
  `com.ansca.corona.CoronaActivity`, `main.lua`/`config.lua`/
  `build.settings` project files, `.lu` chunk names. Scout today: absent.
- **Achievement mechanism**:
  - **Google Play Games plugin** (`plugin.gpgs.v2`, v3 same shape):
    `gpgs.achievements.unlock({ achievementId = "...", listener = fn })`,
    `gpgs.achievements.increment(params)`, `.reveal(params)`,
    `.setSteps(params)`, `.load(params)`, `.show(listener)`;
    `achievementId` required, `listener` optional. Exact `require`
    string **UNVERIFIED** in retrieved snippets. `increment`/`setSteps`
    are progress-shaped — §2.3.
  - **Legacy `gameNetwork`** (Game Center / Google Play):
    `gameNetwork.request("unlockAchievement", { achievement = {
    identifier = "...", percentComplete = 100, showsCompletionBanner =
    true }, listener = ... })` — note `percentComplete`, i.e. a progress
    call requiring the 100% guard. Also `"loadAchievements"`; reset
    command spelling **UNVERIFIED**.
- **Id-list source**: Lua compiled to bytecode (`.lu` chunks, Lua 5.1
  signature) packed into `resource.car` (header + name/offset index +
  payloads, module names flattened with dots, e.g. `scene.menu.lu`);
  images/audio/fonts ship as ordinary files. *[inference]* Ids are string
  constants in Lua bytecode; unpack `resource.car`, then strings/
  decompile.
- **Save/persistent state**: no mandated API verified; games typically
  write via `system.pathForFile` directories with JSON (exact pattern
  **UNVERIFIED**); GPGS snapshots exist for cloud saves.
- **Switch-port reality**: no official Solar2D Switch target verified
  (**UNVERIFIED**).
- **Scout hook strategy**: *[inference]* Detection markers now;
  `resource.car` reader only on corpus demand.
- **Effort / Switch relevance**: M. Relevance low (mobile-first catalogue).
- **Sources**: [gpgs2 achievements.unlock](http://docs.coronalabs.com/plugin/gpgs2/achievements/unlock.html) ·
  [gpgs2 achievements](https://docs.coronalabs.com/plugin/gpgs2/achievements/index.html) ·
  [gameNetwork request](https://docs.coronalabs.com/plugin/gameNetwork-apple/request.html) ·
  [Solar2D formats](https://www.decompiler.com/solar2d)

### 5.13 libGDX — P4

- **Detection**: `com.badlogic.gdx` package strings, `assets/` layout,
  libGDX native libraries, `Gdx.app`/`Gdx.files` references. Scout today:
  absent.
- **Achievement mechanism**: **gdx-gamesvcs**, unified
  `IGameServiceClient`: `gsClient.unlockAchievement(achievementId)`,
  `gsClient.submitToLeaderboard(leaderboardId, score, tag)`,
  `gsClient.submitEvent(eventId, 1)`, `gsClient.isSessionActive()`,
  `gsClient.providesAchievementsUI()`. Exact interface signature beyond
  this call form **UNVERIFIED**. Supported services: Google Play Games,
  Apple Game Center, Amazon GameCircle (legacy), GameJolt, Kongregate,
  Newgrounds — note Scout's generic finder already recognises several of
  these as platform owners.
- **Id-list source**: Java/Kotlin bytecode string constants or asset JSON;
  `assets/` folder shared across platforms. No mandated manifest
  *[inference]*.
- **Save/persistent state**: `Gdx.app.getPreferences(name)` key-value
  store, `prefs.flush()`; desktop XML in `~/.prefs/`, Android
  SharedPreferences, iOS dictionary file, browser localStorage.
- **Switch-port reality**: official targets are Windows/Linux/macOS/
  Android/iOS/Web — no Switch. A community homebrew backend exists
  (SwitchGDX, Java-to-C++ transpilation); not an official/commercial path.
- **Scout hook strategy**: *[inference]* Detection markers + owner words
  (`gamesvcs`, `unlockachievement` already generic). Deeper work only on
  corpus demand; a transpiled Switch build would present as native code
  to `makeNative` anyway.
- **Effort / Switch relevance**: M for anything beyond markers. Relevance
  low.
- **Sources**: [gdx-gamesvcs](https://github.com/SimonIT/gdx-gamesvcs) ·
  [libGDX Play Games wiki](https://libgdx.com/wiki/third-party/google-play-games-services-in-libgdx) ·
  [libGDX preferences](https://libgdx.com/wiki/preferences) ·
  [libGDX features/targets](https://libgdx.com/features/)

### 5.14 MonoGame / FNA / XNA beyond BRUTE — P3

- **Detection**: `Microsoft.Xna.Framework` namespace/assembly references
  (MonoGame and FNA keep the XNA API surface — Scout's current markers),
  `.xnb` content files (`XNB` header + platform/version bytes), `Content/`
  layout, MonoGame/FNA assembly names.
- **Current state**: BRUTE ports are deep (§3.1: method table + UTF-16
  string objects). Non-BRUTE .NET builds are not specifically handled.
- **Achievement mechanism**: neither MonoGame nor FNA has its own
  achievement system *[inference from framework scope]*; wrappers:
  - **Steamworks.NET** (thin mapping): `SteamUserStats.SetAchievement(apiName)`,
    `SteamUserStats.StoreStats()`.
  - **Facepunch.Steamworks** (idiomatic): `new Achievement("FIRST_WIN").Trigger()`
    (sets and stores), enumeration via `SteamUserStats.Achievements`
    (`a.Name`, `a.State`). Exact constructor/property signatures beyond
    this usage **UNVERIFIED**.
- **Id-list source**: .NET assembly IL metadata — type/method names and
  the user-string heap, including ids passed to `SetAchievement` /
  `Achievement(...)`, recoverable unless obfuscated or AOT-compiled
  *[inference — standard .NET behaviour]*. The same metadata reader would
  serve Unity Mono (§3.1 gap) and Godot C# (§5.2): three engines, one
  parser. Content ships as `.xnb` via `Content.Load<T>()`; custom
  JSON/XML/CSV may ship loose.
- **Save/persistent state**: no mandated format verified; games write
  their own JSON/XML/binary to app-data locations *[inference]*. XNA-era
  `StorageContainer` **UNVERIFIED** here.
- **Switch-port reality**: MonoGame/FNA are commonly used for console
  ports via platform backends, but no public official Switch target was
  verified (**UNVERIFIED**). *[inference]* On Switch the IL may be
  AOT-compiled, removing easy metadata extraction — per-title
  verification needed. This is the same question as the Unity Mono gap:
  is there metadata on the Switch build at all?
- **Scout hook strategy**: *[inference]* If corpus specimens carry
  assemblies, a .NET metadata reader (types, methods, user strings) is
  the shared investment; hook strategy then mirrors il2cpp (method taking
  a string/enum, wrapper by name). If specimens are AOT/native, BRUTE
  handling + `makeNative` is already the answer and this entry closes.
- **Effort / Switch relevance**: M, shared across three engines.
  Relevance moderate-high *if* metadata survives; verify first (§8).
- **Sources**: [MonoGame content pipeline](https://docs.monogame.net/articles/getting_started/4_adding_content.html) ·
  [Steamworks.NET vs Facepunch](https://flockbay.com/blog/steamworksnet-vs-facepunch/)

### 5.15 Bevy / Rust — P4

- **Detection**: Rust binary strings (`bevy_ecs`, `bevy_app`, `bevy_asset`
  crate paths in panic messages *[inference]*), `assets/` folder,
  wgpu/winit strings. Scout today: absent.
- **Achievement mechanism**: **steamworks-rs** (crate `steamworks`,
  dynamically loads Steamworks SDK libraries):
  `let client = steamworks::Client::init().unwrap();`
  `client.user_stats().achievement("WIN_THE_GAME").set()?;`
  (`AchievementHelper::set(&self) -> Result<(), ()>`, also `get`/`clear`
  with the same shape), `client.user_stats().store_stats()` (exact
  signature **UNVERIFIED** beyond the name). `set` is in-memory only;
  `store_stats` uploads and triggers the overlay. `UserStats` can iterate
  achievement names for the current AppId.
- **Id-list source**: native string literals; loose `assets/` folder by
  default (AssetServer; `BEVY_ASSET_ROOT` / `AssetPlugin::file_path`
  override). No mandated archive.
- **Save/persistent state**: no Bevy-mandated save system verified;
  game-defined (serde formats common) — **UNVERIFIED** as an engine
  feature.
- **Switch-port reality**: no official Bevy Switch target verified
  (**UNVERIFIED**).
- **Scout hook strategy**: *[inference]* Detection markers (`bevy_ecs`
  etc.) + generic native finder; Rust symbol/string shapes are already
  native-code-shaped. Nothing Bevy-specific until a specimen appears.
- **Effort / Switch relevance**: S–M. Relevance low today, watch-list.
- **Sources**: [steamworks-rs user_stats source](https://docs.rs/steamworks/latest/src/steamworks/user_stats/stats.rs.html) ·
  [steamworks crate](https://docs.rs/steamworks/latest/steamworks/) ·
  [Bevy assets](https://bevy.org/learn/book/assets/bevy-s-asset-framework/)

### 5.16 Narrative middleware: Ink, Yarn Spinner, Twine — P4

Short answer: **none of the three has a built-in achievement system** in
the documented APIs. They expose variables, tags, commands, external
functions, and story state; the host game reads those and unlocks
achievements itself. Their value to Scout is as a source of candidate
trigger names, and as detection context for the host engine.

- **Ink** (inkle): `.ink` compiles to intermediate JSON (shipped as
  `*.ink.json` / story JSON text asset). Runtime `new Story(json)`,
  `Continue()`, `currentChoices`, `ChooseChoiceIndex(i)`. Host hooks:
  tags (`# ...`), external functions (`EXTERNAL` +
  `BindExternalFunction`), variables
  (`_inkStory.variablesState["player_health"]`), visit counts
  (`VisitCountAtPathString`). Save: `_inkStory.state.ToJson()` /
  `LoadJson(...)`, stored by the host. *[inference]* Compiled ink JSON
  contains knot/stitch names, variable names, tags, and external-function
  names in plain text — rich trigger candidates, no achievement ids
  unless the game encodes them as tags/variables. Source:
  [Running your ink](https://github.com/inkle/ink/blob/master/Documentation/RunningYourInk.md).
- **Yarn Spinner**: `.yarn` scripts (nodes with `title:` headers) grouped
  by `.yarnproject`; Dialogue Runner dispatches commands
  (`<<wave Rosa>>` → `[YarnCommand("wave")]`), functions query game code,
  variables (`$trust`) live in Variable Storage
  (`InMemoryVariableStorage` default; host `SetValue`/`TryGetValue<T>`,
  save/load to file). *[inference]* A command like
  `<<unlock_achievement X>>` would be a game-defined convention, visible
  as plain text; there is no standard achievement command. Sources:
  [understanding Yarn Spinner](https://yarnspinner.dev/docs/unity/02-understanding-yarn-spinner/),
  [variables and storage](https://yarnspinner.dev/docs/unity/05-connecting-to-your-game/04-variables-and-storage/).
- **Twine**: publishes a single self-contained HTML file; story formats
  (Harlowe default, SugarCube, Chapbook, Snowman) are the embedded
  runtimes; Twee is the plain-text source. Variables/macros are
  format-specific (SugarCube `<<set $x to true>>`, Harlowe
  `(set: $x to true)`). Save behaviour is format-defined (SugarCube has
  save files); no platform achievement integration — a host wrapper would
  bridge JS to platform APIs *[inference]*. Sources:
  [Twine reference](https://twinery.org/reference/en/print.html).
- **Detection**: Ink story-JSON structure / `ink-engine.dll`; `.yarn` /
  `.yarnproject`, `<<...>>` commands, `$variables`; Twine single HTML with
  embedded story-format JS and passage data. Scout today: absent.
- **Scout strategy**: *[inference]* S-tier detection markers only, so
  analysis notes can say "Ink inside Unity" and recording candidates can
  include knot/command names. No finder.
- **Effort / Switch relevance**: S. Relevance as host-engine context only.

### 5.17 Proprietary engines as a class — last

RE Engine / MT Framework (Capcom), Source (Valve), Creation Engine
(Bethesda), REDengine (CD Projekt Red), id Tech, Frostbite (EA), Decima
(Guerrilla), Fox Engine (Konami), Dragon Engine (Ryu Ga Gotoku Studio),
Katana Engine (Koei Tecmo), and every publisher-internal engine besides.
Scout already has two footholds in this class — RE Engine TDB v71 and
MAGES. command tables, plus Sony NP Trophy stubs (§3.1) — which is
exactly how this class gets handled: one verified foothold at a time,
never a generic "proprietary engine" finder.

Verified format facts:

- **RE Engine**: assets in `.pak` archives (`re_chunk_000.pak`, patch paks
  layered); no public Capcom documentation/SDK/archive spec — tooling is
  community reverse engineering, per game; entries may be identified only
  by path hashes, requiring external file lists. Scout's existing support
  is the TDB reflection hook, version 71 only.
- **MT Framework**: `.arc` archives (attested in a Switch-context
  extraction note: `nativeNXx64/.../root.arc`).
- **Source**: VPK archives, BSP maps, MDL models, VTF/VMT materials;
  comparatively well documented by the community.
- **Creation Engine**: BA2 (`BTDX`) archives, `GNRL`/`DX10` flavours,
  version differences per title; Archive2 ships in the Creation Kit.
- **REDengine, id Tech, Frostbite, Decima, Fox, Dragon, Katana**:
  specific archive/reflection details **UNVERIFIED** here; only general
  custom-engine triage (engine-name strings, custom archive magics,
  per-game loaders) is source-backed.

Why per-engine parsers are Unreal-sized efforts *[inference, grounded in
the facts above]*:

1. Each engine has its own archive container, compression, and often
   hash-only filenames needing community file lists (RE Engine verified).
2. Formats drift per title/patch even within one engine (BA2 versions, RE
   patch paks verified): "one parser per engine" becomes "one per engine
   generation/title".
3. No public specs; knowledge is reverse-engineered and uneven, so
   maintenance tracks community research, not documentation.
4. No documented reflection system comparable to managed/bytecode engines
   was verified for this class. Whatever editor/serialization metadata
   exists is internal and title-specific. Achievement definitions tend to
   live in native string literals, proprietary data tables, or platform
   backend configuration only — sometimes there is no id list in the
   shipped files at all.
5. Even after unpacking, the unlock path is the platform SDK or the game's
   wrapper — which `makeNative`, plain-C inference, Sony NP, and recording
   already address without engine-specific code.

**Detection**: engine-name strings in the binary (`RE Engine`,
`Frostbite`, `Decima`, `REDengine`, `id Tech` — triage list
source-verified), archive extensions/magics (`.pak`, `.arc`, `.vpk`,
`.ba2`/`BTDX`), characteristic folder layouts. Adding these as
*informational* markers is S effort and improves analysis notes; parsers
are L each.

**Switch relevance**: RE Engine and MT Framework Switch builds are
directly evidenced by extraction notes (RomFS PAKs, `nativeNXx64` ARC
paths). Other engines' Switch presence is **UNVERIFIED** here and
title-by-title.

**Sources**: [RE Engine modding](https://reengine.net/re-engine-modding) ·
[REE.PAK.Tool](https://github.com/Ekey/REE.PAK.Tool) ·
[BA2 toolkit](https://github.com/soredake/ba2-toolkit) ·
[custom-engine triage](https://initialrise.github.io/REWiki/06-topics/game-engine-re/)

---

## 6. Backend services (not engines)

Backends appear *inside* Unity/Unreal/Godot/custom games. The decisive
question is whether the service has a true client-side unlock call
carrying an achievement id in the binary. Several popular backends are
statistics/progression-only: there, "achievements" are game-side logic
plus a generic stat/trigger write, and Scout should not invent id
semantics for them.

### 6.1 Summary table

| Service | Achievements? | Client unlock call (exact name) | Id naming | Incremental? |
|---|---|---|---|---|
| AccelByte AGS | **Yes** | `UnlockAchievement(achievementCode, …)` | `achievementCode` string | Yes — stat-threshold auto-unlock; manual only for non-incremental |
| Microsoft PlayFab | **No — statistics-only** | none; `UpdatePlayerStatistics` | statistic name string | Stats only (Last/Min/Max/Sum) |
| LootLocker | **No dedicated API found** — marketed, built on Progressions/Triggers | `InvokeTriggersByKey(keys, …)` | trigger / progression key string | Progression tiers by points |
| Beamable | **No — statistics/items-only** | none; `StatsService.SetStats(access, dict)` | stat key string | Numeric stats, game-side logic |
| Nakama (core) | **No** (leaderboards/storage) | none | — | — |
| Hiro (Heroic Labs, on Nakama) | **Yes** | `UpdateAchievementsAsync(updates)` + `ClaimAchievementsAsync(…)` | achievement ID string | Yes, incl. recurring |
| brainCloud | **Yes** | `GamificationService.AwardAchievements(ids, …)` | achievement ID / short name | Via Milestones watching user stats |
| GameSparks (original) | Yes historically — **shut down 2022** | UNVERIFIED exact request name | UNVERIFIED | UNVERIFIED |
| Unity Gaming Services | **No native service**; official sample "Building Block" composed of other UGS services | none native | defined in Remote Config file | Sample supports in-progress |
| Firebase | **No** — Analytics event only; achievements are Google Play Games | none; `logEvent(UNLOCK_ACHIEVEMENT, …)` | `ACHIEVEMENT_ID` param | n/a |
| Epic EOS | Yes (already deep in Scout) | `EOS_Achievements_UnlockAchievements` | achievement ID string | Stat-threshold auto-unlock + direct unlock |
| Steamworks | Yes (already deep) | `ISteamUserStats::SetAchievement(pchName)` + `StoreStats()` | API Name string | Progress via stats |
| Apple Game Center | Yes (guarded progress in Scout) | `GKAchievement.report([achievement])`, `percentComplete` | identifier string | Percent 0–100 |
| Google Play Games | Yes (guarded progress in Scout) | `PgsAchievementsClient_unlock` / `AchievementsClient.unlock…` | achievement ID string | Incremental steps |
| mod.io | No achievements feature found (UGC/mods) | — | — | — |
| Xsolla | Mixed: Backend (XBE) yes; Launcher contradictory | UNVERIFIED client signature | `code` string + integer `id` | UNVERIFIED |

### 6.2 Entries

**AccelByte AGS — yes, confirmed.** Unity:
`void AccelByte.Api.Achievement.UnlockAchievement(string achievementCode,
ResultCallback callback)`, plus `BulkUnlockAchievement(string[]
achievementCodes, …)` and `ClaimGlobalAchievement(string achievementCode,
…)`. Unreal/C++: `AchievementApi->UnlockAchievement(AchievementCode,
FVoidHandler…, FErrorHandler…)` via `ApiClient->GetAchievementApi().Pin()`;
server variant `ServerAchievement.UnlockAchievement(UserId,
AchievementCode, …)`. Godot SDK exists (`AccelByteSDK`, dictionary
results, empty namespace = configured namespace); exact GDScript unlock
method name **UNVERIFIED** — do not assume `unlock_achievement`.
`achievementCode` is a developer-chosen unique string. Incremental
achievements bind to a Statistics `statcode` + `goalValue` and auto-unlock
server-side; manual unlock works only for non-incremental. Global/
community and hidden achievements exist. Detection strings:
`AccelByte.Api.Achievement`, `AccelByteOnlineSubsystem`,
`GetAchievementApi`, `UnlockAchievement`, `achievementCode`, hostname
pattern `https://<StudioID>-<GameTitleID>.prod.gamingservices.accelbyte.io`.
Scout note: `UnlockAchievement(string)` is exactly the shape the generic
finder already likes; adding `accelbyte` as a known owner + `achievementcode`
to API words is the cheap win. For incremental titles the stat write is
the trigger, not an unlock call.
Sources: [unlocking achievements](https://docs.accelbyte.io/gaming-services/modules/online/achievements/unlocking-achievement/) ·
[achievements module](https://docs.accelbyte.io/gaming-services/modules/online/achievements/) ·
[Unity SDK Achievement class](https://accelbyte.github.io/accelbyte-unity-sdk/d5/da9/class_accel_byte_1_1_api_1_1_achievement.html)

**Microsoft PlayFab — no, statistics-only (checked carefully).** No
first-class achievements API in current Microsoft/Xbox docs. "Progression"
= Player Data + Statistics + Game Saves; where docs say "achievements"
it is the Statistics service doing double duty, and Microsoft's own
scenario table maps "Achievements" → Xbox Achievements, "Player
statistics" → PlayFab. Nearest client call: `UpdatePlayerStatistics`
(REST `POST https://titleId.playfabapi.com/Client/UpdatePlayerStatistics`,
body `Statistics: [{StatisticName, Value, Version}]`; Unity wrapper
`PlayFabClientAPI.UpdatePlayerStatistics(request, resultCallback,
errorCallback, …)` — exact overload from an SDK class-reference mirror,
not an official page). Client stat posting is off by default. No
threshold-unlock; aggregation Last/Min/Max/Sum; achievement logic is
app/server-side. Detection: `PlayFabClientAPI`, `UpdatePlayerStatistics`,
`StatisticName`, `*.playfabapi.com`. Scout note: do **not** add PlayFab as
an achievement owner; a PlayFab stat write is not an unlock. At most,
`playfab` in analysis notes explains why no unlock call exists.
Sources: [player progression overview](https://learn.microsoft.com/en-us/xbox/playfab/player-progression/player-progression-overview) ·
[UpdatePlayerStatistics REST](https://learn.microsoft.com/en-us/rest/api/playfab/server/player-data-management/update-player-statistics?view=playfab-rest) ·
[PlayFab integration](https://docs.xbox.com/services/xbox-services/playfab-integration)

**LootLocker — marketed as achievements, no dedicated API found.** The
platform page lists "Achievements", but its docs link points to
Progressions, and docs search surfaces only Triggers/Progressions/
Leaderboards. Achievements are built from **Triggers** (one-time/limited =
achievement-like): Unity
`LootLockerSDKManager.InvokeTriggersByKey(new string[] { "key_one", … },
response => …)`; Unreal `ULootLockerSDKManager::InvokeTriggersByKey(const
TArray<FString>& KeysToInvoke, const
FLootLockerInvokeTriggersByKeyResponseDelegate& OnComplete, const FString&
ForPlayerWithUlid="")`; legacy `ExecuteTrigger(triggerName, …)`; Godot
variant exact name **UNVERIFIED**. **Progressions** are points-based tiers
unlocking Rewards, with achievements as a listed use case
(`POST /server/players/{player_id}/progressions/{progression_key}/points/add`).
Ids are trigger/progression keys; "Magic Triggers" can auto-grant on
observed events with no game call. Detection: `LootLockerSDKManager`,
`ULootLockerSDKManager`, `InvokeTriggersByKey`, `api.lootlocker.io`.
Scout note: trigger keys *may* be achievement-like but are generic
rewards — owner recognition at low rank only, never id harvesting from
trigger keys without corroboration.
Sources: [platform](https://lootlocker.com/platform/) ·
[progressions](https://docs.lootlocker.com/game-systems/progressions) ·
[triggers](https://docs.lootlocker.com/game-systems/triggers/overview/) ·
[invoke trigger](https://docs.lootlocker.com/game-systems/triggers/how-to/invoke-trigger-in-game/)

**Beamable — no first-class achievements.** Marketing mentions
achievements, but Beamable's own GameSparks-migration doc says
"Achievements — Utilize Items or Stats as a replacement", and its sample
tracks achievements with Stats. Nearest call (Unity):
`await beamContext.Api.StatsService.SetStats(access, statsDictionary)`;
interface `Beamable.Common.Api.Stats.IStatsApi` with
`Promise<EmptyResponse> SetStats(string access, Dictionary<string,string>
stats)` and `GetStats(domain, access, type, id)`. Unreal stat function
names **UNVERIFIED**. Stat keys are created on first write; values are
strings; numeric stats support comparisons and atomic increment.
Detection: `BeamContext`, `Beamable.Common.Api.Stats`, `SetStats`,
`api.beamable.com`. Scout note: statistics-only, same treatment as
PlayFab.
Sources: [GameSparks migration](https://docs.beamable.com/docs/gamesparks-migration) ·
[stats code](https://docs.beamable.com/docs/stats-code) ·
[IStatsApi](https://csharp.cdocs.beamable.com/latest/interfaceBeamable_1_1Common_1_1Api_1_1Stats_1_1IStatsApi.html)

**Nakama core — no. Hiro — yes.** Nakama core: users, storage, social,
chat, multiplayer, leaderboards, tournaments, parties, runtime code; no
achievements, no generic statistics (leaderboard records are the numeric
primitive). **Hiro** (licensed framework on Nakama) has a real system.
Unity: `new AchievementsSystem(logger, nakamaSystem)`,
`await achievementsSystem.UpdateAchievementsAsync(Dictionary<string,long>
updates)` or `UpdateAchievementsAsync(string[] ids, long amount)`,
`await achievementsSystem.ClaimAchievementsAsync(new[]{ id },
claimTotalReward)`, `GetAchievements()`, `RefreshAsync()`. Godot:
`hiro.achievementsUpdate(session, request)` (`Hiro.AchievementsUpdateRequest`
with `ids`, `amount`), `hiro.achievementsClaim(session, request)`,
`hiro.achievementsGet(session)`. Unreal exact names **UNVERIFIED**. Ids are
strings configured in Hiro config files; sub-achievements, total rewards,
recurring (daily/weekly) achievements; progress accumulates server-side.
Detection: `AchievementsSystem`, `UpdateAchievementsAsync`,
`ClaimAchievementsAsync`, `NakamaSystem`, `Hiro`; no fixed hostname
(self-hosted/managed). Scout note: `UpdateAchievementsAsync(ids, amount)`
is progress-shaped — amount is progress, not percent; guard logic does
not transfer directly. Treat as owner recognition + recording candidate
until a specimen shows the semantics.
Sources: [Hiro introduction](https://heroiclabs.com/docs/hiro/concepts/introduction/) ·
[Hiro Unity achievements](https://heroiclabs.com/docs/hiro/unity/achievements/) ·
[Hiro Godot achievements](https://heroiclabs.com/docs/hiro/godot/achievements/)

**brainCloud — yes.** C#/Unity:
`_bc.GamificationService.AwardAchievements(string[] achievements,
SuccessCallback, FailureCallback)` (service `gamification`, operation
`AWARD_ACHIEVEMENTS`, param `achievementIds`); also `ReadAchievements`,
`ReadAchievedAchievements`, `ReadAllGamification`. C++/GDScript exact
signatures **UNVERIFIED**. Ids are strings/short names; definitions can
carry platform achievement IDs so awards sync-trigger native platform
achievements. No per-achievement progress API found; **Milestones** watch
User Statistics and auto-award achievements/XP/currency at thresholds;
Quests are compound milestones. Detection: `GamificationService`,
`AwardAchievements`, `AWARD_ACHIEVEMENTS`,
`api.braincloudservers.com/dispatcherv2`. Scout note: true unlock call
with id array — same shape as EOS bulk unlock; owner word `braincloud` +
API word `awardachievements`.
Sources: [AwardAchievements](https://docs.braincloudservers.com/api/capi/gamification/awardachievements) ·
[gamification concepts](https://docs.braincloudservers.com/learn/key-concepts/gamification)

**GameSparks — dead.** Original GameSparks had achievements/rewards (per
Beamable/brainCloud migration docs); exact client request name and id
format **UNVERIFIED** (official docs gone — do not assume
`AwardAchievementRequest`/`shortCode`). AWS shutdown: new sign-ups
disabled 2021-07-22, publishing to Live disabled 2022-03-31, Live
snapshots until 2022-09-30, console access ended 2022-10-01.
"Amazon GameSparks (Preview)" never left preview. Scout note: irrelevant
for live Switch titles unless a fossil build still contains the SDK;
detection string `GameSparks` is enough.
Sources: [AWS shutdown notice](https://pages.awscloud.com/GLOBAL-ln-DL-IMM-ISC-GMT-gamesparks-2021-learn.html) ·
[Beamable migration](https://docs.beamable.com/docs/gamesparks-migration)

**Unity Gaming Services — no native achievements service.** UGS offers
Authentication, Cloud Save, Cloud Code, Remote Config, Leaderboards,
Economy, etc. Unity instead ships an **Achievements Building Block**
sample composed of Authentication + Remote Config (definitions in a
`.rc`/`Achievement.ach` config) + Cloud Save (per-player state) + Cloud
Code (server-authoritative claiming) + Access Control; it explicitly does
not integrate with console/Steam achievements. States
Locked/Unlocked/Hidden/In progress; incremental supported by the sample;
exact class/method names **UNVERIFIED**. Detection: `CloudSaveService`,
`CloudCodeService`, `RemoteConfigService`, packages
`com.unity.services.cloudsave` / `com.unity.services.cloudcode` /
`com.unity.remote-config`. Separate and worth a Scout string: Unity
**Platform Toolkit** `Unity.PlatformToolkit.IAchievementSystem` with
`void Unlock(string id)` / `void UpdateProgress(string id, int progress)`
— a platform-abstraction layer, not UGS; `UpdateProgress` is
progress-shaped (§2.3).
Sources: [Building Blocks](https://docs.unity.com/en-us/engine/6000.3/manual/building-blocks/liveops) ·
[IAchievementSystem](https://docs.unity3d.com/Packages/com.unity.platformtoolkit@1.0/api/Unity.PlatformToolkit.IAchievementSystem.html)

**Firebase — no achievements.** Only an Analytics event:
`FirebaseAnalytics.Event.UNLOCK_ACHIEVEMENT` (`"unlock_achievement"`)
with param `ACHIEVEMENT_ID`, meant to log Play Games unlocks. Unlocking
itself is Google Play Games. Detection strings `unlock_achievement`,
`ACHIEVEMENT_ID`, `FirebaseAnalytics` are an analytics log, not an unlock:
Scout must not treat it as authoritative, though a nearby id string may
still be informative. Source:
[integrate Play Games](https://firebase.google.com/docs/android/integrate-play-games).

**Already-known platform services (one line each).** EOS:
`EOS_Achievements_UnlockAchievements`, stat-linked auto-unlock + direct
unlock (C# overload exact form **UNVERIFIED** against official docs here;
Scout's C signature is already hard-coded). Steamworks:
`bool ISteamUserStats::SetAchievement(const char* pchName)` + `StoreStats()`,
progress via stats + `IndicateAchievementProgress`
([docs](https://partner.steamgames.com/doc/api/isteamuserstats)).
Game Center: `GKAchievement(identifier:)` + `percentComplete` (0–100) +
`GKAchievement.report([achievement])`
([docs](https://developer.apple.com/documentation/gamekit/rewarding-players-with-achievements)).
Play Games: `PgsAchievementsClient_unlock(client, achievementId)`,
incremental `PgsAchievementsClient_increment` auto-unlocking at required
steps; REST `POST https://games.googleapis.com/games/v1/achievements/{achievementId}/unlock`
([docs](https://developer.android.com/games/pgs/cpp/achievements)).

**mod.io / Xsolla (brief).** mod.io: no achievements feature found —
UGC/mods platform. Xsolla is two things: **Xsolla Backend (XBE)** lists an
Achievements service (client signature **UNVERIFIED**); **Xsolla
Launcher/Login** documents an Achievements API (object with `code` string
"unique achievement ID in the game, may be used while granting", integer
`id`, `hidden`, lock/unlock images) while its FAQ says the Launcher has
no achievements feature — contradictory, treat Launcher achievements as
**UNVERIFIED** for in-game unlocks. Note the AccelByte×Xsolla partnership:
AGS-powered backends via Xsolla would surface as AccelByte strings.
Sources: [mod.io docs](https://docs.mod.io/getting-started) ·
[Xsolla Launcher achievements API](https://developers.xsolla.com/launcher-achievements-api/achievements/create-game-achievement/)

### 6.3 The cheap win: backend owner recognition

Scout's generic finder already has the machinery: first-pass owners
(`kOther`), second-pass owners (`kMore` in `otherPlatform`, kept only when
called by game code, at lowered rank), API-word filtering, and the
progress guard. Adding backends is therefore mostly list work:

- **Add as second-pass owners**: `accelbyte`, `braincloud`, `hiro`,
  `lootlocker` (low rank — generic rewards), `gamesparks` (fossil
  detection), `platformtoolkit` (Unity abstraction).
- **Add API words** so these names are never harvested as ids:
  `awardachievements`, `claimachievements`, `updateachievements`,
  `achievementcode`, `invoketriggersbykey`, `activateachievement`,
  `claimachievement`.
- **Do not add** PlayFab, Beamable, Nakama core, UGS, or Firebase as
  achievement owners: their writes are statistics/analytics, and owner
  status would promote stat writes into false unlocks. Detection strings
  for analysis notes only.
- **Progress semantics differ per backend**: AccelByte/EOS incremental
  and brainCloud milestones have no client unlock moment (stat write is
  the trigger); Hiro's amount is progress units, not percent; Play Games
  increment and Game Center percent are the guarded cases Scout already
  handles. Any backend hook beyond owner recognition needs a specimen
  and explicit guard design — not a list entry.

Effort: S, including fixture tests with synthetic symbols. This is batch 1
material alongside Ren'Py (§7).

---

## 7. Prioritised roadmap

Batches are ordered by extraction reliability × Switch relevance ÷
effort. Each batch ships only when its acceptance criteria pass; batches
are independent and can be reordered if the corpus (§8) says otherwise.

**Standing acceptance criteria for every batch**

1. Synthetic fixture tests for every new parser/finder (crafted files in
   the engine's format, including malformed/truncated variants that must
   be refused, not crashed on).
2. Corpus regression: existing games' Scout patches byte-identical unless
   a change is intended and explained (the corpus-hash discipline from
   the `hook.cpp` split plan).
3. Host test suites green (`scout/tests/run.sh`, app host tests, language
   checks as applicable).
4. Progress-shaped APIs hooked only behind the 100% guard (§2.3);
   unreadable percent = refusal, tested.
5. **PC-verified ≠ console-validated.** Nothing is described as working on
   Switch until Choukri has tested it on hardware; release notes say
   which state each engine is in.
6. This document updated: §4 row, §5/§6 entry status, UNVERIFIED items
   resolved or carried forward explicitly.

**Batch 1 — Ren'Py extraction + backend owner names (S–M)**

- RPA reader (2.0/3.0) + restricted `.rpyc` string harvest (no unpickling
  of arbitrary objects); rank ids by `grant`/`register`/`progress`
  proximity; harvest `steam=` remappings; `persistent` reader design
  (same restricted-unpickler constraint).
- Backend owner/API-word additions per §6.3, with negative fixtures
  (PlayFab/Beamable/Firebase writes must not become unlocks).
- Acceptance: fixture `.rpa`/`.rpyc` with known id list extracted exactly;
  dynamic-id and remapped-id fixtures handled or explicitly reported as
  missed; corpus regression clean.

**Batch 2 — Godot deep, stage 1 extraction (M)**

- PCK directory parser (formats ≤3, encrypted-directory refusal with a
  clear note); file inventory in analysis output; harvest `.gdc`
  identifier/constant tables, `.scn`/`.res` strings, loose `.gd`, C#
  assembly strings; rank near `setAchievement`/`unlock_achievement`.
- Replace the blind 256 MB `.pck` scan; keep it as fallback for
  unparseable packs.
- Acceptance: fixture packs (Godot 3-style and 4-style) with known ids;
  encrypted pack refused gracefully; extraction attributed to files, not
  raw offsets. Stage 2 (live hook) is *not* in this batch — it waits on
  the stub-wrapper question (§5.2, §8).

**Batch 3 — RPG Maker / TyranoScript / SRPG Studio text parsers (M)**

- MZ detection fix (root-level `data/`), JSON event-command parser for
  `MapNNN.json`/`CommonEvents.json`, plugin JS scan, Greenworks/
  OrangeGreenworks/Steamworks-MV vocabulary.
- TyranoScript markers + `.ks` tag harvest with developer-tag discovery;
  `app.asar` reader if corpus specimens need it.
- SRPG Studio markers + loose `Script/`/`Plugin/` JS scan;
  `setAchievement` vocabulary; SDTS reader only on demand.
- Acceptance: fixture projects per engine with ids in event parameters
  (not code) extracted exactly; plugin-command aliases covered.

**Batch 4 — Cocos / Defold / Construct / GDevelop (S–M)**

- `sdkbox_config.json` parser (name→id list) + `sdkbox`/`sdkhub` owners.
- Defold `game.arcd`/`game.arci` reader + Lua constant harvest around
  `user_stats_set_achievement` (both `steam.*` and legacy `steamworks.*`).
- Construct/GDevelop markers + `data.json`/exported-JS parameter harvest
  (`Steamworks::ClaimAchievement`, Greenworks/Steamworks actions).
- MonoGame non-BRUTE decision point: if corpus specimens carry .NET
  assemblies, build the shared IL metadata reader (MonoGame + Unity Mono
  + Godot C#); if they are AOT/native, close the entry as covered by
  BRUTE + `makeNative`.
- Acceptance: per-engine fixtures; `.jsc`/encrypted variants refused
  with notes, not garbage ids.

**Batch 5 — Clickteam / Haxe / LÖVE / Solar2D / libGDX / Bevy / narrative (S–M, opportunistic)**

- Detection markers for all; `.love` zip opening + Lua scan (S);
  `SteamWrap_`/`HxSteam_` owner words; Ink/Yarn/Twine markers for
  analysis context.
- Parsers (CCN, `.hl`, `resource.car`) only when a corpus game demands
  one — each is M–L for an uncertain catalogue.
- Acceptance: markers fire on fixtures and stay silent on the existing
  corpus (no false engine attribution).

**Last — proprietary engines**

- Informational markers (engine names, archive magics) whenever cheap.
- RE Engine beyond TDB v71, MT Framework, and any other per-engine
  reflection/archive work only title-by-title, driven by corpus demand
  and open issues, with the same acceptance criteria. Expect L effort
  each and per-title drift (§5.17).

---

## 8. Open questions / verify in corpus

Do not invent answers to these; each needs a specimen from Choukri's local
game corpus, an open issue with a tester report, or a hardware test.

1. **Which of these engines actually appear** in the local corpus and in
   open issues? Engine detection markers already in Scout (Godot, Ren'Py,
   RPG Maker, Cocos2d-x, Clickteam, Defold, LÖVE, Haxe) mean analysis
   logs may already contain the answer — count them before reordering §7.
   No example games are claimed in this document beyond what the codebase
   itself attests (Katana ZERO for GameMaker); corpus counting replaces
   guessing.
2. **Godot stub question**: in a Switch Godot build, does the game's
   achievement wrapper survive as a stub, get ifdef'd out, or call a
   native replacement? Determines whether batch 2 ever gets a stage 2.
3. **Ren'Py / RPG Maker / TyranoScript runtime shape on Switch**: embedded
   interpreter (Python/JS) with readable scripts, native command table,
   or rewrite? Determines hook vs extraction-only for batches 1 and 3.
4. **MonoGame/Unity Mono/Godot C# metadata survival**: do Switch builds
   carry .NET assemblies with IL metadata, or AOT/native code only?
   Determines whether the shared IL reader (batch 4) is worth building.
5. **AccelByte Godot unlock name** and **Hiro Unreal names**: exact
   signatures UNVERIFIED in docs; confirm from SDK headers or a specimen
   before adding vocabulary that depends on them.
6. **Clickteam Steamworks object ACE names**: UNVERIFIED; needs the
   extension help file or a specimen. Do not guess.
7. **SDKBox JS/Lua unlock spelling** and `sdkbox_config.json` incremental
   flag key: confirm against the SDKBox version in a specimen.
8. **Construct/GDevelop Google Play Games action names** and GDevelop
   storage API: UNVERIFIED; only matters if a corpus game uses them.
9. **Backend presence in corpus**: do any corpus games contain AccelByte/
   brainCloud/Hiro/LootLocker strings? Owner additions (§6.3) are cheap
   either way, but a specimen would let fixtures use real symbol shapes.
10. **Incremental-backend semantics**: for AccelByte/EOS stat-threshold
    and brainCloud milestone titles, is hooking the stat write +
    definition table viable on Switch, or is recording/save-reading the
    honest ceiling? Needs a specimen with known definitions.
11. **W4 Consoles rollout**: Switch export availability and what happens
    to GodotSteam code in W4 builds (see §5.2). Re-check when the
    Foundation release lands; it may change Godot's priority and hook
    design.
12. **Save-reader overlap**: Ren'Py `persistent`, RPG Maker
    `.rpgsave`/`.rmmzsave`, TyranoScript `.sav`, Cocos `UserDefault` XML,
    libGDX Preferences XML — which of these already have TrophyNX readers
    or Save Lab twins, and which are new work? Cross-check before batch
    planning so extraction and save reading are not built twice.

---

*End of database. Update §3–§4 whenever Scout coverage changes; keep
UNVERIFIED markings honest; PC-verified is not console-validated.*
