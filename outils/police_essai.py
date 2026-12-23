"""police_essai.py LIBERATION_SANS.ttf SORTIE.woff : la petite police d'icônes de tests/pages/banniere.html (RF87).

Trois glyphes de Liberation Sans (« @ », « & », « # ») aux points de code U+E001 à U+E003, en WOFF 1. Liberation est sous SIL Open
Font License 1.1 : cette version réduite aussi, sous le nom que polices_lisses.py lui donne (Caravelle Lisse)."""
import struct
import sys
import zlib
from pathlib import Path

import polices_lisses

d = polices_lisses.reduire(Path(sys.argv[1]).read_bytes(), {0xE001: ord("@"), 0xE002: ord("&"), 0xE003: ord("#")})
nb = struct.unpack_from(">H", d, 4)[0]
tables, corps, o = b"", b"", 44 + 20 * nb
for i in range(nb):
    nom, somme, place, n = struct.unpack_from(">4sLLL", d, 12 + 16 * i)
    b = d[place:place + n]
    z = zlib.compress(b, 9)
    if len(z) >= n:
        z = b
    tables += struct.pack(">4sLLLL", nom, o + len(corps), len(z), n, somme)
    corps += z + b"\0" * (-len(z) & 3)
entete = struct.pack(">4sLLHHLHHLLLLL", b"wOFF", 0x10000, o + len(corps), nb, 0, len(d), 1, 0, 0, 0, 0, 0, 0)
Path(sys.argv[2]).write_bytes(entete + tables + corps)
