# PC → Switch

Reuses PC (Steam) achievement lists for Switch games whose saves can be read. Everything is deterministic:
name matching and save comparisons, no AI and no paid service.

```
Switch app (ZR on Overview) ──> scan_bundle.json ──> samples/ in the repo ──┐
titledb (all Switch games) ──┐                                              ├─> draft.js ──> drafts/<TITLEID>.json + .md
Steam (app list, achievements) ┴─> catalog.js ──> data/pc2switch/ ─────────┘        (pull request, you review)
                                                     └──> Save Lab, tab 6 (same matcher, on the phone)
```

## One-time setup

1. *(Optional)* A Steam Web API key (<https://steamcommunity.com/dev/apikey>) as the repository secret `STEAM_API_KEY`.
   **Not needed**: without it, achievement lists come from Steam's public `IPlayerService/GetGameAchievements`
   endpoint (same idea as the Achievements app / Achievement Watcher) and the Steam app list from the public
   `ISteamApps/GetAppList`, or the matches already in `catalog.json`. The key only speeds up the popularity step of `harvest.js`.
2. *(skip)*
3. Settings → Actions → General → tick **Allow GitHub Actions to create and approve pull requests**.
4. Actions → **PC to Switch** → Run workflow. The first run fetches the Steam app list and up to 3,000
   achievement lists (raise `max_schemas` or let the weekly runs fill the rest; everything is cached).

## Using it

1. On the Switch, open the app, stay on **Overview**, press **ZR**. It mounts every save read-only and writes
   `switch/TrophyNX/scan_bundle.json` (verdicts + copies of readable saves, up to 4 MB each and 17 MB in all) and
   `scan_report.txt`.
2. Either
   - upload `scan_bundle.json` to the repo's `samples/` folder (GitHub → Add file → Upload). The workflow runs
     and opens a pull request with `drafts/README.md` (compatibility of every game) and a draft per readable
     game; or
   - open Save Lab, tab **6 PC → Switch**, import the bundle, *Charger comme capture*, pick the Steam list,
     *Générer les brouillons*, then *Ajouter les sûrs* and export from tab 5.
3. Review the draft: keep `sure` rules, check `maybe` ones against their candidates, drop the rest.
   Remove the `_draft`/`_api` keys if you like (the app ignores them) and move the file to `romfs/games/`
   or the SD card's `games/` folder.

**Shared saves:** after a scan the app lists the player's games; the ones they tick are sent (X) to the collector
(`tools/share-worker/`) as full backups. `inbox.js` downloads them into `samples/scan_bundle-shared-<id>.json` on every run
(git-ignored, never committed), keeping the data of readable formats only. Several shares of the same game add up (at most 6),
so the least advanced save becomes the "new game" hint.

Raw saves work too: put a game's files in `samples/<TITLEID>/` (e.g. from a JKSV backup). With two saves of
different progress, the less advanced one is used as a "new game" hint.

## Every game at once (`bulk.js`)

`node tools/pc2switch/bulk.js [--engines] [--install] [--min-sure 1] [--with-maybe] [--allow-pc-only]` goes through the whole
catalogue (every Switch game also on Steam with achievements) and drafts a definition for each game whose save is known:

- **Switch saves**: same inputs as `draft.js` (`samples/scan_bundle*.json`, `samples/<TITLEID>/`).
- **PC saves**: copy the game's save folder from a PC into `samples/pc/<Steam app id>/` (or `samples/pc/<TITLEID>/`).
  When a game has both, their structures are compared: `compatible` (≥ 60 % of the fields in common), `partial`, `different`.
  With a PC save only, the rules are written on the PC layout (`pc-only`); on the console they simply stay locked if the layout
  differs, and a ZR scan confirms it.
- `--engines` asks PCGamingWiki for each game's engine (cached in `.pc2switch-cache/pcgw_engines.json`) and lists the games
  most worth a save: engines that usually keep the same save files on PC and Switch (Unity, GameMaker, MonoGame/FNA, Godot…).
- `--install` copies into `romfs/games/` the drafts confirmed on a Switch save with at least `--min-sure` sure rules
  (sure rules only unless `--with-maybe`; PC-only drafts only with `--allow-pc-only`). Hand-made definitions are never replaced.

Outputs: `drafts/all/<TITLEID>.json` + `.md`, `drafts/all/coverage.md` (summary) and `drafts/all/coverage.csv` (one line per game).
The workflow runs it on every pass; tick **install** when starting it by hand to put the confirmed sets in the pull request.

## PC saves of the most played games (`harvest.js`)

`node tools/pc2switch/harvest.js [--top 100] [--per-game 4] [--refresh] [--dry-run]` (needs `GITHUB_TOKEN`):

1. ranks the catalogue by number of Steam reviews (cached 60 days) and takes the `--top` most played games not tried in the
   last 30 days, so each weekly run goes further down the list;
2. reads where each one keeps its saves in the Ludusavi manifest (save locations of ~10,000 Steam games, built from PCGamingWiki,
   which itself blocks GitHub's servers);
3. searches public GitHub repositories for those folders (`path:"StardewValley/Saves"`) with the official code search API
   (10 searches a minute);
4. downloads the data files of the best folders (never executables, archives or files over 2 MB), parses them like the
   console and scores them against the Steam achievements;
5. writes the winner to `samples/pc/<Steam app id>/`, with its origin in `samples/pc/SOURCES.md` and `sources.json`.
   That folder is git-ignored: these are other people's saves, only the drafts made from them reach the pull request.

`bulk.js` then drafts those games. Games with a Switch save or a hand-made set are skipped; games with nothing usable are
retried after 30 days. The workflow runs it every Monday and on manual runs (**harvest** box). If GitHub refuses the code
search with the workflow token, add a `SEARCH_TOKEN` secret (fine-grained token, public repositories, read-only).

Expect saves for part of the list only: XML (Stardew Valley, Celeste), encrypted or binary saves are not readable by the
app yet, and many games have no save on GitHub at all.

## Everything at once (`tools/batch.js`)

One command runs the whole pipeline, each existing tool with its own options and caches (it adds no logic of its own):

```
node tools/batch.js                                   # the useful default, no per-game questions
node tools/batch.js --max-schemas 5000
node tools/batch.js --harvest --harvest-top 100       # also look for PC saves on GitHub (needs GITHUB_TOKEN)
node tools/batch.js --install                         # bulk.js --install (see below)
node tools/batch.js --dry-run                         # print the commands only
```

| step | runs | |
|---|---|---|
| tests | `test_pc2switch`, `test_import`, Save Lab `test_engine` / `test_formats`, `test_batch` | required |
| catalog | `catalog.js --max-schemas N` | required |
| memory | clone of switch-cheats-db into a temporary folder (removed afterwards), then `cheats2memory/import.js` | required |
| harvest | `harvest.js --top N --max-minutes M` | only with `--harvest`; **optional**: a failure is reported and the rest goes on |
| inbox | `inbox.js` (scans shared from the app, `tools/share-worker/README.md`) | only with `SHARE_URL` + `SHARE_TOKEN`; **optional**; `--skip-inbox` |
| draft | `draft.js` | required |
| bulk | `bulk.js --engines [--install]` | required |
| savelab | `python3 tools/savelab/build.py` | required |

A required step that fails stops the batch with exit code 1 and says which one. Options: `--max-schemas`, `--harvest`,
`--harvest-top` (default 100), `--harvest-minutes` (default 50), `--install`, `--min-sure`, `--with-maybe`, `--allow-pc-only`
(these three go to `bulk.js`), `--no-engines` (no PCGamingWiki requests), `--cache DIR`, `--cheats-db DIR` (use an existing
clone), `--skip-tests`, `--skip-memory`, `--dry-run`. Environment: `STEAM_API_KEY` (optional; given to `catalog.js` and
`harvest.js`), `GITHUB_TOKEN` or `SEARCH_TOKEN` (given to `harvest.js` only), `PYTHON` (default `python3`, `python` on Windows).

- `--install` is `bulk.js --install` and nothing else (`--engines` only asks PCGamingWiki for engines): it copies drafts
  confirmed on a Switch save with enough sure rules into `romfs/games/`, and never replaces a hand-made definition.
  Memory drafts (`drafts/memory/`) are never installed by anything here.
- Nothing is committed and no cache is deleted. The only thing removed is `drafts/memory/`, which step *memory* regenerates,
  and only after the cheat codes were downloaded.
- Generated: `data/pc2switch/` (catalogue, Steam lists), `drafts/memory/`, `drafts/` and `drafts/all/` (+ `coverage.md`),
  `samples/pc/` (harvested saves), `romfs/games/` (only with `--install`), `tools/savelab/index.html`.
- **GitHub:** Actions → **PC to Switch** → Run workflow (inputs `max_schemas`, `harvest`, `harvest_top`, `install`). It also runs
  every Monday and when `samples/` changes on `main`. The workflow runs `node tools/batch.js`, then opens or updates the single
  pull request `pc2switch/update`.
- **Limits:** a catalogue match is not proof that a game has working achievements: drafts are `sure` / `maybe` and must be
  reviewed. Games without a save in `samples/` get no draft; encrypted or XML saves are not read; harvested PC saves may not
  match the Switch layout; memory drafts come from cheat codes and are **unverified** until tested on a console.
  `harvest.js` and `catalog.js` need the network (and are rate limited), so a run may only fetch part of the list: the next run
  continues from the cache.

## Verdicts

| verdict | meaning |
|---|---|
| `supported` | a save-based set already exists |
| `draftable` | JSON or BYML save: drafts are generated |
| `text` | XML/INI/other text: a reader is needed before drafting |
| `binary` | fixed-layout binary: use Save Lab captures and diffs |
| `encrypted` | compressed or encrypted: not readable as is |
| `no-save` | nothing to read for this user |

## How matching works (`match.js`)

- **Titles**: normalised names (case, accents, ™, edition words such as *Deluxe* / *Definitive Edition*).
  `how` = `exact`, `normalized`, `main-title` or `exact-short` (one short word: check the publisher).
  Different subtitles never match (*Vice City* ≠ *San Andreas*).
- **Achievements → save fields**: words from the Steam API name, description and title are compared with the
  field names (`killedDungDefender` ↔ *Defeat the Dung Defender*), with synonyms (defeat/kill/slay…),
  rarer words weighing more, dialogue/UI flags weighing less. Numbers in descriptions become targets;
  "half"/"all" use the value in the reference save; a family of flags (`mapCrossroads`, `mapGreenpath`…)
  becomes a `count` rule. Time limits, "without…", difficulty modes and online play are skipped.
- **Games that record their own achievements**: the rule reads the game's own entry. Some keep a counter there, not
  "unlocked" (PC Building Simulator: 1879 for *$1,000,000 in the bank*). When one value is above 1, the target comes from the
  description's number; without a clear number the achievement gets no rule, or a `maybe` one.
- **Points**: from the share of Steam players who unlocked the achievement (kept by `catalog.js` as `percent`, and
  copied to the draft as `_steam_percent`): 20 % and more → 10 (bronze), 5 to 20 % → 25 (silver), under 5 % → 50 (gold).
  Lists without percentages (fetched before they were kept, or picked by hand in Save Lab) fall back to 25 for hidden
  achievements and targets of 50 or more, else 10. Cached lists without percentages are fetched again on the next run.
- **Confidence**: `sure` needs a strong, unambiguous match that the reference save actually meets.
  Measured on Hollow Knight (63 achievements, a hard case: its saves use internal code names):
  5 sure, all correct; the right field is among the 3 listed candidates for 25 more.

## Tests

`node tools/pc2switch/test/test_pc2switch.js` (matcher quality, title matching, catalogue and drafts end to end,
offline). The console side is covered by `host/test/test_json.cpp` and the PC build:
`ACH_HOST_ROOT=<dir with saves/<TITLEID>/…> ACH_SCRIPT="B,ZR,PLUS" ./host/achievements_host`.
