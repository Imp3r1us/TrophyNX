#!/usr/bin/env bash
# Host unit tests: builds every test with plain g++ and runs it. CI (.github/workflows/build.yml) runs exactly this.
#
#   host/test/run_tests.sh                 every test
#   host/test/run_tests.sh saveimage lua   only the tests whose name contains one of the words
#   host/test/run_tests.sh --list          names only
#
# Needs g++, python3 and zlib headers; fonts-dejavu-core for the popup tests (Debian names). From Windows, run it in
# the devkitpro/devkita64 Docker image (see CLAUDE.md). Binaries ($WORK/bin) and generated saves go to $WORK (default
# /tmp/trophynx-tests). The app is built without exceptions, so most tests are too (-fno-exceptions).
#
# The list of tests below is read twice: first to build all of them together (tools/cxx.sh: in parallel, and a source
# used by many tests is compiled once per set of flags), then to run them one after the other. JOBS=<n>: compilers at once.
#
# Sanitizers: "asan" tests build with AddressSanitizer + UBSan and run without ASLR, because ASan on the GitHub
# runners' high-entropy ASLR can loop forever on "DEADLYSIGNAL" (it hung a main build for over an hour). If that run
# fails, the test is rebuilt with UBSan only and run again: a real failure fails both runs. Where setarch can't turn
# ASLR off at all (GitHub's container, Docker), the asan tests are built with UBSan only, once.
set -euo pipefail

cd "$(dirname "$0")/../.."                       # repo root: some tests read icon.jpg, romfs/, docs/
CXX=${CXX:-g++}
WORK=${WORK:-${TMPDIR:-/tmp}/trophynx-tests}
FONT=${FONT:-/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf}
FIXTURES=tools/savelab/test/fixtures
BIN="$WORK/bin"                                  # test binaries; the generated saves go in other folders of $WORK
mkdir -p "$BIN"
CXX_OBJ="$WORK/obj"                              # objects shared by the tests of this run (never of an older one)
rm -rf "$CXX_OBJ"
export CXX
# shellcheck source=../../tools/cxx.sh
. tools/cxx.sh

# ---------------------------------------------------------------------------------------------- source groups
# cJSON.c goes last: "-x c" makes g++ read every later file as C.
CJSON="-x c source/cJSON.c"
TREES="source/save_formats.cpp $(echo source/formats/*.cpp) source/json_doc.cpp source/byml.cpp $CJSON"   # save readers -> trees
CORE="source/rules.cpp source/memrules.cpp source/fileutil.cpp $TREES"           # + rule evaluation
NOEXC="-fno-exceptions"
UBSAN="-g -fsanitize=undefined -fno-sanitize-recover=undefined"
ASAN="-g -fsanitize=address,undefined -fno-sanitize-recover=undefined"
STB="-DPOPUP_DRAW_STB_IMPL source/popup_draw.cpp"                                 # popup renderer with stb

# ---------------------------------------------------------------------------------------------- helpers
FILTERS=()
LIST=0
for a in "$@"; do if [ "$a" = "--list" ]; then LIST=1; else FILTERS+=("$a"); fi; done
RAN=0
PASS=build       # build: only notes what to compile; run: runs the tests

