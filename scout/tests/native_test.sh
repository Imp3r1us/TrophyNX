#!/bin/sh
# End to end for makeNative: builds tests/native/fake_game.cpp into an NSO (devkitA64 + libnx, symbols exported)
# and checks that both of its unlock functions are found: Achievements::Unlock(int) by symbol, UnlockByName by
# the ids of tests/native/list.txt passed as strings. Then tests/native/sony_game.cpp, built stripped (no exported
# symbols), for the Sony NP Trophy step, and tests/native/log_game.cpp for unlocks that log themselves. Run in the devkitpro/devkita64 image.
set -e
B=/opt/devkitpro/devkitA64/bin
L=/opt/devkitpro/libnx
out=/tmp/tscout-native
mkdir -p "$out"
for v in num name ps4 plat both cvar cnum; do
    def=; [ $v = num ] && def=-DWITH_NUMBER; [ $v = ps4 ] && def=-DWITH_PS4; [ $v = plat ] && def=-DWITH_PLATFORMS
    [ $v = both ] && def="-DWITH_NUMBER -DWITH_PLATFORMS"
    [ $v = cvar ] && def=-DWITH_VARIABLE_ID; [ $v = cnum ] && def=-DWITH_C_NUMBERS
    # -fno-ipa-ra: as in a real port, where the callee is in another file, a call loses x0-x17
    $B/aarch64-none-elf-g++ -O2 -march=armv8-a+crc+crypto -mtp=soft -fPIE -specs=$L/switch.specs -I$L/include -fno-ipa-ra $def \
        -Wl,--export-dynamic tests/native/fake_game.cpp -L$L/lib -lnx -o "$out/$v.elf"
    /opt/devkitpro/tools/bin/elf2nso "$out/$v.elf" "$out/$v.nso" >/dev/null
done
for v in queue direct lib dead; do
    def=-DSONY_$(echo $v | tr a-z A-Z)
    $B/aarch64-none-elf-g++ -O2 -march=armv8-a+crc+crypto -mtp=soft -fPIE -specs=$L/switch.specs -I$L/include $def \
        tests/native/sony_game.cpp -L$L/lib -lnx -o "$out/sony_$v.elf"
    /opt/devkitpro/tools/bin/elf2nso "$out/sony_$v.elf" "$out/sony_$v.nso" >/dev/null
done
for v in unlock dead; do
    def=-DLOG_$(echo $v | tr a-z A-Z)
    $B/aarch64-none-elf-g++ -O2 -march=armv8-a+crc+crypto -mtp=soft -fPIE -specs=$L/switch.specs -I$L/include $def \
        tests/native/log_game.cpp -L$L/lib -lnx -o "$out/log_$v.elf"
    /opt/devkitpro/tools/bin/elf2nso "$out/log_$v.elf" "$out/log_$v.nso" >/dev/null
done
for v in build switch ifs; do
    def=-DLIST_$(echo $v | tr a-z A-Z)
    $B/aarch64-none-elf-g++ -O2 -march=armv8-a+crc+crypto -mtp=soft -fPIE -specs=$L/switch.specs -I$L/include $def \
        tests/native/list_game.cpp -L$L/lib -lnx -o "$out/list_$v.elf"
    /opt/devkitpro/tools/bin/elf2nso "$out/list_$v.elf" "$out/list_$v.nso" >/dev/null
done
for v in empty live other; do
    def=-DMAGES_$(echo $v | tr a-z A-Z)
    $B/aarch64-none-elf-g++ -O2 -march=armv8-a+crc+crypto -mtp=soft -fPIE -specs=$L/switch.specs -I$L/include $def \
        tests/native/mages_game.cpp -L$L/lib -lnx -o "$out/mages_$v.elf"
    /opt/devkitpro/tools/bin/elf2nso "$out/mages_$v.elf" "$out/mages_$v.nso" >/dev/null
done
for v in table plain works log; do
    def=-DEMPTIED_$(echo $v | tr a-z A-Z)
    $B/aarch64-none-elf-g++ -O2 -march=armv8-a+crc+crypto -mtp=soft -fPIE -specs=$L/switch.specs -I$L/include $def \
        tests/native/emptied_game.cpp -L$L/lib -lnx -o "$out/emptied_$v.elf"
    /opt/devkitpro/tools/bin/elf2nso "$out/emptied_$v.elf" "$out/emptied_$v.nso" >/dev/null
