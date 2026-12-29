"""contrat_pile.py EN-TÊTE : le même en-tête, où les fonctions que porte une structure prennent leurs paramètres sur la pile.

Caravelle les passe en registres (-mregparm). Celles de la fenêtre de Rivage Horizon sont dans un autre programme, qui les attend sur la pile :
« type (*nom)(…); » devient « __stdargs type (*nom)(…); ». L'en-tête d'origine, repris de Rivage tel quel, n'est pas touché."""
import re
import sys

texte = open(sys.argv[1], encoding="utf-8").read()
neuf, faites = re.subn(r"^( +)(\S.*?\(\*[a-z_]+\)\()", r"\1__stdargs \2", texte, flags=re.M)
if faites != len(re.findall(r"\(\*\w+\)\(", texte)) or not faites:
    sys.exit("une fonction du contrat n'a pas été reconnue")
sys.stdout.write("/* Fait par outils/contrat_pile.py : ne pas modifier. */\n" + neuf)
