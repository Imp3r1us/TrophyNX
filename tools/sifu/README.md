# Sifu (01007B5017A12000): what is known

- Save: `SifuSaveGame0..`, `SifuProfile` = AES-256-ECB, key = a string in `exefs/main` (found by TrophyNX itself, see
  `docs/custom-achievements.md`, `decrypt`). Plain data = a 20-byte header, then a bare Unreal property list (GVAS header
  made up by TrophyNX).
- The 60 trophies are the rows of `Content/DB/Trophies/TrophiesDT` (patch pak `pakchunk0-Switch_0_P.pak`, zlib; the base pak
  is stored; the pak index is not encrypted). `TrophiesDT.rows.json` has each row's `AchievementCompletionValue` (target),
  `AchievementTimer` and `AchievementItemList`. 61 on Steam = 60 + the platinum.
- The save's `Achievements` struct keeps the progress of the counted ones: `Progressive_*` = `{Key: trophy id, Value: count}`
  (e.g. `Traversal_Trophy` 1 / 30) and `ItemList_*` = `{Key: id, Value: {items}}` (e.g. `Takedown_Trophy`: 3 of 16 takedown
  types). Unlocked ones are tags in `m_SCSavedData/m_UnlockedAchievements` and `m_BaseProfileData/m_UnlockedAchievements`
  (empty in the only save seen, an early-game one): their tag names are not known yet.
- `drafts/sifu/01007B5017A12000.json` holds the two trophies verified on that save (Stuntmaster, The 36th Chamber of
  Kung-Fu). **To finish the list:** saves with several unlocked trophies (any later-game Switch save) to read the unlock tags.
- `pak11.py` / `pakx.py`: read the pak index and extract assets (`SIFU_PAKS=<Paks folder> python pakx.py <regex>`).
