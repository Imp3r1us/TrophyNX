# Changelog

Each version has its own section. The release workflow copies it into the GitHub release, and the
in-app updater (ZL) shows its first line and its bullets before you install.

How to write a section (see `tools/release/changelog.py`):
- `## X.Y.Z` heading (the APP_VERSION in `include/version.h`), optional date after it.
- First line: one sentence for players, shown as the update's title in the app (max ~100 characters).
- Then `### New`, `### Fixed`, `### Changed`, `### Live module`, `### Known issues`... with `- ` bullets
  written for players: what changed for them, and what they need to do, if anything.
- A release without a section for its version fails in CI.

## 0.59.0 (2026-12-28)

Brotato, Mina the Hollower, Graveyard Keeper 2 and SpongeBob: Titans of the Tide get their achievements.

### New
- **Brotato**: 177 of the 200 Steam achievements, read from your save: the challenges done, and the characters you won with on each map. 62 of them need the Abyssal Terrors DLC. The other 23 come from a newer Steam update.
- **Mina the Hollower**: the 50 Steam achievements, read from the game's own record.
- **Graveyard Keeper 2**: 17 of the 38 Steam achievements, the ones the save keeps (trees cut, dishes cooked, fish caught...). The story ones are not in the save.
- **SpongeBob SquarePants: Titans of the Tide**: 14 of the 27 Steam achievements, the ones whose goal is certain.
- These lists were made from saves shared by players, and are not tested on a console yet. If an achievement unlocks too early or not at all, tell us in a GitHub issue.

- **Scout finds one more kind of unlock**: games that keep their own achievement list, in any order, as an array or as bits. Found in Mina the Hollower (50 of 50 named). Not tested on a console yet.

### Fixed
- **Scout no longer offers a hook that could never work** in Godot games whose scripts turn achievements off on Switch, such as Brotato. It says which line does it.
- **Scout could hook the wrong function** in a game whose achievements are named like its weapons (Mina the Hollower).

### Changed
- **For list makers**: `find` rules have three new options, `utf16` (names of .NET / Unity saves), `item` (an entry of a list written as text) and `json_path` (a value in the JSON that follows). All the texts of a list are now searched in one pass, which makes lists with many of them much faster.

### Live module (sys-trophynx)
- 0.47.0: reads these games while you play. Restart the console after the update.

## 0.58.2 (2026-12-27)

The live module no longer steps back on consoles that still have room.

### Fixed
- **"Low system memory" on consoles with a few background modules** (such as OvlloadNX and SaltyNX). TrophyNX paused its live achievements when 90 % of the console's "sessions" (connections between modules) were in use, which can be normal while a game runs. It now steps back only when fewer than 40 are left. Memory, events and transfer memory keep their limits.

### Live module (sys-trophynx)
- 0.46.2: the new limit. Restart the console after the update.

## 0.58.1 (2026-12-25)

Send a game's logs from the app, and hidden achievements get their descriptions.

### New
- **Send logs**, on a game's page: when something doesn't work, the logs about this game go to the TrophyNX project without taking the SD card out. The app then shows a number: write it in your GitHub issue. They stay private, are deleted after 90 days, and hold neither your name, your passwords nor your saves. Nothing is sent unless you ask.

### Fixed
- **Achievements without a description.** Steam gives the name of a hidden achievement but not its description, so Scout left it empty. Scout now takes the missing texts from the game's PlayStation trophies (TrueTrophies) when the names are the same. **Analyze the game again, then install its hook**, while online. A few can stay empty: games without a PlayStation version, or with other trophies there.
- **"Low system memory" when memory was fine.** The live module showed this message for every system limit that was almost full. It now says "low memory" only when memory is low, and otherwise that the console's system resources are almost used up, often by many background modules.

### Live module (sys-trophynx)
- 0.46.1: the clearer message. Restart the console after the update.

## 0.58.0 (2026-12-25)

See what the running game just unlocked with one button, and name it yourself.

### New
- **− opens the running game's achievements**, from the library or a game's page. Start a game, press HOME, open TrophyNX from the album, press −. It used to take a trip through the game's page, Scout and its tools.
- **Name an achievement on the spot.** Some games only give Scout a number ("Achievement 12"). Do something in the game, come back with −: what just unlocked is marked **New**. Press A and choose its real name. A mistake can be undone from the achievement's details.
- **Scout works out names by itself.** When a game only has numbers, Scout now reads what its code does around each unlock ("plates washed, 300") and compares it with Steam's texts. If enough of them prove that the numbers follow Steam's order, all get their name. If not, only the clear ones do. Analyze a game again to try it.
- **Fewer names to give yourself.** The most likely name is already selected. After three that follow the list's order, TrophyNX offers to name all the others at once; one **Unlink** takes them back.
- **Share your names.** On the same page (L) or on the game's page: when two players give the same name, everybody can get it with the next lists, in the app and in the popups. Nothing is sent unless you choose it.

### Live module
- 0.46.0: its popups use the shared names too. Restart the console after the update.

### Fixed
- **Castle Crashers Remastered no longer shows "Achievement 0", "Achievement 1"...** Scout looked for "Remastered" on Steam, where the game is just called Castle Crashers, and kept a PlayStation list that doesn't fit. If you already installed the hook, open the game's Scout panel, press **Start the analysis**, then install it again with an internet connection. What you unlocked is kept.
- **Scout finds more games on Steam:** when "Remastered", "Definitive Edition" and the like give no result, it searches again without them and lets you choose the game.

## 0.57.0 (2026-12-25)

Tell TrophyNX whether a game's achievements are right, with one button.

### New
- **Does this work?** A new button on a game's page, once its save has unlocked something. Say yes, or tick the achievements that are wrong. You see what is sent first, and nothing leaves before you answer: no name, no user id, and your save only if you choose to add it.
- **Your answers make lists "Tested".** They are counted every day on GitHub. When two players confirm the same version of a game and nobody disagrees, its list is proposed as tested.

### Fixed
- **Mario Kart 8 Deluxe no longer unlocks achievements you haven't earned.** The 17 read from its save were wrong on the current version of the game, so they are gone, including the ones already unlocked. The 4 for play time stay. The others will come back once they are right.

### Live module
- Module 0.45.0. Update it with the app and restart the console.

## 0.56.0 (2026-12-24)

Saves from other versions of a game: TrophyNX tells you, and can read more than one.

### New
- **A clear message when your save comes from another version of the game.** The game's page says so, instead of "not readable".
- **Send this save.** When TrophyNX can't read a game's save, its page has a button to send it, so your version can be added. You see what is sent first, and nothing leaves until you press X.
- **Achievement lists can now support several versions of a save.** A game update no longer means choosing between old and new players.

### Fixed
- **Sonic Origins:** the first list was wrong: it read museum entries as achievements, and could unlock some you hadn't earned. It now has 12 achievements from the save instead of 36, plus the 4 for play time. The ones unlocked with the first list are gone. It reads the 2022 save and the current one. No player has confirmed it yet: tell us in issue #71 if something looks wrong.

### Live module
- Module 0.44.0 reads these saves too. Update it with the app and restart the console.

## 0.55.1 (2026-12-24)

Scout finds more games on Steam when the console isn't in English.

### Fixed
- **Scout and Steam with Russian game titles.** Cyrillic letters were ignored when titles were compared, so a game could be missed or mixed up with another one.
- **Games whose title is translated on your console** are now also searched on Steam by their English title, as was already done for PlayStation. Nobody has tried this on a console yet: tell us if Scout still doesn't find your game.

### New
- **Ready for a Russian translation.** TrophyNX can now write Russian plurals, and *Auto* will pick Russian once there is a language file for it. The translation itself isn't there yet.

### Live module
- Module 0.43.1 has the same language changes. Update it with the app and restart the console.

## 0.55.0

PlayStation ports can now give their trophies' real names straight from the game.

### New
- **Trophy names from the game itself.** Some games first made for PS3, PS Vita or PS4 still carry their
  PlayStation trophy list inside the Switch version. Scout now reads it, so those trophies show their real
  names and descriptions with no download. Checked on a PC with synthetic trophy packs; no real port with one
  has been tried on a console yet, so tell us if a name looks wrong.
- Scout also recognises more PlayStation leftovers when it looks for the unlock function, including the PS4
  spelling of Sony's trophy calls.

## 0.54.0 (2026-12-24)

TrophyNX speaks Portuguese, and achievements get their names in your language.

### New
- **Brazilian Portuguese** for the app, the popups and the play-time achievements. *Auto* picks it when the console is in Portuguese, or choose it in Settings > Popups, sound and language. If a text reads oddly, tell us in issue #200.
- **Achievement names in your language.** When TrophyNX isn't in English, it downloads the names and descriptions of your games' achievements from Steam, in your language. This works for lists made from Steam's achievements and for games whose names Scout took from Steam, when Steam has them in that language; the others stay in English. It happens when you choose a language, then at most once a day at start-up for new games. Hold B to skip. Steam only gets the game's Steam number. Nobody has tried this on a console yet, so tell us if something looks wrong.
- **For list makers:** `"steam_app"` in a list is the game's number on Steam, used to find these names.

### Live module
- Module 0.43.0 shows its popups in Portuguese and with the downloaded names. Update it with the app and restart the console.

## 0.53.0 (2026-12-24)

Nine more games get their real achievements, read from your save.

### New
- **Achievements you already have count straight away** in these games. All of them were checked on a PC with a real save; nobody has tried them on a console yet, so tell us if something looks wrong.
  - Risk of Rain 2: all 205. The newest DLC ones may not exist in the Switch version.
  - Sonic Origins: all 36.
  - Teenage Mutant Ninja Turtles: Shredder's Revenge: 26 of 30.
  - Bluey: The Videogame: all 22.
  - Aeterna Noctis: 21 of 142.
  - Doki Doki Literature Club Plus!: all 19.
  - Crash Bandicoot 4: 17 of 51.
  - No More Heroes 3: 10 of 51.
  - Sonic Mania: 3 of 18.
