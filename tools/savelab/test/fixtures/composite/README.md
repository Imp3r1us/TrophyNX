# "any" / "all" rules

Shared by `host/test/test_composite.cpp` (the app's and the live module's rule engine) and
`tools/savelab/test/test_engine.js` (the Save Lab), so both evaluate the same lists on the same saves the same way.

- `def_json.json` + `save.json`: json reader. `def_binary.json` + `save.bin`: binary_le reader
  (`CMPT`, u32 coins = 120 at 4, u8 boss = 0 at 8, u8 bits = 0b1011 at 9, u16 = 7 at 10).
- `expected.json`: per achievement, what the app computes from the save: `value` / `target`, `met` (the app unlocks it),
  `save_met` (its save rules are met: for an "all" with memory rules, the live module's gate is open), or `skip`
  (nothing read from the save).
