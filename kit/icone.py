#!/usr/bin/env python3
"""Écrire des icônes Workbench classiques ou remplacer les images d'un modèle V39."""
import argparse
from pathlib import Path
from struct import pack, pack_into, unpack_from

from PIL import Image

# DiskObject V1, suivi éventuellement du DrawerData classique, puis des Images.
MAGIE = b"\xe3\x10\x00\x01"
PALETTE = ((170, 170, 170), (0, 0, 0), (255, 255, 255), (102, 136, 187))


def _taille(largeur, hauteur, plans):
    if not (1 <= largeur <= 32767 and 1 <= hauteur < 32767 and 1 <= plans <= 8):
        raise ValueError("Dimensions ou profondeur d’image invalides")
    return 2 * ((largeur + 15) // 16) * hauteur * plans


def separer(modele):
    """Isole l'en-tête modifiable et les données de lancement d'une icône classique."""
    if modele[:4] != MAGIE or len(modele) < 78:
        raise ValueError("DiskObject V1 attendu")
    debut = 134 if any(modele[66:70]) else 78
    fin = debut
    for pos in (22, 26):
        if any(modele[pos:pos + 4]):
            if fin + 20 > len(modele) or any(modele[fin + 16:fin + 20]):
                raise ValueError("Image tronquée ou chaînée")
            fin += 20 + _taille(*unpack_from(">3H", modele, fin + 4))
    if fin > len(modele):
        raise ValueError("Icône tronquée")
    return bytearray(modele[:debut]), modele[fin:]


def assembler(entete, suite, largeur, hauteur, plans, normal, selection=None, position=None):
    """Associe un ou deux jeux de plans, lignes alignées sur des mots de 16 bits."""
    tete = bytearray(entete)
    if tete[:4] != MAGIE or len(tete) != (134 if any(tete[66:70]) else 78):
        raise ValueError("En-tête DiskObject invalide")
    taille = _taille(largeur, hauteur, plans)
    pack_into(">3H", tete, 12, largeur, hauteur + 1, 4 if selection is None else 6)
    if not any(tete[22:26]):
        pack_into(">I", tete, 22, 1)
    pack_into(">I", tete, 26, int(selection is not None))
    pack_into(">ii", tete, 58, *(position if position is not None else (-2147483648,) * 2))
    for image in (normal, selection) if selection is not None else (normal,):
        if len(image) != taille:
            raise ValueError(f"Taille de l’image incorrecte, {taille} octets attendus")
        tete += pack(">5HI2BI", 0, 0, largeur, hauteur, plans, 1, (1 << plans) - 1, 0, 0)
        tete += image
    return bytes(tete) + suite


def chaine(valeur):
    """Chaîne sur disque avec taille sur 32 bits, terminateur compris."""
    if b"\0" in valeur:
        raise ValueError("Caractère nul interdit")
    return pack(">I", len(valeur) + 1) + valeur + b"\0"


def _plans(image):
    largeur, hauteur = image.size
    taille = _taille(largeur, hauteur, 2)
    pas = 2 * ((largeur + 15) // 16)
    donnees = bytearray(taille)
    reference = Image.new("P", (1, 1))
    reference.putpalette(bytes(c for rgb in PALETTE for c in rgb))
    rgba = image.convert("RGBA")
    fond = Image.new("RGB", image.size, PALETTE[0])
    fond.paste(rgba, mask=rgba.getchannel("A"))
    pixels = fond.quantize(palette=reference, dither=Image.Dither.NONE)
    for i, stylo in enumerate(pixels.getdata()):
        y, x = divmod(i, largeur)
        for plan in range(2):
            if stylo & (1 << plan):
                donnees[(plan * hauteur + y) * pas + x // 8] |= 128 >> (x % 8)
    return bytes(donnees)


def outil(normal, selection=None, *, pile=8192, types=()):
    """Produit un DiskObject de type WBTOOL à partir d'images Pillow."""
    if type(pile) is not int or not 1 <= pile <= 0x7fffffff:
        raise ValueError("Taille de pile invalide")
    if selection is not None and selection.size != normal.size:
        raise ValueError("Les deux images doivent avoir les mêmes dimensions")
    tete = bytearray(78)
    tete[:4] = MAGIE
    pack_into(">HH", tete, 18, 1, 1)
    tete[48] = 3  # WBTOOL
    pack_into(">I", tete, 74, pile)
    suite = bytearray()
    if types:
        pack_into(">I", tete, 54, 1)
        suite += pack(">I", 4 * (len(types) + 1))
        for valeur in types:
            if not valeur.partition("=")[0].strip() or "=" not in valeur:
                raise ValueError("ToolType attendu sous la forme CLE=VALEUR")
            suite += chaine(valeur.encode("latin-1"))
    return assembler(tete, suite, *normal.size, 2, _plans(normal),
                     _plans(selection) if selection is not None else None)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tool", action="store_true", required=True)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--selection", type=Path)
    parser.add_argument("--stack", type=int, default=8192)
    parser.add_argument("--tooltype", action="append", default=[])
    parser.add_argument("-o", type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.o.resolve() in [p.resolve() for p in (args.image, args.selection) if p]:
            raise ValueError("Choisir une destination distincte des images")
        if not args.o.name.lower().endswith(".info") or len(args.o.name.encode("latin-1")) > 30:
            raise ValueError("Nom .info attendu, 30 octets maximum")
        selection = None
        if args.selection:
            with Image.open(args.selection) as image:
                selection = image.copy()
        with Image.open(args.image) as image:
            donnees = outil(image, selection, pile=args.stack, types=args.tooltype)
        args.o.parent.mkdir(parents=True, exist_ok=True)
        args.o.write_bytes(donnees)
    except (OSError, ValueError) as erreur:
        parser.error(str(erreur))


if __name__ == "__main__":
    main()
