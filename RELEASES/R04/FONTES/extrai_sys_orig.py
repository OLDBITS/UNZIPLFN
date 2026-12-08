import struct, sys, os
IMG = r"C:\FTP\hd4gmsx.dsk"   # so leitura
OUTD = sys.argv[1]
names = [b"COMMAND2COM", b"MSXDOS  SYS", b"NEXTOR  SYS"]
f = open(IMG, "rb")
mbr = f.read(512)
part = struct.unpack_from("<I", mbr, 446 + 8)[0]
def rd(sec, n=1):
    f.seek((part + sec) * 512); return f.read(512 * n)
bpb = rd(0)
spc = bpb[13]; res = struct.unpack_from("<H", bpb, 14)[0]; nf = bpb[16]
rootn = struct.unpack_from("<H", bpb, 17)[0]; fsz = struct.unpack_from("<H", bpb, 22)[0]
root_start = res + nf * fsz; data_start = root_start + rootn * 32 // 512
fat = rd(res, fsz)
def nxt(c): return struct.unpack_from("<H", fat, c * 2)[0]
root = rd(root_start, rootn * 32 // 512)
os.makedirs(OUTD, exist_ok=True)
for i in range(0, len(root), 32):
    if root[i] == 0: break
    nm = bytes(root[i:i+11])
    if nm in names:
        size = struct.unpack_from("<I", root, i + 28)[0]
        c = struct.unpack_from("<H", root, i + 26)[0]
        data = bytearray()
        while 2 <= c < 0xFFF8 and len(data) < size:
            data += rd(data_start + (c - 2) * spc, spc); c = nxt(c)
        out = os.path.join(OUTD, nm[:8].decode().strip() + "." + nm[8:].decode().strip())
        open(out, "wb").write(bytes(data[:size]))
        print(out, size)