done
for v in saved order data bits none count ask; do
    def=-DOWN_$(echo $v | tr a-z A-Z)
    $B/aarch64-none-elf-g++ -O2 -march=armv8-a+crc+crypto -mtp=soft -fPIE -specs=$L/switch.specs -I$L/include $def \
        tests/native/own_game.cpp -L$L/lib -lnx -o "$out/own_$v.elf"
    /opt/devkitpro/tools/bin/elf2nso "$out/own_$v.elf" "$out/own_$v.nso" >/dev/null
done
for v in awards dead other version; do
    def=-DRE_$(echo $v | tr a-z A-Z)
    $B/aarch64-none-elf-g++ -O2 -march=armv8-a+crc+crypto -mtp=soft -fPIE -specs=$L/switch.specs -I$L/include $def \
        tests/native/re_game.cpp -L$L/lib -lnx -o "$out/re_$v.elf"
    /opt/devkitpro/tools/bin/elf2nso "$out/re_$v.elf" "$out/re_$v.nso" >/dev/null
done
for v in code dead object; do
    def=-DUE_$(echo $v | tr a-z A-Z)
    $B/aarch64-none-elf-g++ -O2 -march=armv8-a+crc+crypto -mtp=soft -fPIE -specs=$L/switch.specs -I$L/include $def \
        tests/native/ue_game.cpp -L$L/lib -lnx -o "$out/ue_$v.elf"
    /opt/devkitpro/tools/bin/elf2nso "$out/ue_$v.elf" "$out/ue_$v.nso" >/dev/null
done
# A YoYo VM runner (GameMaker bytecode games): -fPIC, so its globals go through the GOT like the real runner's.
mkdir -p "$out/gm" "$out/gm_nowin"
$B/aarch64-none-elf-g++ -O2 -fPIC -march=armv8-a+crc+crypto -mtp=soft -specs=$L/switch.specs -I$L/include \
    tests/native/gm_runner.cpp -L$L/lib -lnx -o "$out/gm_runner.elf"
/opt/devkitpro/tools/bin/elf2nso "$out/gm_runner.elf" "$out/gm/main.nso" >/dev/null
cp "$out/gm/main.nso" "$out/gm_nowin/main.nso"
python3 tests/make_test_gamewin.py "$out/gm/game.win"
bash ../tools/cxx.sh -std=c++17 -O2 -Wall -Wextra -Isource tests/hook_cli.cpp source/hook.cpp source/deduce.cpp source/level5.cpp source/gmvm.cpp source/json.cpp source/il2cpp.cpp source/analyzer.cpp \
    source/reflist.cpp source/nso.cpp -o "$out/hook_cli"
fail=0
"$out/hook_cli" "$out/num.nso" native "$out/num" FAKE fake > "$out/num.txt" 2>&1 || true
grep -q "hook Achievements::Unlock(number) at .* (w1)" "$out/num.txt" || { echo "FAIL: Achievements::Unlock(int) not hooked"; cat "$out/num.txt"; fail=1; }
# No unlock symbol (UnlockByName doesn't say achievement): the list's ids, passed as strings, lead to it.
"$out/hook_cli" "$out/name.nso" native "$out/name" FAKE fake tests/native/list.txt > "$out/name.txt" 2>&1 || true
grep -q "3 of 3 known ids are strings in main" "$out/name.txt" || { echo "FAIL: ids not found as strings"; cat "$out/name.txt"; fail=1; }
grep -q "^hook sub_.*(id string) at .* (w0)" "$out/name.txt" || { echo "FAIL: UnlockByName not hooked"; cat "$out/name.txt"; fail=1; }
# Six ids passed to one function from one place: hooked for a switch or a chain of ifs, not when they are all passed in a
# row (the achievement list being built at startup).
for v in build switch ifs; do
    "$out/hook_cli" "$out/list_$v.nso" native "$out/list_$v" FAKE fake tests/native/list_six.txt > "$out/list_$v.txt" 2>&1 || true
