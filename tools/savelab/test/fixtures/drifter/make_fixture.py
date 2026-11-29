#!/usr/bin/env python3
"""Writes synthetic The Drifter saves (same layout as the game's Save<n>.sav, no real player data):
   a few .NET BinaryFormatter streams (slot, name, time, thumbnail), then a gzip block with, for each object, a String key
   stream + a byte[] stream whose bytes are one more stream (the object). Only "Global" matters to TrophyNX.
usage: make_fixture.py <out dir>   -> Save1.sav (chapter 1), Save2.sav (chapter 5, 12 deaths), Save3.sav (chapter 9), Settings.sav (not a slot)"""
import gzip, os, struct, sys

HEADER = bytes([0, 1, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 1, 0, 0, 0, 0, 0, 0, 0])
LIB = 'Assembly-CSharp, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null'

def s7(t):   # length-prefixed string (7-bit encoded length)
    b = t.encode('utf-8'); n = len(b); out = bytearray()
    while True:
        c = n & 0x7F; n >>= 7
        out.append(c | (0x80 if n else 0))
        if not n: break
    return bytes(out) + b

def boxed_int(v):
    return HEADER + b'\x04' + struct.pack('<i', 1) + s7('System.Int32') + struct.pack('<i', 1) + s7('m_value') + b'\x00\x08' + struct.pack('<i', v) + b'\x0b'

def boxed_bool(v):
    return HEADER + b'\x04' + struct.pack('<i', 1) + s7('System.Boolean') + struct.pack('<i', 1) + s7('m_value') + b'\x00\x01' + bytes([1 if v else 0]) + b'\x0b'

def string_stream(t):
    return HEADER + b'\x06' + struct.pack('<i', 1) + s7(t) + b'\x0b'

def byte_array_stream(data):   # the record header, then the bytes themselves, then MessageEnd
    return HEADER + b'\x0f' + struct.pack('<i', 1) + struct.pack('<i', len(data)) + b'\x02' + data + b'\x0b'

def obj_stream(cls, members):
    """members: [(name, 'i'|'b'|'s', value)] -> a ClassWithMembersAndTypes in a BinaryLibrary"""
    out = HEADER + b'\x0c' + struct.pack('<i', 2) + s7(LIB)
    out += b'\x05' + struct.pack('<i', 1) + s7(cls) + struct.pack('<i', len(members))
    for n, _, _ in members: out += s7(n)
    for _, t, _ in members: out += b'\x01' if t == 's' else b'\x00'
    for _, t, _ in members:
        if t == 'i': out += b'\x08'
        elif t == 'b': out += b'\x01'
    out += struct.pack('<i', 2)
    for _, t, v in members:
        if t == 'i': out += struct.pack('<i', v)
        elif t == 'b': out += bytes([1 if v else 0])
        else: out += b'\x06' + struct.pack('<i', 3) + s7(v)
    return out + b'\x0b'

def entry(key, cls, members):
    return string_stream(key) + byte_array_stream(obj_stream(cls, members))

def slot_file(chapter, deaths, died_in_crypt=False, label='Autosave'):
    state = boxed_int(95)
    state += entry('CharMick', 'CharMick', [('m_room', 's', 'BoxCar'), ('m_chapter', 'i', 99)])   # not Global: must be ignored
    state += entry('Global', 'Global', [('m_version', 's', 'v1.0.1'), ('m_chapter', 'i', chapter), ('m_deathCount', 'i', deaths), ('m_diedInCrypt', 'b', died_in_crypt)])
    state += entry('RoomTitle', 'RoomTitle', [('m_visible', 'b', True)])
    thumb = b'\x89PNG\r\n\x1a\n' + bytes(20)   # not a real picture: the reader never looks at it
    head = boxed_int(5) + boxed_int(5) + string_stream(label) + boxed_int(1795947525) + boxed_bool(True) + byte_array_stream(thumb)
    return head + gzip.compress(state, mtime=0)

if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else '.'
    os.makedirs(out, exist_ok=True)
    for name, data in {'Save1.sav': slot_file(1, 0), 'Save2.sav': slot_file(5, 12), 'Save3.sav': slot_file(9, 33, True),
                       'Settings.sav': boxed_int(5) + boxed_int(0) + string_stream('Settings')}.items():
        open(os.path.join(out, name), 'wb').write(data)
    print('wrote 4 files to', out)
