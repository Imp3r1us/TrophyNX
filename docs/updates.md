# Updates and achievement lists

How the app updates itself and how new achievement lists arrive without an update.
Back to the [README](../README.md).

## Updating from the app

**Settings > Check for updates** (classic look: **ZL**): the app asks GitHub for the **latest release** (one per version, `vX.Y.Z`,
created by CI when `include/version.h` changes; its notes come from `CHANGELOG.md`), compares every file with what is installed (SHA-256) and offers
to download the changed ones: the app itself and/or the live module (restarted right away). Downloads go to
`<file>.new` and are checked against the release's `version.json`; nothing is replaced unless every file arrived
intact. Then A restarts the app.
The update screen shows the new version's summary and its "What's new" list (the `CHANGELOG.md` section).

**Achievement lists update on their own.** New games and fixed lists don't wait for a new version: every build of
`main` publishes all lists (`lists.json` + `lists_bundle.json` on the `builds` branch). The app fetches them once a day
when the console is online, and with every update check: 2 requests at most, the lists bundle only when something
changed. Each list is checked (SHA-256, it must load) and saved to `sdmc:/switch/TrophyNX/lists/`; the live module
reads that folder too, so it never needs an update for a new list. Lists are used only while they are newer than the
ones built into the app (after an app update, older downloads are removed), a list that needs a newer app
(`"min_app"`) is skipped, and your own lists in `games/` always come last, so they win.

No setup is needed. Optional `sdmc:/switch/TrophyNX/update.json`:
`{ "channel": "builds" }` to get every build of `main` (test builds, from the `builds` branch) instead of
releases; `"repo"` for a fork; `"token"` (fine-grained, Contents: read-only) for a private copy. Without a token
GitHub allows 60 checks per hour.

Releases: https://github.com/Imp3r1us/TrophyNX/releases — `TrophyNX-sd.zip` (SD card layout), `TrophyNX.nro`,
and the files used by the updater (`sys-trophynx.nsp`, `version.json`...). To publish a version, bump
`APP_VERSION` in `include/version.h` and the `Makefile`, and add its section to `CHANGELOG.md`
(summary line + bullets for players; CI refuses to release a version without one).

Network calls use libcurl from devkitPro (`switch-curl`, TLS through the system). On PC (`platform_host.cpp`)
`ACH_UPDATE_DIR=<dir>` replaces GitHub (`<dir>/release/latest.json` + assets, or a copy of the builds branch), e.g. `ACH_SCRIPT="B,ZL,A"`.
