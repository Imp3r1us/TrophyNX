#!/usr/bin/env python3
"""Writes docs/games.md: for every game with a list or a known hook, whether its achievements come from the save or need a
Scout hook. Made from romfs/games/*.json and romfs/support.json; tools/release/check_support.py checks it is up to date.

  python3 tools/release/games_table.py
"""
import glob, json, os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
OUT = os.path.join(ROOT, "docs", "games.md")
PLAY_LOG = {"launches", "playtime_hours", "playtime_minutes", "days_played", "streak_days", "screenshots"}


def load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def build():
    hooks = load(os.path.join(ROOT, "romfs", "support.json")).get("hooks", {})
    save, hook, play = {}, {}, set()
    names = {}
    for path in sorted(glob.glob(os.path.join(ROOT, "romfs", "games", "*.json"))):
        d = load(path)
        tid, name = d["title_id"].upper(), d["name"]
        names[tid] = name
        if d.get("reader"):
            n = sum(a["rule"].get("type") not in PLAY_LOG for a in d["achievements"])
            support = d.get("support") or {}
            old = save.get(name, (0, False, False, ""))
            note = old[3] or support.get("limits", "")
            save[name] = (max(n, old[0]), support.get("status") == "tested" or old[1], tid in hooks or old[2], note.replace("|", "/"))
        elif tid not in hooks:
            play.add(name)
    for tid, h in hooks.items():
        if names.get(tid) not in save:
            hook[names.get(tid, h["name"])] = (h.get("count", 0), h["status"] == "works")
    key = lambda kv: kv[0].casefold()
    out = ["# Games: from your save, or with a hook?", "",
           "<!-- Made by tools/release/games_table.py: don't edit by hand. -->", "",
           "The app says the same on each game's card (**Save** or **Needs a hook**) and page.", "",
           "- **From your save**: nothing to install. TrophyNX reads the game's save, including what you did before.",
           "- **Needs a hook**: the save doesn't show the achievements. Open the game's page, press **Y** (Scout), start the analysis,",
           "  install the hook and restart the game. Most hooks only see what you unlock afterwards. See [scout.md](scout.md).", "",
           "Any game that isn't here still gets play-time achievements, and you can try Scout on it.", "",
           f"## From your save ({len(save)} games)", "",
           "| Game | Achievements | Confirmed by a player | Hook also possible | Good to know |", "|---|---|---|---|---|"]
    out += [f"| {n} | {c} | {'yes' if t else 'not yet'} | {'yes' if h else ''} | {note} |" for n, (c, t, h, note) in sorted(save.items(), key=key)]
    out += ["", f"## Needs a Scout hook ({len(hook)} games)", "",
            "\"Not yet\" means Scout makes the hook on a PC, but nobody has confirmed it on a console: it may not work.", "",
            "| Game | Achievements | Seen working on a console |", "|---|---|---|"]
    out += [f"| {n} | {c or 'not known'} | {'yes' if w else 'not yet'} |" for n, (c, w) in sorted(hook.items(), key=key)]
    out += ["", f"## Play-time achievements only, for now ({len(play)} games)", "",
            "The save can't be read yet and no hook is known.", "", ", ".join(sorted(play, key=str.casefold)) + ".", ""]
    return "\n".join(out)


def up_to_date():
    if not os.path.exists(OUT):
        return False
    with open(OUT, encoding="utf-8") as f:   # universal newlines: a CRLF checkout is fine
        return f.read() == build()


if __name__ == "__main__":
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(build())
    print("written: docs/games.md")
