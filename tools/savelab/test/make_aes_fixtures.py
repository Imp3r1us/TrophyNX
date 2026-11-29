# Makes tools/savelab/test/fixtures/aes: synthetic AES-ECB saves + fake NSO files, all with a DUMMY key (never a game's).
# Needs pycryptodome once (python -m pip install pycryptodome); the outputs are committed.
import os, random, struct
from Crypto.Cipher import AES

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fixtures', 'aes')
KEY = b'DUMMY-aes-256-key-for-tests-0001'
rnd = random.Random(7)

def fstr(s): b = s.encode() + b'\0'; return struct.pack('<i', len(b)) + b
def bool_prop(n, v): return fstr(n) + fstr('BoolProperty') + struct.pack('<ii', 0, 0) + bytes([1 if v else 0, 0])
def int_prop(n, v): return fstr(n) + fstr('IntProperty') + struct.pack('<ii', 4, 0) + b'\0' + struct.pack('<i', v)
PROPS = bool_prop('bTutoFinished', True) + int_prop('KillCount', 42) + fstr('None')
GVAS = b'GVAS' + struct.pack('<II', 2, 522) + struct.pack('<HHH', 4, 27, 0) + struct.pack('<I', 0) + fstr('++UE4+Release-4.27') + struct.pack('<II', 3, 0) + fstr('/Script/Test.TestSave')

def enc(plain):
    plain += b'\0' * (-len(plain) % 16)
    return AES.new(KEY, AES.MODE_ECB).encrypt(plain)

def rbytes(n): return bytes(rnd.randrange(256) for _ in range(n))

def nso(rodata, compress):
    def lz4_literals(d):
        n = len(d); t = bytearray([min(n, 15) << 4])
        if n >= 15:
            r = n - 15
            while r >= 255: t.append(255); r -= 255
            t.append(r)
        return bytes(t) + d
    text, data = b'\xaa' * 16, b'\x55' * 32
    segs = [(text, False), (rodata, compress), (data, False)]
    h = bytearray(0x100); h[0:4] = b'NSO0'
    struct.pack_into('<I', h, 0xc, 2 if compress else 0)
    body = b''; off = 0x100
    for i, (d, c) in enumerate(segs):
        stored = lz4_literals(d) if c else d
        struct.pack_into('<IIII', h, 0x10 + 16 * i, off, 0, len(d), 0)
        struct.pack_into('<I', h, 0x60 + 4 * i, len(stored))
        body += stored; off += len(stored)
    return bytes(h) + body

def strings(with_key):
    out = b''
    for i in range(40):
        out += ('decoy-string-number-%03d-padding' % i).encode()[:rnd.choice([16, 24, 32, 20, 40])] + b'\0'
        out += rbytes(rnd.randrange(3, 30)).replace(b'\0', b'\1') + b'\0'
        if with_key and i == 23: out += b'\0\0' + KEY + b'\0'
    return out

os.makedirs(OUT, exist_ok=True)
w = lambda n, b: open(os.path.join(OUT, n), 'wb').write(b)
w('props.sav', enc(rbytes(20) + PROPS))       # headerless: 20-byte header, then a bare property list (Sifu)
w('gvas.sav', enc(rbytes(64) + GVAS + PROPS))  # 64-byte header, then a normal GVAS file (SMT V)
w('main_plain.nso', nso(strings(True), False))
w('main_lz4.nso', nso(strings(True), True))
w('main_nokey.nso', nso(strings(False), True))
w('key.txt', KEY + b'\n')

# xorshift128 (JoJo): plain = a few ints + the value 1234 at 0x20 + a 2-byte tail; seed = the game's constant
def xorshift(data, seed=0x0565545A):
    M = 0xffffffff; c = 0x1DA597
    x = ((seed * c) & M) ^ (seed >> 5); y = ((0x85C9C2 + (x >> 5)) & M) ^ ((x * c) & M)
    z = ((0x10B9384 + (y >> 5)) & M) ^ ((y * c) & M); w = ((0x1915D46 + (z >> 5)) & M) ^ ((z * c) & M)
    ks = bytearray()
    while len(ks) < len(data):
        t = x ^ ((x << 11) & M); x, y, z = y, z, w
        w = (w ^ (w >> 19) ^ t ^ (t >> 8)) & M
        ks += struct.pack('<I', w)
    return bytes(a ^ b for a, b in zip(data, ks))
plain = struct.pack('<8I', 3, 1, 2, 2, 0, 0, 0, 0) + struct.pack('<I', 1234) + bytes(37) + b'\x07\x08'
w('xorshift.sav', xorshift(plain))
