#!/usr/bin/env python3
"""Checks the support status of the achievement lists (docs/custom-achievements.md#support-status).

  python3 tools/release/check_support.py [romfs]

- romfs/games/<TITLEID>.json, key "support" (optional):
    status   "tested" | "needs_testing" | "in_progress"
    tested   [{"evidence": "issue #N: ...", "version": "1.2.0", "date": "YYYY-MM-DD"}]   evidence is required
    limits   known compatibility limits, ref  where the work is tracked
  "tested" needs at least one entry with evidence, and a list that reads the save (not a play-time set).
- romfs/support.json: games WITHOUT a list, {"games": {"<TITLEID>": {"name", "status": "requested" | "in_progress", "ref"}}}.
  A game that has a list keeps its status in its own file instead.
- "hooks" in the same file: games Scout can hook, {"<TITLEID>": {"name", "status": "works" | "untested", "count", "evidence"}}.
  "works" (seen on a real console) needs its evidence.
- docs/games.md must be up to date (tools/release/games_table.py).
Exit code 1 on any error.
"""
import glob, json, os, re, sys

import games_table

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
DEF_STATUS = {"tested", "needs_testing", "in_progress"}
INDEX_STATUS = {"requested", "in_progress"}
DEF_KEYS = {"status", "tested", "limits", "ref"}
TEST_KEYS = {"evidence", "version", "date"}
INDEX_KEYS = {"name", "status", "ref", "limits"}
DATE = re.compile(r"\d{4}-\d{2}-\d{2}$")
TID = re.compile(r"[0-9A-F]{16}$")


def check_strings(where, obj, keys, errors):
    for k in keys:
        if k in obj and not isinstance(obj[k], str):
            errors.append(f"{where}: \"{k}\" must be a string")


def check_def(name, d, errors):
    s = d.get("support")
    if s is None:
        return None
    where = f"{name} support"
    if not isinstance(s, dict):
        errors.append(f"{where}: must be an object")
        return None
    for k in s:
        if k not in DEF_KEYS:
            errors.append(f"{where}: unknown key \"{k}\" (expected {', '.join(sorted(DEF_KEYS))})")
    check_strings(where, s, ("status", "limits", "ref"), errors)
    status = s.get("status", "")
    if status not in DEF_STATUS:
        errors.append(f"{where}: status \"{status}\" must be one of {', '.join(sorted(DEF_STATUS))}"
                      + (" (\"requested\" is for romfs/support.json: games without a list)" if status == "requested" else ""))
    tested = s.get("tested", [])
    if not isinstance(tested, list):
        errors.append(f"{where}: \"tested\" must be a list")
        tested = []
    with_evidence = 0
    for i, t in enumerate(tested):
        tw = f"{where} tested[{i}]"
        if not isinstance(t, dict):
            errors.append(f"{tw}: must be an object")
            continue
        for k in t:
            if k not in TEST_KEYS:
                errors.append(f"{tw}: unknown key \"{k}\" (expected {', '.join(sorted(TEST_KEYS))})")
        check_strings(tw, t, TEST_KEYS, errors)
        if not str(t.get("evidence", "")).strip():
            errors.append(f"{tw}: \"evidence\" is required (the issue / PR / report that confirms it)")
        else:
            with_evidence += 1
        if t.get("date") and not DATE.match(str(t["date"])):
            errors.append(f"{tw}: date \"{t['date']}\" must be YYYY-MM-DD")
    if status == "tested":
        if not with_evidence:
            errors.append(f"{where}: \"tested\" needs at least one confirmation with its evidence in \"tested\"")
        if not d.get("reader"):
            errors.append(f"{where}: a play-time set (reader \"\") can't be \"tested\": there is no save to verify")
    return status


def main():
    romfs = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "romfs")
    errors, counts, defined = [], {}, set()
    for path in sorted(glob.glob(os.path.join(romfs, "games", "*.json"))):
        name = os.path.basename(path)
        with open(path, encoding="utf-8") as f:
            d = json.load(f)
        defined.add(str(d.get("title_id", "")).upper())
        tid = str(d.get("title_id", "")).upper()
        if tid + ".json" != name.upper().replace(".JSON", ".json"):
            errors.append(f"{name}: the file name and title_id ({tid}) differ")
        if TID.match(tid) and tid.startswith("01") and int(tid, 16) & 0x1FFF:
            errors.append(f"{name}: {tid} is not a game's ID (an update or DLC ID?): the console never reports it")
        for a in d.get("achievements", []):
            r = a.get("rule", {})
            if r.get("type") == "flag" and str(r.get("path", "")).endswith("[=0]") and "equals" not in r:
                errors.append(f"{name} {a.get('id')}: a [=0] flag has the value 0 and never unlocks: add \"equals\": 0")
        status = check_def(name, d, errors)
        key = status or ("needs_testing (default)" if d.get("reader") else "play-time set")
        counts[key] = counts.get(key, 0) + 1
    index_path = os.path.join(romfs, "support.json")
    if os.path.exists(index_path):
        with open(index_path, encoding="utf-8") as f:
            idx = json.load(f)
        games = idx.get("games", {})
        if not isinstance(games, dict):
            errors.append("support.json: \"games\" must be an object")
            games = {}
        for tid, e in games.items():
            where = f"support.json {tid}"
            if not TID.match(tid):
                errors.append(f"{where}: not a title ID (16 upper-case hex digits)")
            if not isinstance(e, dict):
                errors.append(f"{where}: must be an object")
                continue
            for k in e:
                if k not in INDEX_KEYS:
                    errors.append(f"{where}: unknown key \"{k}\" (expected {', '.join(sorted(INDEX_KEYS))})")
            check_strings(where, e, INDEX_KEYS, errors)
            if e.get("status") not in INDEX_STATUS:
                errors.append(f"{where}: status must be one of {', '.join(sorted(INDEX_STATUS))}")
            for k in ("name", "ref"):
                if not str(e.get(k, "")).strip():
                    errors.append(f"{where}: \"{k}\" is required")
            if tid.upper() in defined:
                errors.append(f"{where}: this game has a list in romfs/games: put its \"support\" there instead")
            counts["index " + str(e.get("status"))] = counts.get("index " + str(e.get("status")), 0) + 1
        for tid, e in idx.get("hooks", {}).items():
            where = f"support.json hooks {tid}"
            if not TID.match(tid) or not isinstance(e, dict):
                errors.append(f"{where}: needs a title ID (16 upper-case hex digits) and an object")
                continue
            if set(e) - {"name", "status", "count", "evidence"}:
                errors.append(f"{where}: unknown key")
            if not e.get("name") or e.get("status") not in ("works", "untested") or not isinstance(e.get("count", 0), int):
                errors.append(f"{where}: needs \"name\" and \"status\" (works or untested); \"count\" is a number")
            if e.get("status") == "works" and not e.get("evidence"):
                errors.append(f"{where}: \"works\" needs its \"evidence\"")
            counts["hook " + str(e.get("status"))] = counts.get("hook " + str(e.get("status")), 0) + 1
    if len(sys.argv) < 2 and not games_table.up_to_date():
        errors.append("docs/games.md is out of date: run python3 tools/release/games_table.py")
    for e in errors:
        print("error:", e)
    print("support:", ", ".join(f"{k} {v}" for k, v in sorted(counts.items())))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
