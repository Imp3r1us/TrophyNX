# Draft lists

Machine-made achievement lists that **nobody has checked on a console yet**. None of them is built into the app: a
draft becomes a real list once someone tests it and copies it to `romfs/games/`
([docs/custom-achievements.md](../docs/custom-achievements.md#2-use-a-ready-made-draft-from-github) explains how to
try one on your Switch).

| Folder | What is in it | Written by |
|---|---|---|
| [`samples/`](samples/README.md) | drafts from console scans players uploaded, with a verdict per game | `tools/pc2switch/draft.js` (weekly bot) |
| [`all/`](all/coverage.md) | one draft per Switch game that has a Steam version, and the coverage table | `tools/pc2switch/bulk.js` (weekly bot) |
| [`memory/`](memory/README.md) | live money / level lists for about 300 games, from cheat codes | `tools/cheats2memory/import.js` (weekly bot) |
| [`community/`](community/README.md) | lists players shared through an issue | the share-list bot |
| [`discovery/`](discovery/report.md) | candidates for PC / Xbox 360 ports | `tools/discovery/discover.js` |

Everything here except this file is generated: a bot or tool rewrites it on its next run, so fix the tool (or the
list, once it is in `romfs/games/`) rather than the draft. Details: [docs/data-pipelines.md](../docs/data-pipelines.md).
