# mkimg512.py - cria uma imagem de disco com MBR e UMA particao FAT16 de cluster
# de 512 bytes (1 setor), para testar o ajuste 14b (diretorio cheio) no openMSX.
# Uso: python -I mkimg512.py <arquivo.dsk>   (cria o arquivo; nunca usar o hd4gmsx.dsk)
import struct, sys

OUT = sys.argv[1]
PART_LBA = 1                  # como o hd4gmsx.dsk (particao no setor 1)
PART_SECTORS = 32768          # 16 MB
FAT_SECTORS = 128             # 32768 setores * 2 bytes / 512
ROOT_ENTRIES = 512            # 32 setores
RESERVED = 1
FATS = 2
HIDDEN = 0                    # como o hd4gmsx.dsk (BPB hidden = 0)

mbr = bytearray(512)
struct.pack_into("<B3sB3sII", mbr, 446, 0x00, b"\x00\x00\x00", 0x06, b"\xFE\xFF\xFF", PART_LBA, PART_SECTORS)
mbr[0:3] = b"\xEB\xFE\x90"
mbr[3:11] = b"NEXTOR20"
mbr[510] = 0x55; mbr[511] = 0xAA

boot = bytearray(512)
boot[0:3] = b"\xEB\x3C\x90"
boot[3:11] = b"NEXTOR20"
struct.pack_into("<HBHBHHBHHHII", boot, 11,
                 512, 1, RESERVED, FATS, ROOT_ENTRIES, 0, 0xF8,
                 FAT_SECTORS, 0, 0, HIDDEN, PART_SECTORS)
struct.pack_into("<BBBI", boot, 36, 0x80, 0, 0x29, 0x12345678)
boot[43:54] = b"UNZTEST    "
boot[54:62] = b"FAT16   "
boot[510] = 0x55; boot[511] = 0xAA

fat = bytearray(512)
struct.pack_into("<HH", fat, 0, 0xFFF8, 0xFFFF)

with open(OUT, "wb") as f:
    f.write(mbr)
    f.seek(PART_LBA * 512)
    f.write(boot)
    for k in range(FATS):
        f.seek((PART_LBA + RESERVED + k * FAT_SECTORS) * 512)
        f.write(fat)
    f.seek((PART_LBA + PART_SECTORS) * 512 - 1)
    f.write(b"\x00")
print("ok", OUT, (PART_LBA + PART_SECTORS) * 512, "bytes")

