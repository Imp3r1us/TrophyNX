#!/usr/bin/env python3
"""Packs romfs/games/*.json into sysmodule/data/games.bin for the live module.

The module keeps this blob in the memory shared by every background module, so it is stored small: each definition
is minified, then LZ4-compressed on its own (the module unpacks only the one it needs).
Per entry: "<file name>\n" + u32 raw size + u32 packed size (little endian) + LZ4 block.
"""
import glob, json, os, struct, sys


def lz4_block(src: bytes) -> bytes:
    n = len(src)
    out = bytearray()
    table = {}
    anchor = i = 0
    limit = n - 12   # a match must start at least 12 bytes before the end; the last 5 bytes stay literals

    def seq(lits: bytes, mlen: int, off: int):
        tok = min(len(lits), 15) << 4 | (min(mlen - 4, 15) if mlen else 0)
        out.append(tok)
        if len(lits) >= 15:
            r = len(lits) - 15
            while r >= 255:
                out.append(255); r -= 255
            out.append(r)
        out.extend(lits)
        if mlen:
            out.extend(struct.pack("<H", off))
            if mlen - 4 >= 15:
                r = mlen - 4 - 15
                while r >= 255:
                    out.append(255); r -= 255
                out.append(r)

    while i < limit:
        key = src[i:i + 4]
        cand = table.get(key)
        table[key] = i
        if cand is not None and i - cand <= 65535:
            m = 4
            maxm = n - 5 - i
            while m < maxm and src[cand + m] == src[i + m]:
                m += 1
            seq(src[anchor:i], m, i - cand)
            i += m
            anchor = i
        else:
            i += 1
    seq(src[anchor:], 0, 0)
    return bytes(out)


def main(games_dir: str, dest: str):
    blob = bytearray()
    files = sorted(glob.glob(os.path.join(games_dir, "*.json")))
    raw_total = 0
    for f in files:
        with open(f, "rb") as fh:
            text = json.loads(fh.read().decode("utf-8-sig"))
        text.pop("support", None)   # verification status: shown by the app only, the module never reads it
        raw = json.dumps(text, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        packed = lz4_block(raw)
        blob += os.path.basename(f).encode() + b"\n" + struct.pack("<II", len(raw), len(packed)) + packed
        raw_total += len(raw)
    with open(dest, "wb") as fh:
        fh.write(blob)
    print(f"data/games.bin: {len(files)} definitions, {len(blob)} bytes (minified {raw_total})")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
