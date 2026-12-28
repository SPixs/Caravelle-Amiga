#!/usr/bin/env python3
"""x25519_d_abord.py BEARSSL : BearSSL 0.6 propose P-256 avant X25519 ; remet X25519 devant, comme le veut son propre commentaire.

    python3 https/x25519_d_abord.py bearssl-0.6        # avant de le compiler

Le test porte sur le compteur de la boucle et non sur le masque des courbes. Un serveur qui suit l'ordre du client prend alors P-256 : 3,9 s l'échange sur un 68020 à 28 MHz, au
lieu de 0,64. Dans le code de la poignée de main (ssl_hs_client.t0, « supported-curves 0 »), le compteur est maintenant empilé après ce test. Même longueur, mêmes sauts.
"""
from pathlib import Path
import re
import sys

CODE = ["40", "01", "00", "26", "01", "82", "80", "80", "80", "00", "17", "06", "0A", "01", "FD", "FF", "FF", "FF", "7F", "17", "01", "1D"]
SUITE = r"(,\s*T0_\w+\([^)]*\)|,\s*0x[0-9A-F]{2}){1}"


def endroits(texte, code, suite=SUITE):
    return list(re.finditer(r",\s*".join("0x" + b for b in code) + suite, texte))


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    f = Path(sys.argv[1]) / "src/ssl/ssl_hs_client.c"
    t = f.read_text()
    trouves = endroits(t, CODE)
    if not trouves and endroits(t, CODE[:1] + CODE[3:]):
        print("X25519 est déjà proposé d'abord")
        return
    if len(trouves) != 1:
        sys.exit(f"{f} : {len(trouves)} endroits à corriger au lieu d'un ; ce n'est pas BearSSL 0.6 ?")
    appel = trouves[0][1].lstrip(", \n\t")
    corrige = ["0x" + b for b in CODE[:1] + CODE[3:]] + [appel, "0x01", "0x00"]
    f.write_text(t[:trouves[0].start()] + ", ".join(corrige) + t[trouves[0].end():])
    print("X25519 est proposé d'abord ; compilez BearSSL de nouveau")


if __name__ == "__main__":
    main()