done
grep -q "left out .*(6 ids in x0.*always called for one id after the other" "$out/list_build.txt" && ! grep -q "^hook " "$out/list_build.txt" ||
    { echo "FAIL (list build): taken as an unlock"; cat "$out/list_build.txt"; fail=1; }
for v in switch ifs; do
    grep -q "^hook sub_.*(id string) at .* (w0)" "$out/list_$v.txt" || { echo "FAIL (list $v): not hooked"; cat "$out/list_$v.txt"; fail=1; }
done
# A PS4 port: the trophy function the game still calls is hooked, the PS5 one nothing calls is reported as disabled.
"$out/hook_cli" "$out/ps4.nso" native "$out/ps4" FAKE fake > "$out/ps4.txt" 2>&1 || true
grep -q "kept PS4Trophies::UnlockTrophy: another platform's unlock, called by Progress::Finish" "$out/ps4.txt" ||
    { echo "FAIL: PS4Trophies::UnlockTrophy not kept"; cat "$out/ps4.txt"; fail=1; }
grep -q "hook PS4Trophies::UnlockTrophy(number) at .* (w1)" "$out/ps4.txt" || { echo "FAIL: PS4 trophy not hooked"; cat "$out/ps4.txt"; fail=1; }
grep -q "left out PS5Trophies::UnlockTrophy: another platform's unlock, disabled on Switch" "$out/ps4.txt" ||
    { echo "FAIL: PS5 trophy not reported as disabled"; cat "$out/ps4.txt"; fail=1; }
grep -q "^hook " "$out/num.txt" && ! grep -q "ShowText" "$out/name.txt" || true
# The other platforms' C APIs, still called by the game: Epic EOS (options struct in x1), Xbox (id in x2,
# percentage in w3, only at 100%), and a plain C unlock_achievement whose callers pass a name. All three hook.
"$out/hook_cli" "$out/plat.nso" native "$out/plat" FAKE fake tests/native/list.txt > "$out/plat.txt" 2>&1 || true
for want in "kept EOS_Achievements_UnlockAchievements: another platform's unlock" \
            "kept XblAchievementsUpdateAchievementAsync: another platform's unlock" \
            "candidate XblAchievementsUpdateAchievementAsync(name) at .* (symbol, x2, only at 100%" \
            "^hook unlock_achievement(name) at .* (w0)" \
            "^hook EOS_Achievements_UnlockAchievements(achievement ids) at .* (w1)" \
            "^hook XblAchievementsUpdateAchievementAsync(name) at .* (w2)" \
            "check patch structure: ok"; do
    grep -q "$want" "$out/plat.txt" || { echo "FAIL (platforms): $want"; cat "$out/plat.txt"; fail=1; }
done
# The platforms' rules only add: a game whose own Achievements::Unlock(int) hooks keeps exactly that hook.
"$out/hook_cli" "$out/both.nso" native "$out/both" FAKE fake tests/native/list.txt > "$out/both.txt" 2>&1 || true
[ "$(grep -c '^hook ' "$out/both.txt")" = 1 ] && grep -q "^hook Achievements::Unlock(number)" "$out/both.txt" ||
    { echo "FAIL: the platforms' rules changed an existing hook"; cat "$out/both.txt"; fail=1; }
# A plain C unlock: constants are its ids; a variable id is not guessed from what the previous call left behind.
for v in cvar cnum; do "$out/hook_cli" "$out/$v.nso" native "$out/$v" FAKE fake > "$out/$v.txt" 2>&1 || true; done
grep -q "^hook unlock_trophy_c(number) at .* (w0)" "$out/cnum.txt" || { echo "FAIL: C unlock by number"; cat "$out/cnum.txt"; fail=1; }
grep -q "left out unlock_trophy_c: a C unlock, but its callers" "$out/cvar.txt" && ! grep -q "^hook " "$out/cvar.txt" ||
    { echo "FAIL: C unlock with a variable id was guessed"; cat "$out/cvar.txt"; fail=1; }
