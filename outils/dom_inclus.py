"""dom_inclus.py js/dom.js js/entites.txt > dom_texte.inc : le DOM en texte C, commentaires et retraits ôtés, pour outils/dom_compile.c."""
import re, sys
t = open(sys.argv[1], encoding="utf-8").read()
t = re.sub(r"(?m)^\s+", "", re.sub(r"(?m)^/\*[\s\S]*?\*/[ \t]*$", "", t))
t = re.sub(r"[ \t]*/\* [^\n]*?\*/[ \t]*$", "", t, flags=re.M)
# Nos champs internes, écrits « _nom » dans dom.js, deviennent « ªnom » : des sites rangent leurs propres _a, _c, _t… sur les éléments (js/hote.c emploie les mêmes, CHAMP).
t = re.sub(r"(?<![\w$])_(?!_)([A-Za-z]\w*)", "\u00aa\\1", t)


def c(nom, t):
    o = t.encode("utf-8"); lignes = []
    print(f"static const char {nom}[] = {{")
    for i in range(0, len(o), 32): print(",".join(str(b if b < 128 else b - 256) for b in o[i:i + 32]) + ",")
    print("0};")


c("dom_js", t); c("entites_js", open(sys.argv[2]).read())
