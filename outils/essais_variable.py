"""essais_variable.py SORTIE.h : une petite police variable pour tests/coeur (deux glyphes et un composé ; axes « wdth » et « wght » ; avar, gvar aux points choisis et
communs, HVAR), et les points que FreeType en donne à quelques graisses."""
import ctypes as C, struct, sys, tempfile
u16 = lambda *v: b"".join(struct.pack(">H", x & 0xFFFF) for x in v); u32 = lambda *v: b"".join(struct.pack(">I", x & 0xFFFFFFFF) for x in v); f2 = lambda *v: u16(*[round(x * 16384) for x in v])
def simple(contours):
    pts = [p for c in contours for p in c]; b = [min(p[0] for p in pts), min(p[1] for p in pts), max(p[0] for p in pts), max(p[1] for p in pts)]; fins = []; n = 0
    for c in contours: n += len(c); fins.append(n - 1)
    o = u16(len(contours), *b, *fins, 0) + bytes(p[2] for p in pts); x = y = 0; dx = []; dy = []
    for p in pts: dx.append(p[0] - x); dy.append(p[1] - y); x, y = p[0], p[1]
    o += u16(*dx) + u16(*dy); return o + b"\0" * (-len(o) % 4)
A = [[(50, 0, 1), (100, 0, 1), (300, 700, 1), (250, 740, 0), (200, 700, 1)], [(320, 0, 1), (420, 0, 1), (420, 500, 1), (370, 560, 0), (320, 500, 1)]]
glyphes = [b"", simple(A), simple([[(80, 0, 1), (380, 0, 1), (380, 100, 1), (80, 100, 1)]]), u16(-1, 50, 0, 940, 740) + u16(0x0023, 1, 0, 0) + u16(0x0003, 2, 520, 30)]
avances = [500, 480, 460, 980]; bords = [0, 50, 80, 50]
octets8 = lambda v: bytes([len(v) - 1]) + bytes(x & 255 for x in v); mots = lambda v: bytes([0x40 | len(v) - 1]) + u16(*v); zeros = lambda n: bytes([0x80 | n - 1])
def points(l):                                           # des numéros en octets, par écarts
    d = [l[0]] + [b - a for a, b in zip(l, l[1:])]; return bytes([len(l), len(l) - 1]) + bytes(d)
def variation(tuples, communs=None):
    tete = donnees = b""; corps = communs or b""
    for index, coords, d in tuples: tete += u16(len(d), index) + coords; donnees += d
    o = u16(len(tuples) | (0x8000 if communs else 0), 4 + len(tete)) + tete + corps + donnees; return o + b"\0" * (len(o) % 2)
g1 = variation([(0xA000, f2(0, 1), points([0, 2, 6, 11]) + mots([-30, 300, 90, 60]) + octets8([0, 20, 0, 0])),                 # quelques points : les autres suivent
                (0xC000, f2(0, .5) + f2(0, .2) + f2(0, .9), octets8([10, 0]) + octets8([20, -5])),                              # les points communs, autour du milieu
                (0xA000, f2(0, -1), b"\0" + octets8([5] * 11 + [25]) + zeros(2) + zeros(14)),
                (0xA000, f2(1, 1), b"\0" + octets8([99] * 14) + zeros(14))], points([1, 8]))                                           # l'autre axe reste à son défaut : rien