# Sony port, stripped: the main thread's queue (w0) wins over the worker thread's unnamed unlock stub (w2, fallback);
# ids 1..12 from the dispatcher's range check, 13 slots with the Platinum's 0; the patch passes hook::verify.
TS_DIRECT_REPORT=1 "$out/hook_cli" "$out/sony_queue.nso" native "$out/sony_queue" FAKE fake > "$out/sony_queue.txt" 2>&1 || true
for want in "seed \"sceNpTrophyInit\" (Sony trophy API sceNpTrophyInit, not an unlock)" "trophy source file" \
            "left out sceNpTrophyCreateContext stub at main+.*: setup or teardown API" \
            "candidate sceNpTrophyUnlockTrophy-shaped stub sub_.* (number id in w2, called by main+.* with x3 = a stack slot set to -1" \
            "fallback (not hooked) sceNpTrophyUnlockTrophy-shaped stub sub_.*(number) at main+.* (w2)" \
            "ids 1..12 seen" "13 slots (TROPHY_0..12)" "id 0 is never passed, it is the Platinum" \
            "check patch structure: ok" "direct report: routine at" "^hook trophy unlock queue sub_.*(number) at .* (w0)"; do
    grep -q "$want" "$out/sony_queue.txt" || { echo "FAIL (sony queue): $want"; cat "$out/sony_queue.txt"; fail=1; }
done
# The same with a list: numbered 0..12 it holds the Platinum already, so 13 slots (one more was a trophy that doesn't
# exist, "Achievement 50" in Persona 4 Golden); numbered 1..13 the Platinum's 0 comes on top.
for n in 0 1; do
    i=$n; : > "$out/sony_list$n.txt"
    while [ $i -lt $((n + 13)) ]; do printf 'ACHIEVEMENT_%03d | Name %d | What to do\n' $i $i >> "$out/sony_list$n.txt"; i=$((i + 1)); done
    "$out/hook_cli" "$out/sony_queue.nso" native "$out/sony_list$n" FAKE fake "$out/sony_list$n.txt" > "$out/sony_l$n.txt" 2>&1 || true
    grep -q "13 in the list: $((n + 13)) slots" "$out/sony_l$n.txt" || { echo "FAIL (sony list from $n): slots"; cat "$out/sony_l$n.txt"; fail=1; }
done
# A named unlock stub the game calls, id in w2.
"$out/hook_cli" "$out/sony_direct.nso" native "$out/sony_direct" FAKE fake > "$out/sony_direct.txt" 2>&1 || true
for want in "candidate sceNpTrophyUnlockTrophy at .* (number id in w2, named stub, 1 live call(s)" "check patch structure: ok" \
            "^hook sceNpTrophyUnlockTrophy(number) at .* (w2)"; do
    grep -q "$want" "$out/sony_direct.txt" || { echo "FAIL (sony direct): $want"; cat "$out/sony_direct.txt"; fail=1; }
done
# Negative: an unlock stub nothing calls, a query stub called like an unlock, look-alike strings: no hook.
# PS4 spelling: the stub logs libSceNpTrophyUnlockTrophy, same API, same w2 id.
"$out/hook_cli" "$out/sony_lib.nso" native "$out/sony_lib" FAKE fake > "$out/sony_lib.txt" 2>&1 || true
for want in "seed \"libSceNpTrophyUnlockTrophy: not implemented\" (Sony trophy API sceNpTrophyUnlockTrophy, unlock)" \
            "^hook sceNpTrophyUnlockTrophy(number) at .* (w2)"; do
    grep -q "$want" "$out/sony_lib.txt" || { echo "FAIL (sony lib): $want"; cat "$out/sony_lib.txt"; fail=1; }
done
"$out/hook_cli" "$out/sony_dead.nso" native "$out/sony_dead" FAKE fake > "$out/sony_dead.txt" 2>&1 || true
for want in "left out sceNpTrophyUnlockTrophy stub at main+.*: disabled on Switch (nothing calls it)" \
            "left out sceNpTrophyGetTrophyInfo stub at main+.*: a query API" "^no hook: "; do
    grep -q "$want" "$out/sony_dead.txt" || { echo "FAIL (sony dead): $want"; cat "$out/sony_dead.txt"; fail=1; }
