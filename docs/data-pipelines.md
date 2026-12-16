# Data pipelines: `data/`, `drafts/` and the bots

Most of `data/` and `drafts/` is **generated**: a tool or a bot writes it, and the next run overwrites it. Editing those
files by hand is pointless (a bot rewrites them) unless the table says otherwise. Nothing in either folder is built into
the app. A list only ships once a person copies it to `romfs/games/` (see
[custom-achievements.md](custom-achievements.md)).

```mermaid
flowchart LR
    scan["console scan<br/>(app: ZR on Overview)"] --> samples["samples/<br/>(uploaded bundles)"]
    titledb["titledb + Steam"] --> catalog["pc2switch/catalog.js"]
    catalog --> dpc["data/pc2switch/<br/>catalog.json, steam/"]
    samples --> draft["pc2switch/draft.js"]
    dpc --> draft
    draft --> dtop["drafts/samples/<br/>&lt;TID&gt;.json + .md, README.md"]
    dpc --> bulk["pc2switch/bulk.js"]
    bulk --> dall["drafts/all/<br/>coverage.md / .csv"]
    cheats["switch-cheats-db"] --> c2m["cheats2memory/import.js"]
    c2m --> dmem["drafts/memory/"]
    issue["issue: shared list"] --> imp["community/import_issue.js<br/>(share-list.yml)"]
    imp --> dcom["drafts/community/"]
    xdbf["Steam cache, Xbox 360 XDBF,<br/>save snapshots"] --> disc["discovery/discover.js"]
    disc --> ddisc["data/discovery/<br/>drafts/discovery/"]
    dtop & dall & dmem & dcom & ddisc --> review["a person checks it<br/>(Save Lab, a console)"]
    review --> romfs["romfs/games/<br/>(ships in the app)"]
```

## Who writes what

| Path | Written by | Run by | Read by | By hand? |
|---|---|---|---|---|
| `data/pc2switch/catalog.json` (~1.7 MB), `catalog.md` | `tools/pc2switch/catalog.js` | `pc2switch.yml` (weekly, Mondays), or `node tools/batch.js` | `draft.js`, `bulk.js`, `cheats2memory`, `discovery`, the Save Lab (PC → Switch tab, via `pages.yml`) | no |
| `data/pc2switch/steam/<appid>.json` | `catalog.js` (Steam achievement lists of matched games) | same | `draft.js`, `discovery` | no |
| `drafts/samples/<TITLEID>.json` + `.md`, `README.md` | `tools/pc2switch/draft.js`, from the scan bundles in `samples/` | same | people reviewing a game | no |
| `drafts/all/<TITLEID>.json` + `.md`, `coverage.md`, `coverage.csv` (~0.9 MB) | `tools/pc2switch/bulk.js` | same | people choosing what to work on next | no |
| `drafts/memory/<TITLEID>.json`, `README.md` | `tools/cheats2memory/import.js` | same (step 3 of `batch.js`) | players trying `memory` lists, [live-module.md](live-module.md) | no |
| `drafts/community/<TITLEID>.json` | `tools/community/import_issue.js` | `share-list.yml`, when an issue uses the *Share a list* template | the next person to make that game's list | the bot's PR can be edited before merging |
| `drafts/community/README.md` | `import_issue.js --index` | `share-list.yml` after a merge | everyone | no |
| `data/discovery/` (`games/*.json`, `ports.json`, `state.json`), `drafts/discovery/` | `tools/discovery/discover.js` | by hand, or `batch.js --discover` | the same tool, people | `ports.json`: yes (Switch ids of ports, with provenance) |

The **pc2switch** bot (`pc2switch.yml`) runs `tools/batch.js`, then commits `data/pc2switch`, `drafts`, `romfs/games`
(only with *install*), `samples/pc` and `tools/savelab/index.html` to the branch `pc2switch/update` and opens (or
updates) the pull request **"PC to Switch: catalogue and drafts"**. Nothing reaches `main` until someone merges that
pull request. Its caches (titledb, the Steam app list, achievement lists) live in the Actions cache
(`.pc2switch-cache/`), not in git.

`pages.yml` rebuilds the Save Lab site when `data/pc2switch/**` or `romfs/games/**` change on `main`, and after every
pc2switch run. It also publishes the cached Steam lists as `steam/<appid>.json` for the site.

## Inputs that are not in git

- `samples/`: scan bundles that players upload (`scan_bundle.json` from the app, **ZR** on Overview). A push to
  `samples/**` on `main` starts the pc2switch bot. `samples/scan_bundle.json` is in `.gitignore`: a bundle holds a
  user id and copies of saves, so it only goes in on purpose.
- `.pc2switch-cache/`: the bot's cache (see above).
- Save archives for `tools/triage/` (`fetch_archive.py` downloads them to a folder you name; keep it out of git).

## Large files

`data/pc2switch/catalog.json` (~1.7 MB), `drafts/all/coverage.csv` (~0.9 MB) and `tools/savelab/index.html` (~2 MB,
the built Save Lab, which must be committed) are the biggest files in the repository. Every merged change adds a new
copy of them to the history. The bot force-pushes one branch (`pc2switch/update`) and keeps one pull request open, so
only the runs that get merged reach `main`: merge it when the drafts are worth it, not every week.

## Running a pipeline locally

```sh
node tools/batch.js --help                     # the whole bot run, step by step (nothing is committed)
node tools/batch.js --max-schemas 200 --skip-memory
node tools/cheats2memory/import.js /tmp/cheatsdb --only <TITLEID> --out /tmp/x
node tools/discovery/discover.js --steam --dry-run
```

The tools' own READMEs have the details: [pc2switch](../tools/pc2switch/README.md),
[cheats2memory](../tools/cheats2memory/README.md), [discovery](../tools/discovery/README.md),
[triage](../tools/triage/README.md). `npm test` runs every tool's tests (CI job *tools*).
