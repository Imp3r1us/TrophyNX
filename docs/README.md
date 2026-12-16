# TrophyNX documentation

Start with the [README](../README.md) (what TrophyNX does, install, controls). Then pick what you need:

## Players

| Page | What it covers |
|---|---|
| [live-module.md](live-module.md) | The live module (sys-trophynx): popups while playing, scan on close, live save, memory achievements, the Tesla overlay, `popup.json` |
| [updates.md](updates.md) | Updating from the app (ZL), and new lists arriving without an update |
| [encrypted-saves.md](encrypted-saves.md) | Games whose save is locked with a password the game carries (Kakarot, Sifu…): how TrophyNX finds it, and their status |
| [dumping-guide.md](dumping-guide.md) | Getting a file from the game itself off your Switch, step by step (for games that need one) |

## Making lists

| Page | What it covers |
|---|---|
| [custom-achievements.md](custom-achievements.md) | Making an achievement list: the Save Lab, readers, rules, testing, sharing, marking a list *Tested* |
| [reference.md](reference.md) | Definition reference: every field, reader, path syntax and rule type |
| [rexglue-ports.md](rexglue-ports.md) | For authors of Xbox 360 ports built with ReXGlue: a small adapter so the port's own achievements show as TrophyNX popups |
| [data-pipelines.md](data-pipelines.md) | `data/` and `drafts/`: which tool or bot writes each file, what reads it, what is never edited by hand |

## Contributors

| Page | What it covers |
|---|---|
| [CONTRIBUTING.md](CONTRIBUTING.md) | Setup, building, the tests to run, rules the code depends on, releases |
| [ARCHITECTURE.md](ARCHITECTURE.md) | How the app, the live module and the overlay fit together (diagrams), where to start reading |
| [translating.md](translating.md) | Adding or fixing a language |
| [../VENDORED.md](../VENDORED.md) | Third-party code in the repository |
| [../CLAUDE.md](../CLAUDE.md) | Short notes for coding agents (and a quick reference for people) |

Tool folders have their own README: [Save Lab fixtures](../tools/savelab/test/fixtures/README.md),
[pc2switch](../tools/pc2switch/README.md), [triage](../tools/triage/README.md),
[discovery](../tools/discovery/README.md), [cheats2memory](../tools/cheats2memory/README.md),
[host tools](../host/tools/README.md). Draft lists: [drafts/](../drafts/README.md),
[drafts/memory/](../drafts/memory/README.md), [drafts/community/](../drafts/community/README.md).
