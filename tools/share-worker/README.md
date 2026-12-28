# Scan collector (shared saves)

After a compatibility scan (**ZR** on the Overview), the app lists the player's games with a save. Only the games they
tick, and only on **+**, are sent: every save file of each game (a backup, like JKSV), gzipped and without the user id,
in uploads of at most 24 MB of saves (`SHARE_BATCH_BYTES` in `include/share.h`). This Worker stores them in an R2
bucket: the save database. The weekly **PC to Switch** workflow downloads them (`tools/pc2switch/inbox.js`) and puts the
readable saves into `samples/` to draft achievement lists; binary and encrypted saves stay in the bucket for Save Lab work.

```
app (ZR, then A) ──POST /upload──> Worker ──> R2 bucket trophynx-share (inbox/<date>/<id>.json.gz)
                                                  │
PC to Switch workflow ── inbox.js (/list, /object, token) ──> samples/scan_bundle-shared-<id>.json ──> draft.js, bulk.js
```

Shared saves are private: they are never committed, never stored in the Actions cache (fork pull requests can read it)
and never published. Only the drafts made from them reach the pull request, and the drafts name no scan.

The answers to **Does this work?** (a game's page) use the same `/upload`: a few KB of JSON, format `trophynx-report`. The daily
**Player reports** workflow reads them (`tools/pc2switch/reports.js`); `inbox.js` leaves them out. The same goes for **Share my names** (format `trophynx-names`, read by
`tools/pc2switch/names.js`).

**Send logs** (a game's page) uses it too: format `trophynx-logs`, the logs about one game. Nothing reads them by itself. To read some:

```sh
node tools/pc2switch/logs.js key ~/logs-key          # once: private.pem stays there; prints the public key
gh workflow run player-logs.yml -f public_key=<it> -f log_id=<the number the app showed>     # or -f title_id=...
git fetch origin player-logs && git show FETCH_HEAD:logs.sealed.json > logs.sealed.json
node tools/pc2switch/logs.js open logs.sealed.json ~/logs-key/private.pem logs/
git push origin --delete player-logs                 # when done
```

The repository is public, so the workflow only lets them out encrypted for that key. With `SHARE_URL` and `SHARE_TOKEN` on your PC,
`logs.js seal` does the workflow's part. Players' logs are never committed or quoted in an issue as they are.

## Setting it up (once)

Free Cloudflare plan: Workers (100,000 requests a day) and R2 (10 GB) are enough, and the Worker's caps keep it there
(see "What it can cost" below).

```sh
cd tools/share-worker
npx wrangler login
npx wrangler r2 bucket create trophynx-share
npx wrangler secret put INBOX_TOKEN        # a long random string, e.g. openssl rand -hex 32
npx wrangler deploy                        # prints https://trophynx-share.<account>.workers.dev
```

Then:

1. In the app: `SHARE_URL_DEFAULT` in `include/share.h` = `https://trophynx-share.<account>.workers.dev/upload`. Until it
   is set, the app never asks (players can test one with `"share_url"` in `sdmc:/switch/TrophyNX/update.json`).
2. In GitHub, Settings → Secrets and variables → Actions: variable `SHARE_URL` =
   `https://trophynx-share.<account>.workers.dev` (no `/upload`), secret `SHARE_TOKEN` = the same string as `INBOX_TOKEN`.
3. Check it: `curl https://trophynx-share.<account>.workers.dev/` answers `TrophyNX scan collector`.

The `[[unsafe.bindings]]` block of `wrangler.toml` limits uploads to 10 a minute from one address (the app waits 20 s and
retries when it hits it). Remove it if your account refuses it; the Worker works without it.

## What it can cost (nothing, with the defaults)

- **Worker requests:** on the free Workers plan, requests past 100,000 a day are refused, never billed. Keep the Worker
  on the free plan.
- **R2** is the only part that can bill, and it has no spending cap of its own. The Worker keeps it inside the free tier
  (10 GB stored, 1 million writes a month) with four limits in `wrangler.toml` `[vars]`:

  | | default | |
  |---|---|---|
  | `MAX_TOTAL_BYTES` | 8 GB | uploads are refused once the bucket holds this much |
  | `MAX_DAY_BYTES` | 1 GB | ...or once this much was accepted today (UTC) |
  | `MAX_DAY_UPLOADS` | 5000 | ...or this many uploads (R2 also bills writes past 1 million a month) |
  | `KEEP_DAYS` | 90 | the daily cron (04:17 UTC) deletes older scans |

  A refused upload writes nothing (the check uses the request's size, before the body is read), and the app shows
  "the collector is full". Someone flooding it can therefore fill the day's quota and hold off sharing until the next
  day, but can't make you pay. Each accepted upload costs 2 writes (the scan and `meta/usage.json`), so 1 GB a day of
  scans stays far below the free million.
- The running total is in `meta/usage.json`. Each upload reserves its size there before it is stored, with a conditional
  write, so uploads at the same moment can't pass a cap together. If the file is lost, it is rebuilt from the bucket; if it
  can't be updated, the upload is refused (429, the app retries). The daily cron recounts it from the bucket. The weekly workflow prints a warning from 80 % of `MAX_TOTAL_BYTES` (`inbox.js`, `usage` in `/list`).
- Change a limit: edit `wrangler.toml`, then `npx wrangler deploy`.

## Endpoints

| | | |
|---|---|---|
| `POST /upload` | the app | gzip body, header `X-TrophyNX-Version`, at most 32 MB → `{"ok":true,"id":"<16 hex>"}`; 507 when a cap is reached |
| `GET /list?cursor=` | `Authorization: Bearer <INBOX_TOKEN>` | `{"objects":[{"key","size","uploaded","app_version"}],"cursor","usage"}` |
| `GET /object?key=` | same | the gzipped scan |
| `DELETE /object?key=` | same | removes it (the next workflow run removes it from `samples/` too) |

No IP address or account is stored with a scan (the rate limit uses the address only for the check itself).

## Deleting a player's scan

The app writes the id of each upload, with the games in it, to `switch/TrophyNX/shared_scans.txt`. When someone asks for
deletion (an issue with those ids), for each id:

```sh
curl -H "Authorization: Bearer $INBOX_TOKEN" https://trophynx-share.<account>.workers.dev/list    # find the key with that id
curl -X DELETE -H "Authorization: Bearer $INBOX_TOKEN" "https://trophynx-share.<account>.workers.dev/object?key=inbox/2026-12-15/<id>.json.gz"
```

## Using the shared scans locally

```sh
SHARE_URL=https://trophynx-share.<account>.workers.dev SHARE_TOKEN=... node tools/pc2switch/inbox.js
node tools/batch.js        # runs inbox.js itself when SHARE_URL and SHARE_TOKEN are set (--skip-inbox to leave it out)
```

Tests: `node tools/pc2switch/test/test_inbox.js` (the Worker on an in-memory R2, `inbox.js`, merging in `draft.js`) and
`host/test/test_share.cpp` (the app's upload).
