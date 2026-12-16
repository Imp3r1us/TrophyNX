# Manual host tools

Small programs for investigating save readers on a PC. They take their input on the command line, so
`host/test/run_tests.sh` and CI don't run them; the unit tests are in `host/test/`.

| Tool | What it does | Build (from the repo root) |
|---|---|---|
| `measure_mem.cpp` | Peak heap of a game's save reader, as the live module would see it (streaming source, limited memory): `measure_mem <game.json> <save folder> [available KB] [grow]` | `g++ -std=gnu++17 -fno-exceptions -O1 -Iinclude host/tools/measure_mem.cpp source/rules.cpp source/memrules.cpp source/fileutil.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/measure_mem` |
| `scan_prune.cpp` | Runs the pruned readers on any save files (names on stdin) and checks that a pruned tree gives the same values as the whole tree; prints both peaks: `find saves -type f \| /tmp/scan_prune` | `g++ -std=gnu++17 -fno-exceptions -O1 -Iinclude host/tools/scan_prune.cpp source/save_formats.cpp source/formats/*.cpp source/json_doc.cpp source/byml.cpp -x c source/cJSON.c -o /tmp/scan_prune` |

`../host_impl.cpp` is not a tool: it compiles `stb_image_write` into the PC build of the app (`Makefile.host`), which
saves each frame as a PNG.
