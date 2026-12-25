"""Les icônes du cadre de Caravelle sur un Workbench en vraies couleurs (src/cadre.c), dessinées ici, 24 × 24 pixels, lissées.

    icones_cadre.py SORTIE.h
    icones_cadre.py --voir SORTIE.ppm          les montre, huit fois plus grandes, sur le fond de la rangée puis sur celui de la bande

Un octet par pixel : la part couverte, de 0 à 127, plus 128 si c'est la seconde couleur de l'icône. Chaque forme : (couleur, contour), couleur 0 ou 1.
"""
from math import cos, hypot, pi, sin
import sys
from pathlib import Path

COTE, FINESSE = 24, 8


def trait(*points, e=1.0):
    """Une ligne brisée d'épaisseur 2e, à bouts ronds."""
    def dans(x, y):
        for (x0, y0), (x1, y1) in zip(points, points[1:]):
            dx, dy = x1 - x0, y1 - y0
            t = max(0.0, min(1.0, ((x - x0) * dx + (y - y0) * dy) / ((dx * dx + dy * dy) or 1)))
            if hypot(x - x0 - t * dx, y - y0 - t * dy) <= e:
                return True
        return False
    return dans


def polygone(*p):
    def dans(x, y):
        c = False
        for (x0, y0), (x1, y1) in zip(p, p[1:] + p[:1]):
            if (y0 > y) != (y1 > y) and x < (x1 - x0) * (y - y0) / (y1 - y0) + x0:
                c = not c
        return c
    return dans


def arc(cx, cy, rx, ry, de=0, a=360, e=1.0):
    n = max(8, int(abs(a - de) / 9))
    return trait(*[(cx + rx * cos((de + (a - de) * k / n) * pi / 180), cy + ry * sin((de + (a - de) * k / n) * pi / 180)) for k in range(n + 1)], e=e)


ICONES = [                                               # dans l'ordre de l'énumération UI_H_* de rivage_ui_horizon.h
    ("précédent", [(1, trait((5, 12), (20, 12))), (0, trait((11, 5.5), (4.5, 12), (11, 18.5), e=1.1))]),
    ("suivant", [(1, trait((4, 12), (19, 12))), (0, trait((13, 5.5), (19.5, 12), (13, 18.5), e=1.1))]),
    ("recharger", [(0, arc(12, 12.5, 7, 7, -40, -318, e=1.1)), (1, polygone((20.6, 3.6), (20.6, 11), (13.2, 11)))]),
    ("arrêter", [(0, trait((6, 6), (18, 18), e=1.2)), (0, trait((18, 6), (6, 18), e=1.2))]),
    ("accueil", [(0, trait((6, 11), (6, 19.5), (10, 19.5), (10, 14.5), (14, 14.5), (14, 19.5), (18, 19.5), (18, 11))),
                 (1, trait((3, 12), (12, 4), (21, 12), e=1.1))]),
    ("globe", [(1, trait((4, 12), (20, 12), e=0.8)), (1, arc(12, 12, 3.8, 8, e=0.7)), (0, arc(12, 12, 8.4, 8.4))]),
    ("cadenas", [(0, arc(12, 9, 3.6, 4.4, 180, 360)), (0, trait((8.4, 9), (8.4, 12))), (0, trait((15.6, 9), (15.6, 12))),
                 (1, polygone((6, 11), (18, 11), (18, 19.5), (6, 19.5))), (0, trait((12, 14.4), (12, 16), e=0.9))]),
    ("voilier", [(0, polygone((11.4, 2.5), (11.4, 14.5), (3, 14.5))), (1, polygone((13, 5.5), (13, 14.5), (19.5, 14.5))),
                 (1, polygone((2, 16.2), (22, 16.2), (18.6, 20.2), (5.4, 20.2)))]),
]


def dessiner(formes):
    pixels = []
    for y in range(COTE):
        for x in range(COTE):
            compte = [0, 0]
            for j in range(FINESSE):
                for i in range(FINESSE):
                    u, v = x + (i + 0.5) / FINESSE, y + (j + 0.5) / FINESSE
                    for couleur, dans in reversed(formes):   # la dernière est devant
                        if dans(u, v):
                            compte[couleur] += 1
                            break
            pixels.append(round(127 * sum(compte) / FINESSE ** 2) + (128 if compte[1] > compte[0] else 0))
    return pixels


def voir(sortie, icones):
    k, fonds = 8, [((255, 255, 255), (24, 48, 73), (0, 147, 145)), ((20, 46, 71), (255, 255, 255), (92, 225, 208))]
    lignes = []
    for fond, a, b in fonds:
        for y in range(COTE * k):
            for p in icones:
                for x in range(COTE * k):
                    o = p[y // k * COTE + x // k]
                    c, part = (b if o & 128 else a), o & 127
                    lignes.append(bytes(f + (e - f) * part // 127 for e, f in zip(c, fond)))
    sortie.write_bytes(b"P6 %d %d 255\n" % (COTE * k * len(icones), 2 * COTE * k) + b"".join(lignes))


def main():
    icones = [dessiner(f) for _, f in ICONES]
    if sys.argv[1] == "--voir":
        return voir(Path(sys.argv[2]), icones)
    t = ["/* Fait par outils/icones_cadre.py : ne pas modifier. */", f"#define ICONE_COTE {COTE}", f"static const UBYTE icones[{len(icones)}][{COTE * COTE}] = {{"]
    for (nom, _), p in zip(ICONES, icones):
        t.append(f"    {{ /* {nom} */")
        t += ["        " + ", ".join(map(str, p[y * COTE:(y + 1) * COTE])) + "," for y in range(COTE)]
        t.append("    },")
    Path(sys.argv[1]).write_text("\n".join(t + ["};", ""]), encoding="utf-8")


main()