- When a game has only some of its achievements, the others are things its save doesn't keep clearly, such as a move or a fight won without being hit.
- **For list makers:** a rule can look for a text in a save (`find`), and the .NET reader can open files made of several parts. Both work in the Save Lab too.

### Live module
- Module 0.42.0 reads these games too. Update it with the app and restart the console.

## 0.52.1 (2026-12-23)

Popups you could hear but not see now show on screen.

### Fixed
- **Popups that played their sound but didn't appear.** The achievement unlocked and the popup even showed in screenshots, but the console often left it out of the screen. Popups now use another display level: tested on a console, where 15 test popups out of 15 were visible. If one is still missing on your screen, on a TV for example, tell us.

### Live module
- Module 0.41.1 has this fix. Update it with the app and restart the console.

## 0.52.0 (2026-12-23)

Scout can now hook It Takes Two's real unlock function.

### New
- **It Takes Two, with Scout.** Open its Scout panel, start the analysis again, install, then restart the game. This replaces the recording Scout used to make for it, which couldn't unlock anything. The achievement names come from the game's own scripts, so some may look like code instead of a title. Checked on a PC only: nobody has tried it on a console yet.
- **Other Unreal Engine games that unlock in the same way** can be found too, when Scout knows their achievement names.

## 0.51.0 (2026-12-23)

Monster Hunter Rise gets its 100 Guild Card awards as achievements.

### New
- **Monster Hunter Rise: 100 achievements**, the game's own awards (50 from the base game, 50 from Sunbreak). They are read from your save, so awards you already have count straight away; with several hunters, an award earned by any of them counts. Checked on a PC with a real save. Nobody has tried them on a console yet: tell us in issue #74 if something looks wrong.
- **The Lord of the Rings: War in the North: its 46 real achievements, with Scout.** The Switch version still calls its unlock code, but that code does nothing. Open its Scout panel, start the analysis, install, then restart the game. Most of what you did before doesn't count until you do it again. Checked on a PC only: nobody has tried it on a console yet, and some story achievements may not come.
- **See at a glance how a game works.** Each game now says **Save** (its achievements are read from your save, nothing to install) or **Needs a hook** (install one with Scout first), on its card and page. The page also says when a hook hasn't been tried on a console yet. All the games are listed in [docs/games.md](https://github.com/Imp3r1us/TrophyNX/blob/main/docs/games.md).
- **Scout tells you why it didn't work, and what you can do about it**: not enough memory, a game too big to search, code that was removed from the Switch version, a game engine it can't read yet... You see it in the Scout panel after the analysis.
- **Scout recognizes games made with Capcom's RE Engine** and looks for the game's own list of awards. Only Monster Hunter Rise was tried, on a PC: other games of this engine may use a version Scout can't read yet, and it says so.

### Fixed
- **Squares in numbers, in French**: "3□175" is now "3 175", everywhere in the app.
- **Scout seemed stuck on "Looking for an unlock hook"** with Monster Hunter Rise: it was writing more than a hundred thousand lines to its log, one at a time. It now writes a short log, all at once.
- **Scout stops before running out of memory**, or after 4 minutes of searching for a hook, instead of crashing or looking frozen. If the app still closes during that search, the next analysis skips it once and tells you.

### Live module
- Module 0.41.0 reads Monster Hunter Rise's save, for popups when the game saves. With version 16.0.2 of the game, it also sees awards in memory the moment you get them. Update it with the app and restart the console.

## 0.50.1 (2026-12-22)

FEZ's achievements are now read from real saves.

### Fixed
- **FEZ: the 12 achievements stayed locked**, because the start of a real save is longer than expected. They are now read: checked on a PC with a finished save, where all 12 count. Nobody has tried it on a console yet: tell us in issue #86 if something looks wrong.

### Live module
- Module 0.40.1 has the same fix, for popups when FEZ saves. Update it with the app and restart the console.

## 0.50.0 (2026-12-22)

We Love Katamari REROLL+ gets its 35 real achievements.

### New
- **We Love Katamari REROLL+ Royal Reverie: all 35 achievements**, read from your save. Everything you already did counts straight away: requests, cousins, the King and Queen, the types of things you rolled up. The 7 play-time ones stay. Nobody has tried it on a console yet: tell us in issue #35 if something looks wrong.

### Live module
- Module 0.40.0 reads We Love Katamari REROLL+'s save, for popups when the game saves. Update it with the app and restart the console.

## 0.49.0 (2026-12-22)

Scout also looks for a game's achievement names on PlayStation.

### New
- **Names from PlayStation when Steam doesn't have the game**, like THEATRHYTHM FINAL BAR LINE. **Start the analysis** looks on Steam, then on PlayStation, and only asks when several games could be it.
- **Choose the platform yourself:** in Scout's search, **R** switches between Steam and PlayStation. You can type the name there too, even with a small mistake in it. PlayStation names come from TrueTrophies; the first search downloads its list of games.
- Unlike Steam's, PlayStation names can't always be matched to what Scout finds by themselves. When they aren't, open the achievement with **A**, then **Link**, to pick the right one.

## 0.48.0 (2026-12-22)

Scout unlocks STEINS;GATE ELITE's achievements.

### New
- **STEINS;GATE ELITE: 24 of the 26 achievements, with Scout.** The story still sends them but nothing receives them on Switch. Open its Scout panel, start the analysis, install, then restart the game. Those you earned before don't count until you play that part again. Missing: all TIPS seen, and everything done.
- **Other visual novels on the same engine** (CHAOS;CHILD, ROBOTICS;NOTES...) should be found the same way, but none has been tried yet. Achievements shown as numbers can be linked to the real ones: open the details with **A**, then **Link**.

## 0.47.0 (2026-12-22)

Tell TrophyNX which achievement a Scout one without a clear name really is.

