"""profil.py PROGRAMME PROFIL [N [OBJETS...]] : les N fonctions où le 68k passe son temps, d'après les points de src/profil.c et les symboles ;
avec les fichiers .o, les fonctions statiques aussi."""
import bisect
import collections
import os
import struct
import subprocess
import sys

nm = os.environ["AMIGA_SDK"] + "/toolchain/amiga-16.2/bin/m68k-amigaos-nm"
symboles = sorted((int(l.split()[0], 16), l.split()[2]) for l in subprocess.run([nm, sys.argv[1]], capture_output=True, text=True).stdout.splitlines()
                  if len(l.split()) == 3 and l.split()[1] in "tT")
globaux = {n: a for a, n in symboles}
for o in sys.argv[4:]:
    ici = [(int(l.split()[0], 16), l.split()[1], l.split()[2]) for l in subprocess.run([nm, o], capture_output=True, text=True).stdout.splitlines() if len(l.split()) == 3]
    base = next((globaux[n] - a for a, g, n in ici if g == "T" and n in globaux), None)
    if base is not None:
        symboles += [(a + base, n) for a, g, n in ici if g == "t"]
symboles.sort()
adresses = [a for a, _ in symboles]
d = open(sys.argv[2], "rb").read()
points = struct.unpack(f">{len(d) // 4}L", d)
n = collections.Counter()
places = collections.Counter()
for p in points:
    if p == 0xFFFFFFFF:
        n["(hors du programme)"] += 1
        continue
    places[p >> 24] += 1
    n[symboles[bisect.bisect_right(adresses, p & 0xFFFFFF) - 1][1]] += 1
print(f"{len(points)} points ; place du compteur dans la pile : {dict(places.most_common(4))}")
for nom, k in n.most_common(int(sys.argv[3]) if len(sys.argv) > 3 else 30):
    print(f"{100 * k / len(points):6.2f} %  {nom}")
