#!/usr/bin/env python3
"""Lit une archive ZIP distante par requêtes HTTP Range (sans tout télécharger).
remotezip.py URL list            -> liste des fichiers
remotezip.py URL get NOM SORTIE  -> extrait un fichier"""
import struct, sys, urllib.request, zlib

def rng(url, start, end):
    req = urllib.request.Request(url, headers={"Range": f"bytes={start}-{end}", "User-Agent": "remotezip"})
    with urllib.request.urlopen(req) as r:
        return r.read()

def size(url):
    req = urllib.request.Request(url, method="HEAD", headers={"User-Agent": "remotezip"})
    with urllib.request.urlopen(req) as r:
        return int(r.headers["Content-Length"])

def entries(url):
    n = size(url)
    tail = rng(url, max(0, n - 70000), n - 1)
    i = tail.rfind(b"PK\x05\x06")
    cd_size, cd_off = struct.unpack("<II", tail[i + 12:i + 20])
    if cd_off == 0xFFFFFFFF:  # ZIP64
        j = tail.rfind(b"PK\x06\x06")
        cd_size, cd_off = struct.unpack("<QQ", tail[j + 40:j + 56])
    cd = rng(url, cd_off, cd_off + cd_size - 1)
    p, out = 0, []
    while p < len(cd) and cd[p:p + 4] == b"PK\x01\x02":
        meth, = struct.unpack("<H", cd[p + 10:p + 12])
        csz, usz = struct.unpack("<II", cd[p + 20:p + 28])
        nl, el, cl = struct.unpack("<HHH", cd[p + 28:p + 34])
        off, = struct.unpack("<I", cd[p + 42:p + 46])
        name = cd[p + 46:p + 46 + nl].decode("utf-8", "replace")
        extra = cd[p + 46 + nl:p + 46 + nl + el]
        q = 0
        while q + 4 <= len(extra):  # champs ZIP64
            hid, hl = struct.unpack("<HH", extra[q:q + 4])
            if hid == 1:
                vals = list(struct.unpack("<" + "Q" * (hl // 8), extra[q + 4:q + 4 + hl]))
                if usz == 0xFFFFFFFF: usz = vals.pop(0)
                if csz == 0xFFFFFFFF: csz = vals.pop(0)
                if off == 0xFFFFFFFF: off = vals.pop(0)
            q += 4 + hl
        out.append((name, meth, csz, usz, off))
        p += 46 + nl + el + cl
    return out

def get(url, e):
    name, meth, csz, usz, off = e
    h = rng(url, off, off + 29)
    nl, el = struct.unpack("<HH", h[26:30])
    data = rng(url, off + 30 + nl + el, off + 30 + nl + el + csz - 1)
    return zlib.decompress(data, -15) if meth == 8 else data

url, cmd = sys.argv[1], sys.argv[2]
es = entries(url)
if cmd == "list":
    for e in es: print(f"{e[3]:>12} {e[0]}")
else:
    e = next(e for e in es if e[0] == sys.argv[3])
    open(sys.argv[4], "wb").write(get(url, e))
    print("ok", sys.argv[4])
