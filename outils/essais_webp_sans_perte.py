"""Les WebP sans perte (VP8L) des essais du cœur (RC4, critère C4a), faits par Pillow (libwebp).

    essais_webp_sans_perte.py

Écrit tests/pages/webp/spNN-nom.webp (WebP sans perte : un chunk 'VP8L') et alphNN-nom.webp (WebP avec perte et
transparence : son chunk 'ALPH', compressé en sans perte, sert d'essai au flux VP8L sans en-tête), et
tests/coeur/webp_sans_perte_essais.h :
- pour chaque fichier sans perte : son chemin, sa taille, et la somme de contrôle des pixels décodés par Pillow,
  s = s × 31 + octet (32 bits), sur les octets R, V, B, A de chaque pixel, rangée après rangée ;
- pour chaque canal alpha : le fichier, la taille de l'image, la place et la longueur du flux VP8L dans le fichier
  (après l'octet d'en-tête de l'ALPH), son filtre, et la somme de contrôle (même formule) des valeurs alpha décodées
  par Pillow.
Images synthétiques, sans droits d'auteur.
"""
import io
import random
import struct
from pathlib import Path

from PIL import Image

RACINE = Path(__file__).resolve().parent.parent
DOSSIER = RACINE / "tests" / "pages" / "webp"
ENTETE = RACINE / "tests" / "coeur" / "webp_sans_perte_essais.h"


def uni(w, h, r):
    return Image.new("RGB", (w, h), (40, 120, 200))


