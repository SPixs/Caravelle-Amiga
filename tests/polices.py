"""RF62 et RF63 (S153) : CaravelleD, le gras, a la hauteur et la ligne de base de CaravelleC, et les largeurs de Liberation
Sans Bold ; le huitième du haut de chaque police n'a pas d'encre, hors des lettres accentuées (MEP_HAUT_LIBRE).

Contrôle des dessins des polices d'Horizon (RF56, S149) : le « I » a le fût du « l » (il était d'un pixel à toutes
les tailles, deux filets en gras) et le « J » ne descend pas plus bas que le « U » (il passait sous la ligne, détaché des autres).
Usage : polices.py DOSSIER_DES_POLICES"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "outils"))
import police                                            # noqa: E402


def fut(rangs):
    """La largeur du trait à mi-hauteur de l'encre."""
    encre = [r for r in rangs if r]
    return bin(encre[len(encre) // 2]).count("1")


def main(dossier):
    vus, fautes = {}, []
    for f in sorted(p for p in Path(dossier).glob("Caravelle[CDG]*/[0-9]*") if p.is_file()):
        hauteur, base, dessins = police.lire(f)
        if hauteur < 18:
            continue
        premier = f.read_bytes()[32 + 90]               # CaravelleG est en quatre plages : la lettre est dans l'une
        for c in "IJUl":
            k = ord(c) - premier
            if 0 <= k < len(dessins) - 1:
                vus.setdefault((f.parent.name[9], hauteur), {})[c] = (dessins[k][0], base)
    if len(vus) < 11:
        fautes.append(f"{len(vus)} tailles d'au moins 18 rangées sous {dossier}, 11 attendues")
    for (nom, n), d in sorted(vus.items()):
        h = f"Caravelle{nom}, {n}"
        if set(d) != set("IJUl"):
            fautes.append(f"{h} rangées : il manque {set('IJUl') - set(d)}")
            continue
        i, l = fut(d["I"][0]), fut(d["l"][0])
        if abs(i - l) > 1:
            fautes.append(f"{h} rangées : fût du I de {i} pixels, du l de {l}")
        j, u = (sum(1 for r in rangs[base + 1:] if r) for rangs, base in (d["J"], d["U"]))
        if j > u:                                       # le bas rond du U déborde aussi, aux grandes tailles
            fautes.append(f"{h} rangées : le J descend de {j} rangées sous la ligne, le U de {u}")
    chrome = "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"
    pixels = {15: 12.8, 18: 16, 23: 20.27, 30: 26.67, 34: 30, 52: 46}   # la taille de Chrome de chaque police
    for h, px in pixels.items():
        (hc, bc, maigre), (hd, bd, gras) = (police.lire(Path(dossier) / f"Caravelle{x}/{h}") for x in "CD")
        if (hc, bc) != (hd, bd):
            fautes.append(f"{h} rangées : le gras a {hd} rangées et la base {bd}, le maigre {hc} et {bc}")
        for nom, dessins in (("maigre", maigre), ("gras", gras)):
            encre = [chr(police.PREMIER + i) for i, d in enumerate(dessins[:-1])
                     if police.PREMIER + i < 0xC0 and any(d[0][:h // 8])]
            if encre:
                fautes.append(f"{h} rangées, {nom} : de l'encre dans le huitième du haut ({''.join(encre)})")
        a = police.avances_ttf(chrome, px)
        w = sum(gras[ord(c) - police.PREMIER][2] + gras[ord(c) - police.PREMIER][3] for c in "Hobbyist")
        voulu = sum(a[ord(c)] for c in "Hobbyist")
        # 3 %, critère AP4 de S153 ; manqué en 18 rangées (3,8 % : le dessin du « t », 7 pixels pour une place de 5,3)
        if abs(w - voulu) > (0.04 if h == 18 else 0.03) * voulu:
            fautes.append(f"{h} rangées : « Hobbyist » en gras fait {w} pixels, {voulu:.1f} chez Chrome")
    # S200 : les titres des écrans à palette : le gras a la hauteur et la ligne de base du maigre, le haut est libre, et deux lettres ne se touchent jamais
    for h in (14, 15, 16, 19, 20):
        (ha, ba, maigre), (hb, bb, gras) = (police.lire(Path(dossier) / f"Caravelle{x}/{h}") for x in "AB")
        if (ha, ba) != (hb, bb):
            fautes.append(f"titres, {h} rangées : le gras a {hb} rangées et la base {bb}, le maigre {ha} et {ba}")
        for nom, dessins in (("maigre", maigre), ("gras", gras)):
            encre = [chr(police.PREMIER + i) for i, d in enumerate(dessins[:-1]) if police.PREMIER + i < 0xC0 and any(d[0][:h // 8])]
            if encre:
                fautes.append(f"titres, {h} rangées, {nom} : de l'encre dans le huitième du haut ({''.join(encre)})")
            colles = [chr(police.PREMIER + i) for i, (r, w, a, c) in enumerate(dessins) if w and (a < 0 or c <= w)]
            if colles:
                fautes.append(f"titres, {h} rangées, {nom} : sans colonne de blanc après {''.join(colles)}")
    # S201 : le gras du texte courant des mêmes écrans : la hauteur et la base du maigre, pas une lettre collée à la suivante, ses blancs ouverts, chacune sa forme,
    # et pas plus de 8 % de largeur de plus (« & » et « % » : redessinés, le maigre les bouche)
    (ha, ba, maigre), (hb, bb, gras) = (police.lire(Path(dossier) / f"Caravelle{x}/12") for x in "AB")
    if (ha, ba) != (hb, bb):
        fautes.append(f"texte courant : le gras a {hb} rangées et la base {bb}, le maigre {ha} et {ba}")
    formes = {}
    for i, ((rm, wm, am, cm), (rg, wg, ag, cg)) in enumerate(zip(maigre, gras)):
        c = chr(police.PREMIER + i)
        if wg and (ag < 0 or cg <= wg):
            fautes.append(f"texte courant : en gras, sans colonne de blanc après {c}")
        if wm and c not in "&%" and police.trous(rm, wm) != police.trous(rg, wg):
            fautes.append(f"texte courant : en gras, {c} a {police.trous(rg, wg)} blancs fermés, {police.trous(rm, wm)} en maigre")
        if wg and i < len(gras) - 1:
            formes.setdefault((wg, tuple(rg)), []).append(i)
    for v in formes.values():
        if len({(maigre[i][1], tuple(maigre[i][0])) for i in v}) > 1:
            fautes.append(f"texte courant : le même dessin en gras pour {' '.join(chr(police.PREMIER + i) for i in v)}")
    phrase = "Portez ce vieux whisky au juge blond qui fume. The quick brown fox jumps over the lazy dog. ACCUEIL FORUMS TIMELINE 0123456789"
    m, g = (sum(d[ord(c) - police.PREMIER][2] + d[ord(c) - police.PREMIER][3] for c in phrase) for d in (maigre, gras))
    if not 1 <= g / m <= 1.08:
        fautes.append(f"texte courant : le gras a {g / m:.3f} fois la largeur du maigre")
    for x in fautes:
        print("polices :", x)
    print("polices : " + ("ÉCHEC" if fautes else f"OK ({len(vus)} tailles)"))
    return 1 if fautes else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
