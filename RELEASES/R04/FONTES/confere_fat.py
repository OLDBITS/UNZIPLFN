import struct, sys
IMG = sys.argv[1]
f = open(IMG, "rb"); mbr = f.read(512); part = struct.unpack_from("<I", mbr, 454)[0]
def rd(sec, n=1):
    f.seek((part + sec) * 512); return f.read(512 * n)
bpb = rd(0); spc = bpb[13]; res = struct.unpack_from("<H", bpb, 14)[0]; nf = bpb[16]
rootn = struct.unpack_from("<H", bpb, 17)[0]; fsz = struct.unpack_from("<H", bpb, 22)[0]
tot = struct.unpack_from("<I", bpb, 32)[0]
root_start = res + nf * fsz; data_start = root_start + rootn * 32 // 512
fat1 = rd(res, fsz); fat2 = rd(res + fsz, fsz)
print("FAT1 == FAT2:", fat1 == fat2)
nclus = (tot - data_start) // spc
def nxt(fat, c): return struct.unpack_from("<H", fat, c*2)[0]
used = {}; cross = []
def mark(c, owner):
    chainl = []
    while 2 <= c < 0xFFF8:
        if c in used: cross.append((c, used[c], owner)); break
        used[c] = owner; chainl.append(c); c = nxt(fat1, c)
    return chainl
def walk(buf_clusters_or_root, path):
    secs = [rd(root_start, rootn*32//512)] if buf_clusters_or_root is None else [rd(data_start+(c-2)*spc, spc) for c in buf_clusters_or_root]
    buf = b"".join(secs)
    for i in range(0, len(buf), 32):
        e = buf[i:i+32]
        if e[0] == 0: break
        if e[0] == 0xE5 or e[11] == 0x0F or e[11] & 0x08: continue
        name = bytes(e[0:8]).strip().decode('ascii','replace') + ("." + bytes(e[8:11]).strip().decode('ascii','replace') if e[8:11].strip() else "")
        c = struct.unpack_from("<H", e, 26)[0]
        if e[11] & 0x10:
            if name in (".", ".."): continue
            ch = mark(c, path + name + "/")
            walk(ch, path + name + "/")
        else:
            mark(c, path + name)
walk(None, "/")
lost = [c for c in range(2, min(nclus+2, len(fat1)//2)) if nxt(fat1, c) != 0 and c not in used]
print("clusters usados:", len(used), "| perdidos (FAT != 0 e sem dono):", len(lost), lost[:10], "| cruzados:", cross[:5])
