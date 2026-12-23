#!/usr/bin/env python3
"""Writes synthetic Monster Hunter Rise saves (same layout as data00<n>Slot.bin around the awards, no real player data).
usage: make_fixture.py <out dir>
  data001Slot.bin  first versions of the game: plain, 64 award bits, 3 awards (0, 1, 36)
  data002Slot.bin  since Sunbreak: raw DEFLATE, 128 award bits, 5 awards (0, 31, 32, 50, 99), 3 MB once unpacked
  data003Slot.bin  since Sunbreak: a new hunter, no award"""
import os, struct, sys, zlib

AWARD_FLAG, FLAG = 0xAA933608, 0x6829AAB6   # MurmurHash3 of the field names

def payload(words, bits, tail):
    v = [0] * words
    for b in bits: v[b // 32] |= 1 << (b % 32)
    # noise with the field's hash in it, as a value and as an array of another kind: neither is the awards
    d = b''.join(struct.pack('<III', (i * 2654435761) & 0xFFFFFFFF, 8, 4) + struct.pack('<I', i) for i in range(3000))
    d += struct.pack('<IIII', AWARD_FLAG, 8, 4, AWARD_FLAG) + b'\1'   # what follows isn't aligned
    d += struct.pack('<IIIIIiIIII', AWARD_FLAG, 0x11, 1, 0x5B85DFA6, FLAG, -1, 7, 4, 1, 0) + struct.pack('<I', 0xFFFFFFFF)
    d += struct.pack('<IIIIIiIIII', AWARD_FLAG, 0x11, 1, 0x5B85DFA6, FLAG, -1, 8, 4, words, 0) + struct.pack('<%dI' % words, *v)
    d += struct.pack('<IiIIII', AWARD_FLAG, -1, 8, 4, words, 0) + bytes([255]) * (words * 4)   # the guild card's copy: not read
    return d + bytes(tail)

def plain(d): return b'DSSS' + struct.pack('<III', 2, 0, 0) + d

def packed(d):
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    z = c.compress(d) + c.flush()
    return b'DSSS' + struct.pack('<IIIQIIQ', 2, 8, 0, len(z) + 16, 1, len(z), len(d)) + z + b'\1\2\3\4\5'

SAVES = {
    'data001Slot.bin': plain(payload(2, [0, 1, 36], 256)),
    'data002Slot.bin': packed(payload(4, [0, 31, 32, 50, 99], 3 << 20)),
    'data003Slot.bin': packed(payload(4, [], 3 << 20)),
}
if __name__ == '__main__':
    os.makedirs(sys.argv[1], exist_ok=True)
    for name, data in SAVES.items():
        with open(os.path.join(sys.argv[1], name), 'wb') as f: f.write(data)
        print(name, len(data))
