# Scout: unlock hooks and tools

Many games keep no trace of their achievements in the save. Scout, part of TrophyNX, reads the game's own code and,
when it can, makes an **unlock hook**: a small Atmosphère patch for that exact game version that notes each unlock in
memory, which TrophyNX reads. It doesn't work for every game. Scout has been checked mostly on a PC; try a hook on
the real game before you trust it.

## What you need

- Atmosphère, with its cheat service on (hooks are read through it).
- Your console's **`prod.keys`** (Lockpick_RCM) in `sdmc:/switch/`: the system doesn't let homebrew read a game's
  code, so Scout decrypts it. eShop games also need **`title.keys`** there. Keys are only read, never logged: never
  share them or put one in an issue.
- The game installed. Dumped files in SD folders are not analyzed.
- Internet is only needed for names from Steam and PlayStation trophy names.

If you used the TrophyScout app, you no longer need it. Its folder, `sdmc:/switch/TrophyScout/`, is still used, so
your hooks, lists and searches are kept.

## Analyze, install, remove

Open a game's **Scout panel**: **Y** on the game anywhere, or **A** on it in the **Scout** section. (Classic look: **A**
on the game's page.) The panel shows three steps, and **A** always does the next one:

1. **Identify** the game on Steam or PlayStation and take the names of its achievements. **X** analyzes without names instead.
2. **Analyze** its code (a few minutes for a big game). One press of **A** does both.
3. **Match**: check the first names shown, then install the hook.

| Button | Does |
|---|---|
| **A** | the next step; once the hook is installed, opens the game's achievements |
| **X** | the other way on: without names, or names from another game |
| **Y** | Tools (analyze again, last analysis, remove the hook, and those below) |
| **B** | close |

After installing or removing, **close the game and start it again**. Installing adds to the game's list and keeps its
other achievements and rules; removing takes out only what the hook added, and your unlocks are kept. A game update
changes the code: the panel says **Hook out of date**, so analyze and install again. Only unlocks that happen with the
hook installed are seen, except in some Unity games whose hook can resend earlier ones.

If a big game fails to analyze with TrophyNX opened from the album, open it by holding **R** while starting a game
(more memory).

## Names from Steam and PlayStation

The Switch code rarely has the real achievement names. **Start the analysis** first looks the game up on Steam (only
its name is sent, and its English title when the console's language names it otherwise; hold **B** to cancel), then on PlayStation when Steam doesn't have it or has no achievements for it. A game with
the same title is used without asking. If none is a sure match, you pick it with **A**, type another name with **X**, switch between
Steam and PlayStation with **R**, or go on without names with **Y**. Offline, it is analyzed without names: some hooks
need them, so analyze again once online. Wrong game? **X** in the panel picks another one.
Check matches marked as guesses in your list.

Steam doesn't give the descriptions of hidden achievements. When you analyze a game while online, Scout fills them from the game's
PlayStation trophies, for the names that are the same in both. The others stay empty.

PlayStation names come from TrueTrophies. Its list of games is downloaded once a month and searched on the console, so the game's
name isn't sent. A trophy list has no ids from the game's code, only names: Scout can name the achievements by itself in games that
kept PlayStation's trophy numbers. In the others, [link them](#linking-an-achievement-without-a-clear-name) yourself. Xbox isn't
offered: its achievement site doesn't let apps read its list of games.

For another store's list, write `sdmc:/switch/TrophyScout/lists/<TITLEID>.txt`, one achievement a line
(`id | name | description | hidden`, or `name | description`).

## Games that switch their own achievements off (Balatro)

Balatro still has all its achievements on Switch: one line of a script turns them off. For such a game Scout doesn't search the
code or need Steam. **Start the analysis** reads that script from your installed game, **Install the hook** puts a copy with the
line changed in `sdmc:/atmosphere/contents/<TITLEID>/romfs/`. The game then unlocks its achievements, shows its own popups and
keeps them in its save, where TrophyNX reads them.

- The installed game isn't modified. **Tools > Remove the hook** deletes the copy.
- If another mod already has that file, Scout leaves it alone and says so.
- **After a game update** the copy is taken out by itself (an old script could crash the new version), and the panel says **Hook out
  of date**: analyze and install again. This needs the live module running, or TrophyNX opened before the game.
- Balatro doesn't count achievements in seeded runs, or in a profile where **Unlock all** was used.

Only games with a recipe in TrophyNX can do this: see
[custom-achievements.md](custom-achievements.md#script-hooks-switch-a-games-own-achievements-back-on).

### Finding more of these games

Every analysis also searches the game's readable scripts (Lua, JavaScript, Ren'Py, Python, GDScript...) for achievement code. When
there is no hook, the panel says **why it didn't work** and **what you can do**. When such code exists, the panel says so, and **Tools > Last analysis** lists it: switches with **Achievements OFF**,
the game's unlock functions and their ids. Nothing is changed in the game. Report it on GitHub with that page: the game may only
need a recipe. A find isn't a promise: the switch can be unused, or the game may not keep what it unlocks.

Compiled scripts (Lua bytecode, `.rpyc`, `.gdc`) and archives (`.love`, `.rpa`) can't be read, and are only counted.

## Achievements earned before the hook

Most hooks only see what is unlocked while they are installed. Some games send the old ones again when a save loads, and Ni no
Kuni's hook tests its conditions on the game in progress: play a little first. For the others, **A** on the achievement >
**Mark as unlocked**. It counts from now, without a popup; **Re-lock**, in the same place, undoes it.

## Linking an achievement without a clear name

Scout sometimes finds an achievement but not its name ("Trophy 12"). When you know which one it is: **A** on it > **Link**, then
pick the real one, from the game's list and the names Scout fetched. In the game's list, the two become one, which the hook
unlocks; otherwise Scout's one takes the name. **X** in **Hidden achievements** does the same for a hidden one. **Unlink** undoes
it. What was unlocked through the link stays unlocked: use **Re-lock** if it was a mistake.

Scout also tries on its own: it reads what the game's code does around each unlock and compares it with Steam's texts. Where that isn't
enough, the most likely name is already selected on the link page, and after three links that follow the list's order TrophyNX offers to name
the others. Those are a guess: they aren't shared, and **Unlink** on one takes them all back.

If something doesn't work, **Send logs** on the game's page sends what Scout and the live module wrote about this game to the project.
The app shows a number: put it in your issue.

**Share my names**, on the game's page, sends the names you gave. When two players agree, everybody can get them. If a name you received is
wrong, link the achievement to the right one: your own choice always wins.

## Hiding what Scout added

Scout's achievements carry a **SCOUT** mark (**+ SCOUT**: one of the game's list that the hook unlocks too).
**Settings** > **Popups, sound and language** > **Scout achievements** hides them: not shown, not counted in 100%, no popup, and the
live module doesn't unlock them.

