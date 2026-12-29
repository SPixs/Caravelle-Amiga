"""police.py : une police Amiga proportionnelle, tirée d'une police TrueType libre (étape D, sonde S29).

  police.py police SOURCE.ttf TAILLE NOM DOSSIER [--largeur L] [--lisible [--revue] [--plein] [--rythme]]   écrit
      DOSSIER/NOM.font et DOSSIER/NOM/<hauteur>
  police.py apercu SOURCE.ttf TAILLE TEXTE.txt IMAGE.png [--largeur L] [options de police]   le texte rendu comme
      sur l'écran Classic (rangées doublées)
  police.py rendre DOSSIER/NOM/<hauteur> TEXTE IMAGE.png   une ligne de texte avec la police écrite (pour les essais)

Chaque caractère Latin-1 (32 à 255) est rendu en noir et blanc par la libfreetype du système (ctypes), à la taille
en pixels donnée, avec l'interlettrage de la police (avance arrondie au pixel par FreeType). --largeur L (sonde S33)
donne une taille horizontale différente : L pixels de large pour TAILLE de haut. Les pixels de l'écran Classic sont
deux fois plus hauts que larges ; à 13 × 9, DejaVu Sans prend la largeur du texte de Chrome (Liberation Sans à
13 px) sans changer de hauteur. La hauteur est recadrée sur l'encre de
tous les caractères (accents compris) : pas de rangée vide en haut ni en bas. Sur Amiga, un caractère proportionnel
avance de son approche (tf_CharKern, ajoutée avant le dessin) plus sa chasse (tf_CharSpace) : l'approche est la
marge gauche du dessin, la chasse l'avance FreeType moins cette marge. Le fichier de taille est un exécutable
Amiga (un seul segment, relogeable) qui contient un DiskFontHeader et sa TextFont : même disposition que les polices
de Rivage (rivage/tall.py), avec chasse (tf_CharSpace) et approche (tf_CharKern) par caractère. Les caractères 127 à
159 et ceux que la police n'a pas prennent le dessin « inconnu » (un rectangle).

--lisible (sonde S30) : chaque dessin est ramené à son encre, sans approche, et avance d'une colonne de blanc de
plus que son encre (l'arrondi de FreeType laissait des lettres se toucher, d'autres s'écarter) ; le « I » capitale
prend deux empattements (il ressemblait au « l ») ; le point, la virgule, les deux-points et le point-virgule ont deux
colonnes de blanc de chaque côté (sonde S30 : avec une seule, « 2.1 » se lisait « 21 »).

--revue (sonde S32, après --lisible) : les corrections retenues de la revue par quatre sous-agents. Les lettres
accentuées sont refaites (la lettre de base et un accent dessiné, centré : À et Á étaient identiques) ; les guillemets
« » deviennent des chevrons (c'étaient des pâtés) ; les pixels de coin intérieur des courbes sont ôtés ; les arches de
n h m u a sont arrondies ; dix dessins sont retouchés ; ø Ø ð descendent sur la ligne de base ; le « 1 » prend un
drapeau sans pied (il ne différait du « I » que d'un pixel) ; la ligne de base est déclarée une rangée plus bas, sans
changer les dessins, pour que le soulignement de graphics.library ne colle plus aux lettres. Sur une police plus
large que haute (S33), %, ³ et ß gardent le dessin de FreeType, et les grumeaux épargnent les diagonales ; le « 1 »
y prend un drapeau en biais et un pied (S34 : celui de FreeType se lisait « I »).

Plusieurs tailles (S43) : écrire une police dans un dossier où elle existe déjà ajoute sa taille au fichier .font.

--plage A-B (RF40) : seuls les caractères A à B (et le dessin « inconnu ») : une partie d'une police trop grande pour
les 64 Kio d'une police Amiga (tf_Message.mn_Length) ; Caravelle en réunit les parties (core/peinture.h).

Le gras (RF42) : tf_BoldSmear, l'étalement des dessins vers la droite par graphics.library et le peintre de Caravelle,
est d'une colonne jusqu'à 29 rangées, puis d'une de plus par tranche de 20 (52 rangées : 3 ; 131 : 7).

--chasses SOURCE RAPPORT (RF52) : après les autres options, chaque caractère prend l'avance qu'il a dans SOURCE (la
police de Chrome, Liberation Sans) à TAILLE × RAPPORT pixels (LARGEUR × RAPPORT avec --largeur ; 16/15 : le DejaVu
15 px d'Horizon pour le 16 px de Chrome), au moins la largeur de son dessin, le dessin au milieu de l'encre du même caractère dans SOURCE (RF56) ; le
« I » garde alors le dessin de la police. --jour (S200) : et toujours une colonne de blanc après l'encre : les titres des
écrans à palette. --lettre X SOURCE (RF56) : le caractère X pris dans une autre police.
--serre (RF56) : la dernière rangée ôtée si seuls « _ » et « | » l'occupent. --comme FICHIER (RF62) : la hauteur et la
ligne de base d'une taille déjà écrite.

--plein (sonde S34) : chaque dessin étalé d'une colonne vers la droite : des fûts de 2 colonnes, de l'épaisseur d'une
barre à l'écran (les fûts d'un pixel paraissaient trop fins). --rythme (S34) : une colonne de blanc devant les
minuscules qui commencent par un fût (« rn » se lisait « m », « minimum » faisait une palissade).

--gras (S201, après --rythme) : le gras du texte courant des écrans à palette, voir la fonction gras.

Aucune police n'est gardée dans le dépôt : elles sont faites à la construction, depuis une police installée sur le PC.
"""
import ctypes as C
import ctypes.util
import sys
from pathlib import Path
from struct import pack, unpack

from PIL import Image

PREMIER, DERNIER = 32, 255
NB = DERNIER - PREMIER + 2               # les caractères, puis le dessin « inconnu »
FPF_PROPORTIONAL, FPF_DESIGNED, FPF_DISKFONT = 0x20, 0x40, 0x02
NT_FONT = 12
CHARGER_RENDU, CIBLE_MONO = 1 << 2, 2 << 16     # FT_LOAD_RENDER, FT_LOAD_TARGET_MONO


class _Generique(C.Structure):
    _fields_ = [("data", C.c_void_p), ("finalizer", C.c_void_p)]


