# Achievement discovery (PC / Xbox 360 -> Switch ports)

Finds out **what** a game's achievements are (metadata), then looks for **evidence of how** a save records them
(conditions), and writes TrophyNX definitions only as unverified candidates. No AI, no network, no credentials: it reads
what `tools/pc2switch/catalog.js` already cached, files you give it, and folders you name.

```
metadata                         conditions                               TrophyNX
Steam list (cached)  ┐                                                    drafts/discovery/<TITLEID>.json
Xbox 360 XDBF file   ┴─> data/discovery/games/*.json ──+─> candidate ──>  (never installed by this tool)
                           (metadata-only records)      │
your save snapshots (read-only, before / after) ────────┘   report.md: counts, unresolved matches, diagnostics
```

## Commands

```
node tools/discovery/discover.js --steam                       # every cached Steam list -> records (bounded by --max, default 200)
node tools/discovery/discover.js --xdbf "C:\x\454107D9.xdbf=454107D9"        # Xbox 360 achievements from an extracted XDBF/SPA
node tools/discovery/discover.js --scan-dir "D:\saves\profile 1"             # list + recognise the files of a folder, nothing else
node tools/discovery/discover.js --game xbox360-454107d9 --achievement 1 --unlocked-at 1 --endian big \
    --run "snap0;snap1;snap2" --run "other0;other1;other2" --control 2      # compare snapshots (';' on Windows, ':' elsewhere)
node tools/batch.js --discover --scan-dir "D:\saves"                         # the same, inside the batch (see below)
```

Options: `--max N`, `--refresh` (read unchanged sources again), `--dry-run` (prints what would be written), `--json` (one JSON log line per event).
Roots: `DISCOVERY_ROOT` (default: the repository). Exit code 1 on an error that stops the run, 2 on bad options; a bad source file is
counted (`failed`) and the run goes on.

### In `tools/batch.js`

The discovery step is **off unless asked for**, runs before `draft.js`, and is required when requested. `--discover` (cached Steam lists),
`--xdbf FILE=TITLEID`, `--scan-dir DIR`, `--run A;B;C` with `--game --achievement --unlocked-at --endian --control`, `--discover-max N`,
`--refresh-discovery`. `--install` keeps its meaning (`bulk.js --install`): discovery never writes to `romfs/`. The GitHub workflow is unchanged.

## Sources

| adapter | reads | gives | does **not** give |
|---|---|---|---|
| Steam | `data/pc2switch/steam/<appid>.json` (catalog.js), or a raw Steam schema | id, title, description, hidden, Switch match from the catalogue | any unlock condition |
| Xbox 360 XDBF | an `.xdbf` / SPA file, **or the folder an extractor writes** (XeXtractor: `Bins/58414348.XACH`, `Strings/en-US.xstr`...; pass the folder as `FOLDER=TITLEID`), format of Free60 / Xenia (BSD), independent code | id, localized titles and descriptions, gamerscore, flags, image ids | conditions; the secret flag is not interpreted (`hidden: null`) |

Not supported: STFS profile/save containers, GPD profile files, icons. Nothing here bypasses DRM or touches signatures.

### `--xex FILE`: what it can and cannot do

Pipeline, step by step (each failure names its step):

| step | `--xex` | notes |
|---|---|---|
| identify the container | yes | `XEX2` header; `XEX1` and non-XEX files are refused |
| read the resource table | yes | title id (execution info) and the title-data resource: name, address, size. Checked on a real Most Wanted `default.xex`: `454107D9`, 237,124 bytes at `0x82C90000` |
| extract the resource | **only unencrypted images** with no or basic compression | retail files are AES-encrypted (key unwrapped with a console key) and LZX-compressed: the step is reported as unavailable, with the resource's size and address |
| parse the XDBF | yes | the same parser as `--xdbf` |
| normalize, match the Switch id | yes | `data/discovery/ports.json` / the catalogue |

Xenia and Xenia Manager (both BSD-3-Clause) extract the SPA by decrypting the image with built-in retail/devkit keys, then LZX. This tool does not copy that:
for an encrypted file it stops and tells you to extract the title data yourself with a tool you trust (Xenia Manager shows achievements; XeXtractor writes the
folder read by `--xdbf FOLDER=TITLEID`). The format description comes from Xenia's `xex2_info.h` (BSD-3-Clause); no code was copied.

