#!/usr/bin/env python3
"""Writes synthetic FEZ saves (same layout as the game's SaveSlot<n>, no real player data).
usage: make_fixture.py <out dir>   -> SaveSlot0 (started: 2 achievements), SaveSlot1 (all 12), SaveSlot2 (new game: no level)"""
import os, struct, sys

def s7(t):   # length-prefixed string (7-bit encoded length)
    b = t.encode('utf-8'); n = len(b); out = bytearray()
    while True:
        c = n & 0x7F; n >>= 7
        out.append(c | (0x80 if n else 0))
        if not n: break
    return bytes(out) + b

def strings(items): return struct.pack('<i', len(items)) + b''.join(s7(i) for i in items)

def slot(level, cubes, anti, artifacts, earned, tutorials=(), warps=(), maps=()):
    d = struct.pack('<q', 1700000000)                       # time of the save
    d += struct.pack('<qq', 6, 638000000000000000)          # version, creation time
    d += bytes([0, 0, 1, 0, 1, 0])
    d += struct.pack('<i', len(tutorials)) + b''.join(s7(t) + bytes([1]) for t in tutorials)
    d += s7(level) + struct.pack('<i', 1) + struct.pack('<fff', 1.5, 20.0, -3.25) + struct.pack('<q', 432000000000)
    d += strings(warps)
    d += struct.pack('<6i', 3, cubes, anti, 5, 1, 0)
    d += strings(maps)
    d += struct.pack('<i', len(artifacts)) + b''.join(struct.pack('<i', a) for a in artifacts)
    d += strings(earned) + strings([])                      # achievements, gamer pictures
    return d + s7('') + bytes(64)                           # the rest of the save, not read

IDS = ['Achievement_%02d' % k for k in range(1, 13)]
SAVES = {
    'SaveSlot0': slot('NATURE_HUB', 1, 1, [], ['Achievement_02', 'Achievement_09'], ['DOT_INTRO', 'x' * 200], ['NATURE_HUB'], ['MAP_\u00e9']),
    'SaveSlot1': slot('GOMEZ_HOUSE', 32, 32, [0, 1, 2, 3], IDS[::-1], ['DOT_INTRO'], ['NATURE_HUB', 'SEWER_HUB'], []),
    'SaveSlot2': slot('', 0, 0, [], []),
}
if __name__ == '__main__':
    for name, data in SAVES.items():
        open(os.path.join(sys.argv[1], name), 'wb').write(data)
