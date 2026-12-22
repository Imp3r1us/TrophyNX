# Xbox 360 ports (ReXGlue): achievement popups

> Most ports need nothing of this page: when the port writes `achievements/names.toml`, TrophyNX finds its achievements
> by itself ([ports.md](ports.md)). This adapter is for a port that can't.

Xbox 360 recompilations built with [ReXGlue](https://github.com/rexglue/rexglue-sdk) (for example the Switch ports
based on [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base)) report the game's own
Xbox achievements. A small adapter on the **port's** side turns each unlock into a line of a JSON file on the SD card;
TrophyNX reads that file like any save (`sd_save_dir` + the `json` reader) and shows its normal popup. TrophyNX does
not link ReXGlue and needs no network or Xbox Live.

```
guest game -> XamUserWriteAchievements -> ReXGlue AchievementManager::UnlockAchievement
   -> (unlock persisted) -> notification callback -> adapter: StateFile::Unlock(id)
   -> sdmc:/switch/<port>/trophynx/progress.json   (tmp file + rename)
   -> sys-trophynx sees (size, mtime) change -> json reader -> rules -> TrophyNX store -> popup
```

## The state file

```json
{
 "format": "trophynx-rexglue/1",
 "title_id": "415607E6",
 "rev": "0000000002",
 "unlocked": {
  "00000001": 1,
  "0000000A": 1
 }
}
```

The keys are the XEX achievement ids (8 upper-case hex digits), so the mapping never depends on order. `rev` is a
fixed-width counter. The adapter writes `progress.json.tmp`, flushes it and renames it over the file, and makes the
file's modification time at least one second later than before, because the live module compares size and time in
whole seconds. An id that is already unlocked changes nothing.

## For the port developer

1. **Adapter** (in the ReXGlue project, `tools/trophynx_bridge/` of the adapter branch): copy `trophynx_bridge.h` and
   `trophynx_rexglue.h` (or `trophynx_renut.h` for the SDK vendored in renut_nx_ultimate_base) next to your title app.
   They only need the SDK headers; nothing to link.
2. **Attach** it in your title app, after the title's achievements are loaded:

   ```cpp
   trophynx::RexGlueBridge bridge_{{"sdmc:/switch/MyPort/trophynx", "progress.json", "415607E6"}};
   rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
     bridge_.Attach(title.GetAchievementManager());   // also copies unlocks the port already had
     return rex::Ok();
   }
   void OnTitleExit(rex::kernel::TitleExitReason r) override { bridge_.Detach(); TitleApp::OnTitleExit(r); }
   ```

   The three config values are the output folder, the file name and (optional) the XEX title id.
3. **Definition**: call `RexGlueBridge::DefinitionFor(manager, "Game name", "<forwarder title id>", "<sd folder>")` once
   and save the result as `romfs/games/<FORWARDER_TITLE_ID>.json` (or use it as a custom list). It lists every achievement of the
   XEX with its name, description and gamerscore (TrophyNX points). `docs/examples/rexglue-port.json` shows the result.
4. **Replace the placeholders** of that file: `title_id` (the NSP forwarder's `05...` id; the live module only follows
   ports started through a forwarder), `name`, and `sd_save_dir` (the same folder as the adapter's output path).
5. Achievement ids in TrophyNX are `x360_<XEX id>`. Keep them: unlocks are stored under them.

Limits: TrophyNX has no per-achievement icon field, so the XEX icons are not carried over. The XEX "secret" flag is
not mapped either; add `"hidden": true` by hand where you want it.