wanted() {   # <name>: true when no filter is given or one of them is part of the name
    [ ${#FILTERS[@]} -eq 0 ] && return 0
    local f; for f in "${FILTERS[@]}"; do case "$1" in *"$f"*) return 0 ;; esac; done
    return 1
}

begin() {    # <name>: false (skip) when not wanted; prints a log group on GitHub Actions
    wanted "$1" || return 1
    [ "$PASS" = run ] || return 1
    if [ "$LIST" = 1 ]; then echo "$1"; return 1; fi
    RAN=$((RAN + 1))
    if [ -n "${GITHUB_ACTIONS:-}" ]; then echo "::group::$1"; else echo "== $1"; fi
}

end() { if [ -n "${GITHUB_ACTIONS:-}" ]; then echo "::endgroup::"; fi; }

add() {      # <binary> <compiler flags and sources...> (the words of the variables above are split on purpose)
    local out=$1; shift
    # shellcheck disable=SC2068
    cxx_add -std=gnu++17 $@ -o "$BIN/$out"
}

build() { add "$@"; cxx_build; }      # at once, for the few built while the tests run

# <name> <binary> <flags and sources>: true in the first pass, where a wanted test is only added to the build
building() {
    [ "$PASS" = build ] || return 1
    if [ "$LIST" = 0 ] && wanted "$1"; then add "$2" $3; fi
}

# t <name> "<flags and sources>" [args...]: build, then run with the args
t() {
    local name=$1 src=$2; shift 2
    building "$name" "$name" "$src" && return 0
    begin "$name" || return 0
    "$BIN/$name" "$@"
    end
}

# Can ASLR be turned off here? Containers without the personality syscall (GitHub's, Docker's defaults) can't: there
# the ASan build could never run, so the asan tests go straight to UBSan instead of building twice (checked once).
NO_ASLR=0
if setarch "$(uname -m)" -R true >/dev/null 2>&1; then NO_ASLR=1; fi

# asan <name> "<flags and sources>" [args...]: ASan + UBSan without ASLR, or UBSan only (see the top of the file)
asan() {
    local name=$1 src=$2; shift 2
    if [ "$NO_ASLR" = 0 ]; then building "$name" "${name}_ub" "$UBSAN $src" && return 0
    else building "$name" "$name" "$ASAN $src" && return 0; fi
    begin "$name" || return 0
    if [ "$NO_ASLR" = 0 ]; then
        timeout 300 "$BIN/${name}_ub" "$@"
        end
        return 0
    fi
    if ! timeout 300 setarch "$(uname -m)" -R "$BIN/$name" "$@"; then
        echo "ASan run failed or ASLR could not be disabled: retrying with UBSan only"
        build "${name}_ub" "$UBSAN $src"
        timeout 300 "$BIN/${name}_ub" "$@"
    fi
    end
}

# ---------------------------------------------------------------------------------------------- generated data
# Only made when a test that needs it is selected.
gen() {      # <dir> <command...>: run the generator once per run
    local dir=$1; shift
    if [ "$LIST" = 1 ] || [ "$PASS" = build ]; then return 0; fi
    rm -rf "$dir"; "$@"
}

tests() {   # every test, in order (called once per pass)
# ---------------------------------------------------------------------------------------------- save readers
t title_id        "-Iinclude host/test/test_title_id.cpp"
t es3_key         "$NOEXC $UBSAN -Iinclude host/test/test_es3_key.cpp $CORE"
asan aes_save     "$NOEXC -Iinclude host/test/test_aes_save.cpp $CORE"
t byml            "-Iinclude host/test/test_byml.cpp source/byml.cpp"     # no save fixtures here: builds, survives junk
t json            "-Iinclude host/test/test_json.cpp source/json_doc.cpp source/byml.cpp $CJSON"
t formats         "$NOEXC -Iinclude host/test/test_formats.cpp $TREES"
t sgb             "$NOEXC -Iinclude host/test/test_sgb.cpp $TREES"
# the live module's Hades reader (in pieces, rule values only) gives the app's values in a small heap
t sgb_stream      "$NOEXC $UBSAN -Iinclude host/test/test_sgb_stream.cpp $CORE" romfs/games
if wanted deltarune; then gen "$WORK/drsave" python3 tools/deltarune/make_test_save.py "$WORK/drsave"; fi
t deltarune       "$NOEXC -Iinclude host/test/test_deltarune.cpp $TREES" "$WORK/drsave"
# THEATRHYTHM (AES + raw DEFLATE + MessagePack) on synthetic saves, DUMMY password
asan theatrhythm  "$NOEXC -Iinclude host/test/test_theatrhythm.cpp $CORE"
t glob            "$NOEXC $UBSAN -Iinclude host/test/test_glob.cpp $CORE"                 # wildcards in save_files
t xml             "$NOEXC $UBSAN -Iinclude host/test/test_xml.cpp $CORE" $FIXTURES/xml romfs/games/01005070088E0000.json
t lua             "$NOEXC $UBSAN -Iinclude host/test/test_lua.cpp $CORE" $FIXTURES/balatro romfs/games/0100CD801CE5E000.json
t drifter         "$NOEXC $UBSAN -Iinclude host/test/test_drifter.cpp $CORE" $FIXTURES/drifter romfs/games/010073202069A000.json
asan fez          "$NOEXC -Iinclude host/test/test_fez.cpp $CORE" $FIXTURES/fez romfs/games/01008D900B984000.json
asan mhrise       "$NOEXC -Iinclude host/test/test_mhrise.cpp $CORE" $FIXTURES/mhrise romfs/games/0100B04011742000.json
if wanted sdsave; then gen "$WORK/sdsave" mkdir -p "$WORK/sdsave"; fi
asan sdsave       "$NOEXC -Iinclude host/test/test_sdsave.cpp $CORE" "$WORK/sdsave"         # save folder on the SD card
if wanted rexglue_bridge; then gen "$WORK/rexglue_bridge" mkdir -p "$WORK/rexglue_bridge"; fi
t rexglue_bridge  "$NOEXC $UBSAN -Iinclude host/test/test_rexglue_bridge.cpp $CORE" docs/examples/rexglue-port.json "$WORK/rexglue_bridge"

# Xbox 360 / PS Vita / PS3 ports: lists made from the port's own files, then read like any other list (ports.cpp)
if wanted ports; then gen "$WORK/ports" mkdir -p "$WORK/ports"; fi
asan ports        "$NOEXC -Iinclude host/test/test_ports.cpp source/ports.cpp $CORE" "$WORK/ports"

# ---------------------------------------------------------------------------------------------- pruned / streamed reads (live module)
t nrbf_prune      "$NOEXC $UBSAN -Iinclude host/test/test_nrbf_prune.cpp $TREES" $FIXTURES/nrbf
t gvas_prune      "$NOEXC $UBSAN -Iinclude host/test/test_gvas_prune.cpp $TREES" $FIXTURES/gvas
t tree_prune      "$NOEXC $UBSAN -Iinclude host/test/test_tree_prune.cpp $TREES" $FIXTURES/xml $FIXTURES/balatro $FIXTURES/drifter
if wanted deltarune_prune; then gen "$WORK/drprune" python3 tools/deltarune/make_test_save.py "$WORK/drprune"; fi
t deltarune_prune "$NOEXC $UBSAN -Iinclude host/test/test_deltarune_prune.cpp $TREES" "$WORK/drprune/deltarune.sav" "$WORK/drprune/deltarune_all.sav"
# scan on close = the app's values, from every built-in list on synthetic saves
if wanted stream || wanted byml_smo; then gen "$WORK/streamroot" python3 host/test/gen_saves.py "$WORK/streamroot" romfs/games; fi
t stream          "$NOEXC -Iinclude host/test/test_stream.cpp $CORE" romfs/games "$WORK/streamroot/saves" "$WORK/streamroot/defs"
# Super Mario Odyssey: the BYML read in pages (live module) gives the same leaves as the whole file
t byml_smo        "$UBSAN -Iinclude host/test/test_byml.cpp source/byml.cpp" "$WORK/streamroot/saves/0100000000010000/File0.bin" "$WORK/streamroot/saves/0100000000010000/File1.bin"
# live save = save image read from raw NAND while the game runs
if wanted saveimage; then
    gen "$WORK/img1" python3 host/test/make_save_image.py "$WORK/img1"
    gen "$WORK/img2" python3 host/test/make_save_image.py "$WORK/img2" --header-b --v4 --seed 7
    gen "$WORK/img3" python3 host/test/make_save_image.py "$WORK/img3" --seed 3
fi
asan saveimage    "$NOEXC -Iinclude host/test/test_saveimage.cpp source/saveimage.cpp source/rawfat.cpp source/sha256.cpp $CORE" "$WORK/img1" "$WORK/img2" "$WORK/img3"

# ---------------------------------------------------------------------------------------------- rules, data files, updater
asan memrules      "$NOEXC -Iinclude host/test/test_memrules.cpp $CORE"
# "any" / "all" rules: parsing, the shared fixtures (also read by the Save Lab's test_engine.js), the live module's side
asan composite     "$NOEXC -Iinclude host/test/test_composite.cpp $CORE" $FIXTURES/composite
# Scout: duplicates merged with the game's list, hidden achievements, hook state per game (rules.cpp, hookstate.cpp)
if wanted scout; then rm -rf "$WORK/scout_sd"; fi
asan scout         "$NOEXC -Iinclude host/test/test_scout.cpp source/hookstate.cpp source/scripthook.cpp source/sha256.cpp $CORE" "$WORK/scout_sd"
# script hooks (Balatro): the recipe, the game's list, other mods, game updates
if wanted scripthook; then rm -rf "$WORK/script_sd"; fi
t scripthook       "-Iinclude host/test/test_scripthook.cpp source/scriptinstall.cpp source/scripthook.cpp source/hookstate.cpp source/sha256.cpp $(echo scout/source/{hook,deduce,level5,gmvm,il2cpp,json,reflist,analyzer,nso,scanner,engines,scriptscan,romfs,applog}.cpp) $CORE" "$WORK/script_sd" romfs/games
# faster start: results of unchanged saves, names, play log (startcache.cpp)
asan startcache    "$NOEXC -Iinclude host/test/test_startcache.cpp source/startcache.cpp $CORE" "$WORK"
asan syslimits     "$NOEXC -Isysmodule/include host/test/test_syslimits.cpp"                              # when the live module steps back
asan patchcheck    "$NOEXC -Iinclude host/test/test_patchcheck.cpp"                                  # stale TrophyScout patches
asan overlay_data  "$NOEXC -Iinclude host/test/test_overlay_data.cpp source/overlay_data.cpp $CJSON"   # Tesla overlay
asan find         "$NOEXC -Iinclude host/test/test_find.cpp $CORE" tools/savelab/test/fixtures/nrbf/list.dat tools/savelab/test/fixtures/nrbf/save0.dat   # "find", "nrbf_with:"
asan katamari     "$NOEXC -Iinclude host/test/test_katamari.cpp $CORE" romfs/games/0100E71018D1A000.json romfs/games/0100C22018D20000.json   # "ranges"
asan binary_slots  "$NOEXC -Iinclude host/test/test_binary_slots.cpp $CORE"                           # binary_le slots, bits, masks
t captures         "$NOEXC -Iinclude host/test/test_captures.cpp source/captures.cpp source/share_server.cpp source/fileutil.cpp $CJSON -lpthread"
# "what changed" between captures: tree paths, sets / keyed lists, binary words, ranking, noisy paths, rules (capdiff.cpp)
asan capdiff       "$NOEXC -Iinclude host/test/test_capdiff.cpp source/capdiff.cpp source/captures.cpp $CORE"
t prefs            "$NOEXC -Iinclude host/test/test_prefs.cpp source/prefs.cpp source/fileutil.cpp $CJSON"
# save sharing: batches, the gzip upload without the user id, 429 retries, shared_scans.txt (share.cpp)
# "Does this work?": who can be asked, the answer, the list's hash (also in tools/pc2switch/test/test_reports.js)
asan report        "$NOEXC -Iinclude host/test/test_report.cpp source/report.cpp $CORE" "$WORK/report"
asan share         "$NOEXC -Iinclude host/test/test_share.cpp source/share.cpp source/fileutil.cpp $CJSON -lz"
# compatibility scan: quick and deep format names agree, reads stay bounded, the save backup (scan.cpp)
asan scan          "$NOEXC -Iinclude host/test/test_scan.cpp source/scan.cpp $CORE -lz"
# fr, es and pt have exactly the keys and {placeholders} of en (romfs/lang/*.json, include/i18n.h)
t i18n             "$NOEXC -Iinclude host/test/test_i18n.cpp source/i18n.cpp source/fileutil.cpp $CJSON"
if begin lang_files; then python3 tools/release/check_lang.py; python3 tools/release/game_lang.py check; end; fi
# "support" blocks: "tested" only with evidence (docs/custom-achievements.md, support status)
if begin support_files; then python3 tools/release/check_support.py; end; fi
asan support       "$NOEXC -Iinclude host/test/test_support.cpp $CORE"
t history          "-Iinclude host/test/test_history.cpp source/history.cpp"                         # play history
t touch            "$NOEXC $UBSAN -Iinclude host/test/test_touch.cpp source/touch.cpp"                # touch screen gestures
if wanted lists; then gen "$WORK/lists_out" python3 tools/release/make_lists.py romfs/games 1 test "$WORK/lists_out"; fi
t lists            "$NOEXC -Iinclude host/test/test_lists.cpp source/lists.cpp source/i18n.cpp source/sha256.cpp $CORE" "$WORK/lists_out"
if wanted ach_names; then rm -rf "$WORK/names_sd"; fi
asan ach_names     "$NOEXC -Iinclude host/test/test_ach_names.cpp source/ach_names.cpp source/i18n.cpp scout/source/steam.cpp scout/source/json.cpp $CORE" "$WORK/names_sd"   # names from Steam, per language
t sha256           "-Iinclude host/test/test_sha256.cpp source/sha256.cpp"                            # updater

# ---------------------------------------------------------------------------------------------- popups
t popup            "-Isysmodule/include -Iinclude sysmodule/test/test_popup.cpp $STB" "$WORK"
t popup_config     "-Iinclude host/test/test_popup_config.cpp source/popup_config.cpp source/i18n.cpp source/fileutil.cpp $STB $CJSON" "$WORK" "$FONT"
t jingle           "-Iinclude host/test/test_jingle.cpp source/jingle.cpp"
t playstats        "$NOEXC -Iinclude host/test/test_playstats.cpp source/overlay_data.cpp $CORE"
# live save follow-up popups (live check, already unlocked, progress)
t livepopups       "$NOEXC -Isysmodule/include -Iinclude sysmodule/test/test_livepopups.cpp sysmodule/source/livepopups.cpp source/i18n.cpp $STB source/overlay_data.cpp $CORE"

# ---------------------------------------------------------------------------------------------- live module
if begin guard; then   # crash guard: writes its files in the current folder
    build guard "$NOEXC -Isysmodule/include -Iinclude sysmodule/test/test_guard.cpp sysmodule/source/guard.cpp"
    rm -rf "$WORK/guardtest" && mkdir "$WORK/guardtest" && (cd "$WORK/guardtest" && "$BIN/guard")
    end
fi
asan pool_alloc    "$NOEXC -Isysmodule/include host/test/test_pool_alloc.cpp sysmodule/source/pool_alloc.cpp"   # fixed pool + heap region
# popup in bands, written straight into the block-linear framebuffer (same bytes as libnx), memory budget
t popup_mem        "$UBSAN -Isysmodule/include -Iinclude sysmodule/test/test_popup_mem.cpp sysmodule/source/blocklinear.cpp $STB" "$FONT"
t popup_cache      "$UBSAN -Iinclude host/test/test_popup_cache.cpp source/popup_cache.cpp source/jingle.cpp $STB"     # icons, sounds
t store_file       "$UBSAN -Iinclude -Isysmodule/include host/test/test_store_file.cpp sysmodule/source/store_file.cpp $CJSON"   # unlock file in pieces
t stackmark        "-Isysmodule/include sysmodule/test/test_stackmark.cpp sysmodule/source/stackmark.cpp"
t flagscan         "$UBSAN -Isysmodule/include sysmodule/test/test_flagscan.cpp sysmodule/source/flagscan.cpp -lz"     # heap scanner

}

if [ "$LIST" = 0 ]; then
    tests
    if [ -n "${GITHUB_ACTIONS:-}" ]; then echo "::group::Build"; else echo "== build"; fi
    start=$SECONDS
    cxx_build
    echo "built in $((SECONDS - start)) s"
    end
fi
PASS=run
tests
if [ "$LIST" = 0 ]; then
    if [ "$RAN" = 0 ]; then echo "no test matches: $*" >&2; exit 1; fi
    echo "ALL PASSED ($RAN)"
fi
