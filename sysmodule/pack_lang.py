#!/usr/bin/env python3
"""Packs romfs/lang/*.json into sysmodule/data/lang.json for the live module.

One JSON object {"en": {...}, "fr": {...}, ...} with only the keys the module needs (popup texts, Ultrahand toasts):
those starting with "pop.", "mod.", "univ." (play-time achievements) or "lang.". The file stays small because the module keeps it in memory.
Every language file found is packed: adding romfs/lang/<code>.json is all it takes.
"""
import glob, json, os, sys

PREFIXES = ("pop.", "mod.", "lang.", "univ.")


def main(lang_dir: str, dest: str):
    bundle = {}
    for f in sorted(glob.glob(os.path.join(lang_dir, "*.json"))):
        with open(f, "rb") as fh:
            data = json.loads(fh.read().decode("utf-8-sig"))
        bundle[os.path.splitext(os.path.basename(f))[0]] = {k: v for k, v in data.items() if k.startswith(PREFIXES)}
    # English first: it is the fallback
    ordered = {"en": bundle.pop("en")}
    ordered.update(bundle)
    raw = json.dumps(ordered, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    with open(dest, "wb") as fh:
        fh.write(raw)
    print(f"data/lang.json: {len(ordered)} languages, {len(raw)} bytes")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
