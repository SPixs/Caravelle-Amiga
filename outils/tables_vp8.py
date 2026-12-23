"""Les tables du décodeur VP8 (WebP avec perte, RC4), tirées du décodeur de référence de la RFC 6386.

    tables_vp8.py rfc6386.txt

Écrit core/vp8_tables.h : probabilités par défaut des coefficients et leurs probabilités de mise à jour, probabilités
des modes 4 × 4 des images clés, tables de quantification. Le texte de la RFC se télécharge sur
https://www.rfc-editor.org/rfc/rfc6386.txt ; le code qu'elle contient est sous la licence BSD reproduite dans
l'en-tête produit.
"""
import re
import sys
from pathlib import Path

RACINE = Path(__file__).resolve().parent.parent
SORTIE = RACINE / "core" / "vp8_tables.h"
DIMENSIONS = {"BLOCK_TYPES": "4", "COEFF_BANDS": "8", "PREV_COEFF_CONTEXTS": "3", "ENTROPY_NODES": "11"}
TABLES = [  # (fichier de la RFC, nom dans la RFC, nom dans Caravelle, type)
    ("vp8_prob_data.h", "k_coeff_entropy_update_probs", "vp8_maj_coefs", "unsigned char"),
    ("vp8_prob_data.h", "k_default_coeff_probs", "vp8_coefs_defaut", "unsigned char"),
    ("modemv_data.h", "kf_b_mode_probs", "vp8_modes4_cle", "unsigned char"),
    ("dequant_data.h", "dc_q_lookup", "vp8_quant_dc", "short"),
    ("dequant_data.h", "ac_q_lookup", "vp8_quant_ac", "short"),
]


def sources(rfc):
    """Les fichiers du décodeur de référence (section 20), sans les sauts de page de la RFC."""
    fichiers, nom = {}, None
    for l in Path(rfc).read_text(encoding="utf-8", errors="replace").split("\n"):
        m = re.match(r"^20\.(\d+)\.  (\S+)$", l)
        if m:
            nom = m.group(2)
            fichiers[nom] = []
            continue
        if re.match(r"^2[01]\.\d*\.?  ", l):
            nom = None
        if nom is None or "\f" in l or l.startswith("RFC 6386 ") or l.startswith("Bankoski, et al."):
            continue
        fichiers[nom].append(l[3:] if l.startswith("   ") else l.strip())
    return {k: "\n".join(v) for k, v in fichiers.items()}


def tableau(texte, nom):
    """Les dimensions et les valeurs du tableau nom (commentaires ôtés), dans l'ordre."""
    i = texte.index(nom)
    j = texte.index("=", i)
    entete = texte[i + len(nom):j]
    for k, v in DIMENSIONS.items():
        entete = entete.replace(k, v)
    dims = [int(x) for x in re.findall(r"\[\s*(\d+)\s*\]", entete)]
    profondeur, k = 0, j
    while True:                                          # jusqu'à l'accolade qui ferme le tableau
        k += 1
        if texte[k] == "{":
            profondeur += 1
        elif texte[k] == "}":
            profondeur -= 1
            if profondeur == 0:
                break
    corps = re.sub(r"/\*.*?\*/", "", texte[j:k + 1], flags=re.S)
    corps = re.sub(r"//[^\n]*", "", corps)
    valeurs = [int(x) for x in re.findall(r"-?\d+", corps)]
    total = 1
    for d in dims:
        total *= d
    assert len(valeurs) == total, (nom, dims, len(valeurs))
    return dims, valeurs


def imbriquer(dims, valeurs, retrait):
    """Les accolades de chaque dimension (GCC les veut : -Wmissing-braces)."""
    marge = "    " * retrait
    if len(dims) == 1:
        return [marge + "{" + ", ".join(str(v) for v in valeurs) + "}"]
    pas = len(valeurs) // dims[0]
    lignes = [marge + "{"]
    for a in range(dims[0]):
        sous = imbriquer(dims[1:], valeurs[a * pas:(a + 1) * pas], retrait + 1)
        sous[-1] += ","
        lignes += sous
    lignes.append(marge + "}")
    return lignes


def main():
    src = sources(sys.argv[1])
    licence = src["LICENSE"].strip()
    lignes = ["/* vp8_tables.h : produit par outils/tables_vp8.py depuis le décodeur de référence de la RFC 6386",
              "   (VP8), pour core/webp.c. Ces tables viennent de ce code, sous la licence suivante :", "", licence, "*/",
              "#ifndef VP8_TABLES_H", "#define VP8_TABLES_H", ""]
    for fichier, nom, nom_c, type_c in TABLES:
        dims, valeurs = tableau(src[fichier], nom)
        lignes.append(f"static const {type_c} {nom_c}{''.join(f'[{d}]' for d in dims)} =")
        lignes += imbriquer(dims, valeurs, 0)
        lignes[-1] += ";"
        lignes.append("")
    lignes.append("#endif")
    SORTIE.write_text("\n".join(lignes) + "\n")
    print(f"{SORTIE.relative_to(RACINE)} : {', '.join(t[2] for t in TABLES)}")


if __name__ == "__main__":
    main()