To hide only one (an achievement that doesn't work, or without a name): on the game's page, **A** on it > **Hide**. **Hidden
achievements**, on the right of the page, lists the hidden ones; **A** shows one again. This is in the new look only, but
what is hidden there is hidden in the classic look too.

## Tools

**Y** in the Scout panel.

| Tool | Does |
|---|---|
| **Check the running game** | is the patch applied, what did it record |
| **Memory search** | find a counter in the game's memory and make an achievement unlock from it |
| **Record what the game does** | on / off: find which function goes with an achievement |
| **Chosen events** | the achievements you gave a function to |
| **Analyze again** | after a game update, or with other names |
| **Last analysis** | what Scout checked, or the technical reason of a failure |
| **Remove the hook** | takes out the hook and the achievements it added (it asks first) |

The first two tools read the running game: start it, press **HOME**, then open TrophyNX **from the album**. **−**, in the library
or on a game's page, goes straight to the check.

**Achievements without a name** ("Achievement 12"): some games only give a number. Open the check, do something in the game, open it
again: what just unlocked is marked **New**. **A** links it to its real name. To undo: the achievement's details, **Unlink**.

## Recording: when nothing unlocks

1. **Tools > Record what the game does** (it analyzes and makes a recording hook, which unlocks nothing).
2. **A** installs it. Start the game again and go to just before the moment that earns the achievement.
3. **HOME**, open TrophyNX from the album, **Tools > Check the running game**: the first snapshot.
4. Back to the game, do nothing for a few seconds, then **Check** again (this shows what always runs).
5. Back to the game, do the action, **Check** again: the list shows the functions that ran only then.
6. **A** on one, then pick the achievement. Repeat for others.
7. **Tools > Chosen events**, **A**: makes the real hook (**X** there removes a line). **A** installs it; start the
   game again.

While the recording hook is installed, the achievements of the normal hook are out of the list. Turning recording off in
Tools puts both back. After a game update a chosen
function is looked up by its name; if it has none, record again.

## Memory search: a counter, no hook

For achievements such as "collect 100 items" in a game with no hook and an unreadable save.

1. With the game running, **Tools > Memory search**. Pick the **type** (`u32` for most counters, `f32` / `f64` for
   decimals) and **where** to search (*main + heap*, or *main only*: quicker, addresses that never move).
2. **New search: a value I can see**, and enter it: **Left / Right** choose a digit, **Up / Down** change it, **X**
   zero, **R** the sign, **A** OK, **Y** the system keyboard. From the album the keyboard may refuse to open: use the
   digits. For a value the game never shows, the last
   line (**Advanced**) copies the game's memory to the SD card, often 1 to 4 GB: it shows the size and asks first,
   holding **B** stops it, and the first refine deletes the copy.
3. Go back to the game, change the value, reopen TrophyNX and the search, then **Refine** (equal to, increased,
   changed...). Repeat until few candidates are left.
4. **Candidates**: **A** on a `main+...` one makes a rule. A `heap+...` address can move after a restart: **X** looks
   for **pointer paths**; restart the game, open **Pointer paths found**, press **Y**, type the value, then **A** on
   a path that still reads it.
5. Pick the achievement (the game's list; get it from Steam in the Scout panel if it has none), check the
   comparison, target and ceiling, then **Write the rule**. Close the game and start it again.

A rule works for one game version: after an update, search again. A search can't be refined after the game restarts.

## Troubleshooting

| You see | Do |
|---|---|
| Keys errors, or "titlekek_XX missing" | dump `prod.keys` (and `title.keys`) again with an up-to-date Lockpick_RCM |
| `2002-6001` in the log | normal: Scout then uses your keys |
| Analysis fails on a big game | open TrophyNX by holding **R** while starting a game |
| "Hook installed", nothing unlocks | close the game completely, start it again, then **Check the running game** |
| "No game is running" | open TrophyNX from the album while the game is suspended |
| The game crashes after installing a hook | remove the hook (**Tools > Remove the hook**) and report it |
| No candidate left | try another type (`s32`, `f32`, `f64`) |

The log is `sdmc:/switch/TrophyScout/log.txt`; include the relevant lines in a bug report (no keys). Patches are in
`sdmc:/atmosphere/exefs_patches/TrophyScout_<TITLEID>/`, and a list TrophyNX had before is kept as `.json.bak` in
`sdmc:/switch/TrophyNX/games/`. How hooks work: [scout/docs/HOOKS.md](../scout/docs/HOOKS.md).