done
! grep -qi "atrophy\|^hook \|Trophy unlocked" "$out/sony_dead.txt" || { echo "FAIL (sony dead): hooked, or a look-alike string taken as a seed"; cat "$out/sony_dead.txt"; fail=1; }
# A stripped game that logs its own unlocks: the logged number leads to the function's parameter (w2), its range check
# gives the 12 numbers; with a list numbered the same way every one is named.
"$out/hook_cli" "$out/log_unlock.nso" native "$out/log_unlock" FAKE fake > "$out/log_unlock.txt" 2>&1 || true
for want in "unlock log text \"Achievement %d unlocked.\" at main+.*: 1 code ref" \
            "candidate the function at main+.* with its number in w2, 2 call(s), numbers 0..11 (its range check)" \
            "hooked 1 function(s), 12 achievements" "check patch structure: ok" "^hook sub_.*(number) at .* (w2)"; do
    grep -q "$want" "$out/log_unlock.txt" || { echo "FAIL (log text): $want"; cat "$out/log_unlock.txt"; fail=1; }
done
! grep -q "log text .*guest" "$out/log_unlock.txt" || { echo "FAIL (log text): the guest line was taken as an unlock"; fail=1; }
# Negative: a count, a failure, points, a number from memory, a function nothing calls: no hook.
"$out/hook_cli" "$out/log_dead.nso" native "$out/log_dead" FAKE fake > "$out/log_dead.txt" 2>&1 || true
for want in "that logs an unlock: the number it logs isn't one of its arguments" "that logs an unlock: nothing calls it on Switch" "^no hook: "; do
    grep -q "$want" "$out/log_dead.txt" || { echo "FAIL (log text dead): $want"; cat "$out/log_dead.txt"; fail=1; }
done
! grep -q "log text .*\(achievements\|Failed\|points\)" "$out/log_dead.txt" || { echo "FAIL (log text dead): a look-alike text was read"; cat "$out/log_dead.txt"; fail=1; }
# Unreal, functions registered by code: UnlockAchievement(.., FName) hooked at its own entry; emptied or without a name
# parameter: no hook.
for v in code dead object; do
    "$out/hook_cli" "$out/ue_$v.nso" - "$out/ue_$v" FAKE fake tests/native/list_ue.txt > "$out/ue_$v.txt" 2>&1 || true
done
for want in "candidate UnlockAchievement(Achievement) at .* x2 = the name" "name pool's blocks at main+.*(3 of 3" \
            "check patch structure: ok" "^hook UnlockAchievement(Achievement) at .* (w2)" "^2 achievements of names (Unreal FName)"; do
    grep -q "$want" "$out/ue_code.txt" || { echo "FAIL (Unreal names): $want"; cat "$out/ue_code.txt"; fail=1; }
done
grep -q "left out UnlockAchievement(Achievement) at .*: it does nothing on Switch" "$out/ue_dead.txt" || { echo "FAIL (Unreal emptied)"; cat "$out/ue_dead.txt"; fail=1; }
! grep -q "^hook Unlock.*(Achievement)" "$out/ue_dead.txt" "$out/ue_object.txt" || { echo "FAIL (Unreal): hooked an emptied or nameless function"; cat "$out/ue_object.txt"; fail=1; }
# The MAGES. script engine: command 0x2F hooked at its own call (the menu's call to the same function stays out), named
# by a list that starts with the trophy for all the others; another list leaves numbers.
for v in empty live other; do
    "$out/hook_cli" "$out/mages_$v.nso" native "$out/mages_$v" FAKE fake tests/native/list_mages.txt > "$out/mages_$v.txt" 2>&1 || true
done
for v in empty live; do
    for want in "candidate script command 0x2F of the table at main+.*its number in w0 at the call main+" "check patch structure: ok" \
                "hooked 1 function(s), 6 achievements" "^hook script command achievement at main+.*(number) at .* (w0)" "3 CLEAR_A .*Ending A"; do
        grep -q "$want" "$out/mages_$v.txt" || { echo "FAIL (mages $v): $want"; cat "$out/mages_$v.txt"; fail=1; }
    done
done
grep -q "candidate .*emptied on Switch" "$out/mages_empty.txt" && ! grep -q "emptied on Switch" "$out/mages_live.txt" ||
    { echo "FAIL (mages): emptied or not"; fail=1; }
