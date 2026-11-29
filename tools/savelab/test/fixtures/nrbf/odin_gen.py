# Writes odin.dat: a synthetic save shaped like BALL x PIT's Balls_Saves (a .NET BinaryFormatter list of files, each
# with a byte[] "data"), whose /meta1.yankai is Sirenix Odin binary data. Same field names as the game, made-up values:
#   levels 0 (BONExYARD), 2 (GORYxGRASSLANDS) and 7 done; level 0 by 11 characters (Warrior = 0 among them), level 2 by 2;
#   NumKills 100000, TotalResources [6000, 999, 1000, 0, 0], 50 blueprints, Nosferatu (hero 27) obtained, building 68.
# Also exercises: wide and 8-bit strings, a type reused by id (0x30), a struct of unnamed floats, Single / Boolean /
# Int64 primitive arrays, a null, an internal reference, a char, and a byte[] that is not Odin (kept as numbers).
import os, struct

def i32(v): return struct.pack('<i', v)
def ostr(s, wide=True): return bytes([1]) + i32(len(s.encode('utf-16-le')) // 2) + s.encode('utf-16-le') if wide else bytes([0]) + i32(len(s)) + s.encode('latin-1')

class Odin:
    def __init__(self): self.b = bytearray(); self.types = {}; self.ref = 0
    def type(self, name):
        if name in self.types: self.b += b'\x30' + i32(self.types[name])
        else: self.types[name] = len(self.types); self.b += b'\x2f' + i32(self.types[name]) + ostr(name)
    def name(self, n): self.b += ostr(n)
    def start_ref(self, n, t):
        self.b += b'\x01' if n else b'\x02'
        if n: self.name(n)
        self.type(t); self.b += i32(self.ref); self.ref += 1
    def start_struct(self, n, t):
        self.b += b'\x03' if n else b'\x04'
        if n: self.name(n)
        self.type(t)
    def end(self): self.b += b'\x05'
    def int(self, n, v): self.b += b'\x17'; self.name(n); self.b += i32(v)
    def long(self, n, v): self.b += b'\x1b'; self.name(n); self.b += struct.pack('<q', v)
    def boolean(self, n, v): self.b += b'\x2b'; self.name(n); self.b += bytes([1 if v else 0])
    def string(self, n, v, wide=True): self.b += b'\x27'; self.name(n); self.b += ostr(v, wide)
    def float_unnamed(self, v): self.b += b'\x20' + struct.pack('<f', v)
    def prim_array(self, n, t, fmt, vals):
        self.start_ref(n, t)
        size = struct.calcsize('<' + fmt)
        self.b += b'\x08' + i32(len(vals)) + i32(size) + b''.join(struct.pack('<' + fmt, v) for v in vals)
        self.end()
    def array(self, n, t, items):   # items: callables writing one unnamed node each
        self.start_ref(n, t)
        self.b += b'\x06' + struct.pack('<q', len(items))
        for f in items: f()
        self.b += b'\x07'
        self.end()

o = Odin()
o.start_ref(None, 'MetaSaveData, Assembly-CSharp')
o.int('VersionNum', 3)
o.prim_array('TotalResources', 'System.Int32[], mscorlib', 'i', [6000, 999, 1000, 0, 0])
o.string('Note', 'Ballbylon é', wide=False)
o.string('Wide', 'Pit ✓ 😀')
o.b += b'\x25'; o.name('Grade'); o.b += struct.pack('<H', ord('S'))
o.b += b'\x2d'; o.name('Nothing')
o.b += b'\x09'; o.name('Again'); o.b += i32(0)   # internal reference -> null
o.start_struct('LastHarvestAim', 'UnityEngine.Vector2, UnityEngine.CoreModule'); o.float_unnamed(0.5); o.float_unnamed(-2.25); o.end()
o.prim_array('Seen', 'System.Boolean[], mscorlib', 'B', [1, 0, 1])
o.prim_array('Times', 'System.Single[], mscorlib', 'f', [899.0, 818.3016357421875])
o.prim_array('Big', 'System.Int64[], mscorlib', 'q', [-5, 1 << 40])
def level(t, done, chars):
    def f():
        o.start_ref(None, 'LevelData, Assembly-CSharp')
        o.int('Type', t); o.boolean('DidComplete', done)
        o.prim_array('BestDifficultyByChar', 'System.Int32[], mscorlib', 'i', [(1 if c in chars else 0) for c in range(31)])
        o.end()
    return f
lv = {0: (True, set(range(0, 22, 2))), 2: (True, {8, 14}), 7: (True, {0}), 5: (False, set())}
o.array('LvlData', 'LevelData[], Assembly-CSharp', [level(t, *lv.get(t, (False, set()))) for t in range(12)])
def node(t, fields):
    def f():
        o.start_ref(None, t)
        for k, v in fields: o.int(k, v) if isinstance(v, int) and not isinstance(v, bool) else o.boolean(k, v)
        o.end()
    return f
o.array('Blueprints', 'BlueprintInst[], Assembly-CSharp', [node('BlueprintInst, Assembly-CSharp', [('TgtBuilding', i), ('HasBlueprint', i < 50)]) for i in range(60)])
o.array('HeroStats', 'HeroMetaStats[], Assembly-CSharp', [node('HeroMetaStats, Assembly-CSharp', [('NumObtained', 1 if i == 27 else 0)]) for i in range(114)])
o.array('PassiveStats', 'PassiveMetaStats[], Assembly-CSharp', [node('PassiveMetaStats, Assembly-CSharp', [('NumObtained', 0)]) for i in range(117)])
o.array('Buildings', 'System.Collections.Generic.List`1[[BuildingInst, Assembly-CSharp]], mscorlib',
        [node('BuildingInst, Assembly-CSharp', [('Id', i), ('Type', t)]) for i, t in enumerate([9, 68, 7])])
o.long('WorldTime', 1015562)
o.int('NumKills', 100000)
o.end()
odin = bytes(o.b)

# NRBF: PlatformSaveFileList { platformSaveFileList: object[] of PlatformSaveFile { filePath: string, data: byte[] } }
def lps(s):
    b = s.encode('utf-8'); n = len(b); out = bytearray()
    while True:
        c = n & 0x7f; n >>= 7
        out.append(c | (0x80 if n else 0))
        if not n: return bytes(out) + b
n = bytearray(b'\x00' + i32(1) + i32(-1) + i32(1) + i32(0))
n += b'\x0c' + i32(2) + lps('Assembly-CSharp, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null')
n += b'\x05' + i32(1) + lps('Toybox.Utilities.Save.PlatformSaveFileList') + i32(1) + lps('platformSaveFileList') + bytes([5]) + i32(2)
n += b'\x09' + i32(3)
files = [('/saveslotinfo.balls', b'\x01\x02\x03\x04\x05\x06\x07\x08\x09'), ('/meta1.yankai', odin)]
n += b'\x10' + i32(3) + i32(len(files))
for k, (path, data) in enumerate(files):
    oid = 10 + 3 * k
    if k == 0:
        n += b'\x05' + i32(oid) + lps('Toybox.Utilities.Save.PlatformSaveFile') + i32(2) + lps('filePath') + lps('data') + bytes([1, 7]) + bytes([2]) + i32(2)
    else:
        n += b'\x01' + i32(oid) + i32(10)
    n += b'\x06' + i32(oid + 1) + lps(path)
    n += b'\x0f' + i32(oid + 2) + i32(len(data)) + bytes([2]) + data
n += b'\x0b'
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'odin.dat'), 'wb').write(bytes(n))
print('odin.dat', len(n), 'bytes, Odin part', len(odin))
