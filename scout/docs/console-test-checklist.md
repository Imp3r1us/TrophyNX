# Console test checklist: Scout (TrophyNX 0.42.0)

Everything below was built and checked on the PC (corpus table, emulator) but never run in a game. One pass on the
Switch turns each line into a yes or a no. Tick the box, and note the result beside it.

## Before starting

- [ ] TrophyNX **0.42.0** with its live module (0.35.0), from the same build.
- [ ] Atmosphère's cheat service on (the running-game check reads memory through it).
- [ ] Each game updated to the version that is in the corpus. After an update, analyze again and reinstall the hook
      (the build changes).

**Two logs to read after each test:**

| Log | What to look for |
|---|---|
| `sdmc:/switch/TrophyScout/log.txt` | the running-game check: patch applied, how often the hooks ran, last name, bits set |
| `sdmc:/switch/TrophyNX/live_log.txt` | `UNLOCKED <id> (<name>) ... [memory, TrophyScout hook]`, or `[hook, reported by the game]` for a direct report |

**The `-` check** below means: while the game runs, press HOME, open TrophyNX from the **album**, then a game's Scout
panel > **L** (Tools) > **Check the running game**.

## 1. Save-based unlocks are kept next to a hook (TrophyNX 0.38.1)

SIGNALIS `0100307018934000`, which lost 7 save-based unlocks when its hook list hid the built-in one.

- [ ] Analyze and install the hook (Scout panel: A, then Y). `games/0100307018934000.json` should have
      `"created_list": true` if the SD had no list before.
- [ ] Start the game, load the save, then quit.
- [ ] TrophyNX shows the **7** save-based unlocks again.
- [ ] `live_log.txt` lists the source as the built-in or downloaded list **+** `games/0100307018934000.json`.

## 2. Achievement objects (0.15.17)

The id is read from a field of the achievement object instead of a string argument.

- [ ] **DAVE THE DIVER** `010097F018538000`: earn any achievement. The `-` check shows the hook ran and a bit set;
      `live_log.txt` has an `UNLOCKED` line with a Steam-style name.
- [ ] **Nine Sols** `0100D810170D0000`: earn any achievement. Write down the **last name's hash** the `-` check
      shows, even if no bit is set. Expected: probably no bit, because the id read is the save id
      (id + type name), not the Steam name. A no here confirms that the hook needs `XboxAch_ID` (+0x138) or
      `PsAch_ID` (+0x140) instead.

## 3. Turning a disabled achievement class back on (0.15.17)

- [ ] **Ultimate Chicken Horse** `0100FCF002A58000`: earn any achievement. The `-` check shows
      `NoAchievementChecker.SetAchievement` ran (count > 0) and a bit set. No crash at start or in a level.

## 4. Second hook on SIGNALIS (0.15.17)

- [ ] **SIGNALIS**: earn one achievement the save doesn't show. `NintendoAchievementsWorker.Unlock` ran
      (count > 0). Earlier sessions never set a bit, so a 0 here is still worth noting.

## 5. Recording when a port dropped its unlock calls (0.15.14)

On a game that already hooks, so a result is easy to check. Graveyard Keeper 2 `0100005027A18000` is the safest.

- [ ] **Tools > Record what the game does**, **Y** to install, restart the game.
- [ ] Follow [docs/scout.md](../../docs/scout.md), "Recording": check before, check while idle, do the action, check
      after.
- [ ] The last check lists the achievement's function among those that ran only during the action.
- [ ] Turn recording off and install the normal hook afterwards.

## 6. Unreal (0.15.x and 0.16.2)

- [ ] **GTA Trilogy** `0100C3C012718000` (0.16.2: hooked in the middle of a function, the first such cave): earn
      one GTA III achievement. No crash, and `UNLOCKED` with the right name.