g2 = variation([(0x2000, b"", b"\0" + octets8([-10, 60, 60, -10, 0, 50, 0, 0]) + octets8([0, 0, 40, 40, 0, 0, 0, 0]))])        # le pic partagé ; tous les points
g3 = variation([(0xA000, f2(0, 1), b"\0" + octets8([0, 70, -8, 100, 0, 0]) + octets8([0, 12, 0, 0, 0, 0]))])                    # le décalage d'un morceau, et l'origine
var = [b"", g1, g2, g3]; ou = [0]
for v in var: ou.append(ou[-1] + len(v))
partages = f2(0, 1); gvar = u16(1, 0, 2, 1) + u32(20 + 2 * 5) + u16(4, 0) + u32(20 + 2 * 5 + len(partages)) + u16(*[x // 2 for x in ou]) + partages + b"".join(var)
fvar = u16(1, 0, 16, 2, 2, 20, 0, 12) + b"wdth" + u32(75 << 16, 100 << 16, 125 << 16) + u16(0, 256) + b"wght" + u32(100 << 16, 400 << 16, 900 << 16) + u16(0, 257)
avar = u16(1, 0, 0, 2) + u16(3) + f2(-1, -1, 0, 0, 1, 1) + u16(4) + f2(-1, -1, 0, 0, .4, .3, 1, 1)
region = u16(2, 1) + f2(0, 0, 0) + f2(0, 1, 1); magasin = u16(1) + u32(12) + u16(1) + u32(12 + len(region)) + region + u16(4, 1, 1, 0) + u16(0, 61, 50, 108)
hvar = u16(1, 0) + u32(20, 0, 0, 0) + magasin
loca = [0]
for g in glyphes: loca.append(loca[-1] + len(g))
cmap = u16(0, 1, 3, 1) + u32(12) + u16(4, 40, 0, 6, 4, 1, 2) + u16(0x62, 0x65, 0xFFFF, 0) + u16(0x61, 0x65, 0xFFFF) + u16(1 - 0x61, 3 - 0x65, 1) + u16(0, 0, 0)
T = {b"avar": avar, b"cmap": cmap, b"fvar": fvar, b"glyf": b"".join(glyphes), b"gvar": gvar, b"head": u32(0x10000, 0x10000, 0, 0x5F0F3CF5) + u16(0, 1000) + b"\0" * 16 + u16(50, 0, 940, 740, 0, 8, 2, 1, 0),
     b"hhea": u32(0x10000) + u16(800, -200, 0, 980, 0, 0, 980, 1, 0, 0, 0, 0, 0, 0, 0, 4), b"hmtx": b"".join(u16(a, b) for a, b in zip(avances, bords)), b"HVAR": hvar, b"loca": u32(*loca),
     b"maxp": u32(0x10000) + u16(4, 10, 2, 14, 3, 1, 0, 0, 0, 0, 0, 0, 2, 1)}
tete = u32(0x10000) + u16(len(T), 0, 0, 0); place = 12 + 16 * len(T); rep = corps = b""
for n in sorted(T): rep += n + u32(0, place + len(corps), len(T[n])); corps += T[n] + b"\0" * (-len(T[n]) % 4)
police = tete + rep + corps
ft = C.CDLL("libfreetype.so.6"); P = C.POINTER
class Vec(C.Structure): _fields_ = [("x", C.c_long), ("y", C.c_long)]
class Gen(C.Structure): _fields_ = [("d", C.c_void_p), ("f", C.c_void_p)]
class Bmp(C.Structure): _fields_ = [("a", C.c_uint * 2), ("p", C.c_int), ("b", C.c_void_p), ("n", C.c_ushort), ("m", C.c_ubyte * 2), ("q", C.c_void_p)]
class Out(C.Structure): _fields_ = [("nc", C.c_short), ("np", C.c_short), ("pts", P(Vec)), ("tags", C.c_void_p), ("ct", C.c_void_p), ("flags", C.c_int)]
class Slot(C.Structure): _fields_ = [("z", C.c_void_p * 3), ("gi", C.c_uint), ("gen", Gen), ("m", C.c_long * 8), ("lh", C.c_long * 2), ("adv", Vec), ("fmt", C.c_ulong), ("bmp", Bmp), ("bl", C.c_int * 2), ("o", Out)]
class Face(C.Structure): _fields_ = [("l", C.c_long * 5), ("n", C.c_void_p * 2), ("nfs", C.c_int), ("s", C.c_void_p), ("ncm", C.c_int), ("c", C.c_void_p), ("gen", Gen), ("bb", C.c_long * 4), ("u", C.c_ushort), ("v", C.c_short * 7), ("slot", P(Slot))]
lib = C.c_void_p(); ft.FT_Init_FreeType(C.byref(lib)); tmp = tempfile.NamedTemporaryFile(suffix=".ttf"); tmp.write(police); tmp.flush(); f = P(Face)()
assert ft.FT_New_Face(lib, tmp.name.encode(), 0, C.byref(f)) == 0
attendus = []
for poids in (100, 250, 550, 700, 900):
    assert ft.FT_Set_Var_Design_Coordinates(f, 2, (C.c_long * 2)(100 << 16, poids << 16)) == 0
    for g in (1, 2, 3):
        assert ft.FT_Load_Glyph(f, g, 1) == 0
        s = f.contents.slot.contents; attendus.append((poids, g, s.m[4], [(s.o.pts[k].x, s.o.pts[k].y) for k in range(s.o.np)]))
o = ["/* variable_essais.h : fait par outils/essais_variable.py. */", "static const unsigned char police_variable[] = {" + ",".join(map(str, police)) + "};",
     "static const struct { int poids, glyphe, avance, nb; short p[14][2]; } figes[] = {"]
o += ["    {%d, %d, %d, %d, {%s}}," % (a, b, c, len(d), ", ".join("{%d, %d}" % q for q in d)) for a, b, c, d in attendus]; open(sys.argv[1], "w").write("\n".join(o) + "\n};\n")