"$out/hook_cli" "$out/mages_empty.nso" native "$out/mages_six" FAKE fake tests/native/list_six.txt > "$out/mages_six.txt" 2>&1 || true
grep -q "numbers without names" "$out/mages_six.txt" && grep -q "^hook " "$out/mages_six.txt" && ! grep -q "[0-9] ACH_" "$out/mages_six.txt" ||
    { echo "FAIL (mages): named by a list in another order"; cat "$out/mages_six.txt"; fail=1; }
grep -q 'left out script command 0x2F of the table .*: not "type 1, one number, one call"' "$out/mages_other.txt" && ! grep -q "^hook " "$out/mages_other.txt" ||
    { echo "FAIL (mages other): hooked, or not seen"; cat "$out/mages_other.txt"; fail=1; }
# RE Engine: the method named after awards that sets a bit by number, found by the names in the type database; the game's
# own count gives how many there are. Not one that clears, that nothing calls, or that isn't named after awards.
for v in awards dead other version; do
    "$out/hook_cli" "$out/re_$v.nso" native "$out/re_$v" FAKE fake > "$out/re_$v.txt" 2>&1 || true
done
for want in "RE Engine: 2 method(s) named after awards" "candidate RecordManager::updateAwardUnlock at" "the game counts 40 of them; hooked 1 place(s)" \
            "check patch structure: ok" "^hook RecordManager::updateAwardUnlock(number) at"; do
    grep -q "$want" "$out/re_awards.txt" || { echo "FAIL (RE Engine): $want"; cat "$out/re_awards.txt"; fail=1; }
done
grep -q "left out RecordManager::updateAwardUnlock: nothing calls it on Switch" "$out/re_dead.txt" || { echo "FAIL (RE Engine dead)"; cat "$out/re_dead.txt"; fail=1; }
grep -q "why it didn't work: FAILED, this is an RE Engine game and its method names were read" "$out/re_other.txt" || { echo "FAIL (RE Engine other)"; cat "$out/re_other.txt"; fail=1; }
grep -q "why it didn't work: FAILED, RE Engine type database version 99 isn't supported" "$out/re_version.txt" || { echo "FAIL (RE Engine version)"; cat "$out/re_version.txt"; fail=1; }
! grep -q "^hook " "$out/re_dead.txt" "$out/re_other.txt" "$out/re_version.txt" || { echo "FAIL (RE Engine): a look-alike was hooked"; fail=1; }
# The game's own list, set by number: hooked where the entry is stored, named by the table main builds in the list's order.
# A table kept as data names them in any order; one built in another order gives numbers without names. Achievements kept as
# bits too. Not a progress, not a function that only asks, not without a table.
for v in saved order data bits none count ask; do
    "$out/hook_cli" "$out/own_$v.nso" native "$out/own_$v" FAKE fake tests/native/list_own.txt > "$out/own_$v.txt" 2>&1 || true
done
for want in "its own table of achievements: 12 of 12 ids, in the list's order" "(1[12] of the 12 numbers in w0, 12 calls): sets the game's own entry" \
            "counted when w" "check patch structure: ok" "^hook own unlock at main+.*(number) at" "^12 achievements"; do
    grep -q "$want" "$out/own_saved.txt" || { echo "FAIL (own list): $want"; cat "$out/own_saved.txt"; fail=1; }
done
for v in order data bits; do
    grep -q "^hook own unlock at main+.*(number) at" "$out/own_$v.txt" && grep -q "check patch structure: ok" "$out/own_$v.txt" || { echo "FAIL (own list $v): not hooked"; cat "$out/own_$v.txt"; fail=1; }
done
grep -q "12 achievements, 0 named" "$out/own_order.txt" || { echo "FAIL (own list order): named by a guess"; cat "$out/own_order.txt"; fail=1; }
grep -q "12 achievements, 12 named" "$out/own_data.txt" && grep -A8 '"id": "lopsided"' "$out"/own_data/switch/TrophyNX/games/FAKE.json | grep -q '"_enum_value": 0' || { echo "FAIL (own list data): names"; cat "$out/own_data.txt"; find "$out/own_data"; fail=1; }
! grep -q "^hook own unlock" "$out/own_none.txt" "$out/own_count.txt" "$out/own_ask.txt" || { echo "FAIL (own list): a look-alike was hooked"; fail=1; }
for v in count ask; do
    grep -q "it doesn't mark an entry by number" "$out/own_$v.txt" || { echo "FAIL (own list $v)"; cat "$out/own_$v.txt"; fail=1; }
