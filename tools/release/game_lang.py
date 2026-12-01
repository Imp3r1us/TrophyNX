#!/usr/bin/env python3
"""Translations of the game achievement lists (names and descriptions), one small file per game and language:

    romfs/lang/games/<code>/<TITLEID>.json   {"<achievement id>": {"name": "...", "desc": "..."}, ...}

  python3 tools/release/game_lang.py template <TITLEID> <code>   a file to translate, filled with the English texts
  python3 tools/release/game_lang.py import <list.json> <code>   turns a whole translated list (the same JSON as
                                                                 romfs/games/<TITLEID>.json, texts translated) into that file
  python3 tools/release/game_lang.py check                       validates every file, shows what is still untranslated

Only "name" and "desc" are read, by achievement id. Rules, points and ids always come from romfs/games, so a
translation can never change how an achievement unlocks. A missing id or text shows the English one.
"""
import glob, json, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
GAMES = os.path.join(ROOT, "romfs", "games")
LANG = os.path.join(ROOT, "romfs", "lang")


def load(path):
    with open(path, "rb") as f:
        return json.loads(f.read().decode("utf-8-sig"))


def game_list(tid):
    path = os.path.join(GAMES, tid + ".json")
    if not os.path.exists(path):
        sys.exit("no list for %s in romfs/games" % tid)
    return load(path)


def out_path(tid, code):
    if not re.fullmatch(r"[a-z]{2,3}(-[A-Za-z0-9]+)?", code) or code == "en":
        sys.exit("language code: two or three letters, not 'en' (English is the list itself)")
    return os.path.join(LANG, "games", code, tid + ".json")


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("{\n")
        items = list(data.items())
        for i, (k, v) in enumerate(items):
            f.write('  %s: %s%s\n' % (json.dumps(k), json.dumps(v, ensure_ascii=False), "," if i < len(items) - 1 else ""))
        f.write("}\n")


def cmd_template(tid, code):
    tid = tid.upper()
    lst = game_list(tid)
    path = out_path(tid, code)
    if os.path.exists(path):
        sys.exit("%s already exists: edit it (or delete it to start again)" % os.path.relpath(path, ROOT))
    write(path, {a["id"]: {"name": a["name"], "desc": a.get("desc", "")} for a in lst["achievements"]})
    print("wrote", os.path.relpath(path, ROOT), "- translate the values, keep the ids")


def cmd_import(src, code):
    data = load(src)
    tid = str(data.get("title_id", "")).upper()
    lst = game_list(tid)
    english = {a["id"]: a for a in lst["achievements"]}
    out = {}
    for a in data.get("achievements", []):
        if a["id"] not in english:
            print("skipped: %s is not an achievement of the list (new achievements go through an achievement-list issue)" % a["id"])
            continue
        out[a["id"]] = {"name": a["name"], "desc": a.get("desc", "")}
        if a.get("rule") != english[a["id"]].get("rule") or a.get("points") != english[a["id"]].get("points"):
            print("note: %s has other rules/points than the list; they are ignored" % a["id"])
    path = out_path(tid, code)
    write(path, out)
    print("wrote %s (%d of %d achievements)" % (os.path.relpath(path, ROOT), len(out), len(english)))


def cmd_check():
    errors = 0
    files = sorted(glob.glob(os.path.join(LANG, "games", "*", "*.json")))
    for path in files:
        rel = os.path.relpath(path, ROOT).replace("\\", "/")
        tid = os.path.splitext(os.path.basename(path))[0]
        try:
            tr = load(path)
        except ValueError as e:
            print("%s: invalid JSON (%s)" % (rel, e)); errors += 1; continue
        if not re.fullmatch(r"[0-9A-F]{16}", tid) or not os.path.exists(os.path.join(GAMES, tid + ".json")):
            print("%s: no list romfs/games/%s.json (the file name is the title id, upper case)" % (rel, tid)); errors += 1; continue
        english = {a["id"]: a for a in game_list(tid)["achievements"]}
        for k, v in tr.items():
            if k not in english:
                print("%s: unknown achievement id %r" % (rel, k)); errors += 1
            elif not isinstance(v, dict) or set(v) - {"name", "desc"} or not all(isinstance(x, str) for x in v.values()):
                print("%s: %s must be {\"name\": \"...\", \"desc\": \"...\"}" % (rel, k)); errors += 1
        todo = [k for k in english if k not in tr]
        same = [k for k, v in tr.items() if k in english and isinstance(v, dict) and v.get("name") == english[k]["name"] and v.get("desc", "") == english[k].get("desc", "")]
        print("%s: %d/%d translated%s%s" % (rel, len(tr) - len(same), len(english),
              ", missing: " + ", ".join(todo) if todo else "", ", still English: " + ", ".join(same) if same else ""))
    print("%d file(s), %d problem(s)" % (len(files), errors))
    return 1 if errors else 0


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[:1] == ["template"] and len(a) == 3: cmd_template(a[1], a[2])
    elif a[:1] == ["import"] and len(a) == 3: cmd_import(a[1], a[2])
    elif a[:1] == ["check"] and len(a) == 1: sys.exit(cmd_check())
    else: sys.exit(__doc__)
