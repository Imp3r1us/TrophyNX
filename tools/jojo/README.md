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