### New
- **Link a Scout achievement to the real one.** When you recognize what "Trophy 12" stands for, open its details with **A**, choose **Link**, then pick the real achievement. If it is in the game's list, the two become one and Scout's hook unlocks it. If only its name is known, from Steam or PlayStation, Scout's one takes that name and description.
- **From the hidden ones too:** in **Hidden achievements**, **X** links the selected one.
- **Unlink**, in the details, undoes it. Your links are kept when you analyze the game again.
- **Scout takes the Steam names by itself.** **Start the analysis** looks the game up on Steam, takes its achievement names and goes straight on when the title is the same. It only asks when it isn't sure which game it is. Before, a game analyzed without its names could miss its real hook.
- **All 31 Balatro achievements.** The list goes from 11 to 22, read from your save: stake wins, collection, challenges and the Completionist ones. The other 9 (Royale, Flushed, Speedrunner...) need Scout: Balatro has its own achievements, switched off on Switch, and Scout switches them back on in a copy of the game's script. Open Balatro's Scout panel, start the analysis, install, then start the game again. It then shows its own popups too.
- **Scout reads scripts too.** When a game keeps its scripts readable (Lua, RPG Maker, Ren'Py...), the analysis looks in them for achievement code and for a switch that turns achievements off, as in Balatro. It changes nothing: if it finds one, report the game with what **Tools > Last analysis** shows, so it can be added.
- **FEZ: 12 achievements.** All the Steam ones, read from your save: those you already earned count, and nothing needs installing in the game.
- **Castle Crashers Remastered: all 12 achievements, with Scout.** They are still in the game but do nothing on Switch. Open its Scout panel, start the analysis, install, then restart the game. Those you earned before don't count until you meet their condition again.
- **Scout finds more hooks in games with their own engine**, thanks to messages like "Achievement 3 unlocked" left in the game's code.
- **Safe with updates and mods.** Scout never replaces another mod's file, and takes its copy out when the game is updated: install it again afterwards.

### Fixed
- **Scout no longer unlocks everything at launch in games like FEZ**, where it took the code that builds the achievement list for the one that unlocks them. If you installed Scout's hook for FEZ, uninstall it.

### Live module
- Module 0.39.0 unlocks the linked achievement and shows its real name in the popup. It also takes out Balatro's changed script when the game is updated. Update it with the app and restart the console.

## 0.46.0 (2026-12-22)

Games that unlock through another platform's system (Epic, Xbox, GOG, Google Play...) can now be hooked too.

### New
- **More games can unlock.** Some ports don't use Steam's achievement functions: they still call Epic's, Xbox's, GOG Galaxy's, Google Play's or Game Center's system, or a plain unlock function of their own. Scout now recognizes those calls and hooks them, so their achievements can pop up on Switch. Progress reports (Xbox, Google Play, Game Center) count only at 100%, never halfway.
- **Nothing to do differently:** analyze the game again in Scout and install the hook as usual. If a game was only being recorded before, it may now get a real unlock hook.
- **Hooks that already work don't change:** the new search only runs when the usual one finds nothing.

### Known issues
- This is new and was tested on a PC with made-up games, not yet on a console with a real Epic / Xbox / GOG port. If a game still shows nothing, send its debug log: it now says which platform system Scout found, or that none was called.

## 0.45.0 (2026-12-22)

Hide a single Scout achievement, or mark the ones you already had as unlocked.

### New
- **Mark as unlocked.** Most Scout hooks only see what you earn after they are installed. For an achievement you already had, open its details with **A** and choose **Mark as unlocked**. **Re-lock** undoes it.
- **Hide one Scout achievement.** Open its details with **A** and choose **Hide**: it is no longer shown or counted in the 100%, and gives no popup. To bring it back, open **Hidden achievements** on the right of the game's page.

### Fixed
- **Persona 4 Golden: "Achievement 50" without a description.** The game has no such achievement: Scout counted one too many. It can be hidden now. To remove it for good, analyze the game again and install the hook again. Other games ported from PlayStation could have the same extra one.

### Live module
- Module 0.37.0 leaves the hidden achievements alone too. Update it with the app and restart the console.

## 0.44.0 (2026-12-22)

Ports of Xbox 360 and PS Vita games: the original game's achievements, with popups.

### New
- **Unofficial ports show their own achievements.** Many Xbox 360 games ported to the Switch still unlock their Xbox achievements and save them on the SD card. TrophyNX now finds them by itself: names, descriptions, points, secret ones, in your language when the game has it. What you unlocked before counts too.
- **What you need:** start the port from the HOME menu with an NSP forwarder (made with Sphaira for example), play it once, then open TrophyNX.
- **God of War Collection (PS Vita port):** the trophies of both games are read the same way. PS3 ports are ready too, for when one saves its trophies.

### Live module
- Module 0.36.0 shows the popups of these ports while you play. Update it with the app and restart the console.

### Known issues
- Ports built before December 2026 often save the unlocks without the achievements' names. They need a newer version of the port: Overview > debug log says which ones.
- This is new and was tested on a PC with made-up files, not yet with every port on a console. If a port shows nothing, send its debug log.

## 0.43.1 (2026-12-22)

TrophyNX now asks before it removes a game's Scout hook.

### Fixed
- **Removing a hook asks first.** In Scout's Tools, **Remove the hook** took it out on a single press of **A**. It now asks, and starts on Cancel.
- **Safer build.** Two parts of the app used the same internal name for different things. It caused no known problem, but could have led to a crash in a later version.

## 0.43.0 (2026-12-22)

A new look, with everything one or two buttons away and nothing hidden behind a stick press.

### New
- **Sections on the left.** Overview, Library, Recent, Scout and Settings: **L / R** changes section, or go left with the D-pad. Your points, level of completion and trophies are always visible there.
- **Overview starts with your games.** The last ones you played are first, then your points, latest unlocks and the games you have almost finished.
- **Library.** The selected game is shown large, with its progress. **X** opens the sort menu, **ZL / ZR** jumps three rows.
- **A game's page.** More achievements on screen, the latest unlocks first, the next goal, and Scout, save captures, the debug log and re-lock next to the list (press right). **X** filters: all, unlocked, locked, hidden. **L / R** goes to the previous or next game.
- **Achievement details.** **A** on an achievement shows its full text and date. When Scout has the game's Steam list, it also shows how Steam says to unlock it. A hidden achievement stays hidden until you unlock it.
- **Scout in three steps.** Identify the game on Steam, analyze, match the names and install: the panel shows where you are and what to do next. The likely Steam game is selected first, but you always choose. A search on Steam can be cancelled by holding **B**.

### Changed
- **Settings** has its own section: look, popups and language, rescan, compatibility scan, updates, debug log and re-lock everything.
- **Clearer errors in Scout.** They say what to do. The technical reason is in Tools > Last analysis.
- **Removing a hook** is now in Scout's Tools, and every question that would erase something starts on Cancel.
- **B** goes back everywhere, and asks before leaving the app. **+** does nothing.
- The classic look is still there with its own buttons: Settings > Theme.

### Known issues
- The new look was tested on a PC only, not yet on a console.

## 0.42.0 (2026-12-21)

Scout is now part of TrophyNX: find a game's own achievements in its code without leaving the app.

### New
- **Scout tab.** The last tab of the library (L / R) shows, for every game, whether it was analyzed and whether its unlock hook is installed, out of date or missing. Games with a hook also have a small **S** on their icon in the other tabs.
- **Analyze and install from here.** Press **A** on a game in the Scout tab, or on a game's page: **A** analyzes it, **Y** installs its hook, **-** removes it, **X** gets the achievement names from Steam (if Steam doesn't find them, type the name yourself). Then close the game and start it again. It needs `prod.keys`.
- **Check the running game.** **L** (Tools) in a game's Scout panel: open TrophyNX from the album over the game to see whether the hook is working and what it recorded.
- **Memory search.** In Tools: find a counter in the running game's memory and make an achievement unlock from it. The search for a value the game never shows copies gigabytes to the SD card: it is last in the menu, asks first, and **B** stops it.
- **Record what the game does.** In Tools: when no hook is found, see which functions run when you do something, give one to an achievement and make the hook from it. No file to edit. If the game already has a hook that works, TrophyNX warns first; turning recording off, or analyzing the game again, puts that hook and its achievements back.
- **See what Scout made.** Achievements added by Scout have a **SCOUT** mark and their own filter on the game's page. **+ SCOUT** marks an achievement of the game's list that the hook can unlock too.
- **Hide Scout's achievements.** Settings (right stick) > **Scout achievements**: hidden, they are not shown, not counted in a game's 100%, and don't pop up. While they are hidden, the live module doesn't unlock them either.

### Faster start
- **TrophyNX opens much faster after the first time.** It now reads a save again only when the game was played, the save was written or the achievement list changed. Game names and the play log are kept too. The first start after an update still reads everything, and **Y** always does.

### Fixed
- **Fewer duplicates.** An achievement found by Scout is merged with the same one in the game's list also when only accents, punctuation or an `ACH_` / `TROPHY_` prefix differ, when the name is Japanese, or when only the description is the same. What you had already unlocked under the duplicate is kept.
- A list made only by a memory search no longer hides the game's own list.

### Changed
- You no longer need the TrophyScout app. Its folder (`switch/TrophyScout`) is still used, so your hooks, lists and searches are kept. Dumped game files on the SD card are no longer analyzed: only installed games.

### Live module
- Live module 0.35.0: the same merging and the new setting. Update `exefs.nsp` and restart the console.

### Known issues
- Scout inside TrophyNX was tested on a PC only, not yet on a console.

## 0.41.0 (2026-12-21)

TrophyNX now works with the touch screen: tap, and drag lists to scroll.

### New
- **Touch screen.** In handheld mode, tap a game to select it and tap it again to open it; tap an achievement, a sort or filter tab, a settings row (tap it again, or its arrows, to change the value) or a game in the share list to tick it. Drag the game grid, the achievement list, the debug log and the other lists up and down to scroll. Every button shown at the bottom of the screen, and the **LS** / **RS** chips at the top, can be tapped too. The buttons still work as before.

## 0.40.0 (2026-12-20)

Achievement lists can now combine save and live-memory conditions in one achievement.

### New
- **Combined conditions (`any` / `all`).** For list makers: one achievement can now unlock from the save *or* from the game's memory (`any`), or need several conditions at once, from the save and from memory (`all`), for example "hold 10,000 coins in chapter 5". The app unlocks what the save alone proves; the live module handles the rest while you play. Lists that use it need this version (`"min_app": "0.40.0"`), so players on older versions don't get them. See "Combine save and memory rules" in the list guide.
- **Save Lab** checks and tests these combined rules too.

### Live module
- Live module 0.34.0: reads the combined conditions above. Update `exefs.nsp` and restart the console.

## 0.39.0 (2026-12-19)

See what changed in a game's save after each session, right on the console.

### New
- **What changed (save captures).** In a game's save captures (ZR), press **X** to compare the last two captures: the app lists every value that changed in the save, the most likely achievement conditions first (an item added to a list, something turned on, a counter going up). Values that change every session, like play time, are shown last and greyed out. **L / R** steps through older and newer sessions, and the selected change shows the rule to use in an achievement list. No phone or computer needed; the Wi-Fi Save Lab is still there for deeper work.

## 0.38.1 (2026-12-18)

Installing a TrophyScout hook no longer hides a game's own achievement list.

### Fixed
- **Games that stopped unlocking after a TrophyScout hook.** When TrophyScout made a list just for its hook, TrophyNX used it instead of the game's own list, so a game like SIGNALIS stopped reading your save. The hook's list now adds to the game's list: achievements already in it keep reading your save and can also be unlocked by the hook, and the others are added.
- **Hooks added next to an existing achievement now work.** TrophyScout puts its hook beside an achievement that already has a rule; TrophyNX ignored that part until now. Either one unlocks the achievement.

### Live module
- Live module 0.33.1: the fixes above. Update `exefs.nsp` and restart the console.

## 0.38.0 (2026-12-18)

TrophyNX now tells you when a game update left your TrophyScout patch behind.

### New
- **Out-of-date TrophyScout patches.** A TrophyScout patch only works on the game version it was made for, so after a game update it silently stops unlocking anything. When you start a game whose TrophyScout patches are all for older versions, a popup now says "TrophyScout patch out of date", once per game version, and the game's page in the app shows it too. Analyze the game again in TrophyScout to make a new patch; the warning goes away once the patch matches your version.

### Live module
- Live module 0.33.0: the out-of-date patch popup. Update `exefs.nsp` and restart the console.

## 0.37.0 (2026-12-18)

Games patched with TrophyScout now tell the live module the moment you unlock an achievement.

### Live module
- **Instant unlocks from TrophyScout patches.** A game patched with TrophyScout 0.15.20 or later now reports each achievement to the live module as soon as the game unlocks it, instead of waiting for the next memory check. The memory rule still works as before if the report doesn't arrive.
- **TrophyScout stays optional.** Without TrophyScout patches nothing changes, and a patched game still runs normally on an older live module or without it.
- Live module 0.32.0: update `exefs.nsp` and restart the console.

## 0.36.0 (2026-12-16)

You can now share your saves from the app, so more games get achievement lists.

### New
- **Share your saves to help add games.** After the compatibility scan (ZR on the Overview), the app lists your games that have a save. Tick the ones you want to share (A, or Y for all / none) and press X to send them to the TrophyNX project, or B to keep them to yourself. Nothing is sent unless you press X. Every week, achievement lists are drafted from all the shared saves, so you no longer need a GitHub account to upload `scan_bundle.json`.
- **What is sent:** every save file of the games you tick (a full backup, like JKSV), each game's name and title id, and the app version. Your user id is not sent. A save can still hold a name you typed in a game. Shared saves are only used to write and check achievement lists, and they are never published. The ids of your shares are saved in `switch/TrophyNX/shared_scans.txt`: open an issue with them to have your saves deleted.

