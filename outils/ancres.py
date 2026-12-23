"""Les autorités de confiance de Caravelle : d'un fichier PEM au fichier Caravelle.ancres lu par l'Amiga.

    ancres.py BRSSL CERTIFICATS.pem SORTIE

BRSSL est l'outil brssl de BearSSL 0.6 (construit sur le PC) ; « brssl ta » lit les certificats et en tire les
ancres de confiance (nom et clé publique). Ce script les écrit dans un format binaire simple, gros-boutiste :

    « CARANC1\\n »                      8 octets
    nombre d'ancres                     2 octets
    pour chaque ancre :
        type de clé (1 RSA, 2 EC)       1 octet
        drapeaux (1 : autorité)         1 octet
        longueur du nom, nom (DER)      2 octets + n
        RSA : longueur, module ; longueur, exposant      2 + n, 2 + n
        EC  : courbe (23, 24 ou 25), longueur, point    1, 2 + n

Le fichier se remplace sans recompiler Caravelle (sonde S7).
"""
import re
import struct
import subprocess
import sys

COURBES = {"BR_EC_secp256r1": 23, "BR_EC_secp384r1": 24, "BR_EC_secp521r1": 25}


def lire(sortie_brssl):
    tableaux = {nom: bytes(int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", corps))
                for nom, corps in re.findall(r"static const unsigned char (\w+)\[\] = \{(.*?)\};", sortie_brssl, re.S)}
    ancres = []
    motif = re.compile(r"\{\s*\(unsigned char \*\)(TA\d+)_DN, sizeof \w+\s*\},\s*(BR_X509_TA_CA|0),\s*\{\s*"
                       r"BR_KEYTYPE_(RSA|EC),\s*\{\s*\.(?:rsa|ec) = \{(.*?)\}\s*\}", re.S)
    for ta, drapeaux, type_cle, corps in motif.findall(sortie_brssl):
        nom = tableaux[ta + "_DN"]
        if type_cle == "RSA":
            ancres.append((1, drapeaux == "BR_X509_TA_CA", nom, tableaux[ta + "_RSA_N"], tableaux[ta + "_RSA_E"]))
        else:
            courbe = COURBES[re.search(r"(BR_EC_\w+)", corps).group(1)]
            ancres.append((2, drapeaux == "BR_X509_TA_CA", nom, courbe, tableaux[ta + "_EC_Q"]))
    attendu = int(re.search(r"#define TAs_NUM\s+(\d+)", sortie_brssl).group(1))
    if len(ancres) != attendu:
        raise SystemExit(f"{len(ancres)} ancres lues au lieu de {attendu}")
    return ancres


def ecrire(ancres):
    d = bytearray(b"CARANC1\n") + struct.pack(">H", len(ancres))
    for a in ancres:
        type_cle, autorite, nom = a[0], a[1], a[2]
        d += struct.pack(">BBH", type_cle, 1 if autorite else 0, len(nom)) + nom
        if type_cle == 1:
            d += struct.pack(">H", len(a[3])) + a[3] + struct.pack(">H", len(a[4])) + a[4]
        else:
            d += struct.pack(">BH", a[3], len(a[4])) + a[4]
    return bytes(d)


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    brssl, pem, sortie = sys.argv[1:]
    texte = subprocess.run([brssl, "ta", pem], check=True, capture_output=True, text=True).stdout
    ancres = lire(texte)
    donnees = ecrire(ancres)
    with open(sortie, "wb") as f:
        f.write(donnees)
    print(f"{len(ancres)} ancres, {len(donnees)} octets -> {sortie}")
