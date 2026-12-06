#!/usr/bin/env python3
"""Convertit un DeviceTree Apple (format binaire d'iBoot/XNU) en texte.
Nœud : nb_propriétés (u32), nb_enfants (u32), propriétés, enfants.
Propriété : nom (32 octets), longueur (u32, bit 31 = valeur remplie par iBoot), valeur alignée sur 4."""
import struct, sys

def fmt(v):
    if v and all(32 <= c < 127 or c == 0 for c in v) and v[0] != 0 and v.rstrip(b"\0"):
        parts = [p.decode() for p in v.rstrip(b"\0").split(b"\0")]
        if all(len(x) >= 2 for x in parts): return " | ".join(f'"{x}"' for x in parts)
    if len(v) % 4 == 0 and len(v) <= 256:
        return "<" + " ".join(f"0x{w:08x}" for w in struct.unpack(f"<{len(v)//4}I", v)) + ">"
    return f"[{len(v)} octets] " + v[:64].hex()

def node(d, p, depth, out):
    nprop, nchild = struct.unpack("<II", d[p:p + 8]); p += 8
    props = []
    for _ in range(nprop):
        name = d[p:p + 32].split(b"\0")[0].decode(); ln, = struct.unpack("<I", d[p + 32:p + 36])
        flag, ln = ln >> 31, ln & 0x7FFFFFFF
        v = d[p + 36:p + 36 + ln]; p += 36 + (ln + 3) // 4 * 4
        props.append((name, v, flag))
    name = next((v.rstrip(b"\0").decode() for n, v, f in props if n == "name"), "?")
    ind = "  " * depth
    out.append(f"{ind}{name} {{")
    for n, v, f in props:
        if n != "name": out.append(f"{ind}  {n} = {fmt(v)}{'   (rempli par iBoot)' if f else ''}")
    for _ in range(nchild):
        p = node(d, p, depth + 1, out)
    out.append(f"{ind}}}")
    return p

d = open(sys.argv[1], "rb").read()
out = []; node(d, 0, 0, out)
print("\n".join(out))
