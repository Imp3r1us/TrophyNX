# TrophyNX

**Achievements for your Nintendo Switch games.** A homebrew app for a Switch running Atmosphère that reads your play
statistics and saves (read-only), unlocks achievements, and shows a popup in game the moment you earn one.

[![Latest release](https://img.shields.io/github/v/release/Imp3r1us/TrophyNX?label=release)](https://github.com/Imp3r1us/TrophyNX/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/Imp3r1us/TrophyNX/total)](https://github.com/Imp3r1us/TrophyNX/releases)
[![Build](https://github.com/Imp3r1us/TrophyNX/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/Imp3r1us/TrophyNX/actions/workflows/build.yml)
[![License: GPL v2+](https://img.shields.io/badge/license-GPL--2.0--or--later-blue)](LICENSE)
[![Save Lab](https://img.shields.io/badge/Save%20Lab-online-8a2be2)](https://imp3r1us.github.io/TrophyNX/)

![Achievement popup in Breath of the Wild](docs/popup-botw.jpg)

> **Help wanted!** TrophyNX is a one-person project and grows with its players: save files, achievement ideas and
> tests on more games. See [How you can help](#how-you-can-help).

## Contents

- [Features](#features) · [Supported games](#supported-games) · [Install](#install) · [Usage](#usage)
- [Live achievements while playing](#live-achievements-while-playing) · [Save captures](#save-captures-record-a-game-share-over-wi-fi)
- [Making your own lists](#making-your-own-lists) · [Troubleshooting](#troubleshooting) · [How you can help](#how-you-can-help)
- [Project structure](#project-structure) · [Roadmap](#roadmap) · [Credits](#credits) · [License](#license)

## Features

- **Achievements for every game**: first launch, hours played, launches, days played, streaks, screenshots… from the
  system's own play log and album. Plus global ones across your whole library.
- **Save-based achievements for 40+ games**: Breath of the Wild, Tears of the Kingdom, Super Mario Odyssey, Smash
  Ultimate, Hollow Knight, Hades, Cuphead, Celeste, Balatro… Many follow the game's Steam achievements.
- **Popups while you play**: the live module unlocks during play (when the game saves, when it closes, from its
  memory) and draws a card over the game, with a sound. Card, colours, position, size and sound are yours to choose.
- **In-game menu**: a Tesla / Ultrahand overlay lists the running game's achievements and progress.
- **Bronze, silver, gold and platinum medals**, points, a profile card and two looks: a game grid or the classic list.
- **Honest support status**: each game says whether its list is Tested, Unverified, In progress or Requested.
- **Scout**: for games whose save shows nothing, TrophyNX can read the game's code and make an unlock hook
  (needs your `prod.keys`; not every game). See [docs/scout.md](docs/scout.md).
- **Your own lists**: achievement lists are plain JSON. The online [Save Lab](https://imp3r1us.github.io/TrophyNX/)
  compares your saves and drafts them for you.
- **Updates from the app**, and new or fixed lists arrive on their own, without an update.
- **English, French, Spanish and Brazilian Portuguese**, and more through a language file. Achievement names come in
  your language too when Steam has them.
- **Read-only**: saves are opened with the system's read-only save API and game memory is only ever read.
  Unlocks stay on your SD card.

| Overview | Library |
|---|---|
| ![Overview: the last games played, points, latest unlocks and games almost finished](docs/ui-overview.png) | ![Library: the selected game shown large, then every game as a card](docs/ui-library.png) |
| **Game page** | **Scout** |
| ![Game page: progress, the achievement list, the next goal and the game's tools](docs/ui-game.png) | ![Scout: identify the game, analyze it, match its achievements](docs/ui-scout.png) |

Prefer the original layout? **Settings > Theme** switches to the classic look and back.

![Classic look: game list on the left, achievements on the right](docs/ui-classic.png)

*Screenshots from the PC preview build (placeholder icons and play times).*

## Supported games

| Source | Works for | Examples |
|---|---|---|
| Play statistics (system play log) | **every installed game** | first launch, 10/50/100 hours, 25 launches |
| Global | your whole library | play 5/20/50 games, 100/500/1000 hours, unlock 25/100 achievements |
| Play log, themed | **28 more games** (Persona 5 Royal, Metroid Dread…) | 1 launch goal + 3 play-time goals named after each game, scaled to its length |
| Live memory | **any game**, per game version | money, level… with a `memory` list ([about 300 unverified drafts](drafts/memory/README.md)) |
| Save file | **40+ games**, below | |

**Does my game read the save, or does it need a hook?** See [the list of games](docs/games.md). The app also says it on each
game's card: **Save** or **Needs a hook**.

<details>
<summary><b>Games with save-based lists</b></summary>

| Game | Achievements | Examples |
|---|---|---|
| **Monster Hunter Rise** | 100 (from the save; also live from its memory, version 16.0.2) | the Guild Card awards of the base game and Sunbreak: Kamura Amulet, Dreadnought Destroyer Plaque, Gold Crown Plaque… |
| **Zelda: Breath of the Wild** | 33 (also live, from its memory) | first minutes (Old Shirt, Sheikah Slate, leaving the cave), shrines, Divine Beasts, Master Sword, Ganon, Koroks, hearts, stamina, Lynels… |
| **Zelda: Tears of the Kingdom** | 37 | shrines, Skyview Towers, Lightroots, Koroks, caves, wells, Bubbulfrogs, Gleeoks… |
| **Super Smash Bros. Ultimate** | 23 + 4 play-time | fighters unlocked, KOs, Classic Mode, World of Light, spirits, online, Elite Smash… |
| **Super Mario Odyssey** | 59 + 4 play-time | Power Moons, captures, kingdoms visited and cleared, regional coins, outfits, souvenirs, checkpoints, Jaxi, Toadette's achievements… |
| **Hollow Knight** | 56 + 4 play-time | charms, masks, soul vessels, every boss and dream boss, Dreamers, grubs, Hunter's Journal, Colosseum, Grimm Troupe, pantheons, 112%… |
| **SIGNALIS** | 13 + 4 play-time | the game's own 13 achievements, with their original names (3 endings hidden) |
| **DELTARUNE** | 30 + 4 play-time | the 30 PS4/PS5 trophies: chapter ends without anything else; all of them with the [trophy patch](tools/deltarune/README.md) |
| **Hades** | 41 + 4 play-time | 38 of the 49 Steam achievements, from the game's own conditions: escapes, prophecies, keepsakes, companions, aspects, Codex, fishing… |
| **DAVE THE DIVER** | 56 + 4 play-time | the 56 Steam achievements, from the game's own record and counters |
| **Blasphemous** | 45 + 4 play-time | the 45 Steam achievements, from the game's own achievement tracker |
| **Slay the Spire**, **Vampire Survivors**, **Vampire Crawlers** | 46, 243, 161 (+ 4 each) | every Steam achievement, from the game's own record |
| **OCTOPATH TRAVELER** | 22 | travelers, levels, story chapters, chests, side stories, enemy weaknesses |
| **KINGDOM HEARTS HD 1.5+2.5 ReMIX** | 53 + 5 play-time | 53 of the 197 Steam achievements of KH Final Mix and KH II Final Mix: keyholes, cups, superbosses, Data Organization XIII… (every save slot counts) |
| **Paper Mario: The Origami King** | 16 + 4 play-time | coins, battles won, ring puzzles, cheers, museum… |
| **Cuphead** | 42 + 4 play-time | 42 of 42 Steam achievements, from the game's own `unlockedAchievements` list |
| **Untitled Goose Game** | 24 + 4 play-time | 21 of 25 Steam achievements: finishing, every bonus goal, the four "Quickly" lists, the secret prize |
| **Tetris Effect: Connected** | 8 + 4 play-time | 4 of 41 Steam achievements: player level 10 / 30 / 50 / 100, game modes, in-game play time |
| **SpongeBob SquarePants: The Patrick Star Game** | 9 + 4 play-time | 3 of 33 Steam achievements: Gary's park, the art show, Plankton's treasure, mission tasks, sand dollars |
| **Surgeon Simulator CPR** | 2 + 4 play-time | "Doctor Doctor" and "Pinky Swear", each in its own save file |
| **BALL x PIT** | 66 + 4 play-time | 66 of 82 Steam achievements: every level, with 10 / 30 characters, with each character, the DLC levels, kills, buildings… |
| **Katana ZERO** | 9 + 4 play-time | 9 of 22 Steam achievements: the five keys, beating the story, Hard Mode, the speedrun Gold Medal |
| **Hollow Knight: Silksong** | 30 + 4 play-time | 30 of 52 Steam achievements: bosses, wishes, the Citadel song, two endings, 100%, speedruns, Steel Soul |
| **PC Building Simulator** | 36 + 4 play-time | 36 of 94 Steam achievements, from the game's own counters: money, jobs, levels, workbenches, benchmarks (not verified yet) |
| **Matchpoint: Tennis Championships** | 16 + 4 play-time | 16 of 23 Steam achievements, from the game's own record (not verified yet) |
| **Little Goody Two Shoes** | 15 + 4 play-time | 15 of 40 Steam achievements, from the game's own record (not verified yet) |
| **Shovel Knight: Treasure Trove**, **TOEM**, **Contra: Operation Galuga** | 138, 48, 41 (+ 4 each) | every Steam achievement, from the game's own record (not verified yet) |
| **THE HOUSE OF THE DEAD: Remake** 1 and 2 | 41, 36 (+ 4 each) | every Steam achievement, from the game's own record (not verified yet) |
| **Caves of Qud**, **Zombie Rollerz: Pinball Heroes**, **EVERSPACE** | 150, 73, 33 (+ 4 each) | every Steam achievement, from the game's own record (not verified yet) |
| **Formula Legends**, **Chasm**, **Expeditions: A MudRunner Game** | 25, 20, 20 (+ 4 each) | every Steam achievement, from the game's own record (not verified yet) |
| **Barony**, **Minecraft Dungeons II**, **Discounty** | 233, 33, 10 (+ 4 each) | 233 of 301, 33 of 42 and 10 of 23 Steam achievements, from the game's own record (not verified yet) |
| **Mina the Hollower** | 50 + 4 play-time | every Steam achievement, from the game's own record (not verified yet) |
| **Brotato** | 177 + 4 play-time | 177 of 200 Steam achievements, 62 of them for the Abyssal Terrors DLC (not verified yet) |
| **Graveyard Keeper 2**, **SpongeBob SquarePants: Titans of the Tide** | 17, 14 (+ 4 each) | 17 of 38 and 14 of 27 Steam achievements, from the game's own record (not verified yet) |
| **Croc Legend of the Gobbos** | 36 + 4 play-time | every achievement but "Kersplatinum!", from the game's own record |
| **PAW Patrol World** | 21 + 4 play-time | the 21 Steam achievements, from the game's own record |
| **Demon Slayer: The Hinokami Chronicles** 1 and 2 | 37, 22 (+ 4 each) | 37 of 47 and 22 of 38 Steam achievements, from the game's own record |
| **Stardew Valley** | 42 + 4 play-time | 42 of 49 Steam achievements: the game's own record, the mines, skill levels |
| **Risk of Rain 2** | 205 + 4 play-time | every Steam achievement, from the game's own record (the newest DLC may not be on Switch) |
| **Sonic Origins** | 12 + 4 play-time | rings, enemies, Spin Dash, S rank missions, Mirror Mode and the museum (movies, sounds, art); reads the 2022 save and the current one |
| **TMNT: Shredder's Revenge** | 26 + 4 play-time | 26 of 30 Steam achievements, from the game's own record |
| **Bluey: The Videogame** | 22 + 4 play-time | every Steam achievement, from the game's own record |
| **Aeterna Noctis** | 21 + 4 play-time | 21 of 142 Steam achievements: bosses, story, level 20, 1,000 deaths |
| **Doki Doki Literature Club Plus!** | 19 + 4 play-time | every Steam achievement, from the game's own record |
| **Crash Bandicoot 4** | 17 + 4 play-time | 17 of 51 Steam achievements: gems, relics, N. Verted levels, tapes, 100% and 106% |
| **No More Heroes 3** | 10 + 4 play-time | 10 of 51 Steam achievements: the end of the story and full collections |
| **Sonic Mania** | 3 + 4 play-time | 3 of 18 Steam achievements: an ending, all silver and gold medallions |
| **And more** | | Balatro, Celeste, Cat Quest, CrossCode, FEZ, Diablo II: Resurrected, DRAGON BALL Z: KAKAROT, Enter the Gungeon, The Binding of Isaac: Afterbirth+, Skyward Sword HD, Sifu, Moonlighter, We Love Katamari REROLL+, Overcooked!, Reigns, The Drifter, Heavenly Bodies, THEATRHYTHM FINAL BAR LINE… |

Every list is in [`romfs/games/`](romfs/games) (one file per title ID), and each game's page in the app shows its
status. Heavenly Bodies and THEATRHYTHM have encrypted saves, and DELTARUNE's trophy patch needs a file from your own
copy of the game: see [Getting game files from your Switch](docs/dumping-guide.md).
</details>

Unlocks are permanent: if you later delete or overwrite a save, what you unlocked stays unlocked. When a game has
several save slots, the best slot counts.

**How sure is each list?** Every game shows its support status on its card and its page: **Tested** (a player
confirmed the achievements unlock correctly, on the game version shown), **Unverified** (the list reads the save,
but nobody has confirmed it yet: most lists today), **In progress** or **Requested** (no list yet, an issue asks for
one). The game page also shows the save reader and known limits; its **debug log** has the full details. Only confirmations on record count:
see [Support status](docs/custom-achievements.md#9-support-status-mark-a-list-as-tested).

## Install

You need a Switch running [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) and its Homebrew Menu.

1. Download `TrophyNX-sd.zip` from the [latest release](https://github.com/Imp3r1us/TrophyNX/releases/latest).
2. Unzip it at the **root of the SD card**. It holds:

   | File | What |
   |---|---|
   | `switch/TrophyNX.nro` | the app |
   | `atmosphere/contents/420000000000AC01/` | the live module `sys-trophynx` (popups while you play), started at boot (`flags/boot2.flag`); `toolbox.json` lets ovl-sysmodules toggle it |
   | `switch/.overlays/TrophyNX.ovl` | the in-game menu (needs a Tesla / Ultrahand menu and nx-ovlloader) |

3. Restart the console (or start the module from ovl-sysmodules), then open **TrophyNX** from the Homebrew Menu (album
   or title override both work) and pick your user.

The app also starts the live module if it isn't running; the Overview's status line says whether it runs, or why
it couldn't start.

**Updating:** Settings > **Check for updates**. It installs the newest release (the app and/or the live module, every file
checked before anything is replaced), and new or fixed achievement lists arrive on their own once a day when the
console is online. Details, and the test-build channel: [docs/updates.md](docs/updates.md).

## Usage

### Controls

The buttons that do something are always written at the bottom of the screen.

| Button | Action |
|---|---|
| D-pad (or stick) | Move. Left from the first column goes to the sections; on a game's page, Right goes to its tools |
| A | Open, confirm. On an achievement: its details |
| B | Back. In the Library: quit (asks first) |
| X | Library: sort. Game page: filter (all, unlocked, locked, hidden, from Scout) |
| Y | Scout, for the selected game |
| − | What the running game just unlocked (TrophyNX opened from the album over it) |
| L / R | Previous / next section (Overview, Library, Recent, Scout, Settings). Game page: previous / next game |
| ZL / ZR | Page up / down |

- **Game page, on the right:** Scout, **save captures** (record the save each time the game closes), the **debug log** (what
  was read, values, errors) and **re-lock**. To re-lock one achievement, open its details.
- **Settings:** the look, popups / sound / **language**, **rescan** (after playing), **compatibility scan** (which saves could get
  their own achievements, see [Share your saves from the app](#share-your-saves-from-the-app)), **updates**, debug log, re-lock everything.
- **Classic look** (Settings > Theme): the first design, with its own buttons: Y rescan, X debug, − re-lock, ZL update, ZR save
  captures (compatibility scan on Overview), left stick press for the new look, right stick press for the settings.

**Touch screen:** tap a game, an achievement, a section or a settings row to select it, and tap the selected one again to
open it (or change the setting's value). Drag a list up or down to scroll it. Every button shown at the bottom of the
screen can be tapped as well.

**Scout** (**Y** on a game) finds a game's own achievements in its code: see
[docs/scout.md](docs/scout.md).

**Tip:** a game suspended in the background keeps its save locked. Close it before scanning in the app.

### First test (5 minutes with Breath of the Wild)

1. Start a **new game** in BotW. In the Shrine of Resurrection, open the chests (Old Shirt, Well-Worn Trousers),
   take the Sheikah Slate from its pedestal, walk out of the cave and pick up a Tree Branch.
2. **Save**: open the menu (+) → System → Save. (Autosaves also work, but a manual save is certain.)
   The new game goes into its own slot; the app checks every slot and uses the best one.
3. **Close the game** completely: HOME → X on the game → Close. With the live module, the popups appear a few
   seconds later.
4. Open TrophyNX. Expected: **Rise and Shine**, **Sheikah Slate** and **Out of the Cave**.

Already-unlocked achievements never re-lock on their own. To replay a test, re-lock it (one achievement in its details,
a game on its page, or everything in Settings), then **rescan** in Settings: anything the save still qualifies for unlocks again.

### Files on the SD card

```
sdmc:/switch/TrophyNX/
  unlocks/<user-id>.json        your unlocked achievements (with unlock dates)
  games/<TITLEID>.json          optional: your own achievement sets (override the built-in ones)
  lists/                        achievement lists downloaded without an app update
  universal.json                optional: replace the play-time achievements
  theme.txt                     the look you picked ("new" or "classic")
  prefs.json                    the Settings page: language ("" = automatic, "en", "fr", "es", "pt"), play-time sets hidden, games switched off
  popup.json                    popup settings (docs/live-module.md, "Popups")
  keys/<name>.txt               passwords of encrypted saves (docs/encrypted-saves.md): yours only, never share them
  lang/<code>.json              optional: a language file that wins over the built-in one, or adds a language (docs/translating.md)
  definition_errors.txt         written only if one of your JSON files has a problem
  log.txt                       full report of the last scan (same content as the X debug view)
  live_log.txt                  what the live module did (unlocks, scans on close, live save, health)
  overlay/<TITLEID>.json        the game's achievements for the Tesla overlay (written by the app at each scan)
  overlay/<TITLEID>.live.json   progress written by the live module while you play (removed by the next app scan)
  overlay/module_status.json    written by the live module: popups paused for low memory, kept on, low resources
  popups_force.flag             the overlay's "Keep popups on" switch (delete it to go back to automatic)
  cache/                        icons and unlock sounds prepared for the live module (safe to delete: made again)
  update_log.txt                last in-app update: each file replaced (or why not) and the live module restart
  scan_bundle.json              written by the compatibility scan: save formats + copies of readable saves (upload for drafts)
  scan_report.txt               written by the compatibility scan: the same verdicts in plain text, with the time each game took
  shared_scans.txt              the ids of your save shares (ask for deletion with them)
  reports.json                  your answers to "Does this work?"
  names_sent.json               the achievement names you shared
  captures/settings.json        games recorded on close and how many captures to keep
  captures/<TITLEID>/<stamp>/   one save capture (the save's files) + <stamp>.json (time, session length, CRC32s)
```

## Live achievements while playing

The live module `sys-trophynx` unlocks achievements without opening the app, with a popup over the game:

| When | For | How |
|---|---|---|
| **The game closes** | every game with a save-based list | its save is free again: the module reads it a few seconds later with the app's own rules |
| **The game saves** (experimental) | every game with a save-based list | the module notices the new save in the console's storage and reads it, without getting in the game's way |
| **Continuously** | Breath of the Wild, and any game with a `memory` list | values in the game's memory (read-only, through Atmosphère's cheat service) |
| **Every minute** | every game | play-time and launch achievements |

- **Popups**: a card drawn on its own layer above the game (also in screenshots and recordings), or an Ultrahand
  toast when the layer can't be created. **Settings > Popups, sound and language** in the app chooses the card, colours,
  position, size, duration, sound and what is shown, with a live preview.
- **In-game menu**: open the Tesla / Ultrahand menu (default **L + D-pad Down + right stick**), pick **TrophyNX**:
  the running game's achievements, in progress first, with their progress. **Open the app once** after installing,
  so every game gets its list there.
- **Safety**: the module only reads, touches only real installed games (not homebrew), keeps very little memory and
  steps back when the console runs low (popups become small notices until it recovers).

Everything about it, from `popup.json` to its log lines: [docs/live-module.md](docs/live-module.md).

### Save captures (record a game, share over Wi-Fi)

To make achievements for a game, the Save Lab compares saves taken at different moments. TrophyNX can take them for you:

1. In the app, open the game, **Save captures**, then **A**: recording is on for that game.
2. Play. Each time you **close** the game (HOME, then X), the live module copies its whole save to
   `sdmc:/switch/TrophyNX/captures/<TITLEID>/<date-time>/` (with the length of the session that just ended).
   A running game keeps its save locked, so closing it is the moment a copy can be taken: close it after each step
   worth comparing (a boss, a new item, a chapter). A save that didn't change since the last capture is not kept twice;
   the last 20 captures per game are kept (`"keep"` in `captures/settings.json`, up to 200); saves above 128 MB are skipped.
3. Back in the app, **Save captures** on the game, then **Y** (*Share over Wi-Fi*): the screen shows an address such as
   `http://192.168.1.20:8080`. Open it on your phone or computer, on the same Wi-Fi: the Switch serves the Save Lab
   itself, with a **From your Switch** panel listing the captures. Pick some, **Load**, then ⚡ Auto or Differences.
   **Download .zip** packs the selected captures, to attach them to a [Save batch issue](https://github.com/Imp3r1us/TrophyNX/issues/new?template=save-batch.yml).
4. Or stay on the console: **Save captures**, then **X** (*What changed*) compares the last two captures. Every value
   that changed is listed, the likeliest achievement conditions first (a name added to a list, false -> true, a small
   counter going up); values that also changed in the session before (play time, seeds) are greyed out at the bottom.
   **L / R** go to older / newer sessions, and the selected change shows its rule (`{"type":"count","path":...}`).
   Saves the app can read as a tree (JSON, GVAS, .NET, Lua, XML, GameMaker, RPG Maker...) are compared by path; other
   files by offset (little-endian words), and a file that changed almost everywhere is reported as encrypted or compressed.

The share server is read-only, only serves the capture folders, and runs only while that screen is open
(the console doesn't go to sleep meanwhile). B stops it. In the panel, − twice deletes the game's captures.
Log lines: `capture: ...` in `live_log.txt`.

## Making your own lists

Achievement lists are plain JSON, so you can add or tweak them without recompiling: drop a file named after the
game's title ID in `sdmc:/switch/TrophyNX/games/`.

- **Step by step**: [Making your own achievement list](docs/custom-achievements.md): ready-made drafts, finding a
  game's title ID and save files, play-time lists for any game, save-based rules, testing, sharing.
- **The Save Lab** (<https://imp3r1us.github.io/TrophyNX/>): a single page that runs in any browser, phones
  included, and your saves stay on your device. It compares saves, finds what changed and drafts the achievements;
  its **🌐 Share with everyone** button (tab 5) sends your list to [`drafts/community/`](drafts/community) through a
  checked pull request, so everyone can use it (your saves are never sent).
- **Encrypted saves** (THEATRHYTHM, Heavenly Bodies): [Getting game files from your Switch](docs/dumping-guide.md)
  and [encrypted saves](docs/encrypted-saves.md).
- **PC → Switch**: many Switch games keep their PC save format. the **compatibility scan** (Settings) writes `scan_bundle.json`;
  it holds each game's save format and verdict (supported, draftable, text, binary, encrypted) plus copies of the
  readable saves. Upload it to `samples/` and the *PC to Switch* workflow (no Steam key needed) opens a pull request
  with drafts made from the games' Steam achievements, with a confidence for each rule (no AI involved). Or do the
  same on your phone in the Save Lab, tab 6. See
  [tools/pc2switch](tools/pc2switch/README.md).
- **Reference**: every reader, path syntax and rule type in [docs/reference.md](docs/reference.md).

## Troubleshooting

Open the game and its **debug log**: it shows what was read. With Breath of the Wild, for example:

| Debug line | Meaning |
|---|---|
| `Save mount failed: rc=0x7D402 ... no save data` | this user has no save for the game (wrong user picked?) |
| `Save mount failed: rc=...` (other code) | the game is probably still running or suspended: close it and rescan |
| `N/game_data.sav: not present` for every slot | save folders are named differently than expected |
| `... NOT RECOGNISED` | file found but the header is unknown (game version?) |
| `old_shirt: 0 / 1 [not yet]` | save read fine, the flag isn't set yet in that save: save again in game |
| `!! 1/1 flag(s) missing in save` | the flag name doesn't exist in this save (wrong name or version) |
| `NEW UNLOCK: ...` | unlocked during this scan |

No popups while playing? Press **X** on Overview: the bottom shows the live module's log (`live_log.txt`). What its
lines mean: [docs/live-module.md](docs/live-module.md#popups). Still stuck? Open a
[Bug report](https://github.com/Imp3r1us/TrophyNX/issues/new?template=bug.yml) with `log.txt` and `live_log.txt`.

## How you can help

Every game needs someone to work out *where* its progress is stored and *which* achievements make sense.
That is where help is needed most, and you don't need to know how to code.

### Send a save TrophyNX can't read

After a game update, its save can change: the game's page then says that the save comes from another version of the game,
and nothing is unlocked from it. **Send this save**, on the right of that page, shares this game's save so your version can
be added. What is sent and what for is shown first (see below), plus the game's version; nothing leaves without **X**.

### Share your saves from the app

The quickest help, no account needed. After the compatibility scan (Settings), the app lists your games
that have a save. Tick the ones to share (**A**, **Y** for all / none) and press **X**, or **B** to keep them to
yourself: nothing is sent otherwise.

- **What is sent:** every save file of the ticked games (a backup, like JKSV), each game's name and title id, and the
  app version. Your user id is not sent, but a save can still hold a name you typed in a game.
- **What for:** writing and checking achievement lists. Shared saves are never published, and are deleted after 90 days.
  Every week the *PC to Switch* workflow drafts lists from them.
- **Deleting them:** the ids of your shares are in `switch/TrophyNX/shared_scans.txt`. Open an issue with them.
- Collector setup (for maintainers): [tools/share-worker](tools/share-worker/README.md).

### Say whether a list works

**Does this work?**, on the right of a game's page, appears once its save has unlocked something. Answer **Yes, all
correct**, or **No** and tick the achievements that are wrong.

- **What is sent:** your answer, the game and its version, the versions of the app and the list, which achievements are
  unlocked, and a random number for that game, so that a new answer replaces the old one. No name, no user id. Your save
  goes with it only if you add it (**Y**).
- **What for:** the answers are counted every day in the *Player reports* issue on GitHub, without anything about you, and
  deleted from the collector after 90 days. Two "yes" for the same version and no "no": the list is proposed as **Tested**.

### Share the names you gave

Some games only give Scout numbers ("Achievement 12"). Once you linked one to its real achievement, **Share my names** appears on the
game's page (and **L** on the running game's page). It sends the names, the game, the app's version and a random number for that
game. No name of yours, no user id, no save. When two players give the same name and nobody another one, it is proposed on GitHub; once accepted,
everybody gets it with the next lists. Names are only ever taken from the game's Steam list.

### 1. Share batches of saves (most useful)

Achievements are made by comparing saves of the same game at different moments. For a game you'd like supported:

1. Easiest: turn on **save captures** for the game (on its page in TrophyNX, see
   [Save captures](#save-captures-record-a-game-share-over-wi-fi)), play, close the game after each step, then
   share them over Wi-Fi and press **Download .zip** in the Save Lab. Or back up your save with
   [JKSV](https://github.com/J-D-K/JKSV) (or another save manager) at a few points:
   - a **fresh** save (just after the intro),
   - saves right **after specific events** (first boss beaten, an item collected, a new area reached…),
   - an **advanced or 100 %** save if you have one.
2. Write down what you did between two saves. "Beat the first boss, nothing else" is perfect.
   A "control" pair (two saves with nothing done in between) is very useful too: it shows what changes on its own.
3. Open a [Save batch issue](https://github.com/Imp3r1us/TrophyNX/issues/new?template=save-batch.yml) with the
   zip files, the game version (shown in the HOME menu under *Options*), and your notes.

All saves of one batch must come from **the same game version**: offsets and formats can move between updates.
Saves can contain your in-game name or your console nickname. Only share what you're fine with making public.

### 2. Suggest achievements

What would be fun to unlock in a game you love? Open an
[Achievement idea issue](https://github.com/Imp3r1us/TrophyNX/issues/new?template=achievement-idea.yml).
Good ideas are things the save actually remembers: items owned, bosses beaten, collectibles, counters, endings.
Things like "beat the game without taking damage" or speedruns usually can't be read from a save.

### 3. Test and report

- Most lists show **Unverified** in the app: nobody has confirmed them on a console yet. Played one? Press
  **Does this work?** on its page: that's all it takes (see below). With a GitHub account, you can also open a
  [List works / tested issue](https://github.com/Imp3r1us/TrophyNX/issues/new?template=tested.yml) with the game
  version and what unlocked: it turns the list into **Tested** for that version
  ([what counts as evidence](docs/custom-achievements.md#what-counts-as-evidence)).
- Especially wanted: a save of the current version of **Mario Kart 8 Deluxe** (its save achievements were wrong and are
  out for now), and answers for **Smash Ultimate**,
  **Super Mario Odyssey**, **Tears of the Kingdom**.
- If an achievement unlocks too early, too late or never, open a
  [Bug report](https://github.com/Imp3r1us/TrophyNX/issues/new?template=bug.yml) with
  `sdmc:/switch/TrophyNX/log.txt` (open the debug log in the app to see the values read for each game).

### 4. Know a save format? Write a definition

If you already know how a game stores its data (from an editor, a decompilation or a cheat table), write its
definition yourself: see [Making your own lists](#making-your-own-lists).

### 5. Code, translate

[docs/CONTRIBUTING.md](docs/CONTRIBUTING.md) explains how to build, test and send a change, and
[docs/translating.md](docs/translating.md) how to add a language. How the code fits together:
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Project structure

```
TrophyNX/
├── source/              the app (C++17): main loop, scan, rule engine, platform layers
│   ├── ui/              one file per screen (library, game page, settings, panels…)
│   └── formats/         save readers, one file per format (GVAS, NRBF, Easy Save 3, Lua, XML…)
├── include/             headers shared by the app, the live module and the overlay
├── sysmodule/           the live module sys-trophynx (popups, scans, live save, memory rules)
├── overlay/             the Tesla overlay (in-game menu)
├── scout/               Scout: reads a game's code and builds its unlock hook (its own tests and docs)
├── romfs/
│   ├── games/           built-in achievement lists, one JSON per game (title ID)
│   ├── lang/            the texts, one JSON per language (en, fr, es)
│   ├── universal.json   play-time achievements for every game
│   └── support.json     requested games without a list yet
├── drafts/              candidate lists (community, memory, discovery), not built in
├── tools/
│   ├── savelab/         the Save Lab web page (JS twins of the C++ readers)
│   ├── pc2switch/       drafts from Steam achievements and PC saves
│   ├── gamescan/        what a Unity game's own code says about its achievements and save
│   ├── triage/, discovery/, cheats2memory/   more list-drafting tools
│   └── release/         changelog, language and support checks, list publishing
├── data/                inputs of the drafting tools (discovery, pc2switch)
├── host/, host2/        PC build of the app, host tests (host/test/run_tests.sh) and their sample saves
├── docs/                guides (lists, translating, dumping) and the architecture
└── .github/workflows/   CI: tests, Switch builds, releases, Save Lab site, list bots
```

To build and test it, see [docs/CONTRIBUTING.md](docs/CONTRIBUTING.md).

## Roadmap

- More games ported from PC: their Switch save often keeps the PC format (Hollow Knight: same JSON, unencrypted), and
  the PC game's own achievement checks can be reused. Then games with documented save formats: Pokémon (PKHeX),
  Animal Crossing (NHSE), Mario Kart 8 Deluxe, Smash Ultimate.
- Live memory watching for more games: `memory` rules (pointer chains) work for any game; TotK's flag layout next.
- More lists confirmed as **Tested** by players.
- Export your unlocks to a web profile page.

## Credits

- Memory rules (live achievements for any game): the idea of watching cheat-code values per build ID, the
  `[[main+X]+Y]+Z` address syntax, the 3-checks-in-a-row rule and the wait before attaching come from
  [HomeNX's achievement packs](https://github.com/ad3333m/homenx/blob/master/docs/achievement-packs.md) by ad3333m
  (reimplemented here, no HomeNX code copied). Imported addresses come from the codes in
  [switch-cheats-db](https://github.com/HamletDuFromage/switch-cheats-db), written by their respective cheat authors.
- Live mode: BotW flag layout from the zeldaret/botw decompilation; `dmntcht.c/h` client from Atmosphère/EdiZon (GPLv2); popup layer technique from Tesla (libtesla); fallback toasts via Ultrahand's `.notify` files.
- Save layouts and flag names come from [Marc Robledo's savegame editors](https://github.com/marcrobledo/savegame-editors). The BotW names were datamined by MrCheeze, and the TotK hashes were compiled by MacSpazzy, MrCheeze, savage13 and others.
- Smash Ultimate offsets: [Ultimate-Smasher](https://github.com/CapitanRetraso/Ultimate-Smasher) by CapitanRetraso; MK8D offsets: [EdiZon configs](https://github.com/WerWolv/EdiZon_CheatsConfigsAndScripts) by Ac_K.
- In-game menu built with [libtesla](https://github.com/WerWolv/libtesla) by WerWolv.
- Built with [libnx](https://github.com/switchbrew/libnx), [stb](https://github.com/nothings/stb) (truetype, image) and [cJSON](https://github.com/DaveGamble/cJSON).
- Uses the console's own system font.

## License

TrophyNX is free software under the **GNU General Public License, version 2 or (at your option) any later
version** (see [LICENSE](LICENSE)). You can use, change and share it, including in your own projects, as long as
you keep it open source under the same license and keep the credits: please mention TrophyNX and link to this
repository.

Parts written by others keep their own license: `sysmodule/source/dmntcht.c` and `sysmodule/include/dmntcht.h`
(Atmosphère-NX, GPL version 2 only, so the built module is distributed under GPLv2), cJSON (MIT), stb (public
domain / MIT), libnx (ISC) and libtesla (GPL version 2, used by the overlay; fetched at build time, not in this
repository).
