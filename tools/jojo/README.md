# JoJo's Bizarre Adventure: All-Star Battle R (010017A0128C4000) save

Found by reading the game's code (`exefs/main`, version 1.0.0), not by guessing.

- File: `JOJOASB.S`, fixed size **2,265,256 bytes**, in the save data (`ccSaveManager_NX.cpp`, `save:/`).
- The save worker (command 1, function at 0x806844 in 1.0.0) writes it through one routine (0x807850) that XORs the buffer
  with an **xorshift128** keystream: 4 bytes (little-endian) per step, seeded with the constant **0x0565545A**. The same call
  decrypts. There is no secret key (the seed is a constant of the code), so definitions can ship it:
  `"decrypt": "xorshift128", "decrypt_seed": "0x0565545A"`. Implemented in `source/save_formats.cpp` (`xorshift128Crypt`) and
  `tools/savelab/formats.js`; `host/test/test_aes_save.cpp` checks the keystream (first bytes `cd d2 57 1b 88 e2 d2 a1 ...`).
- Decrypted, the file starts with the little-endian words `3, 1, 2, 2, 0, ...` (version-like header), about 91 % of it is
  zeros, and its last 4 bytes change with the content (a checksum, not verified by TrophyNX).
- Layout seen on two real saves (a fresh-ish one and a 100 % one): small records at 0x0, 0x410, 0x820, 0xC2C, 0x105C,
  0x14AC, then **per-character records of stride 0x1644 (5700 bytes) from 0x1CB4**, about 5.4 KB of data each. The two saves
  differ in about 6,500 bytes, mostly in those records. **Which offsets mean which achievement is not mapped yet** (needs saves
  with known states: win counts, story chapters, costumes...).

## Mapping attempt (no achievements written, on purpose)

The Steam list has 46 achievements: story-panel clears per part (All-Star Battle mode), purchasing 500 gallery items,
10 wins in a row in Endless Battle, and a 100 % one. The Switch build has no achievement code to read (no Steam, no trophy
strings in `main`), so the meaning of the save fields cannot be read from the game. A diff of two real saves (a partly
played one and a 100 % one, decrypted) shows:

- Outside the big record table only two spots differ: `0x830..0x838` (three words; 0,2,2 -> 1,1,1, probably per-part status
  flags, 0/1/2 states) and `0x14F0..0x14FC` (four words 10,10,10,10 -> 0,0,0,0).
- The rest sits in the record table from `0x1CB4` (0x1644 bytes per record fits the first records, but the table is not
  uniform: 396 slots plus a 708-byte remainder), where the first word of record 0 is 13,600 -> 1,000,000 (a currency counter
  capped at one million). The last 4 bytes of the file (0x2290A4) change as well: the checksum.
- Writing rules from this would risk false unlocks (a rule that is wrong for one real save unlocks for everyone), so none
  were written. What is needed: saves taken at **known states**, ideally one change at a time: a fresh save, then the same
  save after (1) clearing one story panel of one part, (2) buying one gallery item, (3) winning one Endless Battle match.
  Diffing consecutive saves pins down the exact bytes.
