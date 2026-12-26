"""proprietes.py > core/proprietes.inc : les propriétés CSS que lit core/cascade.c, triées (S160)."""
longues = """display position float clear box-sizing overflow-x overflow-y top right bottom left width height min-width min-height max-width max-height
margin-top margin-right margin-bottom margin-left padding-top padding-right padding-bottom padding-left border-top-width border-right-width border-bottom-width
border-left-width border-top-style border-right-style border-bottom-style border-left-style border-top-color border-right-color border-bottom-color border-left-color
border-top-left-radius border-top-right-radius border-bottom-right-radius border-bottom-left-radius background-color background-image background-repeat
background-position-x background-position-y background-size color font-size font-family font-weight font-style line-height letter-spacing word-spacing text-align
text-indent text-transform text-decoration-line text-decoration-color white-space vertical-align list-style-type list-style-position visibility opacity z-index
flex-direction flex-wrap flex-grow flex-shrink flex-basis order justify-content align-items align-content align-self justify-items justify-self row-gap column-gap
grid-template-columns grid-template-rows grid-template-areas grid-auto-columns grid-auto-rows grid-auto-flow grid-column-start grid-column-end grid-row-start
grid-row-end border-collapse border-spacing table-layout content transform translate scale object-fit aspect-ratio text-overflow -webkit-line-clamp clip clip-path
overflow-wrap column-count column-width caption-side counter-reset counter-increment
break-inside appearance
mask-image mask-repeat mask-position-x mask-position-y mask-size fill object-position-x object-position-y box-shadow animation-name animation-fill-mode
-c-position -c-repeat background-clip background-attachment -webkit-text-fill-color text-shadow filter container-type container-name direction""".split()
courtes = """margin padding border border-top border-right border-bottom border-left border-width border-style border-color border-radius background
background-position font list-style flex flex-flow gap overflow inset margin-inline margin-block padding-inline padding-block inset-inline inset-block grid-area
grid-column grid-row grid-template grid place-items place-content place-self text-decoration columns border-inline border-block mask mask-position object-position animation all container""".split()
synonymes = {"inline-size": "width", "block-size": "height", "min-inline-size": "min-width", "max-inline-size": "max-width", "min-block-size": "min-height",
             "max-block-size": "max-height", "grid-gap": "gap", "grid-row-gap": "row-gap", "grid-column-gap": "column-gap", "word-wrap": "overflow-wrap",
             "word-break": "overflow-wrap", "line-clamp": "-webkit-line-clamp", "-webkit-box-sizing": "box-sizing", "-webkit-flex": "flex",
             "-webkit-border-radius": "border-radius", "border-start-start-radius": "border-top-left-radius", "border-start-end-radius": "border-top-right-radius",
             "border-end-end-radius": "border-bottom-right-radius", "border-end-start-radius": "border-bottom-left-radius"}
for p in ("background-clip", "filter", "appearance", "box-shadow", "mask", "mask-image", "mask-repeat", "mask-position", "mask-size"):
    synonymes[f"-webkit-{p}"] = p
for p in ("animation", "animation-name", "animation-fill-mode"):
    synonymes[f"-webkit-{p}"] = p
for p in ("page-break-inside", "-webkit-column-break-inside"):
    synonymes[p] = "break-inside"
for logique, cote in (("inline-start", "left"), ("inline-end", "right"), ("block-start", "top"), ("block-end", "bottom")):
    synonymes[f"inset-{logique}"] = cote
    synonymes[f"border-{logique}"] = f"border-{cote}"
    for p in ("margin", "padding"):
        synonymes[f"{p}-{logique}"] = f"{p}-{cote}"
    for q in ("width", "style", "color"):
        synonymes[f"border-{logique}-{q}"] = f"border-{cote}-{q}"


def ident(p, c="P_"):
    return c + p.strip("-").upper().replace("-", "_")


def lignes(morceaux):
    ligne = "   "
    for m in morceaux:
        if len(ligne) + len(m) + 1 > 150:
            print(ligne)
            ligne = "   "
        ligne += " " + m
    print(ligne.rstrip(","))


print("/* proprietes.inc : fait par outils/proprietes.py ; les propriétés que lit cascade.c. */")
print("enum Propriete {")
lignes(i + "," for i in ["P_AUCUNE"] + [ident(p) for p in longues] + ["P_LONGUES"] + [ident(p, "S_") for p in courtes] + ["P_PERSO", "P_TOUTES"])
print("};\nstatic const struct { const char *nom; unsigned char id; } proprietes[] = {")
lignes('{"%s", %s},' % e for e in sorted([(p, ident(p)) for p in longues] + [(p, ident(p, "S_")) for p in courtes] +
                                          [(a, ident(b, "P_" if b in longues else "S_")) for a, b in synonymes.items()]))
print("};")
