# Live module, popups and in-game menu

What the live module (`sys-trophynx`) does while you play, how to set up its popups, and the Tesla overlay.
Back to the [README](../README.md).

## Live achievements while playing (experimental)

Any game: `memory` rules watch a value at a known address (money, level…) for each game version, the way cheat
codes find it, and unlock the moment it's reached. See [docs/custom-achievements.md](custom-achievements.md#5b-live-achievements-from-memory-any-game);
[`drafts/memory/`](../drafts/memory/README.md) has unverified drafts for about 300 games made from switch-cheats-db.

Games patched with [TrophyScout](https://github.com/Imp3r1us/TrophyScoutNX) 0.15.20 or later also report each unlock
to the module themselves (the `tnx:hook` port), so the matching memory achievement unlocks at once. TrophyScout is optional:
without it, or if the report doesn't arrive, the memory rule unlocks the achievement as usual.

A hook never takes a game's own list away. When TrophyScout had to create `games/<TID>.json` for its hook alone
(`"_trophyscout_hook": {"created_list": true}`), TrophyNX lays it over the game's built-in or downloaded list: an
achievement already there (same id, same name, or its `"steam"` name equals the hook's id) keeps its save rule and gets the
hook's memory rule beside it, and the others are added. A hook rule TrophyScout put beside an existing rule
(`"_hook_rule"`) is read too: either rule unlocks the achievement.

Achievements with an `any` / `all` rule ([combined rules](custom-achievements.md#combine-save-and-memory-rules-any--all))
are read from both sides: the save reads unlock an `any` (or an `all` of save rules only) like any save achievement,
the memory watcher watches each memory rule of an `any`, and the memory part of an `all` only unlocks it while the last
save read met all of its save rules.

A TrophyScout patch only works on the game version it was made for. When a game update leaves only patches for older
versions, the module shows a popup once for that version ("TrophyScout patch out of date") and the game's page in the
app says so: analyze the game again in the app's Scout tab (or in TrophyScout) to make a new patch.

With Settings > **Scout achievements: Hidden** (`"hide_scout": true` in `prefs.json`), the module ignores the
achievements Scout added: no unlock, no popup. Achievements of the game's own list keep their hook rule.

## Breath of the Wild

`sys-trophynx` is a background module that does what RetroAchievements does on emulators:
it watches the game's memory while you play and unlocks Breath of the Wild achievements the moment
they happen, with an in-game popup: a card in the top-left corner with the achievement's name, its
description, the game icon and a bronze/silver/gold/platinum medal, sliding in for 4 seconds.

How it works:
- It detects that BotW is running, then attaches to it through Atmosphère's cheat service (`dmnt:cht`,
  the same thing EdiZon uses). It only **reads** memory.
- BotW stores every game flag as a small object on the heap: vtable, type, value, and the flag's CRC32
  hash (layout from the [zeldaret/botw](https://github.com/zeldaret/botw) decompilation, `gdtFlag.h`).
  The module scans the heap once (about 25 s after launch, takes a few seconds), keeps the objects
  whose layout checks out, then re-reads their values every 3 seconds.
- Because it looks for the flags' hashes instead of fixed addresses, it doesn't depend on the game
  version (cheat codes, by contrast, only exist for v1.6.0).
- Unlocks go into the same unlock file as the app, so they show up there too.

Safety (module 0.8.2+):
- Only real installed games are touched. Homebrew started like a game (hbmenu as an application,
  forwarders, launchers such as homeNX, title takeover with R) is logged as "ignored": no live mode,
  no capture, no scan on close.
- The raw NAND save probes (research for reading saves while a game runs) are off. Create an empty
  `sdmc:/switch/TrophyNX/probe.flag` to turn them on again.
- Health check: every minute the module reads how much of the shared "system" resources (sessions,
  events, threads, transfer memory) all background modules use, and logs it every 30 minutes and after
  each scan on close (`health:` lines in `live_log.txt`). Above 90 % of a limit (sessions: with fewer
  than 40 left) it switches to **safe mode**:
  no display layer (popups become Ultrahand toasts), no save mounts, no probes, until usage drops again. Memory and sessions are
  read again right before each popup. `sessions:` lines say how many were in use during each popup and save read (counted
  for all modules together, so a game that starts meanwhile is in it). The Ultrahand notice says which it is: low memory, or the other
  resources (the log names them after `high:`).

Install: copy `atmosphere/contents/420000000000AC01/` to the SD card. The `boot2.flag` starts it at boot;
opening the app also starts it if it isn't running (the Overview status line shows "Live module: running",
or the exact system error code if it couldn't start). It can also be started from ovl-sysmodules without rebooting.
It can be toggled with ovl-sysmodules (`toolbox.json` included).

## Scan on close (every game with a save reader)

When any game closes, its save is free again: about 3 seconds later the module reads it with the same rule
engine as the app (`source/rules.cpp`) and unlocks what is met right away, with the same popups (on the HOME
menu or over the next game). This covers every game whose definition has a `reader` (Smash, Odyssey, Hollow
Knight, SIGNALIS, TotK...), not only BotW. Play-time achievements still come from the app.

- Definitions: the ones built into the module (copied from `romfs/games` at build time), then
  `sdmc:/switch/TrophyNX/games/*.json`, like the app.
- The module keeps very little memory and takes more only while it reads a save (`sysmodule/include/heap.h`), so it
  reads saves in a low-memory mode: hash/value saves (BotW, TotK) are read in
  64 KB chunks keeping only the needed values, fixed-offset saves (Smash, MK8D) only the bytes the rules use.
  Tree saves (BYML, JSON, GVAS, NRBF) are read whole, one file at a time; a file too big for the heap is skipped
  and left to the app (`close_log.txt` says so). MessagePack saves (THEATRHYTHM FINAL BAR LINE) are built with
  only the values the rules use (~2.3 MB instead of ~11 MB for its song records), and the reader stops cleanly
  if even that would not fit. `host/test/test_stream.cpp` checks that the values are identical to the app's.
- Encrypted saves (THEATRHYTHM, Heavenly Bodies) need their password in `sdmc:/switch/TrophyNX/keys/` (never shipped):
  the app finds it by itself in the installed game or in the game file dumped with nxdumptool, or the Save Lab's
  **🔑 Save password** page (<https://imp3r1us.github.io/TrophyNX/#key>) makes the key file from that file and one save
  (see [docs/dumping-guide.md](dumping-guide.md)).
- More than 4 new unlocks at once (first scan of an advanced save): 3 cards, then a "+N more achievements" card.
- `"close_scan": false` in a definition turns it off for that game.
- Report of the last scan on close: `sdmc:/switch/TrophyNX/close_log.txt`; one summary line per scan in
  `live_log.txt` (`close scan: <game> - save read in 120 ms, 12/37 met, 2 new`).

## Live save: popups while you play (every game with a save reader, experimental)

The same achievements also pop up **in the game**, a few seconds after it saves, without closing it.
A running game keeps its save mounted (locked), but each time it saves, the system writes the new state to the
save's image in NAND (`User:/save/<SaveDataId>`). The module reads that image from the partition's raw sectors
(read-only, it never opens the file, so it can't get in the game's way), parses the save container like
hactool does (`source/saveimage.cpp`, `source/rawfat.cpp`) and runs the same rules as the scan on close.

- About 20 s after the game starts, the module finds its save image (`live save: <game> - save image ...` in
  `live_log.txt`). Then it checks the image's header every 4 seconds (a 32 KB read); when the game has saved,
  it reads the save and unlocks what is met (`live save: <game> - save read in 80 ms, 12/37 met, 1 new`).
- Only values from one complete save are trusted: if the game saves again while the module reads, it reads again.
- Popups follow the game's own saves: autosave games are close to instant, games with manual saves show them
  when you save. The scan on close still runs, as before.
- `"live_save": false` in a definition turns it off for that game (it follows `close_scan` by default).
- Report of the last read: `sdmc:/switch/TrophyNX/live_save_log.txt`. If the image can't be found or read, the log
  says why and that game only gets popups on close.

## Popups

The module draws the popup itself, on its own small display layer above the game (like Tesla/Ultrahand
overlays do; it also shows in screenshots and recordings). If that layer can't be created, it falls back
to an **Ultrahand Overlay 2.1+** toast (notifications enabled); without Ultrahand it unlocks silently.

**Settings in the app:** **Settings > Popups, sound and language** (classic look: press the **right stick**). Up / Down picks a
setting, Left / Right or A changes it, Y switches the preview (Unlock, Progress, Live save check, Already
unlocked), X restores the defaults, B saves, - leaves without saving. The preview is drawn by the live module's
own renderer, with the selected game's icon and achievements: a small TV shows where the popup appears, and a
close-up shows the card. The live module reads the file before every popup: no restart needed.

They are saved in `sdmc:/switch/TrophyNX/popup.json` (it can also be edited by hand; every key is optional):

```json
{ "style": "custom", "card": "compact", "duration_ms": 0, "live_check": true, "progress": true,
  "theme": "dark", "icon": "right",
  "position": "top-left", "compact_theme": "dark", "accent": "tier", "opacity": 88,
  "border": true, "show_icon": true, "show_label": true, "size": "large" }
```

- `style`: `custom` (default), `both` (custom + Ultrahand toast), `ultrahand` (toast only), `off`.
- `card`: `classic` (default: text bar + tier medal) or `compact`: a small dark card (360x70 at 1080p)
  with the icon, an uppercase label coloured by tier (bronze / silver cyan, gold or a hidden achievement
  gold, platinum violet), the title and a short line (`+25 pts`, `5 / 10`). It slides in with a fade.
- `size` (compact card): `small` (360x70 at 1080p), `medium` (1.25x), `large` (1.5x, default), `xl` (1.75x).
  The card and its text are drawn at that size (not stretched).
- `position` (compact card): `top-left` (default), `top-right`, `bottom-left`, `bottom-right`, 24 px from the edges.
- `compact_theme` (compact card): `dark` (default), `light`, `midnight`, `oled` (black), `warm`.
- `accent` (compact card): `tier` (default, as above), or one colour for every popup: `cyan`, `gold`, `violet`,
  `green`, `pink`, `orange`, `red`, `white`. On the light theme it is darkened to stay readable.
- `opacity` (compact card): background opacity, 50 to 100 % (default 88).
- `border`, `show_icon`, `show_label` (compact card): the thin border, the icon, the small uppercase line
  (without it, a small accent mark sits next to the title). All `true` by default.
- `theme`: `dark` (translucent black bar, white text) or `light` (white bar, dark text). Classic card.
- `icon`: `right` (after the text) or `left` (at the screen edge, text after it). Classic card.
- `duration_ms`: 0 = default (classic 4000; compact 220 ms in + 3.3 s + 180 ms out), or 1500 to 15000. When other
  popups are waiting, each one is shorter (compact 1.7 s, classic 2.2 s) so a burst doesn't stay on screen long.
- `live_check`: on the first live-save read of a game session, a **Live save** card (`3/41 met · read in 80 ms`),
  then up to 3 achievements you already have that the save meets (**Already unlocked**): proof that it reads your game.
- `progress`: while you play, a **Progress** card when a locked achievement's counter goes up
  (`Pet Cerberus 5 / 10`), at most 3 per save + one `+N more` card. Hidden achievements never show it.

Unlock sound: a short chime or fanfare made on the fly, or your own WAV (`sdmc:/switch/TrophyNX/sounds/unlock.wav`),
played while the popup is on screen. Pick it, or turn it off, in the app's Settings ("sound": `chime`, `fanfare`,
`custom`, `off` in `popup.json`).

Popup medal: an achievement's optional `"tier"` (`bronze`, `silver`, `gold`, `platinum`), otherwise from its
points (up to 10 bronze, up to 25 silver, up to 50 gold, above that platinum, as in the app). Icon: `sdmc:/switch/TrophyNX/art/<TITLEID>/<id>.png`
(or `.jpg`) if present, otherwise the game's own icon.

Known limit: if a Tesla/Ultrahand menu is open at the same moment, the two layers compete for the top;
use `"style": "both"` if you often play with an overlay open.

Checking it: open the app, **Settings > Debug log**. The bottom shows the module's log
(`live_log.txt`): when it saw the game, how much memory it scanned, how many flags it found, each unlock.

| Live log line | Meaning |
|---|---|
| no log at all | module not installed / not started (check the folder and reboot) |
| `ERROR dmnt:cht init` | Atmosphère's cheat service is disabled |
| `found 0/160 flags` repeatedly | the memory layout differs from the decompilation on your version |
| `anchor flags not found yet` | game still loading; it retries every 30 s |
| `UNLOCKED ...` | worked |
| `close scan: ... mount failed` | the save was still in use (game restarted right away); retried 3 times |

Notes: it uses under 1 MB of system memory and runs on the system core. Attaching through `dmnt:cht`
takes the cheat service's single slot while BotW runs (cheats still work through it).

## In-game menu (Tesla overlay)

`sdmc:/switch/.overlays/TrophyNX.ovl` (in the SD zip) adds **TrophyNX** to the Tesla / Ultrahand menu: the
running game's achievements without leaving it. Open the menu (Tesla's default: **L + D-pad Down + Right stick**),
pick TrophyNX.

- The top shows how many are unlocked, your points and medals for this game.
- Then **In progress** (closest to done first, with "37 / 120"), **Locked** and **Unlocked** (most recent first, with the date).
- **A** on one: its medal, description, points and a progress bar. **B** goes back.
- **Popups**: whether the live module is pausing popups because the console is low on memory, and a **Keep popups
  on** switch that brings them back (it stays on until you turn it off; `popups_force.flag` in the data folder).
  It comes first on the page while popups are paused, at the end otherwise. Low *resources* (sessions, events,
  transfer memory near their limit) still turn popups into small notices: that one can't be overridden.

It needs a Tesla menu and its loader (nx-ovlloader) installed, as for any overlay. It reads what the app and
the live module write, and changes nothing else than that switch:

- The game's list comes from the **app**, which prepares one for every game each time it scans
  (`overlay/<TITLEID>.json`). **Open the app once** after installing so your games get one.
- Unlocks come from your unlock file, so a popup you just got shows at once.
- Progress comes from the live module while you play (`overlay/<TITLEID>.live.json`): values read on a live
  save or on close, and memory values (at most every 5 s). Otherwise it is the progress at the last app scan.
