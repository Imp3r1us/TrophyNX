# Encrypted saves: which games, and what is known

TrophyNX reads three kinds of encrypted saves without a player-made key file:

| Game | Title id | Scheme | Key | Status |
|---|---|---|---|---|
| Sifu | `01007B5017A12000` | AES-256-ECB, 20-byte header, bare UE property list | string in `exefs/main`, found by TrophyNX from a copied `main` | decrypts and reads on a real Switch; list: draft with 2 trophies |
| SHIN MEGAMI TENSEI V Vengeance | `010069C01AB82000` | AES-256-ECB, 64-byte header, then GVAS whose payload is raw binary | string in `exefs/main` | decrypts; no list (needs `binary_le` offsets) |
| JoJo's Bizarre Adventure: All-Star Battle R | `010017A0128C4000` | xorshift128 keystream | constant seed in the game's code (shipped in the definition) | decrypts; no list (offsets not mapped) |

## Other games that may need `decrypt` (not confirmed)

Scan of the 489 titles of the public NX_Saves archive for saves that look like AES in ECB mode (a multiple of 16 bytes
with repeated 16-byte blocks, high entropy). These are **candidates**: repeated blocks can also come from structured
compressed data, and the key may not be in `main` (derived keys and per-console keys can't be found this way). Checking one
takes the game's `main` and one save: `Copy-Main.ps1` + a definition with `decrypt`, or the Save Lab key tab.

| Title id | Game | File |
|---|---|---|
| `010010400D46A000` | Snack World The Dungeon Crawl Gold | `game1.sw` (54 % repeated blocks) |
| `0100FAA00B168000` | Hello Neighbor | `sf_0..` (58 %) |
| `0100FDB00AA80000` | Layton's Mystery Journey DX (JP) | `head.lmj` |
| `0100BE7013E06000` | Ni no Kuni II: Revenant Kingdom | `data.bin` |
| `01009A9012022000` / `0100B1400CD50000` | Atelier Ryza 2 / Atelier Lulua | `data.dat` |
| `01006ED00BC76000` | Nelke & the Legendary Alchemists | `SAVE_DATA_00` |
| `010032C00AC58000` | Dragon's Dogma: Dark Arisen | `DD_Savedata` |
| `010008900705C000` | Dragon Quest Builders | `WDAT0000.BIN` |
| `0100C8B00C4AE000` | SpeedRunners | `Replay_*` (replays) |
| `01008D1001512000` | Cars 3: Driven to Win | `P0` |
| `0100FA5010788000` | Game Builder Garage | `LgcTpb.bin` |

Not candidates for this method: first-party Nintendo titles (Pokémon, Splatoon, Mario...), whose saves use console-bound
keys, and the ~70 other encrypted-looking titles of the archive, where no ECB pattern shows (CBC, CTR, compression or
console keys). Existing separate cases: THEATRHYTHM and Heavenly Bodies (password in the game's metadata / assets).