def degrade(w, h, r):
    im = Image.new("RGB", (w, h))
    im.putdata([((x * 255) // max(1, w - 1), (y * 255) // max(1, h - 1), ((x + y) * 3) & 255)
                for y in range(h) for x in range(w)])
    return im


def couleurs(n):
    def f(w, h, r):
        pal = [(r.randrange(256), r.randrange(256), r.randrange(256)) for _ in range(n)]
        im = Image.new("RGB", (w, h))
        im.putdata([pal[((x // 3) + (y // 2) * 7 + r.randrange(2)) % n] for y in range(h) for x in range(w)])
        return im
    return f


def bruit(w, h, r):
    im = Image.new("RGB", (w, h))
    im.putdata([(r.randrange(256), r.randrange(256), r.randrange(256)) for _ in range(w * h)])
    return im


def alpha_variable(w, h, r):
    im = Image.new("RGBA", (w, h))
    im.putdata([((x * 7) & 255, (y * 11) & 255, 128, (x * 255 // max(1, w - 1) + r.randrange(-8, 9)) & 255)
                for y in range(h) for x in range(w)])
    return im


def alpha_nul(w, h, r):
    """Des zones d'alpha nul dont le RVB est gardé (exact=True)."""
    im = Image.new("RGBA", (w, h))
    im.putdata([((x * 9) & 255, (y * 5) & 255, (x ^ y) & 255, 0 if (x // 4 + y // 4) % 3 == 0 else 200)
                for y in range(h) for x in range(w)])
    return im


def motif(w, h, r):
    """Un motif répété : des références arrière et le cache de couleurs."""
    tuile = [(r.randrange(256), r.randrange(256), r.randrange(256)) for _ in range(5 * 3)]
    im = Image.new("RGB", (w, h))
    im.putdata([tuile[(x % 5) + 5 * (y % 3)] for y in range(h) for x in range(w)])
    return im


def photo(w, h, r):
    """Une « photo » synthétique : dégradés, bords nets, bruit léger."""
    im = Image.new("RGB", (w, h))
    px = []
    for y in range(h):
        for x in range(w):
            v = ((x * 255) // max(1, w - 1), (y * 255) // max(1, h - 1), ((x ^ y) * 37) & 255)
            if (x // 13 + y // 9) % 3 == 0:
                v = (255 - v[0], v[2], v[1])
            px.append(tuple(max(0, min(255, c + r.randint(-6, 6))) for c in v))
    im.putdata(px)
    return im


# (nom, fabrique, largeur, hauteur, options de Pillow)
CAS = [
    ("uni", uni, 16, 16, {}),
    ("degrade", degrade, 61, 43, {"method": 4}),
    ("2-couleurs", couleurs(2), 37, 29, {}),
    ("4-couleurs", couleurs(4), 41, 23, {}),
    ("16-couleurs", couleurs(16), 53, 31, {}),
    ("200-couleurs", couleurs(200), 47, 35, {}),
    ("bruit", bruit, 64, 48, {"method": 0, "quality": 0}),
    ("alpha", alpha_variable, 59, 41, {"method": 6, "quality": 100}),
    ("alpha-nul-exact", alpha_nul, 45, 33, {"exact": True}),
    ("grand", photo, 211, 157, {"method": 5, "quality": 90}),
    ("impair", photo, 3, 97, {}),
    ("pixel", uni, 1, 1, {}),
    ("motif", motif, 128, 64, {"method": 6}),
]

# Canaux alpha (chunk ALPH d'un WebP avec perte) : (nom, largeur, hauteur, options)
ALPHAS = [
    ("alph-degrade", 57, 39, {"quality": 80, "method": 4}),
    ("alph-zones", 64, 40, {"quality": 50, "method": 6}),
]


def somme(octets):
    s = 0
    for o in octets:
        s = (s * 31 + o) & 0xFFFFFFFF
    return s


def chunks(donnees):
    """Les chunks d'un fichier RIFF/WEBP : (fourcc, début des données, longueur)."""
    assert donnees[:4] == b"RIFF" and donnees[8:12] == b"WEBP"
    i, r = 12, []
    while i + 8 <= len(donnees):
        fourcc, n = donnees[i:i + 4], struct.unpack("<I", donnees[i + 4:i + 8])[0]
        r.append((fourcc, i + 8, n))
        i += 8 + n + (n & 1)
    return r


def main():
    DOSSIER.mkdir(parents=True, exist_ok=True)
    lignes = ["/* Produit par outils/essais_webp_sans_perte.py (RC4) : les WebP sans perte de tests/pages/webp/ (sp*) et la",
              "   somme de contrôle des pixels R, V, B, A décodés par Pillow ; les canaux alpha compressés (alph*) : place",
              "   et longueur du flux VP8L dans le fichier, filtre, somme des valeurs alpha décodées par Pillow. */",
              "struct EssaiSansPerte {", "    const char *nom, *fichier;", "    int largeur, hauteur;",
              "    unsigned long somme;", "};", "", "static const struct EssaiSansPerte essais_sans_perte[] = {"]
    for k, (nom, fabrique, w, h, options) in enumerate(CAS, 1):
        im = fabrique(w, h, random.Random(k))
        b = io.BytesIO()
        im.save(b, "WEBP", lossless=True, **options)
        donnees = b.getvalue()
        assert donnees[12:16] == b"VP8L", (nom, donnees[12:16])
        f = DOSSIER / f"sp{k:02d}-{nom}.webp"
        f.write_bytes(donnees)
        decode = Image.open(f)
        decode.load()
        rgba = decode.convert("RGBA")
        assert rgba.size == (w, h)
        lignes.append(f'    {{"{nom}", "tests/pages/webp/{f.name}", {w}, {h}, 0x{somme(rgba.tobytes()):08X}UL}},')
    lignes += ["};", "", "struct EssaiAlpha {", "    const char *nom, *fichier;", "    int largeur, hauteur;",
               "    unsigned long debut, longueur;   /* le flux VP8L sans en-tête, après l'octet d'en-tête de l'ALPH */",
               "    int filtre;", "    unsigned long somme;", "};", "", "static const struct EssaiAlpha essais_alpha[] = {"]
    for k, (nom, w, h, options) in enumerate(ALPHAS, 1):
        r = random.Random(100 + k)
        im = Image.new("RGBA", (w, h))
        im.putdata([((x * 5) & 255, (y * 7) & 255, ((x + y) * 3) & 255,
                     (x * 255 // (w - 1)) if k == 1 else (0 if (x // 8 + y // 5) % 2 else 255 - r.randrange(64)))
                    for y in range(h) for x in range(w)])
        b = io.BytesIO()
        im.save(b, "WEBP", lossless=False, **options)
        donnees = b.getvalue()
        alph = [c for c in chunks(donnees) if c[0] == b"ALPH"]
        assert alph, nom
        _, debut, n = alph[0]
        entete = donnees[debut]
        assert entete & 3 == 1, (nom, "ALPH non compressé")      # compressé en sans perte
        filtre = (entete >> 2) & 3
        f = DOSSIER / f"alph{k:02d}-{nom}.webp"
        f.write_bytes(donnees)
        decode = Image.open(f)
        decode.load()
        alpha = decode.convert("RGBA").tobytes()[3::4]
        lignes.append(f'    {{"{nom}", "tests/pages/webp/{f.name}", {w}, {h}, {debut + 1}UL, {n - 1}UL, {filtre}, '
                      f'0x{somme(alpha):08X}UL}},')
    lignes += ["};", ""]
    ENTETE.write_text("\n".join(lignes))
    print(f"{len(CAS)} WebP sans perte et {len(ALPHAS)} canaux alpha écrits dans {DOSSIER.relative_to(RACINE)}, "
          f"{ENTETE.relative_to(RACINE)}")


if __name__ == "__main__":
    main()