class _Vecteur(C.Structure):
    _fields_ = [("x", C.c_long), ("y", C.c_long)]


class _Bitmap(C.Structure):
    _fields_ = [("rows", C.c_uint), ("width", C.c_uint), ("pitch", C.c_int), ("buffer", C.POINTER(C.c_ubyte)),
                ("num_grays", C.c_ushort), ("pixel_mode", C.c_ubyte), ("palette_mode", C.c_ubyte),
                ("palette", C.c_void_p)]


class _Case(C.Structure):                          # FT_GlyphSlotRec, jusqu'à bitmap_top
    _fields_ = [("library", C.c_void_p), ("face", C.c_void_p), ("next", C.c_void_p), ("glyph_index", C.c_uint),
                ("generic", _Generique), ("metrics", C.c_long * 8), ("linearHoriAdvance", C.c_long),
                ("linearVertAdvance", C.c_long), ("advance", _Vecteur), ("format", C.c_uint), ("bitmap", _Bitmap),
                ("bitmap_left", C.c_int), ("bitmap_top", C.c_int)]


class _Face(C.Structure):                          # FT_FaceRec, jusqu'à glyph
    _fields_ = [("num_faces", C.c_long), ("face_index", C.c_long), ("face_flags", C.c_long),
                ("style_flags", C.c_long), ("num_glyphs", C.c_long), ("family_name", C.c_char_p),
                ("style_name", C.c_char_p), ("num_fixed_sizes", C.c_int), ("available_sizes", C.c_void_p),
                ("num_charmaps", C.c_int), ("charmaps", C.c_void_p), ("generic", _Generique), ("bbox", C.c_long * 4),
                ("units_per_EM", C.c_ushort), ("ascender", C.c_short), ("descender", C.c_short),
                ("height", C.c_short), ("max_advance_width", C.c_short), ("max_advance_height", C.c_short),
                ("underline_position", C.c_short), ("underline_thickness", C.c_short), ("glyph", C.POINTER(_Case))]


def _face(source, taille, largeur):
    """La police TrueType chargée par la libfreetype du système, à largeur × taille pixels (FT_Set_Pixel_Sizes) :
    Pillow ne sait rendre qu'une taille pour les deux sens."""
    nom = ctypes.util.find_library("freetype") or "libfreetype.so.6"
    ft = C.CDLL(nom)
    lib, face = C.c_void_p(), C.POINTER(_Face)()
    if ft.FT_Init_FreeType(C.byref(lib)) or ft.FT_New_Face(lib, str(source).encode(), 0, C.byref(face)):
        raise SystemExit(f"police.py : {source} illisible par {nom}")
    if ft.FT_Set_Pixel_Sizes(face, largeur, taille):
        raise SystemExit(f"police.py : taille {largeur} × {taille} refusée")
    return ft, face


