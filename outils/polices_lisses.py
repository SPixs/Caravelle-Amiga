"""polices_lisses.py : les polices lissées de Caravelle (RF85, sonde S159), tirées des polices Liberation installées sur le PC.

  polices_lisses.py DOSSIER_LIBERATION SORTIE

Douze fichiers TrueType, CaravelleL0 à CaravelleL11 (famille × 4 + gras + 2 × italique : sans, avec empattements, à chasse fixe),
réduits aux caractères que la page peut écrire (Latin-1 et les signes de core/lisse.h) et aux tables que core/truetype.c lit.
Liberation est la police de Chrome sous Linux, aux largeurs d'Arial, de Times New Roman et de Courier New. Licence SIL Open Font
License 1.1 : une version modifiée ne peut pas porter le nom « Liberation » ; celles-ci s'appellent Caravelle Lisse, et la licence
est écrite à côté (OFL.txt).

Et douze autres, CaravelleX0 à CaravelleX11 (S160), lues seulement quand une page en a besoin : les autres caractères de ces polices que le
Web emploie (latin étendu, grec, cyrillique, flèches, signes mathématiques, cadres et formes)."""
import struct
import sys
from pathlib import Path

POINTS = sorted(set(range(0x20, 0x7F)) | set(range(0xA0, 0x100)) | {
    0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x0152, 0x0153, 0x2026, 0x2122, 0x201A, 0x201E, 0x2039, 0x203A, 0x2212,
    0x20AC})
ETENDUS = [(0x100, 0x180), (0x2000, 0x200B), (0x202F, 0x2030), (0x192, 0x193), (0x218, 0x21C), (0x2C6, 0x2DE), (0x384, 0x3CF), (0x400, 0x460), (0x490, 0x492), (0x1E80, 0x1E86), (0x1EF2, 0x1EF4),
           (0x2015, 0x2018), (0x2020, 0x2022), (0x2030, 0x2034), (0x203C, 0x2045), (0x2070, 0x208F), (0x20A0, 0x20C0), (0x2105, 0x2106), (0x2113, 0x2117),
           (0x2126, 0x2127), (0x212E, 0x212F), (0x215B, 0x215F), (0x2190, 0x2196), (0x21A8, 0x21A9), (0x2202, 0x2266), (0x2302, 0x2303), (0x2310, 0x2311),
           (0x2320, 0x2322), (0x2500, 0x25FF), (0x263A, 0x2670)]
POINTS_X = sorted({p for a, b in ETENDUS for p in range(a, b)} - set(POINTS) | set(map(ord, " .,:;-'\u00ab\u00bb\u2019\u00a0")))   # et ce qui les touche : le crénage
FACES = [f"Liberation{f}-{s}.ttf" for f in ("Sans", "Serif", "Mono") for s in ("Regular", "Bold", "Italic", "BoldItalic")]
FACES += [f"DejaVuSansMono{s}.ttf" for s in ("", "-Bold", "-Oblique", "-BoldOblique")]   # « monospace », pour Chrome sous Linux
DEJAVU = "/usr/share/fonts/truetype/dejavu"
OFL = """Caravelle Lisse
Version modifiée (réduite) des polices Liberation, Copyright (c) 2012 Red Hat, Inc., with Reserved Font Name Liberation ;
digitized data copyright (c) 2010 Google Corporation with Reserved Font Arimo, Tinos and Cousine.
Licensed under the SIL Open Font License, Version 1.1: https://openfontlicense.org

The Font Software may be used, studied, modified, embedded and redistributed, bundled with any software, provided that each copy
contains this notice, that it is not sold by itself, and that modified versions do not use the Reserved Font Names. It is
provided "AS IS", without warranty of any kind.

CaravelleL12 à L15 et X12 à X15 : versions modifiées (réduites) de DejaVu Sans Mono. Fonts are (c) Bitstream; DejaVu changes are in public
domain. Bitstream Vera Fonts Copyright: Copyright (c) 2003 by Bitstream, Inc. All Rights Reserved. Bitstream Vera is a trademark of
Bitstream, Inc. Permission is hereby granted, free of charge, to any person obtaining a copy of the fonts accompanying this license
("Fonts") and associated documentation files (the "Font Software"), to reproduce and distribute the Font Software, including without
limitation the rights to use, copy, merge, publish, distribute, and/or sell copies of the Font Software, and to permit persons to whom the
Font Software is furnished to do so, subject to the following conditions: the above copyright and trademark notices and this permission
notice shall be included in all copies of one or more of the Font Software typefaces. The Font Software may be modified, altered, or added
to, and in particular the designs of glyphs or characters in the Fonts may be modified and additional glyphs or characters may be added to
the Fonts, only if the fonts are renamed to names not containing either the words "Bitstream" or the word "Vera". The Font Software may be
sold as part of a larger software package but no copy of one or more of the Font Software typefaces may be sold by itself.
THE FONT SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND.
"""


