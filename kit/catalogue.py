#!/usr/bin/env python3
"""Compiler les textes d'une application en valeurs C et catalogue Amiga IFF CTLG."""
import argparse
import json
from pathlib import Path
import re
from struct import pack


def _unique(paires):
    objet = {}
    for cle, valeur in paires:
        if cle in objet:
            raise ValueError(f"Clé JSON répétée : {cle}")
        objet[cle] = valeur
    return objet


def _texte(texte):
    if not isinstance(texte, str) or "\0" in texte:
        raise ValueError(f"Chaîne sans caractère nul attendue : {texte!r}")
    return texte.encode("latin-1")


def _chaine_c(texte):
    # Les échappements octaux de largeur fixe préservent les octets Latin-1,
    # même devant un chiffre ou pour un compilateur en UTF-8.
    octets = _texte(texte)
    contenu = "".join(chr(c) if 32 <= c < 127 and chr(c) not in '"\\?'
                      else f"\\{c:03o}" for c in octets)
    return '"' + contenu + '"'


def _bloc(nom, donnees):
    return nom + pack(">I", len(donnees)) + donnees + bytes(len(donnees) % 2)


def compiler(source, *, langue="français", date=None):
    """Renvoie le texte de l'en-tête et les octets du catalogue français."""
    if not isinstance(source, dict) or set(source) != {"catalog", "version", "strings"}:
        raise ValueError("Champs attendus : catalog, version, strings")
    nom, version, messages = source["catalog"], source["version"], source["strings"]
    if not isinstance(nom, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,21}\.catalog", nom):
        raise ValueError("Nom de fichier .catalog invalide ou supérieur à 30 octets")
    if type(version) is not int or not 1 <= version <= 65535:
        raise ValueError("Version de catalogue attendue entre 1 et 65535")
    if not isinstance(messages, dict) or not messages:
        raise ValueError("Le champ strings doit contenir au moins un message")
    lignes = [f'#define CATALOGUE "{nom}"', f"#define CATALOGUE_VERSION {version}"]
    ids = {}
    for cle, entree in messages.items():
        if not re.fullmatch("[A-Z][A-Z0-9_]*", cle) or cle + "_TEXTE" in messages:
            raise ValueError(f"Clé invalide ou conflit de macros : {cle}")
        if not isinstance(entree, dict) or set(entree) != {"id", "en", "fr"}:
            raise ValueError(f"{cle} doit contenir id, en et fr")
        numero = entree["id"]
        if type(numero) is not int or not 0 <= numero <= 0x7fffffff or numero in ids:
            raise ValueError(f"Identifiant invalide ou répété pour {cle} : {numero}")
        ids[numero] = cle
    chaines = bytearray()
    for numero, cle in sorted(ids.items()):
        entree = messages[cle]
        lignes += [f"#define MSG_{cle} {numero}",
                   f'#define MSG_{cle}_TEXTE {_chaine_c(entree["en"])}']
        brut = _texte(entree["fr"]) + b"\0"
        chaines += pack(">II", numero, len(brut)) + brut + bytes(-len(brut) % 4)
    signature = f"$VER: {nom} {version}.0"
    if date:
        signature += f" ({date})"
    corps = (b"CTLG" + _bloc(b"FVER", _texte(signature) + b"\0")
             + _bloc(b"LANG", _texte(langue) + b"\0") + _bloc(b"CSET", bytes(32))
             + _bloc(b"STRS", chaines))
    return "\n".join(lignes) + "\n", _bloc(b"FORM", corps)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--entete", type=Path, required=True)
    parser.add_argument("--catalogues", type=Path, required=True)
    args = parser.parse_args()
    try:
        source = json.loads(args.source.read_text(encoding="utf-8"), object_pairs_hook=_unique)
        entete, donnees = compiler(source)
        cible = args.catalogues / "français" / source["catalog"]
        if len({p.resolve() for p in (args.source, args.entete, cible)}) != 3:
            raise ValueError("Choisir trois chemins distincts")
        cible.parent.mkdir(parents=True, exist_ok=True)
        args.entete.parent.mkdir(parents=True, exist_ok=True)
        args.entete.write_text(entete, encoding="ascii")
        cible.write_bytes(donnees)
    except (OSError, ValueError) as erreur:
        parser.error(str(erreur))


if __name__ == "__main__":
    main()
