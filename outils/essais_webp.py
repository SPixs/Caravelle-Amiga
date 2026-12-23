"""Les WebP avec perte des essais du cœur (RC4, critère C4a), faits par Pillow (libwebp).

    essais_webp.py

Écrit tests/pages/webp/NN-nom.webp et NN-nom.rvba (les pixels RVBA décodés par Pillow, rangée après rangée), et
tests/coeur/webp_essais.h : pour chaque cas, ses deux fichiers et sa taille. Le critère : écart
moyen d'au plus 1 niveau et plus grand écart d'au plus 3 niveaux sur chaque canal. Images synthétiques.
"""
import io
import random
from pathlib import Path

from PIL import Image

RACINE = Path(__file__).resolve().parent.parent
DOSSIER = RACINE / "tests" / "pages" / "webp"
ENTETE = RACINE / "tests" / "coeur" / "webp_essais.h"

# (nom, mode, largeur, hauteur, options de Pillow, en-tête attendu)
CAS = [
    ("q75", "RGB", 61, 43, {"quality": 75, "method": 4}, b"VP8 "),
    ("q20", "RGB", 61, 43, {"quality": 20, "method": 4}, b"VP8 "),
    ("q95", "RGB", 61, 43, {"quality": 95, "method": 6}, b"VP8 "),
    ("q50-m0", "RGB", 61, 43, {"quality": 50, "method": 0}, b"VP8 "),
    ("petit", "RGB", 7, 5, {"quality": 80}, b"VP8 "),
    ("pair", "RGB", 64, 48, {"quality": 70}, b"VP8 "),
    ("grand", "RGB", 203, 141, {"quality": 82}, b"VP8 "),
    ("uni", "RGB", 33, 17, {"quality": 75}, b"VP8 "),
    ("exif", "RGB", 61, 43, {"quality": 75, "exif": b"Exif\x00\x00MM\x00*\x00\x00\x00\x08\x00\x00"}, b"VP8X"),
    # avec un canal alpha (VP8X, ALPH compressé en VP8L, filtré au choix de libwebp), puis sans perte par l'enveloppe
    ("alpha", "RGBA", 61, 43, {"quality": 75}, b"VP8X"),
    ("alpha-q50", "RGBA", 61, 43, {"quality": 75, "alpha_quality": 50}, b"VP8X"),
    ("alpha-grand", "RGBA", 203, 141, {"quality": 80}, b"VP8X"),
    ("sans-perte", "RGB", 61, 43, {"lossless": True}, b"VP8L"),
    ("sans-perte-alpha", "RGBA", 61, 43, {"lossless": True, "exact": True}, b"VP8L"),
]


def image(mode, w, h, graine, uni=False):
    r = random.Random(graine)
    im = Image.new("RGB", (w, h), (120, 160, 200))
    if uni:
        return im.convert(mode)
    if mode == "RGBA":                                   # un alpha en dégradé, avec des zones pleines et vides
        rgb = image("RGB", w, h, graine)
        a = Image.new("L", (w, h))
        a.putdata([0 if x < w // 5 else 255 if x > 4 * w // 5 else (x * 255 // w + y * 3) % 256
                   for y in range(h) for x in range(w)])
        rgb.putalpha(a)
        return rgb
    px = []
    for y in range(h):
        for x in range(w):
            v = ((x * 255) // max(1, w - 1), (y * 255) // max(1, h - 1), ((x ^ y) * 37) & 255)
            if (x // 9 + y // 7) % 3 == 0:
                v = (255 - v[0], v[2], v[1])
            px.append(tuple(max(0, min(255, c + r.randint(-24, 24))) for c in v))
    im.putdata(px)
    return im.convert(mode)


def main():
    DOSSIER.mkdir(parents=True, exist_ok=True)
    lignes = ["/* Produit par outils/essais_webp.py (RC4) : les WebP avec perte de tests/pages/webp/ et les pixels RVBA",
              "   que Pillow (libwebp) en décode. */",
              "struct EssaiWebp {", "    const char *nom, *webp, *rvba;", "    int largeur, hauteur;", "};", "",
              "static const struct EssaiWebp essais_webp[] = {"]
    for k, (nom, mode, w, h, options, entete) in enumerate(CAS, 1):
        im = image(mode, w, h, 100 + k, uni=nom == "uni")
        b = io.BytesIO()
        options = dict(options)
        im.save(b, "WEBP", lossless=options.pop("lossless", False), **options)
        donnees = b.getvalue()
        assert donnees[12:16] == entete, (nom, donnees[12:16])
        f = DOSSIER / f"{k:02d}-{nom}.webp"
        f.write_bytes(donnees)
        decode = Image.open(f).convert("RGBA")
        (DOSSIER / f"{k:02d}-{nom}.rvba").write_bytes(decode.tobytes())
        lignes.append(f'    {{"{nom}", "tests/pages/webp/{f.name}", "tests/pages/webp/{k:02d}-{nom}.rvba", {w}, {h}}},')
    lignes += ["};", ""]
    ENTETE.write_text("\n".join(lignes))
    print(f"{len(CAS)} cas écrits dans {DOSSIER.relative_to(RACINE)} et {ENTETE.relative_to(RACINE)}")


if __name__ == "__main__":
    main()