### Changed
- **The compatibility scan (ZR on the Overview) is much faster**, most of all with many games or big saves. It now reads in full only the saves it can still copy into the scan. For the others it reads just the beginning, enough to tell the format. `scan_report.txt` now shows how long each game took.

## 0.35.1 (2026-12-16)

Popups and the in-game menu now show the same medal as the app.

### Fixed
- **Medals that changed between the app and the popups.** Without a medal of its own, an achievement gets one from its points. The app used 10 / 25 / 50 points, the popups and the in-game menu 25 / 50 and never platinum: a 20-point achievement was silver in the app but bronze in its popup, and a 100-point one platinum in the app but gold in game. Everything now uses the app's rule: up to 10 points bronze, up to 25 silver, up to 50 gold, above that platinum. The popup preview in Settings already showed the app's medal; the popups now match it.

### Live module
- Live module 0.31.2: the popups' medals. Update `exefs.nsp` and restart the console.

## 0.35.0 (2026-12-14)

Every game now shows how sure its list is: Tested, Unverified, In progress or Requested.

### New
- **Support status on every game.** Library cards carry a small label, and the game page shows it under the save status with the details on record: the game versions it was tested on, the save reader, and known limits (for example "Offsets are wrong on the current game version" for Mario Kart 8 Deluxe). Press X for everything: who confirmed it and where.
- **Only what has been checked counts as tested.** A list is marked Tested only when a player confirmed it on GitHub: Heavenly Bodies, Ken Follett's The Pillars of the Earth and Skyward Sword HD for now. Every other save-based list shows Unverified until someone confirms it. Lists that can't read their game's save yet (the Katamari games) show In progress, and games asked for in an issue, such as Persona 4 Golden and Super Mario Bros. Wonder, show Requested.
- **Help turn a list into Tested:** played a game and its achievements unlocked correctly? Open a "List works / tested" issue on GitHub with the game version and what unlocked.

### Changed
- On the game page, the save status line moved up a little to make room for the support line.

## 0.34.1 (2026-12-13)

Play history, play time and launches show again on consoles where the play log said "unavailable".

