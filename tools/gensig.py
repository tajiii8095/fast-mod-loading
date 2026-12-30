# Makes src/signatures.h from the game program. Needs: pip install pefile capstone
# The addresses at the bottom belong to version 1.62.4.2 and must be found again for another version.
import sys,struct,bisect
import pefile
from capstone import *
from capstone.x86 import *
if len(sys.argv) != 2: sys.exit('usage: python gensig.py path/to/eurotrucks2.exe > ../src/signatures.h')
D=open(sys.argv[1],'rb').read()
pe=pefile.PE(data=D,fast_load=True); B=pe.OPTIONAL_HEADER.ImageBase
S=[(s.Name.strip(b'\0').decode(),s.VirtualAddress,s.PointerToRawData,s.SizeOfRawData) for s in pe.sections]
def o2r(o):
    for n,v,p,z in S:
        if p<=o<p+z: return o-p+v
def r2o(r):
    for n,v,p,z in S:
        if v<=r<v+z: return r-v+p
T=[s for s in S if s[0]=='.text'][0]
pd=[s for s in S if s[0]=='.pdata'][0]
F=[]
for i in range(pd[2],pd[2]+pd[3]-11,12):
    a,b,c=struct.unpack_from('<III',D,i)
    if a: F.append((a,b,c))
F.sort(); FA=[f[0] for f in F]
def fn(r):
    i=bisect.bisect_right(FA,r)-1; f=F[i]
    return f if f[0]<=r<f[1] else None
def root(r):
    f=fn(r)
    while f:
        o=r2o(f[2]); 
        if D[o]>>3 &4:
            n=D[o+2]; k=o+4+((n+1)&~1)*2; f=struct.unpack_from('<III',D,k)
        else: return f
md=Cs(CS_ARCH_X86,CS_MODE_64); md.detail=True
def full(r):
    rt=root(r)[0]; i=bisect.bisect_left(FA,rt); e=F[i][1]
    while i+1<len(F) and root(F[i+1][0])[0]==rt: i+=1; e=F[i][1]
    return rt,e
def sig(name,a,n=None):
    e=full(a)[1] if fn(a) else a+n
    if n: e=min(e,a+n)
    code=bytearray(D[r2o(a):r2o(a)+e-a]); m=bytearray(b'\1'*len(code))
    for i in md.disasm(bytes(code),a):
        o=i.address-a
        w=None
        if i.mnemonic=='call' and code[o]==0xE8 or (i.mnemonic=='jmp' and code[o]==0xE9): w=(o+1,4)
        elif i.modrm and (i.modrm&0xC7)==5: w=(o+i.disp_offset,4)
        if w:
            for k in range(w[0],w[0]+4):
                if k<len(m): m[k]=0
    # fixed-length tail of incomplete instructions
    s=' '.join('%02X'%b if k else '??' for b,k in zip(code,m))
    print('static const char *const SIG_%s =\n    "%s";'%(name,s))
print('// Generated from eurotrucks2.exe 1.62.4.2 (addresses masked out).\n#pragma once')
sig('OPEN',0x1433c0,0x6b); sig('STAT',0x143c00); sig('META',0x143ca0); sig('READ',0x143d90); sig('LIST',0x143d10); sig('JOIN',0x115170,0x60); sig('DTOR',0x143370)