def u16(d, o):
    return struct.unpack_from(">H", d, o)[0]


def u32(d, o):
    return struct.unpack_from(">L", d, o)[0]


def reduire(d, points=None):
    """points : {point de code dans la police réduite: point dans la source} ; sans lui, ceux de POINTS à leur place."""
    points = points or {p: p for p in POINTS}
    voulus = set(points.values())
    t = {}
    for i in range(u16(d, 4)):
        nom, _, o, n = struct.unpack_from(">4sLLL", d, 12 + 16 * i)
        t[nom.decode()] = d[o:o + n]
    cm = t["cmap"]
    glyphes = {}
    for i in range(u16(cm, 2)):
        if (u16(cm, 4 + 8 * i), u16(cm, 6 + 8 * i)) != (3, 1):
            continue
        s = cm[u32(cm, 8 + 8 * i):]
        n = u16(s, 6) // 2
        for k in range(n):
            fin, debut = u16(s, 14 + 2 * k), u16(s, 16 + 2 * n + 2 * k)
            delta, r = u16(s, 16 + 4 * n + 2 * k), 16 + 6 * n + 2 * k
            for p in voulus:
                if debut <= p <= fin:
                    g = u16(s, r + u16(s, r) + 2 * (p - debut)) if u16(s, r) else p
                    glyphes[p] = (g + delta) & 0xFFFF if g else 0
    glyphes = {n: glyphes.get(p, 0) for n, p in points.items()}
    long_ = u16(t["head"], 50)
    loca = [u32(t["loca"], 4 * i) if long_ else 2 * u16(t["loca"], 2 * i) for i in range(u16(t["maxp"], 4) + 1)]

    def donnees(g):
        return bytearray(t["glyf"][loca[g]:loca[g + 1]])

    def parties(b):                                      # les places des numéros de glyphes d'un composé
        o, r = 10, []
        if len(b) >= 10 and struct.unpack_from(">h", b)[0] < 0:
            while True:
                f = u16(b, o)
                r.append(o + 2)
                o += 4 + (4 if f & 1 else 2) + (2 if f & 8 else 4 if f & 0x40 else 8 if f & 0x80 else 0)
                if not f & 0x20:
                    break
        return r

    ordre = [0]
    for p in sorted(points):
        if glyphes.get(p) and glyphes[p] not in ordre:
            ordre.append(glyphes[p])
    i = 0
    while i < len(ordre):
        b = donnees(ordre[i])
        for o in parties(b):
            if u16(b, o) not in ordre:
                ordre.append(u16(b, o))
        i += 1
    neuf = {g: i for i, g in enumerate(ordre)}
    glyf, places = bytearray(), []
    for g in ordre:
        b = donnees(g)
        for o in parties(b):
            struct.pack_into(">H", b, o, neuf[u16(b, o)])
        if len(b) >= 10 and struct.unpack_from(">h", b)[0] >= 0:   # sans ses instructions
            o = 10 + 2 * u16(b, 0)
            b[o:o + 2 + u16(b, o)] = b"\0\0"
        elif b:
            for o in parties(b):
                struct.pack_into(">H", b, o - 2, u16(b, o - 2) & ~0x100)
            o = parties(b)[-1] - 2
            f = u16(b, o)
            del b[o + 4 + (4 if f & 1 else 2) + (2 if f & 8 else 4 if f & 0x40 else 8 if f & 0x80 else 0):]
        places.append(len(glyf))
        glyf += b + b"\0" * (len(b) & 1)
    places.append(len(glyf))
    nh = u16(t["hhea"], 34)
    hmtx = b"".join(struct.pack(">H", u16(t["hmtx"], 4 * min(g, nh - 1))) +
                    (t["hmtx"][4 * g + 2:4 * g + 4] if g < nh else t["hmtx"][4 * nh + 2 * (g - nh):4 * nh + 2 * (g - nh) + 2])
                    for g in ordre)
    head = bytearray(t["head"])
    struct.pack_into(">H", head, 50, 0)
    hhea = bytearray(t["hhea"])
    struct.pack_into(">H", hhea, 34, len(ordre))
    maxp = bytearray(t["maxp"])
    struct.pack_into(">H", maxp, 4, len(ordre))
    plages = []                                          # cmap au format 4 : des suites de points et de glyphes
    for p in (p for p in sorted(points) if glyphes.get(p)):
        g = neuf[glyphes[p]]
        if plages and plages[-1][1] == p - 1 and plages[-1][2] + p - plages[-1][0] == g:
            plages[-1][1] = p
        else:
            plages.append([p, p, g])
    plages.append([0xFFFF, 0xFFFF, 0])
    n = len(plages)
    p2 = 1 << (n.bit_length() - 1)
    corps = struct.pack(">HHHHHHH", 4, 16 + 8 * n, 0, 2 * n, 2 * p2, p2.bit_length() - 1, 2 * (n - p2))
    corps += b"".join(struct.pack(">H", b) for _, b, _ in plages) + b"\0\0" + b"".join(struct.pack(">H", a) for a, _, _ in plages)
    corps += b"".join(struct.pack(">H", (g - a) & 0xFFFF if a != 0xFFFF else 1) for a, _, g in plages) + b"\0\0" * n
    cmap = struct.pack(">HHHHL", 0, 1, 3, 1, 12) + corps
    paires = []
    if "kern" in t and u16(t["kern"], 2) and u16(t["kern"], 8) & 0xFF01 == 1:
        k = t["kern"]
        for i in range(u16(k, 10)):
            a, b, v = u16(k, 18 + 6 * i), u16(k, 20 + 6 * i), k[22 + 6 * i:24 + 6 * i]
            if a in neuf and b in neuf:
                paires.append((neuf[a], neuf[b], v))
    paires.sort()
    kern = struct.pack(">HHHHHHHHH", 0, 1, 0, min(65535, 14 + 6 * len(paires)), 1, len(paires), 0, 0, 0)
    kern += b"".join(struct.pack(">HH", a, b) + v for a, b, v in paires)
    nom = "Caravelle Lisse".encode("utf-16-be")
    name = struct.pack(">HHH", 0, 1, 18) + struct.pack(">HHHHHH", 3, 1, 0x409, 1, len(nom), 0) + nom
    tables = {"cmap": cmap, "glyf": bytes(glyf), "head": bytes(head), "hhea": bytes(hhea), "hmtx": hmtx, "maxp": bytes(maxp),
              "loca": b"".join(struct.pack(">H", o // 2) for o in places), "name": name}
    if paires:
        tables["kern"] = kern
    o = 12 + 16 * len(tables)
    entete, corps = struct.pack(">LHHHH", 0x10000, len(tables), 0, 0, 0), b""
    for nom_t in sorted(tables):
        b = tables[nom_t]
        entete += struct.pack(">4sLLL", nom_t.encode(), 0, o + len(corps), len(b))
        corps += b + b"\0" * (-len(b) & 3)
    return entete + corps


def main():
    source, sortie = Path(sys.argv[1]), Path(sys.argv[2])
    sortie.mkdir(parents=True, exist_ok=True)
    total = 0
    for i, f in enumerate(FACES):
        o = (Path(DEJAVU) if f.startswith("DejaVu") else source) / f
        b = reduire(o.read_bytes())
        (sortie / f"CaravelleL{i}").write_bytes(b)
        total += len(b)
        b = reduire(o.read_bytes(), {p: p for p in POINTS_X})
        (sortie / f"CaravelleX{i}").write_bytes(b)
        total += len(b)
    (sortie / "Brotli.mots").write_bytes((Path(__file__).resolve().parent.parent / "ressources/Brotli.mots").read_bytes())   # le dictionnaire des WOFF 2
    (sortie / "OFL.txt").write_text(OFL, encoding="utf-8")
    print(f"polices lissées : {2 * len(FACES)} fichiers, {total // 1024} Kio")


if __name__ == "__main__":
    main()
