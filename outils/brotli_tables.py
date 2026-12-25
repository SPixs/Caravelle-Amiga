"""brotli_tables.py : le dictionnaire du format Brotli (RFC 7932, annexe A) et ses 121 transformations (annexe B), pris dans la bibliothèque
libbrotlicommon du PC (licence MIT, ressources/Brotli.licence).

  brotli_tables.py ressources/Brotli.mots core/brotli_tables.inc"""
import ctypes
import sys
import zlib

L = ctypes.CDLL("libbrotlicommon.so.1")
u8, u16, u32, P = ctypes.c_uint8, ctypes.c_uint16, ctypes.c_uint32, ctypes.POINTER


class Dictionnaire(ctypes.Structure):
    _fields_ = [("bits", u8 * 32), ("places", u32 * 32), ("n", ctypes.c_size_t), ("d", P(u8))]


class Transformations(ctypes.Structure):
    _fields_ = [("n_textes", u16), ("textes", P(u8)), ("places", P(u16)), ("nb", u32), ("t", P(u8))]


L.BrotliGetDictionary.restype, L.BrotliGetTransforms.restype = P(Dictionnaire), P(Transformations)
d, t = L.BrotliGetDictionary()[0], L.BrotliGetTransforms()[0]
mots = bytes(d.d[:d.n])
assert len(mots) == 122784 and zlib.crc32(mots) == 0x5136CB04, hex(zlib.crc32(mots))
textes = [t.textes[k] for k in range(t.n_textes)]
transformations = [(t.places[t.t[3 * k]], t.t[3 * k + 1], t.places[t.t[3 * k + 2]]) for k in range(t.nb)]


def table(genre, nom, valeurs):
    ligne, s = "   ", f"static const {genre} {nom}[{len(valeurs)}] = {{\n"
    for v in valeurs:
        if len(ligne) > 140:
            s, ligne = s + ligne + "\n", "   "
        ligne += f" {v},"
    return s + ligne.rstrip(",") + "\n};\n"


open(sys.argv[1], "wb").write(mots)
with open(sys.argv[2], "w", encoding="utf-8") as f:
    f.write("/* brotli_tables.inc : fait par outils/brotli_tables.py (RFC 7932, annexes A et B). */\n")
    f.write(table("unsigned char", "mots_bits", list(d.bits[:25])))
    f.write("/* Les textes autour d'un mot : leur longueur, puis leurs octets. */\n" + table("unsigned char", "textes", textes))
    f.write("/* Une transformation : la place du texte d'avant, ce qu'elle fait du mot, la place du texte d'après. */\n")
    f.write(table("unsigned char", "transformations", [v for x in transformations for v in x]))
