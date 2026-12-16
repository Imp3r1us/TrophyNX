# Third-party code in this repository

These files come from other projects. They are kept as they are upstream: don't reformat them (`.editorconfig` leaves
them alone and Doxygen skips them). To update one, replace the whole file with the new upstream version and change the
version below.

| File(s) | Project | Version | License |
|---|---|---|---|
| `include/cJSON.h`, `source/cJSON.c` | [cJSON](https://github.com/DaveGamble/cJSON) | 1.7.19 | MIT |
| `include/stb_image.h` | [stb](https://github.com/nothings/stb) | v2.32 | public domain / MIT |
| `include/stb_image_write.h` | stb | v1.18 | public domain / MIT |
| `include/stb_truetype.h` | stb | v1.28 | public domain / MIT |
| `sysmodule/include/dmntcht.h`, `sysmodule/source/dmntcht.c` | [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) cheat service client | 2018-2019 | GPL-2.0 |
| `overlay/libtesla/` (not in git) | [libtesla](https://github.com/WerWolv/libtesla) | commit `f766e9b` (see `overlay/Makefile`) | GPL-2.0 |
| `tools/savelab/test/fixtures/gvas/` | test saves from [localcc/gvas](https://github.com/localcc/gvas) | — | MIT (`gvas/LICENSE`) |

Everything else in `include/` and `source/` is TrophyNX's own code.