- [ ] **Sifu** `01007B5017A12000` / **Poppy Playtime** `0100C3801C786000` (engine's WriteAchievementProgress):
      earn one achievement. `UNLOCKED` with the right name. Sifu only: load a save that already has achievements
      and check whether they come back at load (`m_OnSaveLoadedAchievements`, untested).

## 6b. Trophy names (0.16.18)

- [ ] **PlayStation trophy pack (0.55.0):** analyze a PS3 / Vita / PS4 port that ships `TROPHY.TRP` /
      `TROPCONF.SFM` in its RomFS, offline: the log names the pack and its NPWR id, the trophies show their real
      names without a TrueTrophies download, and earning one lights the trophy whose name matches. A PS4 pack
      (encrypted list) should only give the count, with names still fetched online.

Make Undertale's and Persona 5 Royal's hooks again online: TrophyNX should show the PlayStation names ("The Ruins"...), and a P5R unlock should light the trophy whose name matches what was earned.

## 7. Direct report (0.15.20–0.16.16; off from 0.16.17)

0.16.17: check that Undertale 010080B00AD66000, with a hook made again, no longer freezes on an unlock and that the unlock shows through memory.

SUPERHOT gets 0x10801 (no session left) and still unlocks through memory. Check one game that has room.

- [ ] **Graveyard Keeper 2**: earn an achievement. `live_log.txt` has `[hook, reported by the game]`, and the `-`
      check's report status shows a connect without error.
- [ ] If it shows 0x10801 too, the next step is to connect at game start instead of at the first unlock.
- [ ] **SUPERHOT** (hook made again with 0.16.7): earn two achievements. The `-` check shows 1 attempt, `Latched`,
      and both achievements recorded (no connect per unlock after the first 0x10801).
- [ ] **Cocoon** (resync): load a save, then press `-`. The `Resync` line shows calls started = returned, with no
      warning.

## 8. Newer finders and lists (0.16.8–0.16.12)

- [ ] **Phoenix Wright: Ace Attorney Trilogy** `0100CB000A142000` build 4CF85F82 (0.16.9): hook on
      `TrophyCtrl.set_tropthy` (main+0x986180, w1). Start a new game: `First Steps` (id 26) should be recorded.
- [ ] **Undertale** `010080B00AD66000` build 24DB41FC (0.16.10, 0.16.12): GameMaker VM hook on script 243
      `trophy_unlock`. Earn the first one (`ruins`): recorded by name, and named from the TrueTrophies list.
- [ ] **TrueTrophies list on the console** (0.16.11): after analyzing Persona 4 Golden with no list on the SD,
      `lists/010062B01525C000.txt` is fetched (50 trophies) and `TROPHY_34` is named "The Other Self".

## 9. Keys and SUPERHOT (0.16.13, from a user's log)

- [ ] **Complete title.keys** (Lockpick_RCM on current firmware): Garfield - Escape From Monday, FEZ, Heavenly Bodies
      read `main` again. The log says `title key from title.keys, titlekek_XX` (0.16.12 failed every game here).
- [ ] **SUPERHOT** hook made by 0.16.13: start the Subway level. Before, the `-` check showed `Last name passed:
      0xA3C91014 (not in the list)`: that is `subway`, now in the table through the built-in id map. It should be
      recorded.

## 10. Hook into a Steam-made list (0.16.14)

- [ ] A game whose list on the SD (`switch/TrophyNX/games/<TID>.json`) was made from Steam (entries carry `"steam"`):
      install its hook (Y). Each achievement appears once in TrophyNX, with `_hook_rule` beside its own rule,
      not a second copy named after the internal id.

## Results

| # | Game | Result | Notes |
|---|---|---|---|
| 1 | SIGNALIS (lists) | | |
| 2 | DAVE THE DIVER | | |
| 2 | Nine Sols | | hash: |
| 3 | Ultimate Chicken Horse | | |
| 4 | SIGNALIS (2nd hook) | | |
| 5 | Graveyard Keeper 2 (recording) | | |
| 6 | GTA Trilogy | | |
| 6 | Sifu / Poppy Playtime | | |
| 7 | Graveyard Keeper 2 (direct report) | | status: |
| 8 | Phoenix Wright Trilogy | | |
| 8 | Undertale | | |
| 8 | TrueTrophies list (P4G) | | |
| 9 | Complete title.keys | | |
| 9 | SUPERHOT subway | | |
| 10 | Steam-made list, no duplicates | | |

## Scout inside TrophyNX (TrophyNX 0.42.0, module 0.35.0; PC only so far)

Install both files and restart. Do the first two once from the album and once with R held on a game.

- [ ] **Scout tab** (L / R): a game hooked earlier by TrophyScout shows "Hook installed".
- [ ] **Analyze and install:** A on a game, A to analyze, Y to install, restart the game, unlock one. For a game
      TrophyScout 0.16.19 hooked: is it the same hook? A big Unity or Unreal game from the album: does it finish?
- [ ] **Names:** X (Steam), then ZL (update check) still reaches the network: the shared connection wasn't closed.
- [ ] **Hiding:** Settings > Scout achievements hidden: gone from the list and the 100%, no popup. Shown: back.
- [ ] **Remove:** `-` deletes the patch folder and Scout's achievements; the unlocks stay.
- [ ] **Live check** (L > Check the running game): over a hooked game, it says the patch is applied and counts
      unlocks; with no game, with a game without a hook and after a game update it says so.
- [ ] **Recording, whole flow:** Record > Y > restart game > Check (snapshot) > idle > Check > action > Check > A on a
      function > pick the achievement > Chosen events > A > Y > restart > the achievement unlocks. `-` in Chosen
      events removes a line.
- [ ] **Memory search to a rule:** new search on a visible value, go back to the game, change it, refine, make a rule
      from a `main+` candidate (and from a pointer path, after a game restart); the achievement unlocks. Note how long
      the search and an unknown-value snapshot take, and whether the search is still there after reopening TrophyNX.
- [ ] **Memory copy:** Advanced row > the size and free space are right > Yes > holding B stops it, and no `snap.bin`
      is left in `switch/TrophyScout/memsearch/<TID>`.
- [ ] **Recording over a hook that works:** Tools > Record warns first; turned off, the normal hook is installed again
      and its achievements are back in the list (Ultimate Chicken Horse: 31).
- [ ] **− for the running game (0.58.0):** from the album over a hooked game, the footer shows "− Running game" (not without a game);
      − opens what was recorded. Unlock one more, come back: it is marked New; A links an unnamed one, and its popup has that name.
- [ ] **Hidden descriptions (0.58.1):** analyze a game whose Steam list has empty descriptions (NEW MONOPOLY); the log's "descriptions:" line, the `# descriptions:` line in `lists/<TID>.txt`, the texts on the game's page after installing.
- [ ] **Names worked out (0.58.0):** analyze Overcooked! 2 again; the log's "clues:" line and "names from the reference list by ...". Check the time and memory of the analysis too.
- [ ] **Share my names (0.58.0):** after a link, L on that page (or the game's page) asks, sends, and isn't offered again until a name changes.
- [ ] **Keyboard from the album** over a running game (memory search Y, Steam "type a name"): it may refuse to open.
      Then the digit picker still works and the app shows why.
- [ ] **Touch** (handheld): panel buttons, Tools rows, scrolling the lists, tapping digits in the number picker.
- [ ] **Script hook (Balatro):** Scout > Start the analysis reads `globals.lua` from the installed game (with its update) >
      Install > restart: the game starts, shows its own popup, and the achievement unlocks in TrophyNX. Remove the hook:
      the game is as before. After a game update, the copy is gone and the panel says the hook is out of date.
- [ ] **Unlock log text (Castle Crashers Remastered):** Scout > Start the analysis finds main+0x1C1550 and names 12 of 12; install,
      restart the game, then beat the Barbarian Boss, or dig up items, and check the popup and its name.
- [ ] **MAGES. script command (STEINS;GATE ELITE):** Scout > Start the analysis finds main+0x4E3F8 and names 26 of 26; install,
      restart the game, finish the prologue: "Prologue of the Beginning and the End" pops up. Opening and closing the menus unlocks
      nothing ("Cruel Sister" would be the wrong one).
- [ ] **Emptied unlock (The Lord of the Rings: War in the North, 0.51.0):** Scout > Start the analysis finds main+0x912A60, main+0x912A70 and
      main+0x912C08 and names 46 of 46; install, restart the game. Revive a fallen ally: "Where there's life, there's hope" pops up.
      One kill must not unlock "Foe-hammer" (200 kills).
- [ ] **Unreal's own unlock (It Takes Two, 0.52.0):** remove the recording hook, Scout > Start the analysis finds main+0x318AD9C. The report's
      "Ids given to them" line lists the names from the scripts: keep it, to link them to the real titles. Install, restart the game,
      earn one achievement: it pops up.
- [ ] **The game's own list (Mina the Hollower, 0.59.0):** Scout > Start the analysis finds main+0x33A89C and names 50 of 50; install, restart the
      game, buy something for the first time or beat the first boss on a new save: the right achievement pops up, once.
- [ ] **RE Engine and limits (Monster Hunter Rise, 0.51.0):** Scout > Start the analysis with TrophyNX opened from a game (hold R): it ends,
      with a hook at main+0x665E120 and main+0x665E200. Opened from the album: it stops with "why it didn't work: not enough memory"
      and the app stays open. Close the app during the hook search, analyze again: the search is skipped once, with the reason.
- [ ] **Translated titles (0.55.1):** with the console in Russian (or another language that renames the game), Scout > Start the analysis finds
      the game on Steam: the log shows a second search with "(English title)".
- [ ] **PlayStation names (0.49.0):** THEATRHYTHM FINAL BAR LINE: Scout > Start the analysis finds nothing on Steam, then takes the
      PlayStation names by itself. Note how long the first search takes (it downloads the list of games). In the search, R switches
      between Steam and PlayStation, and "theatrythm final bar line" typed with that mistake still finds it.
- [ ] **Script search:** a game with readable scripts and no recipe: Tools > Last analysis lists them. Note the time it adds.
- [ ] **Other platforms' APIs (0.46.0):** a port that unlocks through Epic EOS / Xbox / GOG Galaxy / Google Play
      (no Steam function): analyze, install, earn one achievement in game: it pops up. For a progress game
      (Xbox / Google Play / Game Center), check a halfway report does **not** unlock it and the 100% one does.
      Also re-analyze one game that hooked before 0.46.0: same hook as before.
