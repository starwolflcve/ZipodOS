#!/usr/bin/env python3
"""img3.py FICHIER.img3 DONNEES.bin : extrait la charge utile (tag DATA) d'une
image img3 d'Apple (format des firmwares 32 bits, iOS 4 à 9).
Écrit aussi DONNEES.bin.tail : les derniers octets (moins de 16), non chiffrés."""
import struct, sys

d = open(sys.argv[1], "rb").read()
if d[:4] != b"3gmI":
    sys.exit("pas une image img3")
p = 20
while p < len(d):
    tag, total, length = struct.unpack("<4sII", d[p:p + 12])
    if tag[::-1] == b"DATA":
        data = d[p + 12:p + 12 + length]
        n = len(data) // 16 * 16                 # AES : blocs de 16 octets
        open(sys.argv[2], "wb").write(data[:n])
        open(sys.argv[2] + ".tail", "wb").write(data[n:])
        sys.exit(0)
    p += total
sys.exit("tag DATA introuvable")
