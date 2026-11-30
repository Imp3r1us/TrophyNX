import struct,zlib,sys,re
from pak11 import *
import os
P=os.environ.get('SIFU_PAKS','Sifu/romfs/Sifu/Content/Paks')+'/'
def open_pak(name):
    f,mp,n,enc,fdi,ver=load_index(P+name); return f,enc,parse_fdi(fdi)
def extract(f,off):
    f.seek(off); h=f.read(8+8+8+4+20); eo,cs,us,comp=struct.unpack_from('<qqqI',h,0)
    blocks=[]
    if comp:
        nb,=struct.unpack('<I',f.read(4)); blocks=[struct.unpack('<qq',f.read(16)) for _ in range(nb)]
    flags=f.read(1); bsz,=struct.unpack('<I',f.read(4))
    if not comp: return f.read(us)
    out=b''
    for s,e in blocks:
        f.seek(off+s); d=f.read(e-s); out+=zlib.decompress(d)
    return out
if __name__=='__main__':
    for name in ('pakchunk0-Switch_0_P.pak','pakchunk0-Switch.pak'):
        f,enc,files=open_pak(name)
        for p,eoff in files:
            if re.search(sys.argv[1],p,re.I): 
                e=decode_entry(enc,eoff) if eoff>=0 else {'usize':'?','comp':'?'}; print(name[:20],p,e['usize'],e['comp'])
