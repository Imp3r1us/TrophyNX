# Scan collector (shared saves)

After a compatibility scan (**ZR** on the Overview), the app asks the player whether to share it. Only on **A** does it
send `scan_bundle.json`, gzipped and without the user id, to this Worker, which stores it in an R2 bucket. The weekly
**PC to Switch** workflow downloads the shared scans (`tools/pc2switch/inbox.js`) into `samples/` and drafts
achievement lists from them, like a scan uploaded by hand.

```
app (ZR, then A) ──POST /upload──> Worker ──> R2 bucket trophynx-share (inbox/<date>/<id>.json.gz)
                                                  │
PC to Switch workflow ── inbox.js (/list, /object, token) ──> samples/scan_bundle-shared-<id>.json ──> draft.js, bulk.js
```

Shared saves are private: they are never committed, never stored in the Actions cache (fork pull requests can read it)
and never published. Only the drafts made from them reach the pull request, and the drafts name no scan.

## Setting it up (once)

Free Cloudflare plan: Workers (100,000 requests a day) and R2 (10 GB) are enough.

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

The `[[unsafe.bindings]]` block of `wrangler.toml` limits uploads to 5 a minute from one address. Remove it if your
account refuses it; the Worker works without it.

## Endpoints

| | | |
|---|---|---|
| `POST /upload` | the app | gzip body, header `X-TrophyNX-Version`, at most 32 MB → `{"ok":true,"id":"<16 hex>"}` |
| `GET /list?cursor=` | `Authorization: Bearer <INBOX_TOKEN>` | `{"objects":[{"key","size","uploaded","app_version"}],"cursor"}` |
| `GET /object?key=` | same | the gzipped scan |
| `DELETE /object?key=` | same | removes it (the next workflow run removes it from `samples/` too) |

No IP address or account is stored with a scan (the rate limit uses the address only for the check itself).

## Deleting a player's scan

The app shows the scan's id after sending it. When someone asks for deletion (an issue with that id):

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
