import struct, sys
IMG = sys.argv[1]
f = open(IMG, "rb"); mbr = f.read(512); part = struct.unpack_from("<I", mbr, 454)[0]
def rd(sec, n=1):
    f.seek((part + sec) * 512); return f.read(512 * n)
bpb = rd(0); spc = bpb[13]; res = struct.unpack_from("<H", bpb, 14)[0]; nf = bpb[16]
rootn = struct.unpack_from("<H", bpb, 17)[0]; fsz = struct.unpack_from("<H", bpb, 22)[0]
root_start = res + nf * fsz; data_start = root_start + rootn * 32 // 512
fat = rd(res, fsz)
def nxt(c): return struct.unpack_from("<H", fat, c*2)[0]
def chain(c):
    out=[]
    while 2 <= c < 0xFFF8 and c not in out: out.append(c); c = nxt(c)
    return out
def entries(cl):
    secs = [rd(root_start, rootn*32//512)] if cl == 0 else [rd(data_start+(c-2)*spc, spc) for c in chain(cl)]
    buf = b"".join(secs); return [buf[i:i+32] for i in range(0, len(buf), 32)]
def lfn_text(ents, idx):
    parts=[]; j=idx-1
    while j>=0 and ents[j][11]==0x0F:
        e=ents[j]; u=bytes(e[1:11])+bytes(e[14:26])+bytes(e[28:32])
        parts.insert(0, u.decode('utf-16-le', 'ignore').split('\x00')[0]); j-=1
    return "".join(parts)
root = entries(0)
sdcc = [e for e in root if e[11]&0x10 and bytes(e[0:8]).strip()==b"SDCC"][0]
ui = [e for e in entries(struct.unpack_from("<H", sdcc,26)[0]) if e[11]&0x10 and bytes(e[0:8]).strip()==b"UNZIPLFN"][0]
full = [e for e in entries(struct.unpack_from("<H", ui,26)[0]) if e[11]&0x10 and bytes(e[0:8]).strip()==b"FULL"][0]
ents = entries(struct.unpack_from("<H", full,26)[0])
for i,e in enumerate(ents):
    if e[0]==0: break
    if e[0]==0xE5: print("   (apagada)"); continue
    if e[11]==0x0F: continue
    nm = bytes(e[0:8]).decode('ascii','replace').strip()+"."+bytes(e[8:11]).decode('ascii','replace').strip()
    print(f"{nm:14} attr={e[11]:02X} LFN='{lfn_text(ents,i)}' cluster={struct.unpack_from('<H',e,26)[0]}")