def glyphes(source, taille, largeur=None):
    """Les dessins : [(colonnes en lignes de bits, largeur, approche, chasse)], la hauteur, la ligne de base et
    l'avance du « n ». taille : la taille verticale en pixels ; largeur : l'horizontale (taille par défaut)."""
    ft, face = _face(source, taille, largeur or taille)
    vus = {}                                        # code -> (lignes de 0 et 1, gauche, haut, avance)
    for code in range(PREMIER, DERNIER + 1):
        if 127 <= code <= 159 or not ft.FT_Get_Char_Index(face, code):
            continue
        if ft.FT_Load_Char(face, code, CHARGER_RENDU | CIBLE_MONO):
            continue
        g = face.contents.glyph.contents
        b = g.bitmap
        lignes = [[(b.buffer[y * b.pitch + x // 8] >> (7 - x % 8)) & 1 for x in range(b.width)] for y in range(b.rows)]
        vus[code] = (lignes, g.bitmap_left, g.bitmap_top, (g.advance.x + 32) >> 6)
    # la hauteur : de la plus haute à la plus basse rangée encrée de Latin-1 ; ascent : rangées au-dessus de la base
    ascent = descent = 0
    for lignes, _, haut, _ in vus.values():
        encre = [y for y, l in enumerate(lignes) if any(l)]
        if encre:
            ascent = max(ascent, haut - encre[0])
            descent = max(descent, encre[-1] - haut + 1)
    hauteur = ascent + descent
    resultat = []
    for code in range(PREMIER, DERNIER + 2):
        g = vus.get(code)
        if g is not None and code == ord(" "):
            resultat.append(([0] * hauteur, 0, 0, g[3]))
            continue
        if g is None or not any(any(l) for l in g[0]):
            resultat.append(None)                   # dessiné plus bas : le rectangle « inconnu »
            continue
        lignes, gauche, haut, avance = g
        w = len(lignes[0])
        rangs = [0] * hauteur
        for y, l in enumerate(lignes):
            r = ascent - haut + y
            if 0 <= r < hauteur:
                for x, v in enumerate(l):
                    if v:
                        rangs[r] |= 1 << (w - 1 - x)
        resultat.append((rangs, w, gauche, avance - gauche))     # approche, chasse : leur somme est l'avance
    # « inconnu » : un rectangle de la hauteur des capitales
    n_chasse = vus[ord("n")][3]
    w = max(3, n_chasse - 2)
    haut = max(0, ascent - vus[ord("H")][2])
    rangs = [0] * hauteur
    for r in range(haut, ascent):
        rangs[r] = (1 << w) - 1 if r in (haut, ascent - 1) else (1 << (w - 1)) | 1
    inconnu = (rangs, w, 1, w + 1)
    resultat = [g if g is not None else inconnu for g in resultat]
    return resultat, hauteur, ascent - 1, n_chasse


def lisible(dessins, empattements=True):
    """Les règles de --lisible : encre seule, approche 0, une colonne de blanc après ; empattements du « I » (sauf avec
    --chasses, RF56 : son fût d'un pixel devenait deux filets en gras, aux grandes tailles)."""
    resultat = []
    for i, (rangs, w, approche, chasse) in enumerate(dessins):
        encre = 0
        for r in rangs:
            encre |= r
        if not encre or i == 0:                         # l'espace (et tout dessin vide) garde son avance
            resultat.append((rangs, w, approche, chasse) if i == 0 else ([0] * len(rangs), 0, 0, approche + chasse))
            continue
        droite = (encre & -encre).bit_length() - 1      # colonnes vides à droite (bits de poids faible)
        largeur = encre.bit_length() - droite           # de la première à la dernière colonne encrée
        rangs = [r >> droite for r in rangs]
        if i == ord("I") - PREMIER and empattements:    # le « I » : une barre, et un empattement en haut et en bas
            lignes = [k for k, r in enumerate(rangs) if r]
            haut, bas = lignes[0], lignes[-1]
            rangs = [0b111 if k in (haut, bas) else (0b010 if haut < k < bas else 0) for k in range(len(rangs))]
            largeur = 3
        if i + PREMIER in (ord("."), ord(","), ord(":"), ord(";")):   # deux blancs de part et d'autre
            resultat.append((rangs, largeur, 1, largeur + 2))
            continue
        resultat.append((rangs, largeur, 0, largeur + 1))
    return resultat


def _grille(rangs, w):
    """Un dessin en grille : une liste de rangées, chacune une liste de 0 et de 1 de gauche à droite."""
    return [[(r >> (w - 1 - x)) & 1 for x in range(w)] for r in rangs]


def _dessin(grille, approche=0, marge=1):
    """Une grille ramenée à son encre : (rangs, largeur, approche, encre + marge de chasse)."""
    h = len(grille)
    cols = [x for x in range(len(grille[0]) if grille else 0) if any(grille[y][x] for y in range(h))]
    if not cols:
        return ([0] * h, 0, 0, 0)
    x0, x1 = cols[0], cols[-1]
    rangs = []
    for y in range(h):
        v = 0
        for x in range(x0, x1 + 1):
            v = v << 1 | grille[y][x]
        rangs.append(v)
    w = x1 - x0 + 1
    return (rangs, w, approche, w + marge)


def _grumeaux(grille):
    """Ôte les pixels de coin intérieur des courbes (« ##.## » de O, C, G...) : un pixel P qui n'a que deux voisins
    orthogonaux, H (même rangée) et V (même colonne), dont le carré H-P-V a sa quatrième case vide, et où H et V
    s'éloignent l'un de l'autre : H et V se touchent déjà en diagonale, P épaissit la courbe. Les coins vifs (E, L, T :
    les bras continuent tout droit) ne sont pas touchés, ni les diagonales en escalier de deux pixels (X, Z, ¼ des
    lettres larges, S33) : là, H ou V est candidat lui aussi, et les ôter tous deux couperait le trait. Rend le
    nombre de pixels ôtés."""
    h, w = len(grille), len(grille[0])
    g = lambda y, x: grille[y][x] if 0 <= y < h and 0 <= x < w else 0
    candidats = {}                                  # (y, x) -> [(H, V)]
    for y in range(h):
        for x in range(w):
            if not grille[y][x]:
                continue
            for dy in (-1, 1):
                for dx in (-1, 1):
                    if not (g(y, x + dx) and g(y + dy, x)):            # H et V
                        continue
                    if g(y, x - dx) or g(y - dy, x) or g(y + dy, x + dx) or g(y - dy, x - dx):
                        continue                                       # autres voisins, case du carré, diagonale
                    if g(y, x + 2 * dx) or g(y + 2 * dy, x):            # un bras continue tout droit : coin vif
                        continue
                    if g(y - dy, x + dx) and g(y + dy, x - dx):         # H s'éloigne de V, V s'éloigne de H
                        candidats.setdefault((y, x), []).append(((y, x + dx), (y + dy, x)))
    a_enlever = [p for p, paires in candidats.items()
                 if any(hh not in candidats and vv not in candidats for hh, vv in paires)]
    for y, x in a_enlever:
        grille[y][x] = 0
    return len(a_enlever)


def revue(dessins, base, large=False):
    """Les règles de --revue (sonde S32) ; dessins : la sortie de lisible(), base : la ligne de base de FreeType.
    Elles gardent la hauteur, et chaque dessin reste « encre + une colonne » de chasse. large (S33 : police rendue
    plus large que haute) : %, ³ et ß gardent le dessin de FreeType, bien formé à cette largeur ; les dessins
    étroits de S32 casseraient la largeur de Chrome. Le « 1 » y prend un drapeau en biais et un pied (S34)."""
    import unicodedata
    d = list(dessins)
    idx = lambda c: ord(c) - PREMIER
    G = lambda c: _grille(d[idx(c)][0], d[idx(c)][1])
    hauteur = len(d[idx("o")][0])
    origine = list(d)

    def poser(c, grille, approche=0, marge=1):
        d[idx(c)] = _dessin(grille, approche, marge)

    def dessiner(c, haut, lignes):
        """Le dessin de c devient les lignes données (« # » = encre), posées à partir de la rangée haut."""
        gr = [[0] * max(len(l) for l in lignes) for _ in range(hauteur)]
        for k, l in enumerate(lignes):
            gr[haut + k] = [1 if ch == "#" else 0 for ch in l.ljust(len(gr[0]), ".")]
        poser(c, gr)

    # Les grumeaux des courbes (D et Ð gardent leurs coins : sinon le D se rapproche du O).
    for i, (rangs, w, a, ch) in enumerate(d):
        if w == 0 or i == len(d) - 1 or chr(i + PREMIER) in "D\u00d0":
            continue
        gr = _grille(rangs, w)
        if _grumeaux(gr):
            d[i] = _dessin(gr, a, ch - w)

    # Les arches : l'épaule de n h m (coin haut droit) et le pied de u a (coin bas gauche) arrondis.
    for c, coins in (("n", "hd"), ("h", "hd"), ("m", "hd"), ("u", "bg"), ("a", "bg")):
        gr = G(c)
        if coins == "hd":
            gr[base - 4][len(gr[0]) - 1] = 0             # la rangée de la hauteur d'x
        else:
            gr[base][0] = 0
            if c == "a":                                 # le haut du ventre du a aussi
                gr[base - 2][0] = 0
        poser(c, gr)

    # Dix retouches.
    cap = base - 6                                       # le haut des capitales et des chiffres
    gr = G("X"); gr[base] = list(reversed(gr[cap])); poser("X", gr)          # X : le bas, miroir du haut
    for c in ("3", "5"):                                 # 3 et 5 : le bas du ventre finit en pointe, comme le S
        gr = G(c); w = len(gr[0])
        gr[base - 1] = [1] + [0] * (w - 2) + [1]; gr[base] = [0] + [1] * (w - 2) + [0]; poser(c, gr)
    six = G("6")                                         # 9 : le 6 tourné d'un demi-tour
    dessiner("9", cap, ["".join("#" if v else "." for v in reversed(six[y])) for y in range(base, cap - 1, -1)])
    gr = G("R")                                          # R : le haut du ventre arrondi, comme P et B
    if gr[cap][3] and gr[cap + 1][3] and not gr[cap][4]:
        gr[cap][3] = 0; poser("R", gr)
    if not large:
        dessiner("%", cap, [".#....#", "#.#..#.", ".#..#..", "...#...", "..#..#.", ".#..#.#", "#....#."])
        dessiner("\u00b3", cap, ["###", ".##", "..#", "###"])
    dessiner("<", base - 4, ["....##", "..##..", "##....", "..##..", "....##"])
    dessiner(">", base - 4, ["##....", "..##..", "....##", "..##..", "##...."])
    if not large:
        dessiner("\u00df", base - 7, [".##.", "#..#", "#..#", "#.#.", "#..#", "#..#", "#..#", "#.#."])

    # ø Ø ð : une rangée trop haut.
    for c in ("\u00f8", "\u00d8", "\u00f0"):
        gr = G(c)
        if max(y for y in range(hauteur) if any(gr[y])) == base - 1:
            poser(c, [[0] * len(gr[0])] + gr[:-1])

    # « » : des chevrons de cinq colonnes au lieu de pâtés.
    chevron = [".#..#", "#..#.", ".#..#"]
    dessiner("\u00ab", base - 3, chevron)
    dessiner("\u00bb", base - 3, [l[::-1] for l in chevron])

    # Les lettres accentuées : la lettre de base et un accent dessiné, centré sur son corps.
    def motif(marque, c2, capitale):
        if marque == "0300":                             # grave
            return ["#.", ".#"], ((c2 - 1) // 2 if c2 % 2 else c2 // 2 - 1)
        if marque == "0301":                             # aigu
            return [".#", "#."], ((c2 - 1) // 2 if c2 % 2 else c2 // 2)
        if marque == "0302":                             # circonflexe
            return ([".##.", "#..#"], (c2 - 3) // 2) if c2 % 2 else ([".#.", "#.#"], c2 // 2 - 1)
        if marque == "0308":                             # tréma
            return (["#..#"], (c2 - 3) // 2) if c2 % 2 else (["#.#"], c2 // 2 - 1)
        if marque == "0303":                             # tilde
            return ["##.#", "#.##"], ((c2 - 3) // 2 if c2 % 2 else (c2 - 2) // 2)
        if marque == "030A" and capitale:                # Å : un vrai rond de trois rangées
            return ([".##.", "#..#", ".##."], (c2 - 3) // 2) if c2 % 2 else ([".#.", "#.#", ".#."], c2 // 2 - 1)
        return None, 0
    for code in range(0xC0, 0x100):
        c = chr(code)
        dec = unicodedata.decomposition(c).split()
        if len(dec) != 2:
            continue
        b, marque = chr(int(dec[0], 16)), dec[1]
        capitale = b.isupper()
        haut_corps = base - 6 if capitale else base - 4  # première rangée du corps : capitale, ou hauteur d'x
        corps = G(b)
        if b == "i":                                     # le i sans son point
            corps = [r if y >= haut_corps else [0] * len(r) for y, r in enumerate(corps)]
        cols = [x for x in range(len(corps[0])) if any(corps[y][x] for y in range(haut_corps, base + 1))]
        c2 = cols[0] + cols[-1]
        m, L = motif(marque, c2, capitale)
        if m is None:                                    # rond (å) et cédille : le signe d'origine, le corps refait
            og = _grille(origine[idx(c)][0], origine[idx(c)][1])
            if len(og[0]) == len(corps[0]):
                poser(c, [corps[y] if haut_corps <= y <= base else og[y] for y in range(hauteur)])
            continue
        x0, x1 = min(0, L), max(len(corps[0]), L + len(m[0]))
        gr = [[0] * (x1 - x0) for _ in range(hauteur)]
        for y in range(haut_corps, hauteur):
            for x, v in enumerate(corps[y]):
                gr[y][x - x0] |= v
        premiere = 0 if len(m) == 3 else (0 if capitale else 2) + (2 - len(m))   # le tréma sur la rangée basse
        for k, l in enumerate(m):
            for x, ch in enumerate(l):
                if ch == "#":
                    gr[premiere + k][L + x - x0] = 1
        poser(c, gr)

    # L'espace insécable comme l'espace, le trait d'union conditionnel comme le trait d'union.
    d[0xA0 - PREMIER] = d[0]
    d[0xAD - PREMIER] = d[idx("-")]

    # Le « 1 » : un drapeau, sans pied, deux colonnes. Sur une police large (S34), un drapeau en biais et un pied, sur
    # cinq colonnes : celui de FreeType, drapeau plat et pied, se lisait « I » (« 1.1 beta » : « I.I beta »).
    rangs = [0] * hauteur
    if not large:
        for k, l in enumerate([".#", "##", ".#", ".#", ".#", ".#", ".#"]):
            rangs[cap + k] = int(l.replace("#", "1").replace(".", "0"), 2)
        d[idx("1")] = (rangs, 2, 0, 3)
    else:
        for k, l in enumerate(["..#..", ".##..", "#.#..", "..#..", "..#..", "..#..", "#####"]):
            rangs[cap + k] = int(l.replace("#", "1").replace(".", "0"), 2)
        d[idx("1")] = (rangs, 5, 0, 6)
    return d


def plein(dessins):
    """--plein (sonde S34) : chaque dessin étalé d'une colonne vers la droite, l'avance élargie d'autant. Les fûts font
    2 colonnes, l'épaisseur d'une barre d'une rangée à l'écran (pixels deux fois plus hauts que larges) ; la colonne
    de blanc après l'encre reste. L'espace garde son avance."""
    resultat = []
    for i, (rangs, w, approche, chasse) in enumerate(dessins):
        if i == 0 or w == 0:
            resultat.append((rangs, w, approche, chasse))
            continue
        resultat.append(([(r << 1) | r for r in rangs], w + 1, approche, chasse + 1))
    return resultat


def trous(rangs, w):
    """Le nombre de blancs fermés d'un dessin (« o » : 1, « B » : 2)."""
    g = [[0] * (w + 2)] + [[0] + l + [0] for l in _grille(rangs, w)] + [[0] * (w + 2)]
    n = 0
    for y in range(len(g)):
        for x in range(w + 2):
            if g[y][x]:
                continue
            n += 1
            g[y][x], a_voir = 1, [(y, x)]
            while a_voir:
                b, a = a_voir.pop()
                for d, c in ((b + 1, a), (b - 1, a), (b, a + 1), (b, a - 1)):
                    if 0 <= d < len(g) and 0 <= c < w + 2 and not g[d][c]:
                        g[d][c] = 1
                        a_voir.append((d, c))
    return n - 1


# --gras : les lettres que la règle bouche ou alourdit, dessinées ; en capitale depuis le haut des capitales, en minuscule depuis leur première rangée.
GRAS = {
    "M": ["###...###", "####.####", "#########", "###.#.###", "###...###", "###...###", "###...###"],
    "N": ["###..###", "####.###", "####.###", "########", "###.####", "###.####", "###..###"],
    "W": ["###...###", "###...###", "###...###", "###.#.###", "#########", "####.####", "###...###"],
    "X": ["###..###", "###..###", ".######.", "..####..", ".######.", "###..###", "###..###"],
    "K": ["###..###", "###.###.", "######..", "#####...", "######..", "###.###.", "###..###"],
    "V": ["###..###", "###..###", "###..###", ".##..##.", ".######.", "..####..", "..####.."],
    "Y": ["###..###", "###..###", ".######.", "..####..", "...###..", "...###..", "...###.."],
    "&": ["..####...", ".##..##..", "..####...", ".###..##.", "###.####.", "###..###.", ".####.###"],
    "%": ["###...##", "#.#..##.", "###.##..", "...##...", "..##.###", ".##..#.#", "##...###"],
    "k": ["###....", "###....", "###....", "###.###", "######.", "#####..", "######.", "###.###"],
    "w": ["###...###", "###.#.###", "###.#.###", ".#######.", "..##.##.."],
    "x": ["###..###", ".######.", "..####..", ".######.", "###..###"],
    "v": ["###..###", "###..###", ".##..##.", ".######.", "..####.."],
}


def gras(dessins, base, poids=1.12):
    """--gras (S201) : le gras du texte courant des écrans à palette, à partir du maigre. Celui de l'Amiga étale chaque lettre sur la colonne de blanc qui la
    sépare de la suivante ; un dessin d'une colonne de plus par lettre (S34) élargit le texte de 13 %. Ici un fût (deux colonnes) en prend une troisième
    vers l'intérieur de la lettre, là où il reste au moins une colonne de blanc. Une lettre d'un seul fût, un signe, ou ce que cela n'épaissit pas assez (poids : son
    encre sur celle du maigre), prend une colonne de plus, si aucun de ses blancs ne se ferme. GRAS : celles qu'il a fallu dessiner."""
    import unicodedata
    r = []
    for i, (rangs, w, approche, chasse) in enumerate(dessins):
        if i == 0 or w == 0:
            r.append((rangs, w, approche, chasse))
            continue
        g = _grille(rangs, w)
        morceaux = [[(k, j) for k in range(w) for j in range(k + 1, w + 1)
                     if all(l[k:j]) and (k == 0 or not l[k - 1]) and (j == w or not l[j])] for l in g]
        futs = [(y, k, j) for y, l in enumerate(morceaux) for k, j in l if j - k == 2 and
                any(0 <= z < len(g) and any(a <= k and b >= j for a, b in morceaux[z]) for z in (y - 1, y + 1))]
        encre, large = sum(map(sum, g)), ([(x << 1) | x for x in rangs], w + 1, approche, chasse + 1)
        choix = None
        if chr(i + PREMIER).isalnum() and (len({k for _, k, _ in futs}) > 1 or any(j < w - 1 for _, _, j in futs)):
            for premiers in (False, True):               # tous les fûts, ou le premier seulement
                n = [l[:] for l in g]
                for y, k, j in futs:
                    if premiers and k != min(f[1] for f in futs):
                        continue
                    if j < w and (j + 1 >= w or not g[y][j + 1]):
                        n[y][j] = 1
                d = [int("".join(map(str, l)), 2) for l in n]
                if trous(d, w) == trous(rangs, w):
                    if sum(map(sum, n)) >= poids * encre:
                        choix = (d, w, approche, chasse)
                    break
        if choix is None:
            choix = large if trous(*large[:2]) == trous(rangs, w) else (rangs, w, approche, chasse)
        r.append(choix)
    hauteur = len(dessins[0][0])
    for i, (rangs, w, approche, chasse) in enumerate(dessins[:-1]):
        c = chr(i + PREMIER)
        lettre = unicodedata.normalize("NFD", c)
        if lettre[0] not in GRAS or len(lettre) > 2:
            continue
        dessin = GRAS[lettre[0]]
        haut, l = base - len(dessin) + 1, len(dessin[0])
        neuf = [[0] * l for _ in range(haut)] + [[int(x == "#") for x in y] for y in dessin] + [[0] * l for _ in range(hauteur - base - 1)]
        if len(lettre) == 2:                              # l'accent du maigre, étalé, au milieu
            accent = _dessin([k for k in _grille([(x << 1) | x for x in rangs[:haut]], w + 1)] or [[0]])
            for y, x in enumerate(accent[0]):
                for k in range(accent[1]):
                    neuf[y][(l - accent[1] + 1) // 2 + k] |= x >> (accent[1] - 1 - k) & 1
        r[i] = _dessin(neuf, approche)
    return r


def _cotes(rangs, w, rangees):
    """Blanc moyen dans la boîte d'encre, à gauche et à droite, sur les rangées données (0 : fût sur toute la
    hauteur ; 0,4 : rond ; 1 et plus : ouvert). Une rangée sans encre compte 4."""
    g = d = 0
    for r in rangees:
        bits = [k for k in range(w) if rangs[r] >> (w - 1 - k) & 1]
        g += min(4, bits[0]) if bits else 4
        d += min(4, w - 1 - bits[-1]) if bits else 4
    return g / len(rangees), d / len(rangees)


def rythme(dessins, base):
    """--rythme (sonde S34) : une colonne de blanc devant les minuscules dont le côté gauche est un fût (b h i k l m n p
    r u et leurs accentuées), mesuré sur la hauteur d'x. Une seule colonne entre deux fûts faisait une palissade
    (« minimum ») et « rn » se lisait « m » ; le blanc entre les mots paraissait trop grand à côté."""
    d = list(dessins)
    for i, (rangs, w, approche, chasse) in enumerate(d):
        c = chr(i + PREMIER)
        if i == len(d) - 1 or w == 0 or not (c.islower() and c.isalpha()) or c in "ªºµß":
            continue
        gauche, _ = _cotes(rangs, w, range(base - 4, base + 1))
        if gauche <= 0.25:
            d[i] = (rangs, w, approche + 1, chasse)
    return d


def _tables_ttf(d):
    n = unpack(">H", d[4:6])[0]
    t = {}
    for i in range(n):
        tag, _, off, ln = unpack(">4sLLL", d[12 + 16 * i:28 + 16 * i])
        t[tag.decode("latin-1")] = (off, ln)
    return t


def _cmap_ttf(d, off):
    """La table cmap au format 4 (Unicode) : le numéro de glyphe d'un code."""
    s = None
    for i in range(unpack(">H", d[off + 2:off + 4])[0]):
        pid, eid, so = unpack(">HHL", d[off + 4 + 8 * i:off + 12 + 8 * i])
        if unpack(">H", d[off + so:off + so + 2])[0] == 4 and (pid, eid) in ((3, 1), (0, 3), (0, 4), (0, 1)):
            s = off + so
            break
    if s is None:
        raise SystemExit("police.py : pas de table cmap Unicode")
    n2 = unpack(">H", d[s + 6:s + 8])[0]
    n = n2 // 2
    fins = unpack(">%dH" % n, d[s + 14:s + 14 + n2])
    debuts = unpack(">%dH" % n, d[s + 16 + n2:s + 16 + 2 * n2])
    deltas = unpack(">%dh" % n, d[s + 16 + 2 * n2:s + 16 + 3 * n2])
    o = s + 16 + 3 * n2
    decal = unpack(">%dH" % n, d[o:o + n2])

    def glyphe(c):
        for k in range(n):
            if debuts[k] <= c <= fins[k]:
                if not decal[k]:
                    return (c + deltas[k]) & 0xFFFF
                a = o + 2 * k + decal[k] + 2 * (c - debuts[k])
                g = unpack(">H", d[a:a + 2])[0]
                return (g + deltas[k]) & 0xFFFF if g else 0
        return 0
    return glyphe


def avances_ttf(source, px):
    """RF52 : l'avance de chaque code Latin-1 dans une police TrueType, sans hinting, à px pixels (tables head, hhea,
    hmtx, cmap) : celle de Chrome, qui place les lettres au sous-pixel."""
    d = Path(source).read_bytes()
    t = _tables_ttf(d)
    em = unpack(">H", d[t["head"][0] + 18:t["head"][0] + 20])[0]
    nh = unpack(">H", d[t["hhea"][0] + 34:t["hhea"][0] + 36])[0]
    hm = t["hmtx"][0]
    glyphe = _cmap_ttf(d, t["cmap"][0])
    r = {}
    for c in range(PREMIER, DERNIER + 1):
        g = glyphe(c)
        if g or c == 32:
            k = min(g, nh - 1)
            r[c] = unpack(">H", d[hm + 4 * k:hm + 4 * k + 2])[0] * px / em
    if 160 not in r and 32 in r:
        r[160] = r[32]
    return r


def encres_ttf(source, px):
    """RF56 : la première et la dernière abscisse de l'encre de chaque code Latin-1 dans une police TrueType, à px pixels
    (tables loca et glyf)."""
    d = Path(source).read_bytes()
    t = _tables_ttf(d)
    em = unpack(">H", d[t["head"][0] + 18:t["head"][0] + 20])[0]
    longues = unpack(">h", d[t["head"][0] + 50:t["head"][0] + 52])[0]
    glyphe = _cmap_ttf(d, t["cmap"][0])
    loca, glyf = t["loca"][0], t["glyf"][0]

    def place(k):
        return unpack(">L", d[loca + 4 * k:loca + 4 * k + 4])[0] if longues else \
            2 * unpack(">H", d[loca + 2 * k:loca + 2 * k + 2])[0]
    r = {}
    for c in range(PREMIER, DERNIER + 1):
        g = glyphe(c)
        if g and place(g) != place(g + 1):
            x0, _, x1, _ = unpack(">4h", d[glyf + place(g) + 2:glyf + place(g) + 10])
            r[c] = (x0 * px / em, x1 * px / em)
    return r


def comme(dessins, hauteur, base, modele):
    """--comme FICHIER (RF62) : la hauteur et la ligne de base d'une taille déjà écrite (la même en maigre), par des
    rangées ajoutées ou ôtées en haut et en bas ; une rangée ôtée ne peut porter que « _ » (qui remonte) et « | »."""
    h2, b2, _ = lire(modele)
    haut, bas = b2 - base, (h2 - b2) - (hauteur - base)
    resultat = []
    for i, (r, w, a, c) in enumerate(dessins):
        rangs = list(r)
        if bas < 0 and i + PREMIER == ord("_"):
            rangs = rangs[-bas:] + [0] * -bas
        perdu = (rangs[:-haut] if haut < 0 else []) + (rangs[bas:] if bas < 0 else [])
        if any(perdu) and i + PREMIER != ord("|"):
            raise SystemExit(f"police.py : --comme, de l'encre perdue ({chr(i + PREMIER)!r})")
        rangs = rangs[-haut:] if haut < 0 else [0] * haut + rangs
        rangs = rangs[:bas] if bas < 0 else rangs + [0] * bas
        resultat.append((rangs, w, a, c))
    return resultat, h2, b2


def lettre_de(dessins, code, source, taille, hauteur, base, large=None):
    """--lettre X SOURCE (RF56) : le dessin d'un caractère pris dans une autre police de la même famille, posé sur la
    même ligne de base (le « J » de DejaVu Sans descend sous elle et n'a que la moitié de la largeur de celui de
    Chrome ; celui de DejaVu Sans Mono est posé et large)."""
    autres, _, base2, _ = glyphes(source, taille, large)
    rangs, _, _, _ = autres[code - PREMIER]
    encre = 0
    for r in rangs:
        encre |= r
    droite = (encre & -encre).bit_length() - 1
    w = encre.bit_length() - droite
    neufs = [0] * hauteur
    for y, r in enumerate(rangs):
        if r and 0 <= y + base - base2 < hauteur:
            neufs[y + base - base2] = r >> droite
    resultat = list(dessins)
    resultat[code - PREMIER] = (neufs, w, 0, w + 1)
    return resultat


def serrer(dessins, hauteur):
    """--serre (RF56) : la dernière rangée ôtée quand seuls « _ » et « | » l'occupent (le « _ » remonte d'une rangée, le
    « | » est coupé d'autant) : une ligne de texte de la hauteur de celle de Chrome (18 pixels pour 16)."""
    autres = [i for i, d in enumerate(dessins) if d[0][-1] and i + PREMIER not in (ord("_"), ord("|"))]
    if autres:
        raise SystemExit(f"police.py : --serre, dernière rangée occupée par {''.join(chr(i + PREMIER) for i in autres)}")
    resultat = [((r[1:] if i + PREMIER == ord("_") else r[:-1]), w, a, c) for i, (r, w, a, c) in enumerate(dessins)]
    return resultat, hauteur - 1


def chasses_de(dessins, source, px, jour=0):
    """--chasses SOURCE RAPPORT (RF52) : chaque caractère prend l'avance qu'il a dans SOURCE (Liberation Sans, la
    police de Chrome) à TAILLE × RAPPORT pixels, arrondie, et au moins la largeur de son dessin ; le dessin (RF56)
    au milieu de l'encre du même caractère dans SOURCE. Les caractères que SOURCE n'a pas gardent la leur. jour
    (--jour, S200) : au moins une colonne de blanc après l'encre, deux lettres ne se touchent jamais."""
    a, encres = avances_ttf(source, px), encres_ttf(source, px)
    r = []
    for i, (rangs, w, approche, chasse) in enumerate(dessins):
        c = PREMIER + i
        if c not in a:
            r.append((rangs, w, approche, chasse))
            continue
        cible = max(w + jour, 1, int(a[c] + 0.5))
        gauche = 0
        if w:
            milieu = sum(encres[c]) / 2 if c in encres else cible / 2
            gauche = min(max(0, int(milieu - w / 2 + 0.5)), cible - w - jour)
        r.append((rangs, w, gauche, cible - gauche))
    return r


def preparer(source, taille, largeur=None, options=()):
    """Les dessins, la hauteur, la ligne de base déclarée et l'avance du « n », avec les options dans l'ordre :
    --lisible, --revue, --plein, --rythme, --gras."""
    dessins, hauteur, base, xsize = glyphes(source, taille, largeur)
    if "--lisible" in options:
        dessins = lisible(dessins, "--chasses" not in options)
    if "--revue" in options:
        dessins = revue(dessins, base, large=(largeur or taille) > taille)
    if "--plein" in options:
        dessins = plein(dessins)
    if "--rythme" in options:
        dessins = rythme(dessins, base)
    if "--gras" in options:
        dessins = gras(dessins, base)
    if "--serre" in options:
        dessins, hauteur = serrer(dessins, hauteur)
    if "--lettre" in options:                           # RF56 : un caractère d'une autre police de la famille
        k = options.index("--lettre")
        dessins = lettre_de(dessins, ord(options[k + 1]), options[k + 2], taille, hauteur, base, largeur)
    if "--comme" in options:                            # RF62 : la hauteur et la base de la taille maigre
        dessins, hauteur, base = comme(dessins, hauteur, base, options[options.index("--comme") + 1])
    if "--chasses" in options:                          # RF52 : les largeurs de Chrome
        k = options.index("--chasses")
        num, den = options[k + 2].split("/")
        dessins = chasses_de(dessins, options[k + 1], (largeur or taille) * int(num) / int(den), "--jour" in options)
    if "--revue" in options:
        base += 1               # déclarée une rangée plus bas : le soulignement descend, le texte ne bouge pas (S32)
    return dessins, hauteur, base, xsize


def ecrire(source, taille, nom, dossier, largeur=None, options=(), plage=None):
    dessins, hauteur, base, xsize = preparer(source, taille, largeur, options)
    premier, dernier = PREMIER, DERNIER
    if plage:                                       # RF40 : une partie (une police Amiga tient en 64 Kio)
        premier, dernier = plage
        dessins = dessins[premier - PREMIER:dernier - PREMIER + 1] + [dessins[-1]]
    # la bande de dessins : tous les caractères côte à côte, chaque rangée arrondie à un mot de 16 bits
    positions, x = [], 0
    for rangs, w, _, _ in dessins:
        positions.append((x, w))
        x += w
    modulo = (x + 15) // 16 * 2
    bande = bytearray(modulo * hauteur)
    for (rangs, w, _, _), (x0, _) in zip(dessins, positions):
        for r in range(hauteur):
            for k in range(w):
                if rangs[r] >> (w - 1 - k) & 1:
                    bit = x0 + k
                    bande[r * modulo + bit // 8] |= 0x80 >> (bit % 8)
    loc = b"".join(pack(">HH", x0, w) for x0, w in positions)
    space = b"".join(pack(">h", c) for _, _, _, c in dessins)
    kern = b"".join(pack(">h", a) for _, _, a, _ in dessins)
    nom_police = (nom + ".font").encode("latin-1")
    # DiskFontHeader (moveq #-1,d0 ; rts ; le nœud ; dfh_FileID 0x0f80 ; dfh_Name) puis la TextFont, à l'octet 58
    tete = bytearray(110)
    tete[0:4] = bytes.fromhex("70ff4e75")
    tete[12] = NT_FONT                              # dfh_DF.ln_Type
    tete[14:22] = pack(">IHH", 26, 0x0F80, 1)       # ln_Name -> dfh_Name, dfh_FileID, dfh_Revision
    tete[26:26 + len(nom_police)] = nom_police
    tete[66] = NT_FONT                              # tf_Message.mn_Node.ln_Type
    tete[68:72] = pack(">I", 26)                    # tf_Message.mn_Node.ln_Name -> dfh_Name
    a_loc = 110
    a_space = a_loc + len(loc)
    a_kern = a_space + len(space)
    a_bande = a_kern + len(kern)
    fin = a_bande + len(bande)
    # RF42 : le gras (tf_BoldSmear, l'étalement des dessins vers la droite) à proportion de la hauteur : 1 jusqu'à 29
    # rangées, puis une colonne de plus par tranche de 20 (33 rangées : 2 ; 52 : 3 ; 131 : 7)
    gras = max(1, (hauteur + 10) // 20)
    tete[76:110] = pack(">HHBBHHHHBBIHIII", fin - 58, hauteur, 0, FPF_PROPORTIONAL | FPF_DESIGNED | FPF_DISKFONT,
                        xsize, base, gras, 0, premier, dernier, a_bande, modulo, a_loc, a_space, a_kern)
    donnees = bytes(tete) + loc + space + kern + bytes(bande)
    donnees += bytes(-len(donnees) % 4)
    n = len(donnees) // 4
    reloge = [14, 68, 92, 98, 102, 106]             # ln_Name ×2, tf_CharData, tf_CharLoc, tf_CharSpace, tf_CharKern
    segment = pack(">8I", 0x3F3, 0, 1, 0, 0, n, 0x3E9, n) + donnees
    segment += pack(f">{5 + len(reloge)}I", 0x3EC, len(reloge), 0, *reloge, 0, 0x3F2)
    d = Path(dossier)
    (d / nom).mkdir(parents=True, exist_ok=True)
    (d / nom / str(hauteur)).write_bytes(segment)
    entree = pack(">256sHBB", f"{nom}/{hauteur}".encode("latin-1"), hauteur, 0,
                  FPF_PROPORTIONAL | FPF_DESIGNED | FPF_DISKFONT)
    # Le fichier .font liste toutes les tailles écrites dans ce dossier (S43) : celle-ci remplace une taille égale.
    contenu = d / f"{nom}.font"
    entrees = {hauteur: entree}
    if contenu.exists():
        ancien = contenu.read_bytes()
        for k in range(unpack(">H", ancien[2:4])[0]):
            e = ancien[4 + 260 * k:4 + 260 * (k + 1)]
            h = unpack(">H", e[256:258])[0]
            if h != hauteur:
                entrees[h] = e
    contenu.write_bytes(pack(">HH", 0x0F00, len(entrees)) + b"".join(entrees[h] for h in sorted(entrees)))
    return hauteur, base


def lire(fichier):
    """Relit un fichier de taille écrit par ecrire : (hauteur, base, dessins comme glyphes())."""
    s = Path(fichier).read_bytes()[32:]             # après l'en-tête du segment (8 mots)
    hauteur, _, _, _, base, _, _, lo, hi, a_bande, modulo, a_loc, a_space, a_kern = unpack(">HBBHHHHBBIHIII", s[78:110])
    dessins = []
    for i in range(hi - lo + 2):
        x0, w = unpack(">HH", s[a_loc + 4 * i:a_loc + 4 * i + 4])
        chasse, = unpack(">h", s[a_space + 2 * i:a_space + 2 * i + 2])
        approche, = unpack(">h", s[a_kern + 2 * i:a_kern + 2 * i + 2])
        rangs = []
        for r in range(hauteur):
            v = 0
            for k in range(w):
                bit = x0 + k
                v = v << 1 | (s[a_bande + r * modulo + bit // 8] >> (7 - bit % 8) & 1)
            rangs.append(v)
        dessins.append((rangs, w, approche, chasse))
    return hauteur, base, dessins


def chasses(fichier):
    """La chasse de chaque caractère d'un fichier de taille écrit par ecrire, telle que l'Amiga la mesure (son avance
    plus son approche) : {code: pixels}. La ligne CHASSE 0 d'une description doit la redonner (essai police, S68)."""
    premier = Path(fichier).read_bytes()[32 + 90]      # lo, dans l'en-tête que lire relit
    _, _, dessins = lire(fichier)
    return {premier + i: d[3] + d[2] for i, d in enumerate(dessins[:-1])}


def rendre(dessins, hauteur, texte):
    """Une ligne de texte : une image 1 bit de la hauteur de la police (comme Text() de graphics.library : la
    position avance de l'approche, le dessin est posé, puis elle avance de la chasse)."""
    largeur = sum(dessins[min(ord(c), DERNIER + 1) - PREMIER][2] + dessins[min(ord(c), DERNIER + 1) - PREMIER][3]
                  for c in texte) + 16
    im = Image.new("1", (max(1, largeur), hauteur), 0)
    x = 0
    for c in texte:
        i = ord(c) - PREMIER if PREMIER <= ord(c) <= DERNIER else NB - 1
        rangs, w, approche, chasse = dessins[i]
        x += approche
        for r in range(hauteur):
            for k in range(w):
                if rangs[r] >> (w - 1 - k) & 1 and 0 <= x + k < largeur:
                    im.putpixel((x + k, r), 1)
        x += chasse
    return im


if __name__ == "__main__":
    ordre = sys.argv[1]
    options = sys.argv[6:]
    largeur = int(options[options.index("--largeur") + 1]) if "--largeur" in options else None
    if ordre == "police":
        plage = tuple(int(v) for v in options[options.index("--plage") + 1].split("-")) if "--plage" in options else None
        h, b = ecrire(sys.argv[2], int(sys.argv[3]), sys.argv[4], sys.argv[5], largeur, options, plage)
        print(f"{sys.argv[4]}/{h} : hauteur {h}, ligne de base {b}")
    elif ordre == "apercu":
        dessins, hauteur, base, _ = preparer(sys.argv[2], int(sys.argv[3]), largeur, options)
        lignes = Path(sys.argv[4]).read_text(encoding="utf-8").splitlines()
        images = [rendre(dessins, hauteur, l) for l in lignes]
        w = max(i.size[0] for i in images)
        page = Image.new("1", (w, (hauteur + 1) * len(images)), 0)
        for k, i in enumerate(images):
            page.paste(i, (0, k * (hauteur + 1)))
        page = page.resize((w, 2 * page.size[1]), Image.NEAREST)   # rangées doublées, comme l'écran Classic
        page.convert("L").point(lambda v: 0 if v else 255).save(sys.argv[5])
    elif ordre == "rendre":
        hauteur, _, dessins = lire(sys.argv[2])
        rendre(dessins, hauteur, sys.argv[3]).save(sys.argv[4])
