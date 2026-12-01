# Encrypted saves with a key in the game (Kakarot, Sifu...)

Some games lock their save with a password that the game itself carries. TrophyNX finds that password for you.

| Game | Title id | Save | Status |
|---|---|---|---|
| DRAGON BALL Z: KAKAROT | `010051C0134F8800` | AES-256-ECB around a plain Unreal save | 29 of 42 achievements ([issue 78](https://github.com/Imp3r1us/TrophyNX/issues/78)) |
| Sifu | `01007B5017A12000` | AES-256-ECB, 20-byte header | decrypts, no list yet |

## How to use it

1. **Play the game once**, so a save exists.
2. **Open TrophyNX.** It looks for the password in the installed game's `main` file by itself. If the game's page then says
   *"Encrypted save: needs its password once"*, the system refused to let the app read the game's code: go to step 3.
3. **Give it the game's `main` file** (about 60 MB, from your own copy of the game: `exefs/main`). Either dump the ExeFS with
   nxdumptool (TrophyNX searches `sdmc:/nxdumptool`), or copy the file named `main` into `sdmc:/switch/TrophyNX/keys/`
   (a sub-folder named after the game is fine).
4. **Reopen TrophyNX.** It tries the text strings of that file on your save, finds the one that opens it and writes a small key
   file (for Kakarot `keys/kakarot.txt`). The `main` copy can then be deleted. The live module (popups while you play) uses that key
   file, so open the app once first. New saves work with the same key, nothing else to do.

Never share the `main` file or the key file: they come from your own copy of the game, and TrophyNX never ships them.

## Kakarot

The game counts progress (D Medals collected, Z Encyclopedia entries, sub stories...), and an achievement unlocks when its counter
reaches the Steam target. The save keeps these counters in `Trophy/AchievementCount` (`NEW_ACHIEVEMENT_1_<n>`, the Steam internal
names). 13 of the 42 achievements are not listed yet (Dragon Ball Master, Mira, the Shenron wishes, and the Training Room, boulder,
instant-victory and machine ones): their counters only appear once you have started them, so a save that has them would let them be added.

## For list authors

The definition needs `"decrypt": "aes-ecb"`, `"key_file": "<name>.txt"`, `"reader": "gvas"` and `"min_app": "0.30.0"`
(see `romfs/games/010051C0134F8800.json`; details in [custom-achievements.md](custom-achievements.md)). The key is a 16, 24 or
32-character string in `main`; if the decrypted save starts with `GVAS` the `gvas` reader works as is.
