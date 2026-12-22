#!/usr/bin/env bash
# g++ for the tests, faster: every source becomes its own object, compiled in parallel, and an object already built
# with the same flags is used again. "g++ a.cpp b.cpp -o t" compiles everything from scratch, on one core.
#
#   bash tools/cxx.sh -std=gnu++17 -Iinclude a.cpp b.cpp -x c c.c -lz -o t      same arguments as g++
#
# Sourced (host/test/run_tests.sh): cxx_add <the same arguments> for each program, then cxx_build builds them all.
#
#   CXX_OBJ=<dir>   keeps the objects there for the next programs. Headers are not checked: start with an empty folder.
#                   Without it, objects go to a temporary folder, removed at the end.
#   JOBS=<n>        compilers at once (default: one per core, 4 at most: memory)
CXX_JOBS=()       # compile commands, one line of shell each
CXX_LINKS=()      # link commands
declare -A CXX_SEEN=()

cxx_quote() { printf '%q ' "$@"; }

cxx_add() {
    local flags=() objs=() libs=() srcs=() langs=() out= lang= i
    while [ $# -gt 0 ]; do
        case "$1" in
            -o) out=$2; shift ;;
            -x) lang=$2; shift ;;
            -idirafter|-include|-isystem) flags+=("$1" "$2"); shift ;;
            -l*|-L*|-Wl,*|*.a|*.o|*.so|*.so.*) libs+=("$1") ;;
            -*) flags+=("$1") ;;
            *) srcs+=("$1"); langs+=("$lang") ;;
        esac
        shift
    done
    [ -n "$out" ] || { echo "cxx.sh: no -o <program>" >&2; return 2; }
    # the order of the flags only matters for the include folders: the same set of flags = the same objects
    local inc=() opt=() f
    for f in "${flags[@]}"; do case "$f" in -g|-fno-exceptions|-fsanitize=*|-fno-sanitize-recover=*) opt+=("$f") ;; *) inc+=("$f") ;; esac; done
    if [ ${#opt[@]} -gt 0 ]; then mapfile -t opt < <(printf '%s\n' "${opt[@]}" | LC_ALL=C sort -u); fi
    flags=("${opt[@]}" "${inc[@]}")
    local key; key=$(cxx_quote "$PWD" "${CXX:-g++}" "${flags[@]}" | cksum | tr ' ' _)
    mkdir -p "$CXX_DIR/$key"
    for i in "${!srcs[@]}"; do
        local s=${srcs[$i]} l=${langs[$i]} x=()
        [ -n "$l" ] && x=(-x "$l")
        local o="$CXX_DIR/$key/${s//\//_}$l.o"
        objs+=("$o")
        [ -n "${CXX_SEEN[$o]:-}" ] && continue
        CXX_SEEN[$o]=1
        # written under another name first: a stopped compiler leaves no half object behind
        [ -f "$o" ] || CXX_JOBS+=("$(cxx_quote ${CXX:-g++} "${flags[@]}" "${x[@]}" -c "$s" -o "$o.tmp")&& mv $(cxx_quote "$o.tmp" "$o")")
    done
    CXX_LINKS+=("$(cxx_quote ${CXX:-g++} "${flags[@]}" "${objs[@]}" "${libs[@]}" -o "$out")")
}

cxx_parallel() {   # <command lines...>: all of them, each one's messages in one piece; fails when one fails
    [ $# -gt 0 ] || return 0
    local n=${JOBS:-$(nproc 2>/dev/null || echo 2)}
    if [ -z "${JOBS:-}" ] && [ "$n" -gt 4 ]; then n=4; fi
    printf '%s\0' "$@" | xargs -0 -P "$n" -n 1 bash -c 'm=$(eval "$1" 2>&1); r=$?; [ -z "$m" ] || printf "%s\n" "$m"; [ $r = 0 ] || { echo "FAILED: $1"; exit 1; }' _
}

cxx_build() {
    local r=0
    cxx_parallel "${CXX_JOBS[@]}" && cxx_parallel "${CXX_LINKS[@]}" || r=1
    CXX_JOBS=(); CXX_LINKS=()
    return $r
}

if [ -n "${CXX_OBJ:-}" ]; then CXX_DIR=$CXX_OBJ; mkdir -p "$CXX_DIR"
else CXX_DIR=$(mktemp -d); trap 'rm -rf "$CXX_DIR"' EXIT; fi

if [ "${BASH_SOURCE[0]}" = "$0" ]; then
    set -euo pipefail
    cxx_add "$@"
    cxx_build
fi
