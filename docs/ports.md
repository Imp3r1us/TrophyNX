# Unofficial ports: the original game's achievements

Ports of Xbox 360, PS Vita and PS3 games made by static recompilation run the original game's code, so the game still
unlocks its own achievements. When the port writes them on the SD card, TrophyNX shows them: names, points, popups while
you play. There is nothing to install or to configure for a port.

## For players

1. Start the port from the HOME menu with an **NSP forwarder** ([Sphaira](https://github.com/NaGaa95/sphaira): the port >
   X > Install Forwarder). A port started from hbmenu or with title takeover is not followed.
2. Play it once, so it writes its files.
3. Open TrophyNX: the port's page has the game's achievements. From then on the live module shows the popups.

What you unlocked in the port before is counted too. **Overview > debug log** has a line per forwarder, under "Ports
started by a forwarder": what was found, or why nothing was.

| The log says | What to do |
|---|---|
| `it saves its unlocks but not the achievements' names (names.toml): update the port` | the port was built before December 2026: use a newer version, or ask its author for `names.toml` |
| `no achievement files` | the port doesn't report achievements, or wasn't played yet |
| `its trophy list is there, but it has not saved any trophy yet` | unlock a first trophy, then open TrophyNX again |
| `several ports have this name, none was chosen` | the console didn't let TrophyNX read the forwarder, and two ports have the same name |

## What is read

| Port | Names | Unlocks |
|---|---|---|
| Xbox 360 ([ReXGlue](https://github.com/rexglue/rexglue-sdk)) | `achievements/names.toml` | `achievements/<XBOX TITLE ID>.toml` |
| PS Vita (vitaRT) | `game/<ID>/sce_sys/trophy/<SET>/TROPHY.TRP` | `data/trophy/<SET>/unlocked.txt` |
| PS3 (ps3recomp) | `[PS3_GAME/]TROPDIR/<SET>/TROPHY.TRP` | `trophies/<SET>.json` |

The folders are looked for in the port's folder (where its `.nro` is) and, for Xbox 360 and PS3, one folder below. `names.toml`
is the format of [PortZone](https://github.com/JohnUzoka/portzone-nx/blob/main/docs/portzone-json.md); ports based on
renut_nx_ultimate_base write it since 4 December 2026.

At each start the app writes the lists it made in `sdmc:/switch/TrophyNX/ports/<FORWARDER TITLE ID>.json` (don't edit them:
they are written again). To change one, copy it to `sdmc:/switch/TrophyNX/games/`: your copy is used instead.

Not checked on a console yet: PS3 (no finished Switch port writes these files so far) and PS Vita. The code is
`source/ports.cpp`, its test `host/test/test_ports.cpp`. A port that can't write these files can still use the adapter of
[rexglue-ports.md](rexglue-ports.md) or a hand-made list ([custom-achievements.md](custom-achievements.md#saves-on-the-sd-card-ports-recompilations)).
