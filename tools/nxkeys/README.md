# Copy only `main` to the Switch

Games whose save is AES-encrypted with a key kept in the game's code (definitions with `"decrypt": "aes-ecb"`, e.g. Sifu)
need the game's `exefs/main` once. The system does not let the app open it from the installed game (error 2002-6001), so
you copy it yourself, **only that one file** (~60 MB), not the whole dump:

- **From a PC, automatically:** `Copy-Main.ps1 -Dumps <folder with your unpacked games>` (Switch connected in MTP mode, DBI).
  It picks the unpacked games that need it and copies `exefs\main` as `switch/TrophyNX/keys/<TITLEID>.main`.
  `-DryRun` shows what it would do; `-Definitions <folder>` adds your own definition files.
- **By hand:** copy `main` to `switch/TrophyNX/keys/` as `<TITLEID>.main` (or put it in a folder named after the title id). Several
  games can be there at once. An nxdumptool ExeFS dump saved under `sdmc:/nxdumptool` is found as well.

Then open TrophyNX: it finds the key in the file, writes the small key file (`sifu.txt`...) and logs that the copy can be
deleted. After that nothing else is needed. The files come from your own copy of the game: never share them.