**Public metadata as a fallback:** none was found that is both keyless and verified (Steam-style public lists do not exist for the Xbox 360; community sites have no
documented free API, and scraping them is not done here). If you have a trusted list, add the achievements as a record by hand under `data/discovery/games/` with
`source.adapter` naming where it came from; such records stay `metadata-only` like all others. Conditions are never taken from any source: only from save evidence.

**Switch match.** Steam: the catalogue's title match. Several Switch games for one app, or a short generic title, stay *unresolved*
(listed in the report, never assigned). Ports have no Switch title id of their own (a forwarder's `05...` id is yours): put it in
`data/discovery/ports.json` (`"switch": "05..."`, with the port's repo as provenance). Without it, conditions wait in the report.

## Save analysis (read-only)

Snapshots are files or folders you name; they are read once, hashed (SHA-256), never written, and nothing outside the paths you give is
scanned. Recognised: `ea-mc02` (Xbox 360 EA profile, checked by its size field), JSON/BYML/GVAS/NRBF/... through the app's parsers, anything else
as `binary` (u32 words and single bytes) or `encrypted-or-compressed` (diagnostic only). Unknown, damaged or truncated files produce a
diagnostic, never fields.

Give **ordered snapshots of the same save** (oldest first), the achievement, and `--unlocked-at N` = the first snapshot in which it was unlocked in game.
Add a few snapshots after it, and `--control N` for snapshot indexes that should equal the previous one (a field that moves there is noise).

| strength | meaning |
|---|---|
| none | noise, wrong moment, or not a progression value (goes back down, odd type) |
| weak | changes at the unlock, but only two snapshots, several changes, or it falls back |
| moderate | changes at the unlock, >= 3 snapshots, changes once and keeps its value |
| strong | the same field links in >= 2 independent runs |

Fields that changed together stay **ambiguous** (no candidate) until another run separates them. A field changing is never proof by itself.

## Metadata-only, candidate, validated

| status | what | written as |
|---|---|---|
| metadata-only | known achievement, no condition | only in `data/discovery/games/` |
| candidate | a save rule with evidence (`weak` or better), a Switch id, **not tested** | `drafts/discovery/<TITLEID>.json`, `"_draft": "unverified"` |
| validated | the exact rule (SHA-256 of file + rule + endianness) is attested in `data/discovery/validations/<key>.json` (`{"achievements": {"<id>": {"rule_hash", "method": "console", "by"}}}`) | same file, status `validated`; a changed rule drops back to candidate |

Only rules the runtime evaluates today are generated: the existing `flag` rule on a path or an offset (`binary_le` + `"endian": "big"`). A memory trigger
cannot be derived from a save field; memory lists stay `tools/cheats2memory` / hand-made. A counter rule uses the value seen at the unlock as its
target (never lower than the real threshold, so it can only unlock late). A hand-made definition in `romfs/games/` is never modified: its ids are skipped;
a draft file this tool did not write is left alone.

## Privacy and safety

No network. Source files are opened read-only; records keep hashes, file base names and rule fields, not your paths. Outputs are deterministic
(sorted keys, no clock) and written atomically only when changed; a corrupted cache file is ignored with a warning. Bounded: 200 files / 16 MB per file per snapshot,
`--max` Steam lists per run, resumable through `data/discovery/state.json`.

## What has been checked

- Hollow Knight (Steam 367520, real schema): 63 achievements -> records, matched to Switch `0100633007D48000` (catalogue `exact`). All `metadata-only`: its Switch list already exists by hand.
- Need for Speed: Most Wanted (Xbox 360 2005, title `454107D9`, port `StevensND/nfsmw-nx`): the achievement table extracted from the user's own copy (XeXtractor folder) gives **15 achievements, 1000 gamerscore, 8 languages**: defeating each of the 15 Blacklist rivals (record `data/discovery/games/xbox360-454107d9.json`, all metadata-only). A real Switch save is recognised as `ea-mc02` (size field = file size); its `actual` and `anterior` copies are identical, and one early save cannot show where progress lives: it needs snapshots around a rival's defeat.
- Candidate -> definition -> the real C++ rule engine (parse, `endian: big`, SD folder): synthetic before/after saves give "not met" then "met". Synthetic data only; **no console test, no real game condition has been found**.

Tests: `node tools/discovery/test/test_discovery.js` (synthetic fixtures, plus the real Hollow Knight schema; `NFSMW_SAMPLE=<path to a real MC02 save>` adds a check on a real file).
