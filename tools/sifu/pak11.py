import struct,sys
def rstr(b,o):
    n,=struct.unpack_from('<i',b,o); o+=4
    if n==0: return '',o
    if n>0: s=b[o:o+n-1].decode('latin1'); return s,o+n
    n=-n; s=b[o:o+2*(n-1)].decode('utf-16le'); return s,o+2*n
def load_index(path):
    f=open(path,'rb'); f.seek(0,2); sz=f.tell()
    f.seek(sz-221); t=f.read(221)
    i=t.find(struct.pack('<I',0x5A6F12E1)); ver=struct.unpack_from('<I',t,i+4)[0]
    ioff,isz=struct.unpack_from('<QQ',t,i+8)
    f.seek(ioff); idx=f.read(isz)
    mp,o=rstr(idx,0); n,=struct.unpack_from('<i',idx,o); o+=4; seed,=struct.unpack_from('<Q',idx,o); o+=8
    hasph,=struct.unpack_from('<I',idx,o); o+=4
    if hasph: o+=8+8+20
    hasfdi,=struct.unpack_from('<I',idx,o); o+=4
    fo,fs=struct.unpack_from('<qq',idx,o); o+=16+20
    esz,=struct.unpack_from('<i',idx,o); o+=4; enc=idx[o:o+esz]
    f.seek(fo); fdi=f.read(fs)
    return f,mp,n,enc,fdi,ver
def parse_fdi(fdi):
    o=0; nd,=struct.unpack_from('<i',fdi,o); o+=4; out=[]
    for _ in range(nd):
        d,o=rstr(fdi,o); nf,=struct.unpack_from('<i',fdi,o); o+=4
        for _ in range(nf):
            fn,o=rstr(fdi,o); off,=struct.unpack_from('<i',fdi,o); o+=4
            out.append((d+fn,off))
    return out
def decode_entry(enc,off):
    o=off; v,=struct.unpack_from('<I',enc,o); o+=4
    cbi=v&0x3f; cbs=(v>>6)&0xffff; comp_blocks=(v>>22)&0x3f; encrypted=(v>>22)&1==1  # fixed below
    compression=(v>>23)&0x3f; encrypted=bool((v>>22)&1); nblocks=(v>>6)&0xffff; blocksize_field=v&0x3f
    offset_32=(v>>31)&1; size_32=(v>>30)&1; usize_32=(v>>29)&1
    def rd(is32):
        nonlocal o
        if is32: x,=struct.unpack_from('<I',enc,o); o+=4
        else: x,=struct.unpack_from('<Q',enc,o); o+=8
        return x
    foff=rd(offset_32); usize=rd(usize_32)
    csize=rd(size_32) if compression else usize
    blocks=[]
    if compression and (nblocks>1 or encrypted):
        for _ in range(nblocks): 
            b,=struct.unpack_from('<I',enc,o); o+=4; blocks.append(b)
    bsz=blocksize_field
    return dict(offset=foff,usize=usize,csize=csize,comp=compression,enc=encrypted,nblocks=nblocks,blocks=blocks,bsz=bsz)
if __name__=='__main__':
    f,mp,n,enc,fdi,ver=load_index(sys.argv[1]); print('mount',mp,'entries',n,'v',ver)
    files=parse_fdi(fdi); print(len(files))
    pat=sys.argv[2].lower()
    for p,off in files:
        if pat in p.lower(): print(p, decode_entry(enc,off))
