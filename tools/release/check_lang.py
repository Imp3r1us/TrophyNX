#!/usr/bin/env python3
"""Checks that the language keys used by the C++ code and romfs/lang/en.json agree.

  python3 tools/release/check_lang.py

- every key the code asks for (TR("..."), i18n::fmt/plural/tr, key tables) must exist in en.json;
- every key of en.json must be used somewhere (so dead texts do not pile up).
fr/es having the same keys and {placeholders} as en is checked by host/test/test_i18n.cpp.
"""
import glob, json, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
SOURCES = ["source/*.cpp", "source/ui/*.cpp", "source/formats/*.cpp", "include/*.h", "sysmodule/source/*.cpp", "sysmodule/include/*.h", "overlay/source/*.cpp"]
# keys without a dot, and key families built in a loop ("date.month.1".. via a table of names is matched literally)
BARE = {"overview", "pts"}
# scout.tool. / scout.check. / scout.mem. / hint.mem.: built from the tool, state, page or hint (ui_scouttools.cpp)
DYNAMIC_PREFIXES = ("lang.", "univ.", "scout.tool.", "scout.check.", "scout.mem.", "hint.mem.")   # lang.name / lang.plural: read by i18n.cpp itself; univ.*: built from the ids of universal.json


def main():
    with open(os.path.join(ROOT, "romfs/lang/en.json"), encoding="utf-8") as f:
        en = json.load(f)
    first = {k.split(".")[0] for k in en}
    used = set()
    for pattern in SOURCES:
        for path in glob.glob(os.path.join(ROOT, pattern)):
            if path.endswith("i18n.cpp"):
                continue
            with open(path, encoding="utf-8", errors="ignore") as f:
                text = f.read()
            for lit in re.findall(r'"([A-Za-z_]+(?:\.[A-Za-z_0-9]+)*)"', text):
                if lit in BARE or ("." in lit and lit.split(".")[0] in first):
                    used.add(lit)

    def exists(k):
        return k in en or (k + ".one" in en and k + ".other" in en)

    errors = 0
    for k in sorted(used):
        if not exists(k) and k not in BARE:
            # a literal that merely looks like a key (file names such as "popup.json") is not an error
            if k.split(".")[0] in first and not k.endswith((".h", ".json", ".txt", ".nro", ".nsp", ".flag", ".dat", ".bin", ".wav")):
                print("missing in en.json:", k)
                errors += 1
    if "overview" not in en or "pts" not in en:
        print("missing in en.json: overview / pts")
        errors += 1
    # play-time achievements: "univ.<id>.name/desc" in en.json must be the texts of romfs/universal.json
    with open(os.path.join(ROOT, "romfs/universal.json"), encoding="utf-8") as f:
        uni = json.load(f)
    ids = set()
    for section in uni.values():
        if not isinstance(section, list):
            continue
        for a in section:
            ids.add(a["id"])
            for field in ("name", "desc"):
                if en.get("univ.%s.%s" % (a["id"], field)) != a[field]:
                    print("en.json univ.%s.%s differs from romfs/universal.json" % (a["id"], field))
                    errors += 1
    for k in en:
        if k.startswith("univ.") and k.split(".")[1] not in ids:
            print("no such achievement in romfs/universal.json:", k)
            errors += 1
    for k in sorted(en):
        base = k.rsplit(".", 1)[0] if k.endswith((".one", ".other")) else k
        if k.startswith(DYNAMIC_PREFIXES) or k in used or base in used:
            continue
        print("unused in the code:", k)
        errors += 1
    print("%d keys in en.json, %d used in the code, %d problem(s)" % (len(en), len(used), errors))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
