#!/usr/bin/env python3
"""Seed corpus for host/fuzz/fuzz_readers.cpp: real saves and lists, each prefixed with the byte that picks its reader.

    python3 host/fuzz/make_corpus.py <out dir>

Saves come from tools/savelab/test/fixtures/<reader>/, lists from romfs/games/. Files over 64 KB are cut (the
fuzzer mutates small inputs best); a few hand-written inputs cover readers that have no fixture.
"""
import glob, hashlib, os, sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
MAX = 64 * 1024
# reader byte, as in LLVMFuzzerTestOneInput: fixture folder -> selector
FOLDERS = {"gvas": 2, "nrbf": 3, "xml": 6, "drifter": 7, "rpgmaker": 9, "gamemaker": 10, "es3": 11,
           "theatrhythm": 12, "botw": 13, "balatro": 5}
HAND = {
    0: [b'{"a":{"b":[1,2,3]},"list":[1,2,{"x":true}]}', b'[]', b'{"a":"\\u00e9\\ud83d\\ude00"}'],
    1: [b"BY\x00\x02\x10\x00\x00\x00", b"YB\x02\x00\x00\x00\x00\x10"],
    4: [b"SGB\x00" + bytes(16)],
    5: [b"return { a = { b = { 1, 2 } }, list = { 1 } }"],
    6: [b"<a><b>1</b><list>1</list></a>"],
    8: [b"Kris\n1\n2\n3\n"],
    14: [bytes.fromhex("04030201") + bytes(64)],
}


def main() -> int:
    out = sys.argv[1] if len(sys.argv) > 1 else "corpus"
    os.makedirs(out, exist_ok=True)
    seeds = []
    fx = os.path.join(ROOT, "tools", "savelab", "test", "fixtures")
    for folder, sel in FOLDERS.items():
        for f in sorted(glob.glob(os.path.join(fx, folder, "**", "*"), recursive=True)):
            if os.path.isfile(f) and not f.endswith((".md", ".txt")):
                with open(f, "rb") as h:
                    seeds.append(bytes([sel]) + h.read(MAX))
    for sel, items in HAND.items():
        seeds += [bytes([sel]) + s for s in items]
    for f in sorted(glob.glob(os.path.join(ROOT, "romfs", "games", "*.json"))):
        with open(f, "rb") as h:
            data = h.read()
        if len(data) <= MAX:
            seeds.append(bytes([15]) + data)
    for s in seeds:
        with open(os.path.join(out, hashlib.sha1(s).hexdigest()), "wb") as h:
            h.write(s)
    print(f"{len(seeds)} seeds in {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