### Fixed
- **"Play history: unavailable" and "Play log: unavailable" for every game** (issue #152). The console lets only a few programs read its play log at the same time, and the live module kept its access open from the moment the console started. On some consoles that left none for the app, so play days, play time, launches and the achievements that use them stayed at zero. The module now reads the play log for a moment once a minute and lets go of it right away, and the app tries again a few times instead of giving up when it starts. If it still can't, the log now says why (an error code to add to your report).

### Live module
- Live module 0.31.1. Update `exefs.nsp` and restart the console: the app's fix needs the new module to work.
- If the play log can't be read when the console starts, play-time and launch popups are no longer turned off until the next restart: the module tries again at each read.

## 0.34.0 (2026-12-13)

The live module needs about half the memory for a popup, and popups paused for low memory can be turned back on from the Tesla menu.

### New
- **Turn popups back on from the Tesla menu.** When the console is low on memory, TrophyNX pauses its popups and live achievements and tells you so. Open TrophyNX in the Tesla menu: a **Popups** section now says what is going on, with a **Keep popups on** switch that brings them back right away and keeps them on until you turn it off. Only one limit stays: when the console's system resources (not its memory) are almost used up, popups still show as small notices, because that is what made consoles stop with an error before.

### Changed
- **Popups take about half the memory.** A card used to take about 1.2 MB of memory while on screen (plus 0.4 MB for its picture before), and the module asked the console for 4 MB to show it. It is now drawn a few rows at a time, only as wide as its text, and written straight to the screen's buffer without an extra copy: 0.6 MB for a short title, 0.95 MB for the longest. The module now asks for 2 MB at most. It looks exactly the same.
- **Game icons and unlock sounds are prepared by the app.** When you open TrophyNX it saves every game's icon at the popup's size, and the unlock sound of your settings, in `switch/TrophyNX/cache/`. The live module reads them as they are, instead of decoding the icon (about 450 KB for a moment) or making the sound (up to 576 KB) while you play. The sound is played in small pieces (48 KB). The first time after this update, opening the app takes a little longer while it saves the icons. If a file is missing, the module makes it once and saves it.
- **Your own achievement pictures** (`art/<TITLEID>/<id>.png`) are decoded once and then read from the cache. If you replace a picture, it is decoded again.

### Live module
- Live module 0.31.0. Update `exefs.nsp` and restart the console.
- **The unlock file is read in small pieces.** The module used to load every unlock of every game into memory several times a minute while you played; it now keeps only the running game's. An unlock file that can't be read is kept as `unlocks/<user>.json.bad` instead of being replaced without a word.
- **Breath of the Wild's live data is only loaded while you play it.** It used to stay in memory from the moment the console started, whatever game you played.
- **One heavy task at a time.** A popup now waits for a save read or a scan on close to finish (and the other way round), so their memory never adds up. Each one writes how much memory it used to `live_log.txt` ("memory: popup used N KB at most").
- The health lines in `live_log.txt` now say how much of each stack the module really uses, so the stacks can be made smaller safely later.

## 0.33.1 (2026-12-12)

The "Low system memory" notice no longer appears just because a game started and showed its popups.

### Fixed
- **"Low system memory: TrophyNX popups are limited…" right after a game's popups.** When a game started, the live module showed its popups (save read, play-time achievements), and the memory it borrowed for those cards (up to 4 MB, given back a few seconds later) was counted as if the console were running out. So the module put itself in safe mode, showed the notice and stopped following the game live. It now leaves its own short-lived memory out of the count, and only goes into safe mode when memory stays low for about 30 seconds, not for the few seconds a game takes to start. The save is still not read while a popup is on screen, as before.

### Live module
- Live module 0.30.1. Update `exefs.nsp` and restart the console.

## 0.33.0 (2026-12-04)

The live module needs far less memory, so popups and achievements keep working on nearly full consoles.

### New
- **Sifu: 30 achievements**, with their Steam names. They are the ones the save keeps a trace of: the bosses, the detective boards, the prologue, skills, age, level score, the age endings and the progress counters (takedowns, throws, arenas...). The other 31 (talismans, shrine rewards, level challenges, arena gold stamps...) are only reported to the console's store and never written to the save. The save is encrypted: TrophyNX finds the key in the installed game the first time, like for SHIN MEGAMI TENSEI V.

### Fixed
- **Popups for SD-card ports (nfsmw-nx and similar) were missing while the game ran.** When the system memory was almost full, the live module stopped looking at every game, including ports whose save is just a folder on the SD card. Those ports are now still followed live, with a lighter popup if memory is very low. The achievement used to be found only after you closed the game.
- **After a 2001-0132 crash the live module no longer starts at boot.** Before, it kept running at boot in low-memory mode, and on a console with very little free system memory that was still enough to stop the console again, a second after it started (the home menu's `am` ran out of memory). Now it exits at once at boot, before it opens anything, for the next 10 boots. Open the TrophyNX app once after the console has started and it starts the module for you (in low-memory mode). If the console stops again after that, the module pauses itself as before; if it stops in a boot where the module did not run, the module is not blamed and stays deferred.
- **A notice when the console is short on memory.** If Ultrahand is installed, the live module now shows one plain Ultrahand notification when it goes into safe mode ("Low system memory: TrophyNX popups are limited and some achievements will only show when you open the app"), once each time the module starts. It uses no memory of its own and is skipped when the popup style is "off".
- **Games saved in .NET format (Blasphemous, BALL x PIT) need far less memory while you play.** The live module used to build the whole save as a tree: about 12 MB for Blasphemous' 190 KB save and 5 MB for BALL x PIT's 700 KB one, so on a console with little free memory their achievements only appeared when you opened the app. It now keeps only the values the achievements read (including the ones picked by position or by a field, like a building of a given type): Blasphemous needs about 0.25 MB and BALL x PIT about 0.8 MB, both inside the module's normal memory. Results are the same as before.
- **Unreal Engine games (OCTOPATH TRAVELER and others) are read in pieces while you play.** The live module used to load the whole save into memory (8 MB for OCTOPATH, and even then it needed far more room to build its tree), so on a console with little free memory their achievements only appeared when you opened the app. It now reads the file through a small window, skips what no achievement uses and keeps only the values it needs: about 1.4 MB for OCTOPATH, whatever the size of the save. Results are the same as before.
- **XML, Lua and The Drifter saves (Ittle Dew, Balatro, The Drifter and other games in those formats) only keep the values the achievements use.** The live module used to build the whole save as a tree, 8 times the size of the file for XML and more for Lua, so on a console with little free memory their achievements waited until you opened the app. Now only the needed values are kept (a few KB instead of several MB on a large test save). Results are the same as before.
- **DELTARUNE's achievements are now found while you play, even when the console is short on memory.** The live module used to build a full tree of the save (a node for each of the thousands of flags: about 2 MB for a 500 KB save), which did not fit, so the trophies only appeared when you opened the app. It now reads the save through a small window and keeps only what the trophies need: about 0.4 MB. Results are the same as before.
- **JSON saves keep even less when an achievement reads a value by position or by a field** (for example an item of a list, or the entry whose name matches). Before, the whole list was kept for such a rule; now only what the rule reads is. Tested on 331 JSON saves of other games: the same values, with an average of 30 KB instead of 133 KB for the whole tree.
- **"Play-time achievements: hidden" now hides all of them**, including the ones that are part of a game's own list (times launched, hours played, days, screenshots).
- **Encrypted Unreal Engine saves (Sifu) are read while you play.** The live module thought Sifu's 109 KB save needed almost 2 MB and skipped it, so its achievements only appeared once you closed the game. Unreal saves are now judged by what the module really keeps: about 0.3 MB for Sifu.

### Live module
- Live module 0.30.0: the live log (`live_log.txt`) now says what the module does for a port: the folder it watches, each change it sees, and why it waits (no user, popup busy, safe mode). The module also takes about 0.5 MB less of the shared system memory (1.6 MB to 1.1 MB for the program itself): it is built for size, and two 64 KB buffers and the exception tables it never uses no longer sit in memory from boot. That leaves more room for the console's own modules, and keeps more consoles out of safe mode.
- The live module now holds about 1.5 MB less of the shared system memory while you play: 0.5 MB instead of 2 MB for its working memory. The console only hands out that memory in 2 MB steps, and the module used about 0.2 MB of it. It now works from a fixed 0.5 MB and takes 2 MB more only while it shows a popup or reads a large save, then gives it back right away. With so little free memory that even this is refused, the popup is a plain Ultrahand notification, as before.
- When a game or a homebrew starts, the live module no longer reads every downloaded achievement list (some are 200 KB) to find the one it needs, only that game's own file. It used to take extra memory for this right while the game was launching. Update `exefs.nsp` and restart the console.

## 0.32.1 (2026-12-01)

The achievements of a game can now be translated too, starting with Breath of the Wild in Spanish.

### New
- **Game achievements in your language.** The names and descriptions of a game's achievements follow the language chosen in Settings, in the app and in the popups while you play. Breath of the Wild is available in Spanish (thanks to the community translator); a game or an achievement without a translation keeps its English text.
- **Anyone can translate a game.** One small file per game and language, no programming: see `docs/translating.md` ("Translating a game's achievements"). You can try it on the console by putting the file in `switch/TrophyNX/lang/games/<code>/`.

### Live module
- The live module (0.29.0) shows the translated achievement names and descriptions in its popups.

## 0.32.0 (2026-12-01)

TrophyNX speaks French and Spanish: pick the language in Settings, and the popups in game follow.

### New
- **Languages: English, French (Français) and Spanish (Español).** Right stick > Settings > "Language". Auto (the default) follows the console's language when it is French or Spanish, and uses English otherwise. The whole app switches at once, and the live module's popups, Ultrahand toasts and "Working: ..." lines follow within ten seconds.
- The play-time achievements (Press Start, Collector, Hundred Hours Club...) are translated too. The achievements of each game keep their English names and descriptions for now.
- **Translating is now just a text file.** Every text lives in `lang/<code>.json`. To add a language or fix a translation, see `docs/translating.md`. You can try a file on the console by putting it in `switch/TrophyNX/lang/`.
- The Settings chip in the header (right stick) is now called "Settings".
- Dates follow the language ("01 déc. 2026").

### Live module
- Live module 0.28.0: popup texts in the chosen language. Update `exefs.nsp` and restart the console.

## 0.31.0 (2026-12-01)

Settings: hide the play-time achievements, switch TrophyNX off for chosen games, and update only the achievement lists.

### New
- **Hide the play-time achievements.** Right stick > Settings > "Play-time achievements": Hidden removes the play-time, play-days and come-back sets from every game, so you only see each game's own achievements. The Overview keeps its totals.
- **TrophyNX off per game.** In the same Settings page, pick a game in the list, then "TrophyNX in the selected game" > Off. TrophyNX no longer reads that game's save, and the live module shows no popups for it. Your unlocks are kept. This also makes scans faster.
- Settings are saved in `switch/TrophyNX/prefs.json`.

### Changed
- The update panel (ZL) now says what each button does: A updates the app, B applies only the new achievement lists. After an app update the app restarts and scans once, instead of scanning before and after.

### Live module
- Live module 0.27.0: follows the new settings (games switched off, play-time sets hidden).

## 0.30.3 (2026-11-30)

Popups are back to normal: the live module's memory safety no longer turns them into toasts.

### Changed
- 0.30.2 replaced popup cards with Ultrahand toasts as soon as the console had less than 3 MB of shared system memory free, and for 10 boots after a 2001-0132 crash. That was too strict: a card lives in the module's own memory and costs the system almost nothing. Cards and the unlock sound now only give way in a real emergency (under 1 MB free), or when the system runs out of sessions or events, like before 0.30.2.
- The heavy work (live save reads, scans on close) now waits only below 2 MB free (it was 3 MB).
- Low-memory mode after a 2001-0132 crash keeps popup cards and live save. It still never grows its memory, skips memory achievements, and reads saves only with 6 MB free.
- Popups wait 30 seconds after boot instead of a minute, and still 15 seconds after a game starts.

### Live module
- 0.26.3. Update `exefs.nsp` and restart the console.

## 0.30.2 (2026-11-30)

The live module now protects your console when system memory runs short, and steps back by itself after a 2001-0132 crash.

### Fixed
- Error 2001-0132 means the memory that all background modules share ran out. The live module (sys-trophynx) now watches that memory every 10 seconds instead of every minute, and below 3 MB free it stops everything that makes the system allocate more: popup cards (an Ultrahand toast instead), the unlock sound, live save reads and scans on close. It resumes from 4 MB free.
- Nothing that needs system memory runs in the first minute after boot or in the first 15 seconds after a game starts, when the console's own modules need it most. Popups wait until then.

### New
- Crash guard: if the console stopped with error 2001-0132, the live module runs in low-memory mode for the next 10 boots: its memory never grows, popups are toasts, no live save or memory achievements, and scans on close only with 8 MB free. Achievements still unlock when you open the app.
- If the console stops with 2001-0132 again during those boots, the live module pauses itself: it no longer runs at all, and the app won't restart it. The app's status line says so. To turn it back on, delete `switch/TrophyNX/module_paused.txt` and restart.

### Live module
- 0.26.2: memory safety checks, crash guard. Update `exefs.nsp` and restart the console.

## 0.30.1 (2026-11-30)

Fixes the console shutting down with error 2001-0132 on consoles with little free system memory.

### Fixed
- The live module (sys-trophynx) kept every built-in achievement list in memory, about 1 MB of the memory the console's own background modules share. With each new game it grew, and on consoles that already run several modules it could leave the system too little room: error 2001-0132 and a shutdown, often when starting a game. The lists are now stored packed (about 190 KB) and only the one for the game being read is opened.

### Live module
- 0.26.1: about 880 KB less memory used, less than the 0.18 module. Update `exefs.nsp` and restart the console.

## 0.30.0 (2026-11-29)

Games whose save is encrypted with a key kept in the game itself can now be read without any key file.

### New
- New `decrypt` option for game lists: the whole save is AES-encrypted (SHIN MEGAMI TENSEI V Vengeance and Sifu use this). When the key file is missing, TrophyNX looks for the key in the installed game's own code (its `main` file) and writes `sdmc:/switch/TrophyNX/keys/<key_file>` itself, like it does for Easy Save 3 games. If the system refuses to open the game's code, copy the game's `main` (from an nxdumptool ExeFS dump) to `sdmc:/switch/TrophyNX/keys/` and TrophyNX finds the key in it.
- The made-up Unreal header lets the existing `gvas` reader read Sifu saves, which have none.

### Live module
- 0.26.0: reads saves with `decrypt` once the key file exists. The key search itself is done by the app.

## 0.29.2 (2026-11-29)

Celeste gets achievements, and a bug in reading XML saves is fixed.

### New
- Celeste: 27 achievements (chapters, B-Sides, Crystal Hearts, strawberry totals, a cassette, all C-Sides, Farewell), read from your save. Not read yet: 1UP!, Real Gamer (PICO-8) and Wow (the moon berry).

### Fixed
- The `xml` reader read an element's own text (for example `<Total>200</Total>`) as a plain string, even when it was really a number or `true`/`false`: a rule comparing it to a number, or checking it as a flag, could be wrong (a `false` text was read as "true" because it is not empty). It is now typed the same way an XML attribute already was. This did not affect Ittle Dew's list (its XML uses `0`/`1`, not `true`/`false`).

## 0.29.1 (2026-11-29)

Checking for updates with ZL no longer makes you wait before the result.

### Changed
- ZL (check for updates) now shows the update result first. When new achievement lists were downloaded, the app applies them after you close the panel, and says so ("Applying the new achievement lists"), instead of reading everything again before showing anything.
- Applying new lists is faster: the games are not asked from the console again, only the lists and your saves are read.
- The loading screen says which step it is on: "Loading games" and then "Checking saves", each with its own count, instead of "Reading your games" twice.

## 0.29.0 (2026-11-29)

Five more games get achievements, and XML saves can be read.

### New
- Enter the Gungeon: 43 achievements (bosses, the six Pasts, chamber clears, shortcuts, challenge modes and more), read from your save.
- CrossCode: the 16 boss achievements and the three Apollo duels. Cat Quest: Super Catventurer, Dungeon Master and Power of the Arcane. Moonlighter: Archeologist and the four gold achievements. Saves from the Switch archive that Viren070 keeps were used to build these lists.
- Ittle Dew: Tool Assisted, Elementary, Wanderer, Keep Your Cool and My Brain Is Large. Request and save by rafaelkai (issue #131).
- New `xml` reader for games that keep their save as XML. The Save Lab recognises those files and reads them with paths such as `Progress[0]/p[k=CompletedMaster]/v`.

### Live module
- 0.25.0: reads the `xml` reader.

## 0.28.0 (2026-11-29)

Balatro now has achievements, and saves wrapped in a compression layer can be read.

### New
- Balatro: Ante Up!, Ante Upper!, Heads Up, Card Player, Card Discarder, 10K, 1,000K, 100,000K, Nest Egg, Legendary and Rule Bender, read from your profile and collection files (all three profile slots count). The other ones need things the save does not keep between runs. Request and save by rafaelkai (issue #102).
- New `lua` reader for LOVE games (Balatro's `.jkr` files are a Lua table compressed with raw DEFLATE). The Save Lab reads them too.
- A game list can say `"unwrap": "auto"` (or `"gzip"`, `"zlib"`, `"deflate"`, or a list of them): the app removes the compression layer before the reader looks at the save. It is not decryption: no key is involved. The Save Lab adds it to the definition by itself when a file is wrapped like that.
- The Save Lab now says what kind of "random-looking" file it is looking at: a block cipher in ECB mode (many repeated 16-byte blocks: Sifu, Dragon Ball Z Kakarot) or strong encryption (JoJo's Bizarre Adventure All-Star Battle R), instead of just "encrypted or compressed". Those need the game's key, which TrophyNX never ships.

### Live module
- 0.24.0: reads the `lua` reader and the `unwrap` layers.

## 0.27.0 (2026-11-29)

New ways to unlock achievements: counting items above a threshold in a save, and five new play-habit achievements for every game.

### New
- Game lists can count the items that pass a test: `"each_min": N` keeps only the values of a list that are at least N, `"each_below": N` the ones under N (after `"diff"`). With `count` it is "3 party members at level 50 or more", or "a reign shorter than 3 years". The Save Lab does the same.
- Reigns: Kings & Queens and Her Majesty: Shooting star and Candle in the wind (a reign that ended in under 3 years).
- Every game now has Weekend Player (10 weekend days), Every Day of the Week (all 7 days) and Long-Term Relationship (play it a year after the first time). All games together: Channel Surfer and Genre Hopper (3 and 5 different games on the same day). They use the system play log, so they work for every game, even the ones whose save cannot be read.

### Live module
- 0.23.0: reads the `each_min` / `each_below` rules.

## 0.26.0 (2026-11-29)

Reigns: Kings & Queens gets the reign-length achievements (Elder, Mummy), and Reigns: Her Majesty its own.

### New
- A game list can use `"diff": true` on a path rule with two paths: the value is `paths[0][i] - paths[1][i]` (a reign's end year minus its start year), and the largest one counts. The Save Lab does the same.
- Reigns: Kings & Queens: Elder (govern more than 50 years) and Mummy (more than 100). Reigns: Her Majesty: Crone, Great Crone, and Millenium also counts its year. Request and saves by rafaelkai (issue #83).

### Live module
- 0.22.0: reads the `diff` rules.

## 0.25.0 (2026-11-29)

The Drifter now has achievements: the 8 chapter ones, read from your save.

### New
- The Drifter: Welcoming Party, Deceased Estate, From Out The Grave, The Hunter Hunted, Chains That Bind, Best Laid Plans, Rogue Hypothesis and A Lesson In History unlock from the chapter your save has reached (best of all the save slots and the autosave). The other ones (final chapter, caretaker, food, tea, squeeze, crypt, 9 lives) need more saves to be found. Request and saves by rafaelkai (issue #57).
- New `drifter` reader for The Drifter's `Save<n>.sav` (a compressed block of .NET data after the thumbnail). The Save Lab reads these saves too.

### Live module
- 0.21.0: reads The Drifter's saves.

## 0.24.0 (2026-11-29)

Games with one save file per character, such as Diablo II: Resurrected, can have achievements.

### New
- A game list can use wildcards in `"save_files"`: `"*.d2s"` reads every matching file of the save, in any folder. Each achievement takes its best value over all of them. Idea and first version by tuineDias (issue #118).
- The Save Lab website understands them too: your captures are matched and tested like the app does.
- `binary_le` rules can use `"equals": N`: the value counts as 1 only when it is exactly N (a character class, a game mode). The Save Lab does the same.
- Diablo II: Resurrected: character class, level, gold and experience achievements (offsets from tuineDias's list, tested on one account only: tell us if a value looks wrong).

### Live module
- 0.20.0: wildcards in `save_files` also work for live save popups, the scan when a game closes and SD-card saves.


## 0.23.0 (2026-11-29)

Games that keep their save on the SD card (unofficial ports, recompilations) can now have achievements.

### New
- A game list can name `"sd_save_dir"`, a folder of the SD card (for example `sdmc:/switch/mygame`), instead of the console's save data. The app reads the save files there, with any reader.
- `binary_le` lists can set `"endian": "big"` to read Xbox 360 / PowerPC saves (big-endian numbers), for recompilations such as Need for Speed: Most Wanted.
- Ports launched through an NSP forwarder (title ID starting with `05`) are now followed by the live module when their list has `sd_save_dir`: popups while you play and a scan when you close the game.

### Live module
- 0.19.0: reads SD-card saves (checked every few seconds, only when a file changed). Homebrew without such a list stays ignored.

### Known issues
- Ports started directly from hbmenu (no forwarder) are not listed yet.

## 0.22.0 (2026-11-29)

BALL x PIT and Katana ZERO now unlock their real Steam achievements from your save.

### New
- BALL x PIT: 66 of its 82 Steam achievements, from your save: every level, every level with 10 and 30 characters, every level with each character, the DLC levels, finishing the game, 100,000 kills, resource totals, blueprints, evolutions and buildings. Thanks to the player who shared a capture.
- Katana ZERO (issue #49): the five keys and Secret hunter, To be continued (beat the story), Hardmode and the speedrun Gold Medal. The other Katana ZERO achievements aren't recorded in the Switch save, so they can't be added. Thanks to the player who shared saves from every stage of the game.

### Changed
- Custom lists: `"file"` now works with every reader, to make a rule read only one of the game's save files. See `docs/custom-achievements.md`.
- .NET saves are read with much less memory when they hold large byte arrays.

### Live module 0.18.0
- Knows BALL x PIT and Katana ZERO, so their achievements pop up while you play.
## 0.21.0 (2026-11-28)

Nine new games from your idea issues, including Poppy Playtime: Chapter 2, Cuphead and Untitled Goose Game.

### New
- Poppy Playtime: Chapter 2 (issue #54): 24 achievements, with the 9 trophies, Memory Master, Undefeated (finish without dying) and Ahead of Schedule (finish in under 45 minutes), plus the story steps. Thanks to the player who shared their saves.
- Cuphead (#105): all 42 official achievements, read from the game's own achievement list in your save.
- Untitled Goose Game (#58): 24 achievements, 21 official (finishing, every bonus goal, the four "Quickly" ones, the secret prize).
- Disney Epic Mickey: Rebrushed (#101): 34 achievements, 30 official, read from the game's own progress list.
- Overcooked! All You Can Eat (#85): 12 achievements, 5 official.
- Reigns: Kings & Queens (#83): 13 achievements, 5 official (the three endings, all deaths, Hecatomb, Millenium).
- SpongeBob: The Patrick Star Game (#63): 9 achievements.
- Tetris Effect: Connected (#62): 8 achievements, the four player-level ones official.
- Surgeon Simulator CPR (#55): its 2 official achievements (Doctor Doctor, Give Me The News and Pinky Swear).
- Thanks to everyone who shared a save in an [Idea] issue.

### Changed
- Saves from Unreal Engine 5.4 games can now be read.
- Custom lists: a rule can require other values in the same save (`requires`), and paths can reach values that games keep in key/value lists or inside text. See `docs/custom-achievements.md`. The Save Lab understands them too.

### Live module 0.17.0
- Knows the nine new games, so their achievements pop up while you play.
- Games with many save slots in one file (KINGDOM HEARTS) are read faster: each slot is read in one go when there's enough memory.

## 0.20.0 (2026-11-28)

Heavenly Bodies (and other Easy Save 3 games) now find their save password by themselves: no dump, no PC.

### New
- When the app can't open the game's files (it happened with Heavenly Bodies, issue #33), the live module now does it: it reads the password from the installed game the first time it reads the save, writes `switch/TrophyNX/keys/heavenlybodies.txt`, and unlocks your achievements right away. Just play and close the game once, then open TrophyNX.
- The game file is read a little at a time, so even a very large `resources.assets` works.

### Changed
- The app tries two more ways to open the game's files before giving up, and its log lists each one with its error code (for example `2002-3001`), so a refusal is easier to report.
- A dump made with nxdumptool, or the Save Lab's 🔑 tab, still work as before if the automatic search can't open the game.

### Live module 0.16.0
- Finds the password of Easy Save 3 saves in the installed game (once per game after each console start) and in `keys/` or `sdmc:/nxdumptool`.

## 0.19.1 (2026-11-28)

KINGDOM HEARTS HD 1.5+2.5 ReMIX is now recognised once you pick a game in its menu, not only on the menu itself.

### Fixed
- Collections such as KINGDOM HEARTS HD 1.5+2.5 ReMIX run each game (Final Mix, Re:Chain of Memories, II Final Mix...) as its own program. The overlay and the live module took it for an unknown program as soon as you entered a game, so the overlay showed nothing and no achievement popped up. Every game of a collection now counts as the collection.
- Days played now include the time spent inside the games of a collection, not only in its menu.

### Live module 0.15.1
- Follows you from the collection's menu into its games and back without ending the session: achievements keep popping up after each save, and the scan on close runs once, when you close the collection. The log shows `program … = program N of application …` when it happens.

## 0.19.0 (2026-11-27)

KINGDOM HEARTS HD 1.5+2.5 ReMIX now unlocks 53 of its Steam achievements from your saves, from every save slot.

### New
- KINGDOM HEARTS HD 1.5+2.5 ReMIX (Switch version, not the Cloud Version): 25 achievements from Kingdom Hearts Final Mix (every keyhole, Monstro, the four cups, Ice Titan, Sephiroth, Kurt Zisa, the Phantom, the Mysterious Man, Oathkeeper, chests, Heartless defeated, Ansem Reports, synthesis) and 23 from Kingdom Hearts II Final Mix (every world's episodes, Roxas, the four cups, the Lingering Will, Data Organization XIII, level 99, game clear on Proud and Critical). Plus 5 play-time achievements. Every one of your save slots is read and the best one counts, so a save from any point of your game unlocks what it has reached. Thanks to the player who shared a full playthrough save.
- Re:Chain of Memories and Birth by Sleep aren't in yet: their save layout still has to be mapped. Achievements the save can't prove (no continue, under 15 hours, gummi ship scores...) are left out.
- The Cloud Version keeps its saves on the server, so only the play-time achievements work there.

### Changed
- Custom lists (binary_le reader): `slots` reads a file that holds many save slots, `file` limits a rule to one save file, `bits` counts set bits, and `masks` gives each offset its own mask. The Save Lab understands them too. See the README's reader table.

### Live module 0.15.0
- Knows the KINGDOM HEARTS list and reads its save slots while you play, so the achievements pop up after the game saves.

## 0.18.3 (2026-11-27)

Poppy Playtime: Chapter 1 now unlocks its official achievements from your save, live while you play.

### New
- Poppy Playtime: Chapter 1: Use Responsibly (complete the GrabPack), Made-A-Friend (assemble the Cat-Bee toy), Narrow Escape (escape from Huggy Wuggy) and Time to Play (complete the game), plus Hands On (pick up the blue hand). They come from the checkpoint your save reached, so a save made after those moments unlocks them right away. Thanks to the player who shared labelled saves in issue #43.
- Avid Listener (every VHS tape) and Your Friend Huggy (his theme) can't be added: the game doesn't write them to its save.

### Live module 0.14.2
- Knows the new Poppy Playtime list, so these achievements pop up a few seconds after the game saves.

## 0.18.2 (2026-11-27)

The app can no longer freeze while reading your games, and a startup log shows where it stops if it ever does.

### Fixed
- The app could loop forever on "Reading your games" if the system kept returning the same page of installed games. The list now stops after the last page.

### Changed
- New `switch/TrophyNX/startup_log.txt`: each startup step with its time and your firmware version. If the app freezes or the console turns off while it starts, its last line shows where.

## 0.18.1 (2026-11-27)

Encrypted saves (Heavenly Bodies, THEATRHYTHM) now unlock live, and a new page makes their password in a minute.

### New
- Save Lab: a new **🔑 Save password** tab (<https://imp3r1us.github.io/TrophyNX/#key>, works on a phone): pick the game, give the game file and one save, and it downloads the key file to copy to `switch/TrophyNX/keys/`.
- The beginner guide now covers Heavenly Bodies (dump `resources.assets` with nxdumptool, TrophyNX does the rest) and sums up the three ways to get a save password.

### Fixed
- Finding the save password in the installed game now also tries the base game when the system refuses to open it with its update.

### Changed
- A game whose encrypted save has no password yet now says so on its page ("Encrypted save: needs its password once"), with what to do in its log (X), instead of "Save found but not readable".

### Live module 0.14.1
- Encrypted saves (Heavenly Bodies, THEATRHYTHM FINAL BAR LINE) now really unlock live, a few seconds after the game saves: the live module now reads the key files in `switch/TrophyNX/keys/`.

## 0.18.0 (2026-11-27)

New achievement lists for Isaac, Heavenly Bodies, Skyward Sword HD, Pillars of the Earth and more, read from your saves.

### New
- The Binding of Isaac: Afterbirth+: the 637 official achievements up to Repentance, read from your save (all 3 save slots). Repentance ones count once you have the Repentance DLC.
- Heavenly Bodies: the 25 official achievements, exactly as the game awards them.
- The Legend of Zelda: Skyward Sword HD: 39 achievements for your progress: swords, dungeons, Triforce pieces, songs, items, Tycoon Wallet and Hero Mode (any of your files counts).
- Ken Follett's The Pillars of the Earth: the 41 official achievements, exactly as the game awards them.
- We Love Katamari REROLL+ Royal Reverie, Once Upon A KATAMARI and Poppy Playtime: Chapter 1: play time, launch, play day and screenshot achievements.
- Encrypted saves of Unity games that use Easy Save 3 (Heavenly Bodies) can now be read. Their password is never included with TrophyNX: the app finds it in the installed game by itself the first time and keeps it in `switch/TrophyNX/keys/`.
- Save Lab: Captures → Encrypted saves → Unity "Easy Save 3" games finds such a password in the game's `resources.assets` and downloads the key file, if the app can't find it by itself.

### Changed
- Save passwords (THEATRHYTHM FINAL BAR LINE too) are now looked for in the installed game first, so most players no longer need to dump anything. A dump in the keys folder or nxdumptool's folder still works.
- Games with several save slots in a fixed-layout save now count your best slot, not only the first one.

### Live module 0.14.0
- Reads the new save formats and achievement lists above, and checks every save slot.
- Encrypted saves (Heavenly Bodies, THEATRHYTHM FINAL BAR LINE) now also unlock live, a few seconds after the game saves, instead of only when you open the app. Open TrophyNX once after installing so it can find the game's password.

## 0.17.0 (2026-11-25)

Achievements now play a sound when they unlock, play time achievements pop up while you play, and the overlay shows live progress.

### New
- Unlock sound: a short chime plays with each achievement popup: a rising whoosh, a soft thump and a two-note bell, with extra sparkle for silver, gold and platinum. Popup settings: Unlock sound (Chime, Fanfare, My sound, Off) and Sound volume.
- Play time and launch achievements ("Play 10 hours", "Launch 25 times") now unlock while you play, with a popup, instead of waiting for the next time you open the app.
- Tesla overlay: refreshes by itself while open, and shows live progress for play time and memory achievements ("12,500 / 50,000").
- Tesla overlay: a Live memory test section for games with memory achievements: the game version (build ID), how many achievements it can watch on that version, and each value it reads. Handy to check a draft from drafts/memory before trusting it.
- Compact popup: two new positions, Top center and Bottom center. The card drops down from the top edge (or rises from the bottom).
- My sound: put your own sound in `switch/TrophyNX/sounds/unlock.wav` (uncompressed PCM .wav, 3 seconds at most) and pick My sound.

### Changed
- Progress popups ("Pet Cerberus 5 / 10") are off by default: a popup shows only when an achievement unlocks. Turn them back on in Popup settings (Progress popups: Every progress). Settings saved with an older version also switch to this default once.

### Live module 0.13.0
- Plays the unlock sound on the console's audio output while the popup is on screen. It is skipped, never the popup, when memory is short.
- Reads the play log once a minute while a game runs and unlocks play time / launch achievements (the game's own and universal.json).
- Writes the live memory test for the overlay while it watches a game's memory.

## 0.16.3 (2026-11-25)

Live popups no longer depend on how big a game's save is: every supported game is read while you play, not only after you open TrophyNX.

### Fixed
- Saves too big for the live module's memory were skipped (achievements only unlocked when you opened the app). This now applies to every save format, not game by game: Hollow Knight and other JSON saves are read in pieces like Odyssey and Hades, and any other format gets more memory for the time of the read.

### Live module 0.12.0
- JSON saves (Hollow Knight, SIGNALIS, Paper Mario: The Origami King, DAVE THE DIVER, Vampire Survivors...) are read 16 KB at a time, and only the values the achievements use are kept, whatever the file size.
- Every other format (Unreal GVAS, .NET NRBF, RPG Maker, GameMaker, DELTARUNE, THEATRHYTHM...): when a file doesn't fit, the module grows its memory for the read (up to 16 MB, only if the console keeps 6 MB free for itself), then gives it back. Same when a reader finds it needs more than expected.
- The logs say when this happens (`memory grown from ... to ... KB`); a file is only skipped if the console really has no room, and the log says so.

## 0.16.2 (2026-11-25)

Super Mario Odyssey achievements now unlock with a popup while you play, not only when you open TrophyNX.

### Fixed
- Super Mario Odyssey: the live module skipped its 2 MB save files because they did not fit in its memory, so nothing unlocked (no popup, no progress in the overlay) until you opened the app. It now reads them in small pieces.

### Live module 0.11.2
- BYML saves (Super Mario Odyssey) are read in 16 KB pages as the achievement paths are walked, with at most 512 KB in memory. Popups come a few seconds after the game saves, and when you quit the game.
- `live_log.txt` / `close_log.txt` show `BYML v3 LE (read in pages, N page reads)` for each file read.


## 0.16.1 (2026-11-25)

The compact popup is bigger, and its size is now a setting.

### Changed
- Compact popup: new Size setting (Small, Medium, Large, Extra large). Large, 1.5x the old card, is the new default. The card and its text are drawn at that size, so they stay sharp.
- The popup settings preview shows the card at its real size on screen.

### Live module 0.11.1
- Draws the compact card at the chosen size.

## 0.16.0 (2026-11-25)

Popup settings in the app: choose the card, its colours and position, and what is shown, with a live preview.

### New
- Popup settings: press the right stick in the app. Card (classic or compact), where popups show (on screen, Ultrahand, off), duration, live save check and progress popups on or off.
- Compact card, made yours: position (any corner), theme (Dark, Light, Midnight, OLED black, Warm), accent colour (by tier, or Cyan, Gold, Violet, Green, Pink, Orange, Red, White), background opacity, border, icon and label line.
- Classic card: dark or light, icon on the right or the left.
- A live preview of the real popup: a small TV shows where it appears, with the selected game's icon and achievements. Y switches it between an unlock, a progress, a live save check and an already unlocked popup.
- Everything is saved in popup.json and used from the next popup, without restarting.

### Changed
- The look switch is now on the left stick only; the right stick opens the popup settings.

### Live module 0.11.0
- Reads the new popup settings (themes, accents, opacity, border, icon, label line).

## 0.15.2 (2026-11-25)

Popups while you play now really work, a new compact popup style, and popups that show TrophyNX is following your game.

### New
- Live save check: the first time live save reads your game's save in a session, a "Live save" popup says what it read (e.g. 3/41 met), then shows up to 3 achievements you already have that the save meets. Turn it off with "live_check": false in popup.json.
- Progress popups: while you play, a popup when a locked achievement's counter goes up (Pet Cerberus 4/10, then 5/10...). At most 3 per save, hidden achievements never. Turn them off with "progress": false.
- Compact popup: "card": "compact" in popup.json for a small dark card with the icon, a coloured label, the title and a short line. Choose the corner with "position" (top-left, top-right, bottom-left, bottom-right).
- Several popups at once now each stay on screen a shorter time.

### Fixed
- Live save never finished a single read, for any game: after each read it lost track of which save it had read, took that for "the game saved meanwhile" and started over, forever. It now keeps that information, so achievements pop up a few seconds after the game saves instead of only when you quit.

### Live module 0.10.2
- The fix above (the module logged "save image not readable: unknown error" three times, then stopped watching until you quit).
- Live check, already unlocked, progress and compact popups.

## 0.15.1 (2026-11-24)

Hades achievements now unlock when you quit the game, not only after a scan in the app.

### Fixed
- Hades: the live module skipped the game's saves (too big for its memory), so achievements only unlocked when you opened the app and rescanned, and the in-game menu kept them locked. It now reads them in small pieces and keeps only the values the achievements need, so they unlock when you quit (and while you play once live save works on your console: see below).
- Already played? Open the app once and rescan (Y): anything you earned meanwhile unlocks then.

### Live module 0.10.1
- Hades saves are read 16 KB at a time, with LZ4 decoded through its 64 KB window: the memory needed no longer grows with the save.
- Live save now says in `live_log.txt` why it could not read a save image (it used to retry silently at every save, so popups during play never came and nothing said why). If you see `save image not readable: ...` there, please share the line.

## 0.15.0 (2026-11-24)

See your achievements without leaving the game: TrophyNX now has a Tesla / Ultrahand menu.

### New
- In-game menu: pick TrophyNX in the Tesla or Ultrahand menu to see the running game's achievements, your points and medals, what is in progress (closest to done first), what is locked and what you unlocked (most recent first). A on one shows its medal, description and progress. Needs a Tesla menu and nx-ovlloader, as for any overlay. Open the app once after updating: it prepares every game's list for the menu when it scans.
- Memory achievements can now watch events, not just values: several conditions at once ("win a race without being hit"), a condition that only counts once it changes during play (nothing already true when the game opens unlocks it), and "gain N in one sitting". See docs/custom-achievements.md.

### Live module 0.10.0
- Runs the new memory conditions (all / becomes / increase).
- Writes your progress for the in-game menu while you play: values read on a live save or on close, and memory values (at most every 5 s).

## 0.14.0 (2026-11-24)

Two new save readers that work for whole game engines: RPG Maker MV / MZ and GameMaker.

### New
- RPG Maker MV / MZ games: the app reads their saves (switches, variables, gold, items, party levels, battles...). One achievement list per game is still needed, but no new code: the Save Lab finds the values.
- GameMaker games: the app reads their INI saves (also when the INI is base64-encoded) and their line-by-line text saves, including the lists and maps GameMaker writes as long hex strings.
- The compatibility scan (ZR on the Overview) now recognises both formats and marks those games "draftable", so they show up as candidates for new achievement lists.
- The Save Lab detects and decodes both formats too, with the same result as the app.

## 0.13.0 (2026-11-24)

Every game gets 7 new achievements from your play days and your album, no save needed.

### New
- New achievements for every game: play on 7 and 30 different days, play 3 and 7 days in a row, come back after 90 days away, take 10 screenshots, record a video clip.
- New global achievements: play on 100 and 365 different days, play something 30 days in a row, keep 100 screenshots or videos in the album.
- Days are read from the console's play log for the selected user, and captures from the album (console memory and SD card). Older play-log entries may already be gone, so long histories can count a little less than the real total.
- The game's debug view (X) now shows its play days, longest streak, longest break and album counts. The Overview shows what the play log and album returned.
- Custom definitions can use the new rule types: days_played, streak_days, comeback_days, screenshots, videos (and days_total, streak_total, captures_total in universal.json). See docs/custom-achievements.md.

## 0.12.0 (2026-11-23)

A new look for the app, and achievement popups while you play, right after the game saves.

### New
- New library: your points, medals by tier and latest unlocks at the top, then every game as a card with its progress. L / R sorts the games (Recent, Progress, Playtime, A-Z...).
- New game page: big icon, play stats, medals by tier and a completion ring. L / R shows All, Unlocked (most recent first) or Locked achievements.
- Prefer the old layout? Press either stick to switch to the classic look and back. The app remembers your choice.
- Memory achievements: definitions can now watch a value in the game's memory (money, level...) per game version, and unlock it the moment it's reached. See docs/custom-achievements.md.

### Live module 0.9.0
- Live save: for every game with a save reader, the module reads the game's latest save while it runs (read-only, without touching the game's own save files) and shows popups a few seconds after the game saves. Turn it off for a game with "live_save": false.
- Runs the new memory achievements while you play.

## 0.11.4 (2026-11-23)

Fixes the console shutting down (error 2001-0132) when a game or sphaira starts.

### Fixed
- On consoles with several background modules, the console could shut down with error 2001-0132 right after booting, or when starting a game, sphaira or TrophyNX. All background modules share one block of system memory, and TrophyNX kept 4 MB of it reserved the whole time. It now keeps 2 MB, and only takes more for a moment when there is room to spare.

### Live module 0.8.6
- The health check now really reads the shared system resources (it always said "resource limit unreadable"), and logs them at every game start and close in `live_log.txt`.
- Heap sized on demand: 2 MB while idle, 4 MB only while a popup is shown or a save is read, and only if at least 6 MB stay free for the other modules. Without room, popups and save checks run in the 2 MB heap.
- Safe mode no longer turns on for threads (the module never creates any after boot), and the scan on close checks resources again right before it runs.
- Tip: if the console still crashes, turn off background modules you don't use (Ultrahand), e.g. emuiibo or sys-clk.

## 0.11.3

Turning the live module off now really keeps it off, even when you open TrophyNX.

### Fixed
- The app started the live module every time it opened, even after you turned it off (Ultrahand, or by renaming/removing `flags/boot2.flag`). Now, without `boot2.flag`, the app never starts it, and an update installs the new module without starting it.

## 0.11.2

Safer live module, a beginner guide for game files, and THEATRHYTHM's password found again.

### New
- Beginner guide for the two games that need a file from your own copy (THEATRHYTHM, DELTARUNE): `docs/dumping-guide.md`.
- The update screen (ZL) now lists what each update changes, like these notes.

### Fixed
- THEATRHYTHM: the app now finds `global-metadata.dat` where nxdumptool really saves it (`sdmc:/nxdumptool/...`, up to 16 folders deep).

### Live module 0.8.2
- Ignores homebrew started like a game (Homebrew Menu, forwarders, launchers such as homeNX, title takeover with R): no live mode, capture or scan on close for them.
- The raw NAND save probes are off. Create an empty `sdmc:/switch/TrophyNX/probe.flag` to turn them back on.
- Fixed a display layer that could stay open if a popup failed to start.
- New health check: `health:` lines in `live_log.txt` show how much of the shared system resources background modules use. Near a limit, the module switches to safe mode (toasts instead of popups, no save reading) until it recovers.

## 0.11.1 (2026-11-21)

THEATRHYTHM FINAL BAR LINE: 19 of the game's own feats added as achievements.

### New
- THEATRHYTHM: 19 feats (first summon, ProfiCard edit, 24/100 hours, 200/500 stages, a song 100 times, 300 Perfect Chains, 32 characters Lv99, 4 characters Star Level 9, 5/20 Series Quests, 1,500 chain in Endless World, every airship and moogle style, 9,800,000+ scores).

### Live module 0.8.1
- Also reads THEATRHYTHM high scores on close, within its memory limit (a save too big is skipped, never a crash).

## 0.11.0 (2026-11-21)

THEATRHYTHM popups when you close the game, and its save password found from the game's own file.

### New
- THEATRHYTHM: popups about 3 seconds after closing the game, like the other save-based games.
- No `keys/theatrhythm.txt`? The app finds the password in the game's `global-metadata.dat` (in `keys/` or nxdumptool's folder) and writes the key file. The Save Lab can do it too.
- THEATRHYTHM FINAL BAR LINE: save reader and 32 of the 42 PS4 trophies (needs the save password, see above).

### Live module 0.8.0
- Reads only the parts of THEATRHYTHM's save that the achievements need (~2.3 MB instead of ~11 MB).

## 0.10.2 (2026-11-21)

DELTARUNE: the 30 PS4/PS5 trophies.

### New
- DELTARUNE: 30 trophies read from `deltarune.sav`. Some unlock on an unpatched save; all of them need the trophy patch in `tools/deltarune/` (you patch your own dump on a PC).

## 0.10.1 (2026-11-20)

The in-app update now really replaces the app and restarts the live module.

### Fixed
- Updating with ZL downloaded everything but left the old app and module running. The app now restarts itself after an update, and the module is restarted once its old process is gone.
- New `update_log.txt`: what happened to each file and to the module.

### Live module 0.7.1
- At boot, installs an app update an older version left behind as `TrophyNX.nro.new`. Coming from 0.10.0: update, then reboot once.

## 0.10.0 (2026-11-20)

Save captures shared over Wi-Fi, Hades achievements and save-based achievements for 7 more games.

### New
- Save captures: ZR on a game, A to record. Each time the game closes, its save is copied; Y shares the captures to a phone over Wi-Fi (Save Lab at `http://<console IP>:8080`).
- Hades: 41 achievements from the save (38 Steam + 3 escape milestones).
- Save-based achievements: DAVE THE DIVER (56), Blasphemous (45), Slay the Spire (46), Vampire Survivors (243), Vampire Crawlers (161), OCTOPATH TRAVELER (22), Paper Mario: The Origami King (22).
- Play-time achievements for Hades and DELTARUNE.

### Live module 0.7.0
- Copies the save of recorded games when they close (keeps the last 20 per game).

## Older versions

See the [GitHub releases](https://github.com/Imp3r1us/TrophyNX/releases) (0.9.1 and before have no detailed notes).