done
# An unlock(number, value) the port emptied but still calls: hooked, with the names and targets of the table the game
# builds; without one, only for the calls that pass -1. Not one that works, nor an emptied function without any -1.
for v in table plain works log; do
    "$out/hook_cli" "$out/emptied_$v.nso" native "$out/emptied_$v" FAKE fake > "$out/emptied_$v.txt" 2>&1 || true
done
for want in "4 call(s) still pass it a number (4 different ones) and a value" "table of 6 achievements" "check patch structure: ok" \
            "^hook emptied unlock at main+.*(number, value) at .* (w1)" "^6 achievements"; do
    grep -q "$want" "$out/emptied_table.txt" || { echo "FAIL (emptied table): $want"; cat "$out/emptied_table.txt"; fail=1; }
done
grep -q "only calls that unlock outright count" "$out/emptied_plain.txt" && grep -q "^hook emptied unlock" "$out/emptied_plain.txt" ||
    { echo "FAIL (emptied plain)"; cat "$out/emptied_plain.txt"; fail=1; }
! grep -q "^hook \|candidate emptied" "$out/emptied_works.txt" "$out/emptied_log.txt" || { echo "FAIL (emptied): a look-alike was hooked"; fail=1; }
# Limits: too little memory or time stops the search, with the reason and what to do.
TS_LIMIT_MB=8 "$out/hook_cli" "$out/re_awards.nso" native "$out/re_mb" FAKE fake > "$out/re_mb.txt" 2>&1 || true
TS_LIMIT_SECONDS=0.000001 "$out/hook_cli" "$out/re_awards.nso" native "$out/re_sec" FAKE fake > "$out/re_sec.txt" 2>&1 || true
grep -q "^no hook: not enough memory" "$out/re_mb.txt" && grep -q "what you can do: FAILED, start TrophyNX from a game" "$out/re_mb.txt" ||
    { echo "FAIL (limits): memory"; cat "$out/re_mb.txt"; fail=1; }
grep -q "^no hook: stopped after" "$out/re_sec.txt" && grep -q "why it didn't work: FAILED, stopped after" "$out/re_sec.txt" ||
    { echo "FAIL (limits): time"; cat "$out/re_sec.txt"; fail=1; }
# GameMaker bytecode: game.win's trophy_unlock (script 2) hooked at the runner's script entry, found from DoCall.
"$out/hook_cli" "$out/gm/main.nso" gamemaker "$out/gm/out" FAKE fake > "$out/gm.txt" 2>&1 || true
for want in "game.win: left out script achievement_get_state" \
            "game.win: script trophy_unlock (number 2): 3 call(s) with a string, 2 id(s)" \
            "VM runner: Script_Data at main+.* (scripts through the GOT slot main+.*, array at +8), script entry at main+" \
            "hooked trophy_unlock (script 2, bytecode 16) by name: 2 names from 3 call site(s) in game.win" \
            "check patch structure: ok" "^hook gml_Script_trophy_unlock(name) via the VM's script entry at"; do
    grep -q "$want" "$out/gm.txt" || { echo "FAIL (gamemaker vm): $want"; cat "$out/gm.txt"; fail=1; }
done
"$out/hook_cli" "$out/gm_nowin/main.nso" gamemaker "$out/gm_nowin/out" FAKE fake > "$out/gm_nowin.txt" 2>&1 || true
grep -q "bytecode games need game.win's scripts" "$out/gm_nowin.txt" || { echo "FAIL (gamemaker vm): no game.win"; cat "$out/gm_nowin.txt"; fail=1; }
# SHOW=1: print the Sony logs too
[ -n "$SHOW" ] && grep -h -E "seed|Sony|stub|candidate|left out|fallback|^hook|no hook|slots" "$out"/sony_*.txt
[ $fail = 0 ] && echo "native: all checks passed"
exit $fail
