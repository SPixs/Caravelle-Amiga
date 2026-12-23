"""Les JPEG progressifs des essais du cœur (RC3, critère C3a), faits par Pillow (libjpeg-turbo).

    essais_progressifs.py

Écrit tests/pages/progressifs/NN-nom-p.jpg (progressif : le script de libjpeg, avec approximations successives) et
NN-nom-b.jpg (de base, mêmes réglages, donc mêmes coefficients), et tests/coeur/progressifs_essais.h : pour chaque
cas, ses deux fichiers, sa taille et la somme de contrôle des pixels décodés par Pillow (celle de test_coeur.c :
s = s × 31 + octet, sur les octets RVB, ligne par ligne). Images synthétiques, sans droits d'auteur.
"""
import io
import random
from pathlib import Path

from PIL import Image

RACINE = Path(__file__).resolve().parent.parent
DOSSIER = RACINE / "tests" / "pages" / "progressifs"
ENTETE = RACINE / "tests" / "coeur" / "progressifs_essais.h"

# (nom, mode, largeur, hauteur, options de Pillow communes aux deux fichiers)
CAS = [
    ("420", "RGB", 61, 43, {"quality": 75, "subsampling": 2}),
    ("422", "RGB", 61, 43, {"quality": 75, "subsampling": 1}),
    ("444", "RGB", 61, 43, {"quality": 75, "subsampling": 0}),
    ("gris", "L", 61, 43, {"quality": 75}),
    ("420-reprise", "RGB", 61, 43, {"quality": 75, "subsampling": 2, "restart_marker_blocks": 2}),
    ("gris-reprise", "L", 61, 43, {"quality": 75, "restart_marker_rows": 1}),
    ("420-q95", "RGB", 61, 43, {"quality": 95, "subsampling": 2}),
    ("420-q20", "RGB", 61, 43, {"quality": 20, "subsampling": 2}),
    ("444-optimise", "RGB", 61, 43, {"quality": 80, "subsampling": 0, "optimize": True}),
    ("petit", "RGB", 7, 5, {"quality": 75, "subsampling": 2}),
    ("grand", "RGB", 203, 141, {"quality": 85, "subsampling": 2}),
    ("422-reprise", "RGB", 61, 43, {"quality": 75, "subsampling": 1, "restart_marker_blocks": 5}),
]


def image(mode, w, h, graine):
    """Dégradés, bords nets et bruit : des coefficients AC dans toutes les bandes."""
    r = random.Random(graine)
    im = Image.new("RGB", (w, h))
    px = []
    for y in range(h):
        for x in range(w):
            v = ((x * 255) // max(1, w - 1), (y * 255) // max(1, h - 1), ((x ^ y) * 37) & 255)
            if (x // 9 + y // 7) % 3 == 0:
                v = (255 - v[0], v[2], v[1])
            px.append(tuple(max(0, min(255, c + r.randint(-24, 24))) for c in v))
    im.putdata(px)
    return im.convert(mode)


def somme(im):
    s = 0
    for o in im.convert("RGB").tobytes():
        s = (s * 31 + o) & 0xFFFFFFFF
    return s


def main():
    DOSSIER.mkdir(parents=True, exist_ok=True)
    lignes = ["/* Produit par outils/essais_progressifs.py (RC3) : les JPEG progressifs de tests/pages/progressifs/, leur",
              "   jumeau de base (mêmes coefficients), et la somme de contrôle des pixels décodés par Pillow. */",
              "struct EssaiProgressif {", "    const char *nom, *progressif, *base;", "    int largeur, hauteur;",
              "    unsigned long somme;", "};", "", "static const struct EssaiProgressif essais_progressifs[] = {"]
    for k, (nom, mode, w, h, options) in enumerate(CAS, 1):
        im = image(mode, w, h, k)
        fichiers = {}
        for sorte, prog in (("p", True), ("b", False)):
            b = io.BytesIO()
            im.save(b, "JPEG", progressive=prog, **options)
            donnees = b.getvalue()
            assert (b"\xff\xc2" in donnees) == prog, nom
            f = DOSSIER / f"{k:02d}-{nom}-{sorte}.jpg"
            f.write_bytes(donnees)
            fichiers[sorte] = f
        decode = Image.open(fichiers["p"])
        decode.load()
        lignes.append(f'    {{"{nom}", "tests/pages/progressifs/{fichiers["p"].name}", '
                      f'"tests/pages/progressifs/{fichiers["b"].name}", {w}, {h}, 0x{somme(decode):08X}UL}},')
    lignes += ["};", ""]
    ENTETE.write_text("\n".join(lignes))
    print(f"{len(CAS)} cas écrits dans {DOSSIER.relative_to(RACINE)} et {ENTETE.relative_to(RACINE)}")


if __name__ == "__main__":
    main()
