/* page.c : des jetons HTML aux appels de mise en page (page.h).
 *
 * Chaque élément ouvert est empilé avec ce qu'il a changé (gras, lien, retrait…), pour le défaire à sa fermeture.
 * Une balise fermante referme l'élément de même nom le plus proche, et tout ce qui a été ouvert après lui ; une
 * fermante sans ouvrante est ignorée. Les fermetures implicites courantes de HTML sont appliquées : un bloc ferme
 * le <p> ouvert, un <li> ferme le <li> précédent de la même liste, une cellule ferme la précédente. */
#include "page.h"
#include "moteur.h"
#include "symboles.h"
#include "image.h"

enum {
    F_GRAS = 1, F_ITALIQUE = 2, F_SOULIGNE = 4, F_PRE = 8, F_CACHE = 16, F_LIEN = 32, F_MARGE = 64, F_BLOC = 128,
    F_TITRE = 256, F_COULEUR = 512, F_FORMULAIRE = 1024, F_TAILLE = 2048, F_ALIGNE = 4096, F_LARGE = 8192,
    F_CSS = 16384,               /* des styles de texte du CSS : ceux d'avant reviennent à la fermeture (RC5) */
    F_ZONE = 32768,              /* RF4 : sa zone (marge et bord droit) ; celle d'avant revient après sa dernière ligne */
    F_GRILLE = 65536,            /* RF4 : une grille CSS ouverte (p->grilles) */
    F_COLONNE = 131072,          /* RF4 : une colonne d'une rangée (p->rangee) */
    F_FLEX = 0x40000,            /* RF4 : une boîte flex en rangée : ses enfants vont bout à bout */
    F_EN_LIGNE = 0x80000,        /* RF4 : un bloc rendu en ligne (inline-block, enfant d'une rangée flex, flottant sans
                                    largeur) : ni ligne ni puce avant ou après lui, un blanc de chaque côté */
    F_CENTRE_BLOCS = 0x100000,   /* RF5 : <center> ou align=center : centre aussi les blocs à largeur et les tableaux */
    F_FLEX_CENTRE = 0x200000,    /* RF14 : une rangée flex centrée (justify-content: center) : ses enfants étroits au
                                    milieu */
    F_TRANSPARENT = 0x400000,    /* RF23 : un tableau d'une rangée dans une case d'un tableau en colonnes gardé : ses
                                    rangées et ses cases restent dans cette case, comme des blocs et du texte */
    F_CONTIENT = 0x800000,       /* RF32 : overflow hidden, auto ou scroll : ses flottants finissent avec lui */
    F_CENTRE_ENFANTS = 0x2000000,   /* RF78 : une grille ou une colonne flex qui centre ses enfants (pas leurs descendants) */
    F_HORS_FLUX = 0x10000000,    /* RF87 : un pseudo-élément en position absolue */
    F_BOUTON_MENU = 0x4000000,   /* RF83 : un bouton de menu : ☰ s'il ne montre rien d'autre */
    F_MENU_MONTRE = 0x8000000,   /* RF83 : un menu caché que la page montre */
    F_FLEX_COLONNE = 0x20000000, /* S200 : une boîte flex en colonne */
    F_ENFERME = 0x40000000,      /* S200 : les marges de ses enfants restent en lui (overflow, enfant d'une boîte flex) : CSS 2.1, 8.3.1 */
    F_BOITE_CASE = (int)0x80000000,   /* S200 : un bloc à fond ou à remplissages dans une case (tableau_boite) */
    F_BANDE = 0x1000000          /* RF69 : une bande qui défile (nowrap et overflow) : ses blocs en ligne sur une rangée */
};

#define AU_PIXEL(p) ((p)->mep.pixels)                   /* RF90 */
#define CORPS 8                                         /* RF91 */

/* L'indice d'une couleur 0xRRGGBB dans la table de la page, ajoutée au besoin (S26) ; 0 sans couleur, ou si la
   table est pleine. */
static int couleur_indice(struct Page *p, long rvb)
{
    int i;
    unsigned char r, v, b;
    if (rvb < 0) return 0;
    r = (unsigned char)(rvb >> 16);
    v = (unsigned char)(rvb >> 8);
    b = (unsigned char)rvb;
    for (i = 0; i < p->nb_couleurs; i++)
        if (p->couleurs[i + 1][0] == r && p->couleurs[i + 1][1] == v && p->couleurs[i + 1][2] == b) return i + 1;
    if (p->nb_couleurs + 1 >= PAGE_COULEURS) {
        long pres = 0x7FFFFFFFL;
        int choix = 0;
        if (!AU_PIXEL(p)) return 0;
        for (i = 1; i <= p->nb_couleurs; i++) {          /* RF90 : table pleine : la plus proche, plutôt qu'un pied de page sans fond */
            long dr = p->couleurs[i][0] - r, dv = p->couleurs[i][1] - v, db = p->couleurs[i][2] - b, d = 3 * dr * dr + 6 * dv * dv + db * db;
            if (d < pres) pres = d, choix = i;
        }
        return choix;
    }
    i = ++p->nb_couleurs;
    p->couleurs[i][0] = r;
    p->couleurs[i][1] = v;
    p->couleurs[i][2] = b;
    return i;
}

/* RF79 : une couleur du CSS sur le fond qui est derrière, selon son opacité (128es, bits 24 à 30 ; 0 : pleine). */
static long mele(long c, long derriere)
{
    long a, r = 0;
    int k;
    if (c <= 0xFFFFFFL || derriere < 0) return c < 0 ? c : c & 0xFFFFFFL;
    a = c >> 24;
    for (k = 16; k >= 0; k -= 8)
        r |= (((c >> k) & 255) * a + ((derriere >> k) & 255) * (128 - a) + 64) / 128 << k;
    return r;
}

enum Categorie { C_EN_LIGNE, C_BLOC, C_VIDE };

enum { COLONNE_RIEN, COLONNE_DE_COTE, COLONNE_ATTENTE, COLONNE_POSEE };   /* S28 */

static int chasse_espace(const struct Page *p)
{
    int w = p->g->chasse[0][' '];
    return w ? w : 8;
}

/* Ce que chaque balise est, une fois pour toutes (S200) : sa catégorie, si son contenu ne se montre jamais, si elle n'est qu'en ligne, sans rien d'à elle qu'un style ou un lien,
   si elle change les lettres, et si, dans un élément caché, elle ne fait vraiment rien. */
enum { S_CACHE = 4, S_SIMPLE = 8, S_LETTRES = 16, S_MUETTE = 32 };
static const unsigned char sortes[B_NOMBRE] = {
#define M S_MUETTE
#define B (C_BLOC | M)
#define V (C_VIDE | M)
#define S (S_SIMPLE | M)
#define L (S_SIMPLE | S_LETTRES | M)
#define C (S_CACHE | M)
#define T (B | S_LETTRES)
    [B_AUTRE] = S, [B_A] = S, [B_ABBR] = S, [B_ADDRESS] = B, [B_ARTICLE] = B, [B_ASIDE] = B, [B_AUDIO] = C, [B_B] = S, [B_BIG] = L, [B_BLOCKQUOTE] = B,
    [B_BODY] = C_BLOC, [B_BR] = V, [B_BUTTON] = M, [B_CANVAS] = C, [B_CAPTION] = B, [B_CENTER] = B, [B_CITE] = S, [B_CODE] = L, [B_DD] = B, [B_DEL] = S,
    [B_DETAILS] = B, [B_DFN] = S, [B_DIV] = B, [B_DL] = B, [B_DT] = B, [B_EM] = S, [B_FIELDSET] = B, [B_FIGCAPTION] = B, [B_FIGURE] = B, [B_FONT] = L, [B_FOOTER] = B,
    [B_FORM] = B, [B_H1] = T, [B_H2] = T, [B_H3] = T, [B_H4] = T, [B_H5] = T, [B_H6] = T, [B_HEAD] = S_CACHE, [B_HEADER] = B, [B_HR] = V, [B_HTML] = C_BLOC, [B_I] = S,
    [B_IFRAME] = C, [B_IMG] = V, [B_INPUT] = V, [B_INS] = S, [B_KBD] = L, [B_LABEL] = S, [B_LEGEND] = B, [B_LI] = B, [B_LINK] = V, [B_MAIN] = B, [B_MARK] = S, [B_MATH] = C,
    [B_META] = V, [B_NAV] = B, [B_NOSCRIPT] = B, [B_OBJECT] = C, [B_OL] = B, [B_OPTION] = 0, [B_P] = B, [B_PICTURE] = S, [B_PRE] = T, [B_Q] = M, [B_S] = S, [B_SAMP] = L,
    [B_SCRIPT] = C, [B_SECTION] = B, [B_SELECT] = C, [B_SMALL] = L, [B_SOURCE] = V, [B_SPAN] = S, [B_STRIKE] = S, [B_STRONG] = S, [B_STYLE] = C, [B_SUB] = S,
    [B_SUMMARY] = B, [B_SUP] = S, [B_SVG] = C, [B_TABLE] = B, [B_TBODY] = B, [B_TD] = M, [B_TEMPLATE] = C, [B_TEXTAREA] = M | S_LETTRES, [B_TFOOT] = B, [B_TH] = M, [B_THEAD] = B,
    [B_TITLE] = 0, [B_TR] = B, [B_TT] = L, [B_U] = S, [B_UL] = B, [B_VAR] = S, [B_VIDEO] = C, [B_WBR] = V, [B_ICONE] = V
#undef M
#undef B
#undef V
#undef S
#undef L
#undef C
#undef T
};
static inline enum Categorie categorie(enum Balise b) { return (enum Categorie)(sortes[b] & 3); }
static inline int cache(enum Balise b) { return sortes[b] & S_CACHE; }

/* La couleur d'un indice de la table (S26), ou blanc pour 0 : le fond d'une page sans couleur. */
const struct FondImage *page_fond_image(const struct Page *p, int indice)
{
    return indice >= PAGE_COULEURS && indice < PAGE_COULEURS + p->nb_fonds ? &p->fonds[indice - PAGE_COULEURS] : 0;
}

int page_fond_couleur(const struct Page *p, int indice)
{
    const struct FondImage *f = page_fond_image(p, indice);
    return f ? f->couleur : indice;
}

static long rvb_indice(const struct Page *p, int k)
{
    k = page_fond_couleur(p, k);                         /* RF81 */
    if (k <= 0 || k > p->nb_couleurs) return 0xFFFFFFL;
    return ((long)p->couleurs[k][0] << 16) | ((long)p->couleurs[k][1] << 8) | p->couleurs[k][2];
}

/* RF10 : une composante de sRVB (0 à 255) en lumière linéaire, comme WCAG, en dix-millièmes. */
static const unsigned short srvb_lineaire[256] = {
    0, 3, 6, 9, 12, 15, 18, 21, 24, 27, 30, 33, 37, 40, 44, 48,
    52, 56, 60, 65, 70, 75, 80, 86, 91, 97, 103, 110, 116, 123, 130, 137,
    144, 152, 160, 168, 176, 185, 194, 203, 212, 222, 232, 242, 252, 262, 273, 284,
    296, 307, 319, 331, 343, 356, 369, 382, 395, 409, 423, 437, 452, 467, 482, 497,
    513, 529, 545, 561, 578, 595, 612, 630, 648, 666, 685, 704, 723, 742, 762, 782,
    802, 823, 844, 865, 887, 908, 931, 953, 976, 999, 1022, 1046, 1070, 1095, 1119, 1144,
    1170, 1195, 1221, 1248, 1274, 1301, 1329, 1356, 1384, 1413, 1441, 1470, 1500, 1529, 1559, 1590,
    1620, 1651, 1683, 1714, 1746, 1779, 1812, 1845, 1878, 1912, 1946, 1981, 2016, 2051, 2086, 2122,
    2159, 2195, 2232, 2270, 2307, 2346, 2384, 2423, 2462, 2502, 2542, 2582, 2623, 2664, 2705, 2747,
    2789, 2831, 2874, 2918, 2961, 3005, 3050, 3095, 3140, 3185, 3231, 3278, 3325, 3372, 3419, 3467,
    3515, 3564, 3613, 3663, 3712, 3763, 3813, 3864, 3916, 3968, 4020, 4072, 4125, 4179, 4233, 4287,
    4342, 4397, 4452, 4508, 4564, 4621, 4678, 4735, 4793, 4851, 4910, 4969, 5029, 5089, 5149, 5210,
    5271, 5333, 5395, 5457, 5520, 5583, 5647, 5711, 5776, 5841, 5906, 5972, 6038, 6105, 6172, 6240,
    6308, 6376, 6445, 6514, 6584, 6654, 6724, 6795, 6867, 6939, 7011, 7084, 7157, 7231, 7305, 7379,
    7454, 7529, 7605, 7682, 7758, 7835, 7913, 7991, 8070, 8148, 8228, 8308, 8388, 8469, 8550, 8632,
    8714, 8796, 8879, 8963, 9047, 9131, 9216, 9301, 9387, 9473, 9560, 9647, 9734, 9823, 9911, 10000,
};

/* La luminance relative d'une couleur, comme WCAG (RF10 ; un gamma de 2 avant) : de 0 (noir) à 100 000 000 (blanc). */
static unsigned long luminance(long rvb)
{
    return 2126UL * srvb_lineaire[(rvb >> 16) & 255] + 7152UL * srvb_lineaire[(rvb >> 8) & 255] +
           722UL * srvb_lineaire[rvb & 255];
}

/* Un texte de couleur a se lit-il sur le fond b ? Un rapport de contraste d'au moins 3, le minimum de WCAG pour un
   grand texte (RC5) : une couleur du CSS qui ne se lirait pas sur le fond que Caravelle peint (celui d'un bloc
   n'est pas peint) est laissée de côté. */
static int contraste(long a, long b, int demis)          /* au moins demis / 2 ? */
{
    const unsigned long d = 5000000UL;                   /* 0,05 */
    unsigned long la = luminance(a), lb = luminance(b), h = la > lb ? la : lb, l = la > lb ? lb : la;
    return (h + d) / demis * 2 >= l + d;
}

/* RF10 : un texte lisible sur ce fond : un contraste de 3. RF84 : quand un élément donne lui-même les deux couleurs, la page
   les a choisies l'une pour l'autre : 2 suffit. */
static int lisible_ici(const struct Jeton *j, long fond)
{
    return contraste(j->css_couleur, fond, j->css_fond >= 0 ? 4 : 6);
}

/* Le fond sous le contenu de l'élément au sommet : celui du plus proche qui en a un, sinon celui de la page. */
static long fond_courant(const struct Page *p)
{
    int i;
    for (i = p->profondeur - 1; i >= 0; i--)
        if (p->pile[i].fond) return rvb_indice(p, p->pile[i].fond);
    return rvb_indice(p, p->fond_page);
}

/* S200 : la couleur que le CSS veut et qui ne se lit pas ici (Page.voulue) ; -1 : plus aucune. */
static void vouloir(struct Page *p, struct ElementOuvert *e, long couleur)
{
    if (!e->voulue_dite) e->voulue_avant = p->voulue, e->voulue_dite = 1;
    p->voulue = couleur;
}

/* RF81 : ce fond-là est-il une image ? Les couleurs du CSS y valent telles quelles : la page les a choisies pour elle. */
static int sur_image(const struct Page *p)
{
    int i;
    for (i = p->profondeur - 1; i >= 0; i--)
        if (p->pile[i].fond) return p->pile[i].fond >= PAGE_COULEURS;
    return p->fond_page >= PAGE_COULEURS;
}

/* S200 : une hauteur du CSS en rangées de l'écran : sur un écran non entrelacé (Classic), une rangée vaut deux pixels. Dans la mise en page au pixel, tout ce qui est
   vertical est en rangées. */
static long rangs(const struct Page *p, long px)
{
    return p->g->hauteur_pixel == 2 ? (px > 0 ? px + 1 : px) / 2 : px;
}

/* RF5 : une marge verticale du CSS en lignes vides : rien jusqu'à 12 pixels, une jusqu'à 32, deux au-delà (une
   ligne de Caravelle vaut à peu près 20 pixels de Chrome ; la marge d'un paragraphe, 16 pixels, en donne une). */
static int lignes_de_marge(const struct Page *p, long v)
{
    long px = css_px(v, p->droite - p->marge);
    if (AU_PIXEL(p)) return px == CSS_AUTO || px < 0 ? 0 : (int)rangs(p, px > 2000 ? 2000 : px);
    if (px == CSS_AUTO || px <= 12) return 0;
    return px <= 32 ? 1 : 2;
}

/* S200 : l'épaisseur en pixels de la bordure complète d'un bloc (border: 1px solid…), 0 sans, ou quand le bas en a été ôté. */
static int cadre_px(const struct Page *p, const struct Jeton *j)
{
    long v;
    int ep;
    if (!((j->css_boite_pose >> JB_CADRE) & 1) || !AU_PIXEL(p) || !((v = j->css_boite[JB_CADRE]) & 1)) return 0;
    if (((j->css_boite_pose >> JB_BORD_BAS) & 1) && !(j->css_boite[JB_BORD_BAS] & 1)) return 0;
    ep = (int)((v >> 1) & 31);
    return ep < 1 ? 1 : ep > 7 ? 7 : ep;
}

/* RF55 : un remplissage CSS (k : JB_REMB_H, B, G ou D), de 0 à 255 : en pixels, en rangées s'il est vertical et au pixel. */
#define remb_px(p, j, k) (((j)->css_boite_pose >> (k)) & 1 ? remb_px_vrai(p, j, k) : 0)
static int remb_px_vrai(const struct Page *p, const struct Jeton *j, int k)
{
    long v;
    v = css_px(j->css_boite[k], p->droite - p->marge);
    if (v == CSS_AUTO || v <= 0 || v > 255) return 0;
    return (int)(AU_PIXEL(p) && (k == JB_REMB_H || k == JB_REMB_B) ? rangs(p, v) : v);
}

/* RF90 : la hauteur demandée d'une rangée ou d'une case (CSS, sinon l'attribut height), 0 sans. */
static int haut_demande(const struct Page *p, const struct Jeton *j)
{
    long v = (j->css_boite_pose >> JB_HAUTEUR) & 1 ? css_px(j->css_boite[JB_HAUTEUR], p->droite - p->marge) : j->hauteur;
    return v == CSS_AUTO || v <= 0 || v > 4000 ? 0 : (int)rangs(p, v);
}

/* Lignes vides avant (ouverture) et après un bloc. Les grands titres h1 et h2 ont deux lignes avant (S17). */
static int espace_bloc(const struct Page *p, enum Balise b, int ouverture)
{
    if (AU_PIXEL(p)) {                                   /* RF90 : les marges de Chrome, en centièmes de cadratin */
        static const unsigned char titres[6] = {67, 83, 100, 133, 167, 233};
        int cem = b >= B_H1 && b <= B_H6 ? titres[b - B_H1] : b == B_P || b == B_BLOCKQUOTE || b == B_PRE || b == B_DL ||
                  b == B_FIGURE || b == B_UL || b == B_OL ? 100 : 0, i;
        if (b == B_PRE && p->police == 160) return (int)rangs(p, 13);
        for (i = 0; (b == B_UL || b == B_OL) && i < p->profondeur - 1; i++)
            if (p->pile[i].balise == B_UL || p->pile[i].balise == B_OL) cem = 0;
        return (int)rangs(p, ((long)p->police * cem + 500) / 1000);
    }
    if (ouverture && (b == B_H1 || b == B_H2)) return 2;
    switch (b) {
    case B_P: case B_H1: case B_H2: case B_H3: case B_H4: case B_H5: case B_H6: case B_BLOCKQUOTE: case B_PRE:
    case B_TABLE: case B_DL: case B_FIGURE:
        return 1;
    case B_UL: case B_OL: {
        int i;
        for (i = 0; i < p->profondeur; i++)            /* une liste dans une liste ne s'aère pas */
            if (p->pile[i].balise == B_UL || p->pile[i].balise == B_OL) return 0;
        return 1;
    }
    default:
        return 0;
    }
}

static int style_courant(const struct Page *p)
{
    return (p->gras ? STYLE_GRAS : 0) | (p->italique ? STYLE_ITALIQUE : 0) | (p->souligne ? STYLE_SOULIGNE : 0) |
           (p->lien ? STYLE_LIEN : 0) | (p->pre ? STYLE_PRE : 0) | (p->entete ? STYLE_TITRE : 0);
}

/* RF85 : la sorte des lettres lissées du texte courant, dans le style passé à la mise en page ; 0 sans elles. Le texte à
   chasse fixe est à 13 pixels quand rien ne donne sa taille, comme chez Chrome. */
static int police_courante(const struct Page *p)
{
    int f = p->pre || p->famille == LISSE_MONO ? LISSE_MONO : p->famille, px = p->police;
    if (!p->g->lisse) return 0;
    if (f == LISSE_MONO && px == 160) px = 130;
    return MEP_POLICE(lisse_sorte(p->g->lisse, px, f, p->espacement));
}

/* Un tableau en colonnes est-il en cours ? Il est alors le plus intérieur des tableaux ouverts (un tableau qui
   s'ouvre dans une de ses cases le déroule), et tout ce qui s'affiche va dans sa case en cours. */
static int en_grille(struct Page *p)
{
    if (p->grille >= 0 && !tableau_actif(&p->tab)) p->grille = -1;
    return p->grille >= 0;
}

/* RF4 : la mise en page où va le contenu : celle de la colonne en cours d'une rangée, sinon celle de la page. */
static struct MiseEnPage *mep_courante(struct Page *p)
{
    int k;
    for (k = PAGE_NIVEAUX - 1; k > 0; k--)                 /* RF17, RF19 : la plus profonde */
        if (p->niv[k].niveau >= 0 && p->niv[k].r.en_colonne) return &p->niv[k].r.colonne;
    return p->niv[0].r.en_colonne ? &p->niv[0].r.colonne : &p->mep;
}

/* RF17 : dans une colonne de la rangée du premier niveau, une rangée peut s'ouvrir au second : le niveau en cours y
   descend (le temps de voir si l'élément en ouvre une) ; remonter : le second niveau sans rangée, le premier redevient
   le niveau en cours. */
static void descendre(struct Page *p)
{
    int k = (int)(p->rg - p->niv);                      /* RF19 : de n'importe quel niveau au suivant */
    if (k + 1 < PAGE_NIVEAUX && p->rg->r.en_colonne && p->niv[k + 1].niveau < 0) p->rg = &p->niv[k + 1];
}

static void remonter(struct Page *p)
{
    if (p->rg != &p->niv[0] && p->rg->niveau < 0) p->rg--;   /* RF19 : d'un niveau */
}

/* RF5, RF7 : la taille de Caravelle d'une taille de police en dixièmes de pixel, comme les classes de Chrome : moins
   de 14,5 pixels petite (3), moins de 18 normale, moins de 23 grande, sinon très grande. */
#define TAILLE_DE_PX(f) ((f) < 145 ? 3 : (f) < 180 ? 0 : (f) < 230 ? 1 : (f) < 270 ? 2 : (f) < 360 ? 6 : (f) < 720 ? 4 : 5)
                                                         /* RF39 : titre ; RF40 : géant ; RF61 : intertitre */

/* RF80 : la largeur que demande la piste k de la grille d'après le contenu de sa colonne, marges comprises ; de : où commence
   ce contenu. */
static long piste_contenu(const struct Rangee *r, const struct GrilleCss *g, int k, int *de)
{
    int c = g->col[k] - 1, a, b;
    long marges;
    *de = -1;
    if (c < 0 || c >= RANGEE_COLONNES) return 0;
    marges = r->col_g[c] - g->zone_g[k] + g->zone_d[k] - r->col_d[c];
    if (r->pixels && r->coupures[c] > 0) {              /* RF90 : son contenu a passé à la ligne : toute la place */
        *de = r->col_g[c];
        return g->zone_d[k] - g->zone_g[k];
    }
    if (!rangee_etendue(r, c, &a, &b)) return marges > 0 ? marges : 0;
    *de = a;
    return b - a + (marges > 0 ? marges : 0);
}

/* RF80 : les largeurs des pistes d'une grille à contenu, d'après les colonnes déjà mises en page. */
static long pistes_largeurs(const struct Rangee *r, const struct GrilleCss *g, long *w, int *de)
{
    long reste = g->largeur - (long)g->ecart * (g->nb - 1), fr = 0;
    int k;
    for (k = 0; k < g->nb; k++) {
        unsigned v = g->pistes[k];
        w[k] = v & CSS_PISTE_FR || v & CSS_PISTE_CONTENU ? piste_contenu(r, g, k, &de[k]) : (de[k] = -1, (long)v - 1);
        if (v & CSS_PISTE_FR) fr += v & 0x3FFF;
        else reste -= w[k];
    }
    if (reste < 0) reste = 0;
    for (k = 0; k < g->nb && fr; k++)
        if (g->pistes[k] & CSS_PISTE_FR) {               /* sa part, ou ce que demande son contenu */
            long part = reste * (long)(g->pistes[k] & 0x3FFF) / fr;
            if (part > w[k]) w[k] = part;
        }
    return fr ? 0 : reste;
}

/* RF80 : la rangée est complète : chaque colonne à la place de sa piste, puis au milieu de la hauteur. */
static void grille_placer(struct NiveauRangee *n)
{
    struct GrilleCss *g = n->grille;
    long w[4], x, reste;
    int de[4], k;
    n->grille = 0;
    if (!g || n->r.directe || n->r.flux || n->r.posees) return;
    if (n->r.en_colonne) rangee_fin_colonne(&n->r);
    if (g->contenu) {
        reste = pistes_largeurs(&n->r, g, w, de);
        for (x = 0, k = 0; k < g->nb; k++) x += w[k] + (k ? g->ecart : 0);
        if (x <= g->largeur + 1)
            for (x = g->marge + (g->contenu == 2 ? reste / 2 : 0), k = 0; k < g->nb; x += w[k] + g->ecart, k++) {
                int c = g->col[k] - 1, dx, a, b;
                if (c < 0 || de[k] < 0) continue;
                if (n->r.pixels && (g->pistes[k] & CSS_PISTE_FR) && rangee_etendue(&n->r, c, &a, &b)) {
                    /* RF90 : son contenu était à droite, ou au milieu, de la place d'avant : de même dans sa piste */
                    int gl = a - n->r.col_g[c], dl = n->r.col_d[c] - b;
                    if (gl > 2 && dl <= 2) {
                        dx = (int)(x + w[k]) - g->zone_d[k];
                        if (dx) rangee_decaler(&n->r, c, dx, (int)x, (int)(x + w[k]));
                        continue;
                    }
                    if (gl > 2 && (gl - dl <= 2 && dl - gl <= 2)) {
                        dx = (int)(2 * x + w[k] - g->zone_g[k] - g->zone_d[k]) / 2;
                        if (dx) rangee_decaler(&n->r, c, dx, (int)x, (int)(x + w[k]));
                        continue;
                    }
                }
                dx = g->pistes[k] & CSS_PISTE_CONTENU ? (int)x + n->r.col_g[c] - g->zone_g[k] - de[k]
                                                      : (int)x - g->zone_g[k];
                if (dx) rangee_decaler(&n->r, c, dx, (int)x, (int)(x + w[k]));
            }
    }
    if (g->milieu) rangee_au_milieu(&n->r);
}

/* RF4 : la rangée finit (ses lignes sont posées dans la page). RF45 : une rangée qui a franchi la fin de son parent
   se pose avant les lignes vides que cette fin a demandées, comme si elle avait fini avec elle. */
static void fin_rangee(struct Page *p)
{
    if (p->rg->niveau < 0) return;
    grille_placer(p->rg);                                /* RF80 */
    if (p->rg->franchie) {
        struct MiseEnPage *m = p->rg->r.page;
        int vides = m->espace_avant;
        m->espace_avant = 0;
        rangee_fin(&p->rg->r);
        if (vides > m->espace_avant) m->espace_avant = vides;
    } else
        rangee_fin(&p->rg->r);
    p->rg->franchie = 0;
    p->rg->niveau = -1;
    remonter(p);                                       /* RF17 */
}

/* RF4 : du contenu ordinaire arrive à côté d'une rangée ouverte (hors de ses colonnes) : une rangée de flottants d'un
   seul côté devient un flottant de la page, que ce contenu contourne ; une autre rangée est posée. */
static void sortir_de_rangee(struct Page *p)
{
    if (p->rg->niveau < 0 || p->rg->r.en_colonne) return;
    if (p->rg->franchie) {                             /* RF45 : posée comme à la fin de son parent */
        fin_rangee(p);
        return;
    }
    /* RF14 : les enfants d'une boîte flex restent dans sa boîte (ce ne sont pas des flottants CSS) : la fin de la boîte
       dégagera le flottant qu'ils deviennent */
    if ((p->pile[p->rg->niveau].effets & F_FLEX) && p->rg == &p->niv[0]) p->case_flottante = p->rg->niveau;
    if ((p->rg->cote == 1 || p->rg->cote == 2) &&
        rangee_en_flottant(&p->rg->r, p->rg->cote, p->rg->cote == 2 ? p->rg->droite : p->rg->gauche)) {
        if (p->rg->cote == 1) p->rg->r.page->flot_absolu = p->rg->absolue;   /* RF90 */
        p->rg->niveau = -1;
        remonter(p);                                   /* RF17 */
        return;
    }
    fin_rangee(p);
}

static void texte(struct Page *p, const char *t, int n);
static void texte_tel(struct Page *p, const char *t, int n);

/* La puce en attente (S18) : écrite avant le premier contenu de son <li>. */
static void puce_ecrire(struct Page *p)
{
    if (p->puce_li < 0) return;
    p->puce_li = -1;
    if (AU_PIXEL(p) && !en_grille(p)) {                /* RF90 */
        static const char ronde = (char)SIGNE_PUCE;
        const int signe = p->g->lisse && (unsigned char)p->puce[0] == 0xB7;   /* des lettres en points n'ont que le point médian */
        const char *t = signe ? &ronde : p->puce;
        int n = signe ? 1 : p->n_puce, s = police_courante(p) | style_courant(p);
        int w = (int)((mep_largeur64(p->g, s, t, n) + 32) >> 6) + 7, avant = mep_courante(p)->nb_morceaux;
        mep_suspendre(mep_courante(p), w);
        texte_tel(p, t, n);
        mep_sans_blanc(mep_courante(p));
        if (!avant) mep_ecart(mep_courante(p), t == &ronde ? 7 : 3);
        return;
    }
    texte_tel(p, p->puce, p->n_puce);                  /* RF29 : sans text-transform */
}

/* Un lien vers une autre langue que celle de la page (une page sans langue : tout hreflang). */
static int autre_langue(const struct Page *p, const char *hreflang)
{
    const char *a = p->langue;
    if (!hreflang || !hreflang[0]) return 0;
    while (*a && *a == *hreflang) { a++; hreflang++; }
    return !p->langue[0] || *a != *hreflang;
}

/* La hauteur d'une ligne des lettres en cours, quand le CSS n'en dit rien. S200 : celle de Chrome (1,15 fois la taille), ou de la police en points si elle est plus haute. */
static int ligne_normale(const struct Page *p)
{
    int h, police;
    if (p->g->lisse) return p->g->lisse->sortes[MEP_POLICE_DE(police_courante(p))].normale;
    police = p->g->ligne_taille[p->pre ? 0 : p->taille];
    h = (int)rangs(p, (p->police * 23L + 100) / 200);
    return h > police ? h : police;
}

/* RF11 : le line-height de Chrome du texte courant, en pixels (0 : normal, la hauteur de la police décide). */
static int interligne_calculer(const struct Page *p)
{
    long v = p->interligne, px;
    if (v == CSS_IL_NORMAL) return AU_PIXEL(p) && !p->g->lisse ? ligne_normale(p) : 0;
    px = CSS_EST_IL_FACTEUR(v) ? ((v - CSS_IL_FACTEUR(0)) * p->police + 500) / 1000 : (v + 5) / 10;
    if (AU_PIXEL(p)) {
        px = rangs(p, px);
        if (px < p->ligne_bloc) px = p->ligne_bloc;      /* RF90 : au moins celle du bloc */
        if (!p->g->lisse) {                              /* S200 : pas moins que des lettres en points, sauf le blanc au-dessus d'un titre (RF63) */
            int police = p->g->ligne_taille[p->pre ? 0 : p->taille], min = p->pre || !p->taille || p->taille == 3 ? police : police - MEP_HAUT_LIBRE(police);
            if (px < min) px = min;
        }
    }
    return (int)(px < 0 ? 0 : px > 255 ? 255 : px);
}

/* S200 : demandé à chaque texte ; gardé jusqu'à ce que les lettres changent (IL_CHANGE : taille, interligne, ligne du bloc, texte préformaté). */
#define IL_CHANGE(p) ((p)->il = -1)
static int interligne_px(struct Page *p)
{
    if (p->il < 0) p->il = (short)interligne_calculer(p);
    return p->il;
}

/* Les lignes d'une première case en attente sont posées telles quelles : ce n'était pas une colonne (S28). */
static void colonne_abandon(struct Page *p)
{
    if (p->colonne != COLONNE_ATTENTE) return;
    mep_poser(&p->mep);
    p->colonne = COLONNE_RIEN;
}

/* RF29 : un caractère Latin-1 en majuscule (les lettres qui en ont une en Latin-1 ; ß et ÿ restent) ou en minuscule. */
static unsigned char majuscule(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) ? (unsigned char)(c - 32) : c;
}

static unsigned char minuscule(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? (unsigned char)(c + 32) : c;
}

static int lettre_ou_chiffre(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c >= 0xC0 && c != 0xD7 &&
                                                                                           c != 0xF7);
}

/* Le texte de la page, avec le text-transform en cours (RF29 : par morceaux de 128 octets, sur la pile). */
static void texte(struct Page *p, const char *t, int n)
{
    char tampon[128];
    int k, i, m;
    if (!p->casse || p->cache || !n) {
        if (n) p->casse_mot = (unsigned char)!lettre_ou_chiffre((unsigned char)t[n - 1]);
        texte_tel(p, t, n);
        return;
    }
    for (k = 0; k < n; k += m) {
        m = n - k < (int)sizeof(tampon) ? n - k : (int)sizeof(tampon);
        for (i = 0; i < m; i++) {
            unsigned char c = (unsigned char)t[k + i];
            tampon[i] = (char)(p->casse == 1 || (p->casse == 3 && p->casse_mot) ? majuscule(c)
                               : p->casse == 2 ? minuscule(c) : c);
            p->casse_mot = (unsigned char)!lettre_ou_chiffre(c);
        }
        texte_tel(p, tampon, m);
    }
}

#define BOUTON_MAX 40                                  /* RF73 : ses caractères, au plus (un mot de mise_en_page.h : 48) */

/* RF73 : ce lien ne tiendra pas en un bouton : un lien ordinaire, à la couleur d'avant (son fond ne sera pas peint). */
static void bouton_abandon(struct Page *p)
{
    struct ElementOuvert *e = &p->pile[p->bouton - 1];
    p->bouton_n = -1;
    e->fond = 0;
    p->couleur = e->couleur_avant;
}

/* RF87 : l'icône d'une police de la page, posée comme une image : src#icone-point-taille-couleur-largeur (icone.h). */
static int image(struct Page *p, const struct Jeton *j);
static void nombre_ecrit(char *t, int *n, unsigned long v, int base, int chiffres)
{
    char c[12];
    int k = 0;
    do c[k++] = "0123456789abcdef"[v % (unsigned)base], v /= (unsigned)base; while ((v || k < chiffres) && k < 12);
    while (k) t[(*n)++] = c[--k];
}

static void icone(struct Page *p, const struct Jeton *j)
{
    static char src[HTML_VALEUR_MAX + 64];
    static const char marque[] = "#icone-";
    struct ElementOuvert *e = p->profondeur ? &p->pile[p->profondeur - 1] : 0;
    struct Jeton im;
    int n = 0, k, l, centre = 0;
    long c;
    if (!p->g->lisse || p->cache || !e || (j->colspan && !j->src)) return;   /* S200 : pas de lettres d'une police de la page sur un écran AGA */
    if (!j->colspan) {                                   /* un trait : posé quand l'élément finira */
        const struct LisseSorte *s = &p->g->lisse->sortes[MEP_POLICE_DE(police_courante(p))];
        int il = interligne_px(p), lettres = s->montee + s->descente, bas, h = (int)j->css_boite[JB_HAUTEUR];
        if (en_grille(p)) return;
        if (!il) il = s->normale;
        if (!(e->effets & (F_EN_LIGNE | F_BLOC))) il = lettres;   /* la boîte d'un élément en ligne : ses lettres */
        bas = s->descente + (il - lettres) / 2;
        e->trait_h = (unsigned char)h;
        e->trait_dy = (short)((j->css_boite_pose >> JB_MARGE_B) & 1 ? bas - css_px(j->css_boite[JB_MARGE_B], il) - h
                                                                    : bas - il + css_px(j->css_boite[JB_MARGE_H], il));
        e->trait_x = (short)(j->css_boite[JB_MARGE_G] == CSS_AUTO || j->css_boite[JB_MARGE_G] < 0 ? 0 : css_px(j->css_boite[JB_MARGE_G], 0));
        c = j->css_boite[JB_LARGEUR];
        e->trait_l = (short)(c == CSS_AUTO || CSS_EST_PC(c) || c > 4000 ? 0 : c);
        e->trait_couleur = (unsigned char)(j->css_fond >= 0 ? couleur_indice(p, j->css_fond) : p->couleur);
        mep_marquer(mep_courante(p), &e->trait);
        return;
    }
    l = e->largeur_css;
    if (!l && p->profondeur >= 2) {                      /* « .fa-fw », ou l'icône au milieu d'une boîte : la largeur de l'élément */
        l = p->pile[p->profondeur - 2].largeur_css;
        centre = (e->effets & F_HORS_FLUX) || p->pile[p->profondeur - 2].texte_centre;
    } else {
        centre = e->texte_centre;
    }
    if (p->alignement == ALIGNE_CENTRE) centre = 1;
    while (j->src[n] && n < HTML_VALEUR_MAX - 1) src[n] = j->src[n], n++;
    for (k = 0; marque[k]; k++) src[n++] = marque[k];
    nombre_ecrit(src, &n, (unsigned long)j->colspan, 16, 1);
    src[n++] = '-';
    nombre_ecrit(src, &n, (unsigned long)p->police, 10, 1);
    src[n++] = '-';
    nombre_ecrit(src, &n, (unsigned long)(p->couleur > 0 ? page_couleur(p, p->couleur) : 0), 16, 6);
    src[n++] = '-';
    nombre_ecrit(src, &n, (unsigned long)l, 10, 1);
    if (centre) src[n++] = 'c';
    src[n] = 0;
    jeton_par_defaut(&im);
    im.balise = B_IMG;
    im.src = src;
    if (l) im.largeur = l, im.hauteur = (p->police + 5) / 10;
    image(p, &im);
}

static void texte_tel(struct Page *p, const char *t, int n)
{
    if (p->cache || !n) return;
    {                                                    /* RF83 */
        int i;
        for (i = 0; i < n && (t[i] == ' ' || t[i] == '\n' || t[i] == '\t' || t[i] == '\r' || (unsigned char)t[i] == 0xA0); i++) {}
        p->produits += i < n;
    }
    if (p->colonne == COLONNE_ATTENTE) {
        int i = 0;
        while (i < n && (t[i] == ' ' || t[i] == '\n' || t[i] == '\t')) i++;
        if (i < n) colonne_abandon(p);                 /* du texte entre deux cases */
    }
    if (p->puce_li >= 0) {
        int i = 0;
        while (i < n && (t[i] == ' ' || t[i] == '\n' || t[i] == '\t')) i++;
        if (i == n) return;                           /* des blancs avant le contenu du <li> : rien */
        puce_ecrire(p);
    }
    int style = style_courant(p) | MEP_COULEUR(p->couleur) | MEP_TAILLE(p->pre ? 0 : p->taille) |   /* S44 */
                MEP_INTERLIGNE(interligne_px(p)) | police_courante(p);   /* RF11 */
    if (en_grille(p)) {
        tableau_texte(&p->tab, t, n, style, p->lien);
        return;
    }
    if (AU_PIXEL(p) && p->profondeur && p->pile[p->profondeur - 1].ecart_flex && (p->pile[p->profondeur - 1].effets & F_FLEX) &&
        p->pile[p->profondeur - 1].enfants + p->pile[p->profondeur - 1].images > 0 && !p->pile[p->profondeur - 1].texte_apres) {
        struct ElementOuvert *f = &p->pile[p->profondeur - 1];   /* RF90 : du texte seul est un enfant de plus d'une rangée flex */
        int k;
        for (k = 0; k < n && (t[k] == ' ' || t[k] == '\n' || t[k] == '\t' || t[k] == '\r'); k++) {}
        if (k == n) return;
        t += k;
        n -= k;
        mep_sans_blanc(mep_courante(p));
        mep_ecart(mep_courante(p), f->ecart_flex);
        f->texte_apres = 1;
    }
    if (p->rg->niveau >= 0 && !p->rg->r.en_colonne) {   /* du texte entre les colonnes : la rangée finit */
        int k;
        for (k = 0; k < n && (t[k] == ' ' || t[k] == '\n' || t[k] == '\t' || t[k] == '\r'); k++) {}
        if (k == n) return;
        sortir_de_rangee(p);
    }
    if (p->bouton && p->bouton_n >= 0) {               /* RF73 : ses blancs ne coupent pas */
        char b[BOUTON_MAX + 2];
        int k, m = 0;
        for (k = 0; k < n && p->bouton_n + m <= BOUTON_MAX; k++) {
            if (t[k] == ' ' || t[k] == '\n' || t[k] == '\t' || t[k] == '\r' || (unsigned char)t[k] == 0xA0) {
                p->bouton_blanc = p->bouton_n + m > 0;
                continue;
            }
            if (p->bouton_blanc) b[m++] = (char)0xA0;
            p->bouton_blanc = 0;
            b[m++] = t[k];
        }
        if (p->bouton_n + m <= BOUTON_MAX) {
            p->bouton_n += m;
            if (m) mep_texte(mep_courante(p), b, m, style, p->lien);
            return;
        }
        bouton_abandon(p);
        style = style_courant(p) | MEP_COULEUR(p->couleur) | MEP_TAILLE(p->pre ? 0 : p->taille) |
                MEP_INTERLIGNE(interligne_px(p)) | police_courante(p);
    }
    mep_texte(mep_courante(p), t, n, style, p->lien);
}

static void bloc(struct Page *p, int lignes, int marge)
{
    p->casse_mot = 1;                                  /* RF29 : un bloc commence un mot */
    if (en_grille(p)) {
        tableau_bloc(&p->tab, lignes, marge);
        return;
    }
    mep_bloc(mep_courante(p), lignes, marge);
    /* RF4 : la dernière colonne d'une rangée, devenue longue, passe dans la page à la fin d'un bloc : les flottants
       et les rangées y redeviennent possibles. */
    if (p->rg->r.en_colonne && p->rg->r.basculer && rangee_basculer(&p->rg->r)) {
        struct MiseEnPage *pg = p->rg->r.page;         /* RF17 : la page, ou la colonne du premier niveau */
        p->rg->niveau = -1;
        remonter(p);
        mep_largeur(pg, p->droite);
        mep_bloc(pg, lignes, marge);
    }
}

static void saut(struct Page *p)
{
    if (en_grille(p)) {
        tableau_saut(&p->tab);
        return;
    }
    sortir_de_rangee(p);
    mep_saut(mep_courante(p));
}

static void regle(struct Page *p)
{
    if (en_grille(p)) {
        tableau_regle(&p->tab);
        return;
    }
    sortir_de_rangee(p);
    mep_regle(mep_courante(p));
}

/* RF43 : le trait de la bordure du bas d'un élément (bord : son bord_bas) ; épais (2 pixels et plus), une bande de son
   épaisseur et de sa couleur ; fin, le trait d'avant. */
static void trait_bordure(struct Page *p, int bord)
{
    int ep = bord & 7;
    if (AU_PIXEL(p) && !en_grille(p)) {                  /* RF90 : juste sa hauteur ; ses marges sont celles du CSS */
        sortir_de_rangee(p);
        ep = (int)rangs(p, ep);
        mep_separateur(mep_courante(p), ep, bord >> 3, ep);
        return;
    }
    if (ep < 2 || en_grille(p)) {
        regle(p);
        return;
    }
    sortir_de_rangee(p);
    mep_trait(mep_courante(p), ep, bord >> 3);
}

static unsigned lien_nouveau(struct Page *p, const char *href)
{
    unsigned i = p->nb_liens, paquet = i / PAGE_LIENS_PAQUET;
    if (paquet >= PAGE_LIENS_PAQUETS) return 0;
    if (!p->liens[paquet]) {
        p->liens[paquet] = (char **)reserve_prendre(&p->reserve, PAGE_LIENS_PAQUET * sizeof(char *));
        if (!p->liens[paquet]) return 0;
    }
    unsigned long n = 0;
    while (href[n]) n++;
    char *copie = (char *)reserve_prendre(&p->reserve, n + 1);
    if (!copie) return 0;
    unsigned long k;
    for (k = 0; k <= n; k++) copie[k] = href[k];
    p->liens[paquet][i % PAGE_LIENS_PAQUET] = copie;
    p->nb_liens++;
    return i + 1;                      /* les numéros commencent à 1 ; 0 veut dire « pas de lien » */
}

/* Une copie terminée par zéro dans la réserve de la page (n octets de t), ou NULL. */
static char *copie(struct Page *p, const char *t, unsigned long n)
{
    char *c = (char *)reserve_prendre(&p->reserve, n + 1);
    unsigned long k;
    if (!c) return 0;
    for (k = 0; k < n; k++) c[k] = t[k];
    c[n] = 0;
    return c;
}

static unsigned long longueur(const char *t)
{
    unsigned long n = 0;
    while (t && t[n]) n++;
    return n;
}

/* <form> (S38) : un formulaire de plus, ouvert jusqu'à </form>. */
static void formulaire(struct Page *p, const struct Jeton *j)
{
    struct Formulaire *f;
    if (p->nb_formulaires >= PAGE_FORMULAIRES) return;
    f = &p->formulaires[p->nb_formulaires];
    f->action = copie(p, j->action ? j->action : "", longueur(j->action));
    if (!f->action) return;
    f->post = (unsigned char)(j->post != 0);
    p->formulaire = p->nb_formulaires++;
}

static void texte(struct Page *p, const char *t, int n);
/* RF47 : copie la chaîne s (ou rien) dans d de taille n, terminée par zéro. */
static void copier_en(char *d, int n, const char *s)
{
    int k = 0;
    if (s)
        while (s[k] && k < n - 1) d[k] = s[k], k++;
    d[k] = 0;
}

/* Le lien d'un bouton qui envoie son formulaire (page.h, PAGE_ENVOI) ; 0 hors d'un formulaire. */
static unsigned lien_envoi(struct Page *p, const struct Jeton *j)
{
    char a[HTML_VALEUR_MAX * 2 + 8];
    int k = 0;
    if (p->formulaire < 0 || p->formulaire > 253) return 0;
    a[k++] = PAGE_ENVOI;
    a[k++] = (char)(p->formulaire + 1);
    a[k] = 0;
    if (j->nom && j->nom[0]) {
        copier_en(a + k, HTML_VALEUR_MAX + 1, j->nom);
        k += (int)longueur(a + k);
        a[k++] = '=';
        copier_en(a + k, HTML_VALEUR_MAX + 1, j->valeur ? j->valeur : "");
    }
    return lien_nouveau(p, a);
}

/* RF46 : un bouton (<input type=submit, button ou reset> ; le premier envoie) : sa valeur, en un mot, dans la casse,
   la graisse et la couleur de son CSS, sur une bande de son fond CSS (sans : le gris clair des boutons de Chrome,
   encre noire). */
static void bouton(struct Page *p, const struct Jeton *j)
{
    char t[64];
    int n = 0, k, casse = CSS_T_CASSE(j->css_texte), gras = p->gras, couleur = p->couleur, lien = p->lien, fond;
    const char *v = j->valeur;
    if (!v || !v[0] || p->cache || en_grille(p)) return;
    for (k = 0; v[k] && n < 60; k++) {
        unsigned char c = (unsigned char)v[k];
        if (c == ' ') c = 0xA0;                          /* un seul mot, comme Chrome ne coupe pas un bouton */
        else if (casse == 2 && ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7))) c -= 32;
        else if (casse == 3 && ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7))) c += 32;
        t[n++] = (char)c;
    }
    while (n > 0 && (unsigned char)t[n - 1] == 0xA0) n--;
    if (!n) return;
    fond = couleur_indice(p, j->css_fond >= 0 ? j->css_fond : 0xEFEFEFL);
    p->couleur = couleur_indice(p, j->css_couleur >= 0 ? j->css_couleur : 0L);
    if (CSS_T_GRAS(j->css_texte) == CSS_T_OUI) p->gras++;
    p->lien = j->type_champ == TYPE_BOUTON ? lien_envoi(p, j) : 0;
    texte(p, t, n);
    {                                                    /* RF59 : son remplissage gauche (le droit, le même) */
        long r = p->g->interligne_css && ((j->css_boite_pose >> JB_REMB_G) & 1) ? j->css_boite[JB_REMB_G] : CSS_AUTO;
        mep_bande_derriere(mep_courante(p), fond, r != CSS_AUTO && !CSS_EST_PC(r) && r >= 0 && r <= 30 ? (int)r : 6);
    }
    p->gras = gras;
    p->couleur = couleur;
    p->lien = lien;
}

/* RF50 : un élément en bloc en ligne ou flottant dont le texte est poussé hors de l'écran (text-indent), à largeur et
   hauteur CSS en pixels (de 4 à 64) et à fond CSS : une boîte de cette couleur, sa marge droite après elle (les
   icônes sociales de hackaday.com, dont Chrome montre le fond). */
static void boite(struct Page *p, const struct Jeton *j)
{
    long l, h, md = 0;
    if (!CSS_T_HORS_ECRAN(j->css_texte) || j->css_fond < 0 || en_grille(p)) return;
    if (!j->css_flotte && j->css_display != CSS_D_BLOC_EN_LIGNE) return;
    if (!((j->css_boite_pose >> JB_LARGEUR) & 1) || !((j->css_boite_pose >> JB_HAUTEUR) & 1)) return;
    l = j->css_boite[JB_LARGEUR];
    h = j->css_boite[JB_HAUTEUR];
    if (l == CSS_AUTO || h == CSS_AUTO || CSS_EST_PC(l) || CSS_EST_PC(h) || l < 4 || l > 64 || h < 4 || h > 64) return;
    if ((j->css_boite_pose >> JB_MARGE_D) & 1) {
        md = j->css_boite[JB_MARGE_D];
        if (md == CSS_AUTO || CSS_EST_PC(md) || md < 0 || md > 64) md = 0;
    }
    mep_boite(mep_courante(p), (int)l, (int)h, couleur_indice(p, j->css_fond), (int)md);
}

static void champ(struct Page *p, const struct Jeton *j);

/* RF59 : ce que champ_boite lit, gardé de <select> à </select>. */
static const unsigned char boites_choix[7] = {JB_REMB_H, JB_REMB_B, JB_REMB_G, JB_REMB_D, JB_TAILLE_POLICE, JB_INTERLIGNE,
                                              JB_LARGEUR};

/* RF47 : le menu déroulant qui se ferme devient un champ non modifiable (CHAMP_CHOIX) : il montre le texte de sa
   première option (indication), envoie sa valeur (celle de l'option, ou son texte) et prend ses couleurs CSS. */
static void menu_deroulant(struct Page *p)
{
    static const struct Jeton vide;
    static struct Jeton j;
    char *texte = p->choix.texte;
    int n = p->choix.n;
    while (n > 0 && texte[n - 1] == ' ') texte[--n] = 0;
    if (!n || p->cache) return;
    j = vide;
    j.type_champ = TYPE_CHOIX;
    j.nom = p->choix.nom;
    j.valeur = p->choix.valeur[0] ? p->choix.valeur : texte;
    j.indication = texte;
    j.css_fond = p->choix.fond;
    j.css_couleur = p->choix.encre;
    j.taille = n + 4 < 60 ? n + 4 : 60;
    for (n = 0; n < 7; n++)
        if ((p->choix.boite_pose >> n) & 1) {
            j.css_boite[boites_choix[n]] = p->choix.boite[n];
            j.css_boite_pose |= 1L << boites_choix[n];
        }
    champ(p, &j);
}

/* RF59 : sous Horizon, la boîte CSS d'un champ : c->haut, sa hauteur (ligne, remplissages, bordures d'un pixel) si elle a
   un remplissage haut ou bas ; rend sa largeur en pixels (0 : celle de ses « _ »), *plein : width: 100 %. Sans largeur
   CSS, celle de Chrome pour size caractères (mesurée sur 13 à 20 pixels, Liberation Sans : 0,59 × size + 1,28 fois la
   taille de police), si le CSS lui donne un remplissage gauche. */
static int champ_boite(const struct Page *p, const struct Jeton *j, struct Champ *c, int *plein)
{
    long r[4], v, f = 133, l = 0, il = 0;
    static const unsigned char cotes[4] = {JB_REMB_H, JB_REMB_B, JB_REMB_G, JB_REMB_D};
    int k;
    *plein = 0;
    c->haut = 0;
    if (!p->g->interligne_css) return 0;
    for (k = 0; k < 4; k++) {
        r[k] = ((j->css_boite_pose >> cotes[k]) & 1) ? j->css_boite[cotes[k]] : 0;
        if (r[k] == CSS_AUTO || CSS_EST_PC(r[k]) || r[k] < 0 || r[k] > 40) r[k] = 0;
    }
    if ((j->css_boite_pose >> JB_TAILLE_POLICE) & 1) {
        v = j->css_boite[JB_TAILLE_POLICE];
        f = CSS_EST_PC(v) ? p->police * (v - CSS_PC(0)) / 10000 : v;
    }
    if (f < 80 || f > 400) f = 133;
    if ((j->css_boite_pose >> JB_INTERLIGNE) & 1) {
        v = j->css_boite[JB_INTERLIGNE];
        il = v == CSS_IL_NORMAL ? 0 : CSS_EST_PC(v) ? f * (v - CSS_PC(0)) / 100000
             : CSS_EST_IL_FACTEUR(v) ? ((v - CSS_IL_FACTEUR(0)) * f + 500) / 1000 : (v + 5) / 10;
    }
    il = rangs(p, il);
    if (il < p->g->hauteur_ligne || j->type_champ == TYPE_CHOIX) il = p->g->hauteur_ligne;   /* menu : normal, chez Chrome */
    if (r[0] + r[1] > 0 && il < 80) c->haut = (unsigned char)(il + rangs(p, r[0] + r[1]) + 2);
    if ((j->css_boite_pose >> JB_LARGEUR) & 1 && (v = j->css_boite[JB_LARGEUR]) != CSS_AUTO) {
        if (CSS_EST_PC(v)) *plein = v - CSS_PC(0) >= 9900;
        else if (v > 24 && v < 2000)
            l = (((j->css_boite_pose >> JB_BORD_COMPRIS) & 1) && BOITE_COMPRIS(j->css_boite[JB_BORD_COMPRIS])) ? v : v + r[2] + r[3] + 2;
    } else if (r[2] > 0) {
        l = (c->taille * 59 + 128) * f / 1000 + r[2] + r[3] + 2;
    }
    return (int)l;
}

/* <input> (S38) : un champ de texte, de mot de passe ou caché ; les autres types sont ignorés. Un champ montré est
   un lien sans adresse, écrit comme un mot insécable de taille « _ », sans style ni couleur. */
static void champ(struct Page *p, const struct Jeton *j)
{
    static const char traits[] = "____________________________________________________________";   /* 60 */
    int genre = j->type_champ == TYPE_ABSENT || j->type_champ == TYPE_TEXTE ? CHAMP_TEXTE
                : j->type_champ == TYPE_MOTDEPASSE ? CHAMP_MOTDEPASSE
                : j->type_champ == TYPE_CACHE ? CHAMP_CACHE : j->type_champ == TYPE_CHOIX ? CHAMP_CHOIX : -1;
    struct Champ *c;
    unsigned long n;
    int max;
    if (j->type_champ == TYPE_BOUTON || j->type_champ == TYPE_INERTE) {   /* RF46 */
        bouton(p, j);
        return;
    }
    if (genre < 0 || p->nb_champs >= PAGE_CHAMPS) return;
    c = &p->champs[p->nb_champs];
    max = j->longueur_max > 0 && j->longueur_max < CHAMP_MAX ? j->longueur_max : CHAMP_MAX;
    n = longueur(j->valeur);
    if (genre == CHAMP_CACHE || genre == CHAMP_CHOIX) max = (int)(n < 0xFFFF ? n : 0xFFFF);   /* ils partent tels quels */
    c->valeur = (char *)reserve_prendre(&p->reserve, (unsigned long)max + 1);
    c->nom = copie(p, j->nom ? j->nom : "", longueur(j->nom));
    if (!c->valeur || !c->nom) return;
    if (n > (unsigned long)max) n = (unsigned long)max;
    for (unsigned long k = 0; k < n; k++) c->valeur[k] = j->valeur[k];
    c->valeur[n] = 0;
    c->formulaire = (unsigned char)(p->formulaire < 0 ? 255 : p->formulaire);
    c->indication = 0;                                   /* RF46 : texte d'aide et couleurs */
    if (j->indication && j->indication[0]) c->indication = copie(p, j->indication, longueur(j->indication));
    c->fond = (unsigned char)(j->css_fond >= 0 ? couleur_indice(p, j->css_fond) : 0);
    c->encre = (unsigned char)(c->fond && j->css_couleur >= 0 ? couleur_indice(p, j->css_couleur) : 0);
    c->genre = (unsigned char)genre;
    c->max = (unsigned short)max;
    c->coche = c->coche_page = c->fixe = 0;
    c->choix = 0;
    c->taille = (unsigned char)(j->taille > 0 ? (j->taille < 60 ? j->taille : 60) : 20);
    c->haut = 0;
    c->largeur = 0;
    c->lien = 0;
    if (genre != CHAMP_CACHE) {
        unsigned numero = lien_nouveau(p, ""), lien = p->lien;
        int gras = p->gras, italique = p->italique, souligne = p->souligne, pre = p->pre, entete = p->entete;
        int couleur = p->couleur, taille = p->taille;
        if (!numero) return;
        c->lien = (unsigned short)numero;
        p->lien = numero;
        p->gras = p->italique = p->souligne = p->pre = p->entete = p->couleur = p->taille = 0;
        IL_CHANGE(p);
        {
            int plein, l = champ_boite(p, j, c, &plein), n = c->taille, u = p->g->chasse[0]['_'];
            c->largeur = 0;
            if (plein && n > 12) n = 12;                 /* RF59 : au plus court, son bouton sur sa ligne ; puis étiré */
            else if (l && u > 0 && n > l / u) n = l / u > 3 ? l / u : 3;
            texte(p, traits, n);
            if (l || plein) mep_elargir(mep_courante(p), l, &c->largeur, plein);
            if (c->haut || (AU_PIXEL(p) && !p->g->lisse)) mep_cale(mep_courante(p), c->haut ? c->haut : p->g->hauteur_ligne);   /* S200 : au moins un gadget de saisie */
        }
        p->lien = lien;
        p->gras = gras, p->italique = italique, p->souligne = souligne, p->pre = pre, p->entete = entete;
        p->couleur = couleur;
        p->taille = taille;
        IL_CHANGE(p);
    }
    p->nb_champs++;
}

/* Une adresse d'image que Caravelle essaie de charger. Le format se reconnaît aux premiers octets du fichier (RC2,
   S86) : une adresse sans extension (les avatars de Gravatar) ou en « .ico » (DuckDuckGo y sert des PNG) est tentée ;
   un format qu'il ne sait pas encore décoder, reconnu à son extension avant ? ou # (.svg, .svgz, .avif), et les
   adresses data: restent en texte. Avant RC2 (S19, S21, S22) : .jpg, .jpeg, .png et .gif seulement ; .webp depuis
   RC4. */
static int image_connue(const struct Page *p, const char *src)
{
    static const char *const ecartees[] = {".svg", ".svgz", ".avif"};
    int n = 0, k, i;
    while (*src == ' ' || *src == '\t' || *src == '\n' || *src == '\r') src++;
    for (k = 0; k < 5 && src[k]; k++) {}
    for (i = 0; p->g->lisse && src[i]; i++)              /* RF87, RF88 : icônes et SVG, avec les lettres lissées */
        if (src[i] == '#' && src[i + 1] == 'i' && src[i + 2] == 'c' && src[i + 3] == 'o') return 1;
    if (k == 5 && (src[0] | 32) == 'd' && (src[1] | 32) == 'a' && (src[2] | 32) == 't' && (src[3] | 32) == 'a' &&
        src[4] == ':')
        return 0;
    while (src[n] && src[n] != '?' && src[n] != '#') n++;
    for (k = p->g->lisse ? 1 : 0; k < (int)(sizeof(ecartees) / sizeof(ecartees[0])); k++) {
        const char *e = ecartees[k];
        int m = 0;
        while (e[m]) m++;
        if (n < m) continue;
        for (i = 0; i < m && ((src[n - m + i] >= 'A' && src[n - m + i] <= 'Z') ? src[n - m + i] + 32
                                                                               : src[n - m + i]) == e[i]; i++) {}
        if (i == m) return 0;
    }
    return 1;
}

/* Range une image ; rend son numéro (à partir de 1), ou 0 si la page n'a plus de place. */
static char *copier_chaine(struct Page *p, const char *t)
{
    unsigned long n = 0, k;
    while (t[n]) n++;
    char *c = (char *)reserve_prendre(&p->reserve, n + 1);
    if (c) for (k = 0; k <= n; k++) c[k] = t[k];
    return c;
}

static unsigned image_nouvelle(struct Page *p, const char *src, const char *alt, int largeur, int hauteur,
                               int lignes)
{
    unsigned i = p->nb_images, paquet = i / PAGE_IMAGES_PAQUET;
    if (paquet >= PAGE_IMAGES_PAQUETS) return 0;
    if (!p->images[paquet]) {
        p->images[paquet] = (struct ImagePage *)reserve_prendre(&p->reserve,
                                                                 PAGE_IMAGES_PAQUET * sizeof(struct ImagePage));
        if (!p->images[paquet]) return 0;
    }
    char *copie = copier_chaine(p, src), *texte = copier_chaine(p, alt ? alt : "");
    if (!copie || !texte) return 0;
    struct ImagePage *im = &p->images[paquet][i % PAGE_IMAGES_PAQUET];
    im->src = copie;
    im->alt = texte;
    im->largeur = (short)largeur;
    im->hauteur = (short)hauteur;
    im->lignes = (unsigned short)lignes;
    im->lien = (unsigned short)p->lien;
    im->fond = im->sur = 0;
    {
        int k, f = 0;
        for (k = p->profondeur - 1; k >= 0 && !f; k--) f = p->pile[k].fond;   /* RF57 */
        im->fond = (unsigned char)page_fond_couleur(p, f);
        if (!f) f = p->fond_page;
        if (f >= PAGE_COULEURS) im->sur = (unsigned char)f;
    }
    p->nb_images++;
    return i + 1;
}

/* Une image JPEG, PNG ou GIF de taille donnée devient un bloc de lignes (S21) : largeur ramenée à la place,
   hauteur proportionnelle, divisée par la hauteur des pixels de l'écran. Dans un tableau en colonnes, elle va
   dans sa case (S24). Rend 0 si elle reste en texte. */
/* La hauteur (S46) et la largeur (S52) à l'écran de l'image numéro n, pour la mise en page. */
static int hauteur_image(void *ctx, unsigned numero)
{
    const struct ImagePage *im = page_image((const struct Page *)ctx, numero);
    return im ? im->hauteur : 0;
}

static int largeur_image(void *ctx, unsigned numero)
{
    const struct ImagePage *im = page_image((const struct Page *)ctx, numero);
    return im ? im->largeur : 0;
}

unsigned long page_empreinte(const char *src)
{
    unsigned long e = 5381;
    while (*src) e = ((e << 5) + e + (unsigned char)*src++) & 0xFFFFFFFFUL;
    return e;
}

/* RC7 : l'ordonnée où ira ce qui se lit maintenant, au moins : le bas de la page posée et, dans des colonnes, les rangs
   déjà lus de celle en cours (comptés aux trois quarts d'une ligne : une rangée de petit texte est moins haute). */
static long ordonnee_au_moins(const struct Page *p)
{
    long y = p->mep.y, rangs = 0;
    int k;
    for (k = 0; k < PAGE_NIVEAUX; k++)
        if ((!k || p->niv[k].niveau >= 0) && p->niv[k].r.en_colonne) rangs += p->niv[k].r.fente;
    return y + rangs * p->g->hauteur_ligne * 3 / 4;
}

/* Note une image sans taille, une fois par adresse, PAGE_SANS_TAILLE au plus (S47). */
static void sans_taille_noter(struct Page *p, const char *src, int largeur, int hauteur)
{
    unsigned i;
    unsigned long e = page_empreinte(src);
    for (i = 0; i < p->nb_sans_taille; i++) {
        const char *a = p->sans_taille[i].src, *b = src;
        if (p->sans_taille[i].empreinte != e) continue;
        while (*a && *a == *b) a++, b++;
        if (*a == *b) return;
    }
    if (p->nb_sans_taille >= PAGE_SANS_TAILLE) return;
    char *copie = copier_chaine(p, src);
    if (!copie) return;
    p->sans_taille[p->nb_sans_taille].src = copie;
    p->sans_taille[p->nb_sans_taille].empreinte = e;
    p->sans_taille[p->nb_sans_taille].y = ordonnee_au_moins(p);
    p->sans_taille[p->nb_sans_taille].largeur = (short)(largeur > 0 ? largeur : 0);
    p->sans_taille[p->nb_sans_taille].hauteur = (short)(hauteur > 0 ? hauteur : 0);
    p->nb_sans_taille++;
}

static int image(struct Page *p, const struct Jeton *j)
{
    int largeur = j->largeur, hauteur = j->hauteur;
    if (!j->src || !j->src[0] || largeur < 0 || hauteur < 0 || !image_connue(p, j->src)) return 0;
    if (!largeur || !hauteur) {                           /* sans taille : celle de l'image, si elle est connue (S47) */
        int l0, h0;
        if (!p->taille_image || !p->taille_image(p->ctx_taille, j->src, &l0, &h0) || l0 <= 0 || h0 <= 0) {
            sans_taille_noter(p, j->src, largeur, hauteur);
            return 0;
        }
        image_taille_html(l0, h0, largeur, hauteur, &largeur, &hauteur);
    }
    if (p->bouton && p->bouton_n >= 0) {                 /* RF73 ; RF87 : une petite image y tient */
        if (AU_PIXEL(p) && hauteur <= 3 * p->g->hauteur_ligne) p->bouton_n++;
        else bouton_abandon(p);
    }
    int hp = p->g->hauteur_pixel == 2 ? 2 : 1, hl = p->g->hauteur_ligne > 0 ? p->g->hauteur_ligne : 1;
    long dispo = mep_courante(p)->droite - p->marge, l = largeur;   /* jusqu'au bord de la page élargie (S56) */
    /* RF36 : sa largeur CSS en pixels (RF32 : une image flottante seulement), sa hauteur à proportion, ou sa hauteur
       CSS en pixels (le logo de l'en-tête de hackaday.com : width: 86px). Pas un pour-cent : sans la proportion de
       l'image (une image pas encore lue), il ferait d'une vignette un carré de toute la largeur. */
    if (((j->css_boite_pose >> JB_LARGEUR) & 1) && j->css_boite[JB_LARGEUR] > 0 && j->css_boite[JB_LARGEUR] < 4000)
        l = j->css_boite[JB_LARGEUR];
    if (AU_PIXEL(p)) {                                   /* S200 : la hauteur seule, donnée ou limitée : la largeur à proportion */
        const int posee = (j->css_boite_pose >> JB_LARGEUR) & 1, libre = posee ? j->css_boite[JB_LARGEUR] == CSS_AUTO : j->largeur <= 0;
        const long hc = (j->css_boite_pose >> JB_HAUTEUR) & 1 ? j->css_boite[JB_HAUTEUR] : 0;
        const long hm = (unsigned)j->css_boite_pose >> JB_HAUTEUR_MAX & 1 ? j->css_boite[JB_HAUTEUR_MAX] : 0;
        if (libre && hc > 0 && hc < 4000) l = largeur * hc / hauteur;
        else if ((libre || (posee && j->css_boite[JB_LARGEUR] > 0 && j->css_boite[JB_LARGEUR] < 4000)) && hm > 0 && (long)hauteur * l / largeur > hm) l = largeur * hm / hauteur;
        if (l < 1) l = 1;
    }
    if (((j->css_boite_pose >> JB_LARGEUR_MAX) & 1) && j->css_boite[JB_LARGEUR_MAX] > 0 &&
        j->css_boite[JB_LARGEUR_MAX] < l)                /* RF66 : max-width en pixels (le logo de micromiga.com) */
        l = j->css_boite[JB_LARGEUR_MAX];
    if (dispo < 8) return 0;
    if (l > dispo) l = dispo;
    long h = (long)hauteur * l / largeur;
    if (((j->css_boite_pose >> JB_HAUTEUR) & 1) && j->css_boite[JB_HAUTEUR] > 0 && j->css_boite[JB_HAUTEUR] < 4000)
        h = j->css_boite[JB_HAUTEUR];
    h = (h + hp - 1) / hp;
    if (h < 1) h = 1;
    if (h > 255L * hl) h = 255L * hl;
    int lignes = (int)((h + hl - 1) / hl);
    puce_ecrire(p);
    unsigned numero = image_nouvelle(p, j->src, j->alt, (int)l, (int)h, lignes);
    if (!numero) return 0;
    p->produits++;                                       /* RF83 */
    if (en_grille(p)) {
        tableau_image(&p->tab, numero, p->lien, (int)l, lignes);
        return 1;
    }
    sortir_de_rangee(p);
    mep_image(mep_courante(p), numero, p->lien, (int)l, lignes);
    return 1;
}

/* RF81 : le fond d'un bloc : l'indice de sa couleur (fond, 0 sans), ou celui d'un fond à image si le jeton en donne une dont la
   taille est connue ; sinon elle est notée, comme une image sans taille : la page relue l'aura. */
static int fond_image(struct Page *p, const struct Jeton *j, int fond, int page)
{
    struct FondImage *f;
    int l, h, k, avant = (int)p->nb_sans_taille;
    long taille;
    if (!((j->css_boite_pose >> JB_FOND_TAILLE) & 1) || !j->src || !j->src[0] || !image_connue(p, j->src)) return fond;
    taille = j->css_boite[JB_FOND_TAILLE] & ~FOND_DE_STYLE;
    if (page && taille != CSS_FOND_AUTO) return fond;    /* cover et contain y sont à la taille de la vue */
    if (!p->taille_image || !p->taille_image(p->ctx_taille, j->src, &l, &h) || l <= 0 || h <= 0 || l > 4000 || h > 4000) {
        if (p->nb_fonds_images < PAGE_FONDS_IMAGES) sans_taille_noter(p, j->src, 0, 0);
        p->nb_fonds_images += (int)p->nb_sans_taille > avant;
        return fond;
    }
    if (p->nb_fonds == PAGE_FONDS) return fond;
    if (!p->fonds && !(p->fonds = (struct FondImage *)reserve_prendre(&p->reserve, PAGE_FONDS * sizeof(struct FondImage))))
        return fond;
    f = &p->fonds[p->nb_fonds];
    f->src = 0;
    for (k = 0; k < p->nb_fonds && !f->src; k++) {
        const char *a = p->fonds[k].src, *b = j->src;
        while (*a && *a == *b) a++, b++;
        if (*a == *b) f->src = p->fonds[k].src;
    }
    if (!f->src && !(f->src = copier_chaine(p, j->src))) return fond;
    f->y = -1;
    f->h = 0;
    f->position = j->css_boite[JB_FOND_POSITION];
    f->taille = taille;
    f->x = f->l = f->dx = f->dy = 0;
    f->nat_l = (short)l;
    f->nat_h = (short)h;
    f->numero = 0;
    f->haut_css = 0;
    if (((j->css_boite_pose >> JB_HAUTEUR) & 1) && j->css_boite[JB_HAUTEUR] > 0 && j->css_boite[JB_HAUTEUR] <= 1000)
        f->haut_css = (short)j->css_boite[JB_HAUTEUR];
    f->ligne = p->mep.nb_lignes;
    f->repete = (unsigned char)FOND_REPETE(f->position);
    f->page = (unsigned char)page;
    f->couleur = (unsigned char)fond;
    for (k = p->profondeur - 1; k >= 0 && !f->couleur; k--)
        f->couleur = (unsigned char)page_fond_couleur(p, p->pile[k].fond);
    if (!f->couleur) f->couleur = (unsigned char)page_fond_couleur(p, p->fond_page);
    return PAGE_COULEURS + p->nb_fonds++;
}

/* RF81 : une longueur de 12 bits de CSS_FOND_DONNEE, pour une boîte de base pixels ; 0 : auto. */
static long cote_de_fond(long v, long base)
{
    v &= 0xFFF;
    return v & 0x800 ? base * (v & 0x7FF) / 1000 : v;
}

/* RF81 : une position de 14 bits, pour la place qui reste (boîte moins image). */
static long place_de_fond(long v, long reste)
{
    v &= 0x3FFF;
    if (v & CSS_FOND_PC) return reste * (v & 0x1FFF) / 1000;
    return v & 0x1000 ? v - 0x2000 : v;
}

/* RF81 : la page est finie : l'étendue de chaque fond à image d'après ses bandes, puis la taille et la place de ses carreaux ;
   une image de la page par adresse et par taille. */
static void fonds_poser(struct Page *p)
{
    unsigned long i;
    int k, q;
    if (!p->nb_fonds) return;
    for (i = 0; i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        for (q = 0; q < l->nb; q++) {
            const struct Morceau *m = &l->morceaux[q];
            struct FondImage *f;
            if (!(m->style & STYLE_FOND) || m->interligne || !m->n || !page_fond_image(p, m->reserve_)) continue;
            f = &p->fonds[m->reserve_ - PAGE_COULEURS];
            if (f->y < 0) {
                f->y = l->y;
                f->x = m->x;
                f->l = (short)m->n;
            }
            f->h = l->y + (l->hauteur ? l->hauteur : p->g->hauteur_ligne) - f->y;
        }
    }
    {                                                    /* RF90 : les fonds des blocs */
        const struct BandeFond *b;
        for (b = p->mep.bandes; b; b = b->suivante) {
            struct FondImage *f;
            if (!page_fond_image(p, b->couleur) || b->y < 0 || b->h <= 0) continue;
            f = &p->fonds[b->couleur - PAGE_COULEURS];
            f->y = b->y;
            f->h = b->h;
            f->x = b->x;
            f->l = b->l;
        }
    }
    for (k = 0; k < p->nb_fonds; k++) {
        struct FondImage *f = &p->fonds[k];
        int hp = p->g->hauteur_pixel == 2 ? 2 : 1;
        long L = f->nat_l, H = f->nat_h, h;
        if (f->page) {
            f->y = 0;
            f->x = 0;
            f->l = (short)p->g->largeur;
            f->h = page_hauteur(p);
        }
        if (f->y < 0 || f->l <= 0 || f->h <= 0) continue;
        h = f->h * hp;                                   /* en pixels carrés, comme le CSS */
        if (f->taille == CSS_FOND_COUVRE || f->taille == CSS_FOND_CONTIENT) {
            int large = (long)f->l * H > h * L;          /* la boîte est plus large que l'image */
            if ((f->taille == CSS_FOND_COUVRE) == large) H = H * f->l / L, L = f->l;
            else L = L * h / H, H = h;
        } else if ((f->taille & 3) == CSS_FOND_DONNEE) {
            long w = cote_de_fond(f->taille >> 2, f->l), v = cote_de_fond(f->taille >> 14, h);
            if (w && !v) v = H * w / L;
            else if (v && !w) w = L * v / H;
            L = w;
            H = v;
        }
        H = (H + hp - 1) / hp;
        if (L < 1) L = 1;
        if (H < 1) H = 1;
        if (L > 4000 || H > 4000) continue;
        f->dx = (short)place_de_fond(f->position >> 14, f->l - L);
        f->dy = (short)(place_de_fond(f->position, h - H * hp) / hp);
        for (q = 0; q < k && !f->numero; q++) {          /* la même image, à la même taille : une seule fois */
            const struct ImagePage *im = p->fonds[q].numero ? page_image(p, p->fonds[q].numero) : 0;
            if (im && p->fonds[q].src == f->src && im->largeur == L && im->hauteur == H && im->fond == f->couleur)
                f->numero = p->fonds[q].numero;
        }
        if (f->numero) continue;
        f->numero = (unsigned short)image_nouvelle(p, f->src, "", (int)L, (int)H, 0);
        if (f->numero) {
            struct ImagePage *im = &p->images[(f->numero - 1) / PAGE_IMAGES_PAQUET][(f->numero - 1) % PAGE_IMAGES_PAQUET];
            im->fond = f->couleur;
            im->sur = 0;
        }
    }
}

/* RF35 : l'image de fond (src d'un élément qui n'est pas une image) d'un flottant de w × h pixels, dans sa colonne :
   posée à la taille de sa boîte (background-size: cover, sans recadrer). */
static void image_fond(struct Page *p, const struct Jeton *j, long w, long hpx)
{
    int hp = p->g->hauteur_pixel == 2 ? 2 : 1, hl = p->g->hauteur_ligne > 0 ? p->g->hauteur_ligne : 1;
    long dispo = mep_courante(p)->droite - p->marge, h;
    unsigned numero;
    if (!j->src || !j->src[0] || !image_connue(p, j->src) || w < 8 || hpx < 8 || dispo < 8) return;
    if (w > dispo) w = dispo;
    h = (hpx + hp - 1) / hp;
    if (h > 255L * hl) h = 255L * hl;
    numero = image_nouvelle(p, j->src, "", (int)w, (int)h, (int)((h + hl - 1) / hl));
    if (numero) mep_image(mep_courante(p), numero, p->lien, (int)w, (int)((h + hl - 1) / hl));
}

/* L'image, ou à défaut son texte alt entre crochets, en italique. */
static void image_ou_alt(struct Page *p, const struct Jeton *j)
{
    int n = 0;
    if (image(p, j) || !j->alt || !j->alt[0]) return;
    while (j->alt[n] && n < 80) n++;
    p->italique++;
    texte(p, "[", 1);
    texte(p, j->alt, n);
    texte(p, "]", 1);
    p->italique--;
}

/* Le fond des lignes que la page pose elle-même (S26) : celui de l'élément ouvert le plus intérieur qui en a un,
   à partir de sa marge, hors du tableau en colonnes (ses rangées et ses cases ont leurs propres bandes). Un fond de
   la couleur de celui de la page n'est pas posé (mep_fond ; Aminet : 935 bandes blanches sur 1 888). */
static int au_bord(const struct Page *p, const struct ElementOuvert *e);

static void fond_actualiser(struct Page *p)
{
    int i, fond = 0, x = 0, d = 0, niveau = -1, bord = 0, haut = en_grille(p) ? p->grille : p->profondeur;
    for (i = haut - 1; i >= 0; i--)
        if (p->pile[i].fond) {
            if (AU_PIXEL(p) && p->pile[i].mep_boite) break;   /* RF90 : un bloc a son rectangle ; S203 : les bandes de ce qui le contient le couvriraient */
            fond = p->pile[i].fond;
            x = p->pile[i].fond_x;
            d = p->pile[i].fond_d;
            niveau = i;
            bord = au_bord(p, &p->pile[i]);              /* RF57 */
            break;
        }
    mep_fond(mep_courante(p), fond, x, d, niveau, bord);
}

/* RF91 : <body> : les marges de ses attributs, sinon 8 pixels, là où le CSS n'en donne pas (zone y ajoute celles du CSS). */
static int marge_corps(const struct Jeton *j, int cote)
{
    int a = (j->colspan >> (cote == JB_MARGE_H || cote == JB_MARGE_B ? 16 : 8)) & 0xFF;
    return (j->css_boite_pose >> cote) & 1 ? 0 : a ? a - 1 : CORPS;
}

static void corps_ouvrir(struct Page *p, const struct Jeton *j)
{
    p->marge = marge_corps(j, JB_MARGE_G);
    p->droite = p->g->largeur - marge_corps(j, JB_MARGE_D);
    p->corps_droite = p->droite;
    mep_largeur(&p->mep, p->droite);
    if (!p->mep.posees) p->mep.espace_avant = 0;
}

/* RF57 : le fond de cet élément va-t-il jusqu'aux bords de la vue ? */
static int au_bord(const struct Page *p, const struct ElementOuvert *e)
{
    return p->bord_a_bord && e->fond_x <= 0 && e->fond_d >= p->g->largeur && categorie((enum Balise)e->balise) == C_BLOC &&
           e->balise != B_TABLE && e->balise != B_TR && e->balise != B_TD && e->balise != B_TH;
}

/* RF90 : la boîte d'un bloc, après sa marge haute : son fond (un rectangle, sauf s'il a la couleur de la page sur la page nue) et
   sa hauteur CSS. */
static void boite_ouvrir(struct Page *p, struct ElementOuvert *e, const struct Jeton *j, int remb)
{
    struct MiseEnPage *m = mep_courante(p);
    if (!e->fond && !(j->css_boite_pose & (1 << JB_HAUTEUR | 1 << JB_CADRE))) return;   /* presque tous */
    const int ep = cadre_px(p, j);
    int rayon = (j->css_boite_pose >> JB_BORD_COMPRIS) & 1 ? BOITE_RAYON(j->css_boite[JB_BORD_COMPRIS]) | BOITE_COINS(j->css_boite[JB_BORD_COMPRIS]) << 5 : 0, i, nu = 1;
    long h = (j->css_boite_pose >> JB_HAUTEUR) & 1 && j->css_boite[JB_HAUTEUR] != CSS_AUTO ? rangs(p, j->css_boite[JB_HAUTEUR]) : 0;
    for (i = 0; e->fond && i < p->profondeur - 1; i++) nu &= !p->pile[i].bande;
    if (!(e->effets & F_ZONE) && e->largeur_css && e->fond_x + e->largeur_css < e->fond_d) e->fond_d = (short)(e->fond_x + e->largeur_css);
                                                         /* trop étroite pour une zone (un filet) : sa boîte quand même */
    if (e->fond) {
        e->mep_boite = m;
        if (!nu || p->fond_page >= PAGE_COULEURS || e->fond != p->fond_page)
            e->bande = mep_bande_ouvrir(m, e->fond, e->fond_x, e->fond_d, au_bord(p, e), rayon);
    }
    if (ep) {                                            /* S200 : son cadre, avec son fond ou seul */
        const long v = j->css_boite[JB_CADRE];
        e->mep_boite = m;
        if (!e->bande) e->bande = mep_bande_ouvrir(m, 0, e->fond_x, e->fond_d, 0, rayon);
        if (e->bande) {
            e->bande->cadre = (unsigned char)(v >> 30 & 1 ? couleur_indice(p, v >> 6 & 0xFFFFFFL) : j->css_couleur >= 0 ? couleur_indice(p, j->css_couleur)
                                              : p->couleur ? p->couleur : couleur_indice(p, 0L));
            e->bande->trait = (unsigned char)ep;
        }
        e->bord_bas = e->separe = 0;                     /* pas un trait de plus en bas */
    }
    if (h > 0 && h < 4000 && !e->image_posee) {
        if (!(((j->css_boite_pose >> JB_BORD_COMPRIS) & 1) && BOITE_COMPRIS(j->css_boite[JB_BORD_COMPRIS]))) h += remb;
        e->mep_boite = m;
        e->haut_boite = (short)h;
        e->y_boite = mep_ordonnee(m);
        e->boite_milieu = (unsigned char)CSS_T_MILIEU(j->css_texte);   /* une rangée flex, une grille d'une rangée */
        e->ligne_boite = m->sortie_px ? (unsigned long)((struct Rangee *)m->ctx_sortie)->nb_px : m->nb_lignes;
        e->bande_boite = m->derniere_bande;
    }
}

static void boite_fermer(struct ElementOuvert *e)
{
    if (e->haut_boite) {
        long y;
        mep_bloc(e->mep_boite, 0, e->mep_boite->marge);
        y = e->y_boite + e->haut_boite;
        if (e->mep_boite->y < y) {
            long dy = (y - e->mep_boite->y - e->mep_boite->espace_avant) / 2;
            if (e->boite_milieu && dy > 0) {             /* align-items: center */
                if (e->mep_boite->sortie_px) rangee_decaler_depuis((struct Rangee *)e->mep_boite->ctx_sortie, (int)e->ligne_boite, dy);
                mep_decaler_depuis(e->mep_boite, e->ligne_boite, e->bande_boite, dy);
            }
            e->mep_boite->espace_avant = 0;
            mep_descendre(e->mep_boite, y - e->mep_boite->y);
        }
    }
    if (e->bande) mep_bande_fermer(e->mep_boite, e->bande);
}

static int trouver(const struct Page *p, enum Balise b, enum Balise arret1, enum Balise arret2);

/* Le bord droit du contenu des lignes mises de côté : texte et images, sans les bandes de fond (S28). */
/* La colonne à gauche (S28) : la première case d'un tableau déroulé, si elle tient dans la moitié de la largeur
   (S37 ; un tiers en S28 : le logo d'Aminet, 288 pixels, passait au-dessus de « Search: » au lieu d'être à côté). */
#define COLONNE_MAX(p) ((p)->g->largeur / 2)

static int colonne_largeur(const struct Page *p)
{
    int i, k, droit = 0;
    for (i = 0; i < p->mep.nb_mises; i++) {
        const struct Ligne *l = &p->mep.mises[i];
        for (k = 0; k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            int x = m->x, c;
            if (m->style & STYLE_FOND) continue;
            if (m->style & STYLE_IMAGE) {
                const struct ImagePage *im = page_image(p, m->n);
                x += im ? im->largeur : 0;
            } else {
                for (c = 0; c < m->n; c++)
                    x += c ? 0 : mep_largeur_morceau(p->g, m);   /* RF85 */
            }
            if (x > droit) droit = x;
        }
    }
    return droit;
}

/* Une case d'un tableau déroulé (S28). La première d'une rangée (sans colspan) est mise de côté ; la suivante, si
   la première est étroite (un tiers de la largeur au plus), en fait une colonne à gauche et se place à sa droite,
   à deux espaces ; sinon, les lignes mises de côté sont posées telles quelles. */
/* La case en cours du tableau en colonnes (la plus proche dans la pile, avant un tableau) : son indice, ou -1. */
static int case_en_cours(const struct Page *p)
{
    int i;
    for (i = p->profondeur - 1; i >= 0; i--) {
        if (p->pile[i].balise == B_TD || p->pile[i].balise == B_TH) return i;
        if (p->pile[i].balise == B_TABLE) return -1;
    }
    return -1;
}

/* RF23 : l'indice dans la pile du tableau le plus proche sous l'élément k ; -1 sans. */
static int tableau_de(const struct Page *p, int k)
{
    for (k--; k >= 0; k--)
        if (p->pile[k].balise == B_TABLE) return k;
    return -1;
}

/* RF23 : l'élément k de la pile (une rangée, une case) est-il d'un tableau transparent ? */
static int dans_transparent(const struct Page *p, int k)
{
    int t = tableau_de(p, k);
    return t >= 0 && (p->pile[t].effets & F_TRANSPARENT);
}

/* RF23 : les numéros des tableaux qui gardent leurs colonnes, dans une seule mesure retenue (numéro 0x4000, nb : leur
   nombre ; les numéros dans mini puis maxi, 2 × TABLEAU_COLONNES au plus) : leurs tableaux intérieurs, tous d'une
   rangée, sont transparents au lieu de les dérouler. */
#define GRILLES_GARDEES (2 * TABLEAU_COLONNES)
static int grilles_contient(const struct MesureTableau *m, unsigned n)
{
    int k;
    for (k = 0; k < m->nb && k < GRILLES_GARDEES; k++)
        if ((unsigned short)(k < TABLEAU_COLONNES ? m->mini[k] : m->maxi[k - TABLEAU_COLONNES]) == n) return 1;
    return 0;
}

static int grille_gardee(const struct Page *p, unsigned n)
{
    int i;
    for (i = 0; i < p->tab.nb_connues; i++)
        if (p->tab.connues[i].numero == 0x4000u) return grilles_contient(&p->tab.connues[i], n);
    return 0;
}

/* RF23 : le tableau e garde ses colonnes : son numéro rejoint la mesure des grilles (une place de celles des rangées,
   RF21) ; nouveau, la page est à relire. */
static void retenir_grille(struct Page *p, const struct ElementOuvert *e)
{
    struct Tableau *t = &p->tab;
    struct MesureTableau *m = 0;
    int i;
    for (i = 0; i < t->nb_retenues; i++)
        if (t->retenues[i].numero == 0x4000u) m = &t->retenues[i];
    if (!m) {
        if (t->nb_retenues >= TABLEAU_CONNUS) return;
        m = &t->retenues[t->nb_retenues++];
        m->numero = 0x4000u;
        m->nb = 0;
    }
    if (grilles_contient(m, e->numero) || m->nb >= GRILLES_GARDEES) return;
    if (m->nb < TABLEAU_COLONNES) m->mini[m->nb] = (short)e->numero;
    else m->maxi[m->nb - TABLEAU_COLONNES] = (short)e->numero;
    m->nb++;
    if (!grille_gardee(p, e->numero)) t->differences++;
}

/* Un tableau apparaît dans une case : le tableau en colonnes se déroule. Si sa rangée en cours a deux cases, la
   seconde ouverte (celle du tableau), la première est reposée comme en S28 : mise de côté, puis colonne à gauche si
   elle est assez étroite, la seconde à sa droite (S37 : l'en-tête d'Aminet, dont le tableau de « Search: » est dans
   la seconde case ; avant, les cases déjà lues étaient reposées l'une sous l'autre). */
static int ouvrir_colonne_case(struct Page *p, struct ElementOuvert *e, int parent, int gauche, long w);
static void fond_actualiser(struct Page *p);

/* S203 : au pixel, la case à côté de la colonne de gauche a son rectangle : les bandes de sa rangée iraient d'un bord à l'autre, par-dessus la colonne
   (l'en-tête d'Aminet : le bas du logo). */
static void fond_a_cote(struct Page *p, struct ElementOuvert *e, int fond, int x)
{
    if (!AU_PIXEL(p) || !fond) return;
    mep_fond(&p->mep, 0, 0, 0, MEP_NIVEAU_TABLEAU, 0);
    mep_fond_suite(&p->mep, fond, x, p->droite);
    e->fond = (unsigned char)fond;
    e->mep_boite = &p->mep;
}

static void derouler(struct Page *p)
{
    struct Tableau *t = &p->tab;
    unsigned long c1, c2;
    int td = case_en_cours(p), tr = trouver(p, B_TR, B_TABLE, B_TABLE);
    /* RF13 : la case en cours (et celles d'avant dans sa rangée), lues en colonnes puis reposées ici, sont du contenu :
       une case à largeur qui viendrait ensuite dans la rangée n'est pas une colonne qui l'ouvre */
    if (td >= 0 && tr >= 0 && !p->pile[tr].compteur) p->pile[tr].compteur = 1;
    /* S200 : la première case de sa rangée, à largeur donnée et d'au plus la moitié de la place : une colonne à gauche, comme si le tableau avait été déroulé d'emblée */
    if (AU_PIXEL(p) && td >= 0 && td == p->profondeur - 1 && tr == td - 1 && p->pile[td].large_case > 0 && p->colonne == COLONNE_RIEN && t->page == &p->mep && p->rg->niveau < 0 &&
        !p->rg->r.en_colonne && p->pile[td].large_case <= (p->droite - p->marge) / 2 && tableau_une_case(t, &c1)) {
        struct ElementOuvert *e = &p->pile[td];
        const int fond = tableau_fond_case(t, c1);
        tableau_derouler(t, 0, c1);
        mep_bloc(&p->mep, 0, p->marge);
        if (ouvrir_colonne_case(p, e, tr, p->marge, e->large_case)) {
            if (fond) e->fond = (unsigned char)fond;
            p->pile[tr].compteur = 1;
            fond_actualiser(p);
            t->page = mep_courante(p);
            t->base = p->marge;
            tableau_derouler(t, c1 + TABLEAU_CASE, tableau_garde(t));
            tableau_fin_deroule(t);
            t->page = &p->mep;
            return;
        }
        tableau_derouler(t, c1, tableau_garde(t));
        tableau_fin_deroule(t);
        return;
    }
    if (td >= 0 && tr >= 0 && p->pile[tr].balise == B_TR) p->pile[tr].contenu_vu = 1;   /* RF16 : son contenu */
    if (td < 0 || p->colonne != COLONNE_RIEN || p->rg->r.en_colonne || t->page != &p->mep ||
        !tableau_deux_cases(t, &c1, &c2)) {
        tableau_lineariser(t);
        return;
    }
    tableau_derouler(t, 0, c1 + TABLEAU_CASE);                      /* jusqu'à la première case, comprise */
    if (!mep_mettre_de_cote(&p->mep, COLONNE_MAX(p))) {
        tableau_derouler(t, c1 + TABLEAU_CASE, tableau_garde(t));
        tableau_fin_deroule(t);
        return;
    }
    tableau_derouler(t, c1 + TABLEAU_CASE, c2);                     /* la première case, mise de côté */
    int w = mep_fin_de_cote(&p->mep) ? colonne_largeur(p) : 0, ecart = 2 * chasse_espace(p);
    if (w > 0 && tableau_voulu_case(t, c1) > w && tableau_voulu_case(t, c1) <= COLONNE_MAX(p)) w = tableau_voulu_case(t, c1);   /* S200 : la largeur qu'elle demande */
    if (w > 0 && w <= COLONNE_MAX(p)) {
        struct ElementOuvert *e = &p->pile[td];
        const int fond = tableau_fond_case(t, c1);
        tableau_derouler(t, c2, c2 + TABLEAU_CASE);                 /* la seconde case : son bloc et son fond */
        mep_colonne(&p->mep, w + ecart / 2, fond);
        fond_a_cote(p, e, tableau_fond_case(t, c2), w + ecart / 2);
        if (w + ecart > p->marge) {
            p->marge = w + ecart;
            e->effets |= F_MARGE;
        }
        mep_bloc(&p->mep, 0, p->marge);
        p->colonne = COLONNE_POSEE;
        p->colonne_td = td;
        tableau_derouler(t, c2 + TABLEAU_CASE, tableau_garde(t));
    } else {
        mep_poser(&p->mep);
        tableau_derouler(t, c2, tableau_garde(t));
    }
    tableau_fin_deroule(t);
}

/* RF13 : une case à largeur (attribut width, en pixels ou en pour-cent de la zone, ou largeur du CSS) d'un tableau
   déroulé, d'au plus la moitié de la zone : une colonne à gauche de cette largeur, comme un flottant à largeur de
   RF4. Les cases à largeur qui se suivent dans la rangée se rangent côte à côte ; une case sans largeur qui vient
   ensuite les contourne (case_contourne) ; la rangée finit avec la sienne. Rend 1 si la case en est une. */
/* RF13, RF16 : la largeur d'une case (CSS, attribut width en pixels ou en pour-cent de la zone W) ; 0 sans. */
static long largeur_case(const struct Page *p, const struct Jeton *j, int W)
{
    (void)p;
    if (((j->css_boite_pose >> JB_LARGEUR) & 1) && j->css_boite[JB_LARGEUR] != CSS_AUTO)
        return css_px(j->css_boite[JB_LARGEUR], W);
    if (j->largeur > 0) return j->largeur;
    if (j->largeur_pc > 0) return (long)W * j->largeur_pc / 100;
    return 0;
}

/* RF16 : la mesure connue (d'une lecture précédente) de la rangée rg : la somme des largeurs de ses cases à droite du
   contenu ; 0 sans. */
static long rangee_connue(const struct Page *p, const struct ElementOuvert *rg)
{
    int i, k;
    for (i = 0; i < p->tab.nb_connues; i++) {
        const struct MesureTableau *m = &p->tab.connues[i];
        if (m->numero == (0x8000u | rg->numero) && m->nb == rg->rang) {
            long s = 0;
            for (k = 0; k < m->maxi[0] && k < 4; k++) s += m->mini[k];
            return s;
        }
    }
    return 0;
}

/* RF16 : une rangée du tableau numéro n a une mesure connue (des colonnes à droite de son contenu) : le tableau est
   déroulé dès son ouverture, pour que ses cases passent par les colonnes. */
static int tableau_a_rangees(const struct Page *p, int n)
{
    int i;
    for (i = 0; i < p->tab.nb_connues; i++)
        if (p->tab.connues[i].numero == (0x8000u | (unsigned)n)) return 1;
    return 0;
}

/* RF16 : la rangée rg a des cases à largeur à droite de son contenu : sa mesure est retenue avec celles des tableaux
   (numéro 0x8000 | celui du tableau, nb : son rang ; mini : leurs largeurs, maxi[0] : leur nombre) ; nouvelle, la page
   est à relire. */
static void retenir_rangee(struct Page *p, const struct ElementOuvert *rg)
{
    struct Tableau *t = &p->tab;
    struct MesureTableau *m;
    int k;
    if (!rangee_connue(p, rg)) t->differences++;
    if (t->nb_retenues >= TABLEAU_CONNUS) return;
    m = &t->retenues[t->nb_retenues++];
    m->numero = (unsigned short)(0x8000u | rg->numero);
    m->nb = rg->rang;
    for (k = 0; k < TABLEAU_COLONNES; k++) m->mini[k] = m->maxi[k] = 0;
    for (k = 0; k < rg->nb_droites && k < TABLEAU_COLONNES; k++) m->mini[k] = rg->droites[k];
    m->maxi[0] = rg->nb_droites;
}

static int ouvrir_colonne_case(struct Page *p, struct ElementOuvert *e, int parent, int gauche, long w);

/* RF16 : à la relecture, la case de contenu d'une rangée dont des cases à largeur suivent (mesure connue) devient une
   colonne : sa largeur, ou ce que laissent les cases de droite. Rend 1 si c'est fait. */
static int contenu_en_colonne(struct Page *p, const struct Jeton *j, struct ElementOuvert *e,
                              const struct ElementOuvert *rg)
{
    int parent = p->profondeur - 2, gauche;
    long droites, propre, w;
    if (p->rg->r.en_colonne || p->colonne != COLONNE_RIEN || p->droite <= p->marge) return 0;
    if (p->rg->niveau >= 0 && p->rg->niveau != parent) return 0;
    if (!(droites = rangee_connue(p, rg))) return 0;
    gauche = p->rg->niveau == parent ? p->rg->gauche : p->marge;
    w = p->droite - gauche - droites;
    propre = largeur_case(p, j, p->droite - p->marge);
    if (propre > 0 && propre < w) w = propre;
    if (w < 8 * chasse_espace(p)) return 0;
    return ouvrir_colonne_case(p, e, parent, gauche, w);
}

/* RF13 : une colonne de largeur w à gauche (gauche) dans la rangée de tableau parent, commencée au besoin. */
static int ouvrir_colonne_case(struct Page *p, struct ElementOuvert *e, int parent, int gauche, long w)
{
    if (p->rg->niveau < 0) {
        if (p->rg == &p->niv[0]) mep_degager(&p->mep, p->marge, p->droite);   /* un flottant de la page : fini */
        if (!rangee_debut(&p->rg->r)) return 0;
        p->rg->niveau = parent;
        p->rg->franchie = 0;                        /* RF45 */
        p->rg->colonne = 0;
        p->rg->cote = 1;                            /* à gauche */
        p->rg->gauche = gauche = p->marge;
        p->rg->droite = p->droite;
    }
    p->marge = gauche;
    p->droite = gauche + (int)w;
    e->fond_d = (short)p->droite;
    e->fond_x = (short)gauche;                       /* RF16 : son fond depuis son bord, pas celui de la page */
    e->effets |= F_MARGE | F_ZONE | F_COLONNE;
    e->niveau_col = (unsigned char)(p->rg - p->niv);   /* RF17, RF19 */
    e->droites[1] = 0;                               /* RF25 : pas de hauteur CSS */
    rangee_colonne(&p->rg->r, p->marge, p->droite);
    p->rg->gauche = p->droite;
    mep_largeur(mep_courante(p), p->droite);
    p->pile[parent].compteur++;                       /* une case de plus dans la rangée (S28 la compte aussi) */
    return 1;
}

static int case_en_colonne(struct Page *p, const struct Jeton *j, struct ElementOuvert *e)
{
    int parent = p->profondeur - 2, W = p->droite - p->marge, gauche;
    long w = 0;
    if (p->cache || p->rg->r.en_colonne || parent < 0 || p->colonne != COLONNE_RIEN || W <= 0) return 0;
    if (p->rg->niveau >= 0 && p->rg->niveau != parent) return 0;
    /* seulement les cases qui ouvrent la rangée de tableau : une colonne à droite, après le contenu, ne se sait pas
       à l'avance (le flux) ; elle reste dessous, comme avant */
    if (p->rg->niveau != parent && p->pile[parent].compteur > 0) return 0;
    w = largeur_case(p, j, W);
    if (w <= 0 || w > W / 2) return 0;
    gauche = p->rg->niveau == parent ? p->rg->gauche : p->marge;
    if (gauche + w > p->droite) return 0;              /* ne tient plus à côté des colonnes d'avant */
    return ouvrir_colonne_case(p, e, parent, gauche, w);
}

static void colonne_case(struct Page *p, const struct Jeton *j, struct ElementOuvert *e)
{
    int tr = trouver(p, B_TR, B_TABLE, B_TABLE);
    if (p->cache || tr < 0) return;
    if (p->colonne == COLONNE_ATTENTE && tr == p->colonne_tr) {
        int w = colonne_largeur(p), ecart = 2 * chasse_espace(p);
        if (w > 0 && w <= COLONNE_MAX(p)) {
            mep_colonne(&p->mep, w + ecart / 2, p->colonne_fond);
            fond_a_cote(p, e, e->fond ? e->fond : p->pile[tr].fond, w + ecart / 2);
            if (w + ecart > p->marge) {
                p->marge = w + ecart;
                e->effets |= F_MARGE;
            }
            mep_bloc(&p->mep, 0, p->marge);
            p->colonne = COLONNE_POSEE;
            p->colonne_td = p->profondeur - 1;
        } else {
            colonne_abandon(p);
        }
    } else if (p->colonne == COLONNE_RIEN && p->pile[tr].compteur == 0 && (j->colspan & 0xFF) == 1 &&
               mep_mettre_de_cote(&p->mep, COLONNE_MAX(p))) {
        p->colonne = COLONNE_DE_COTE;
        p->colonne_fond = e->fond ? e->fond : p->pile[tr].fond;
        p->colonne_tr = tr;
        p->colonne_td = p->profondeur - 1;
    }
    p->pile[tr].compteur++;
}

/* Referme l'élément au sommet de la pile en défaisant ses effets. */
/* RF92 : le bloc fixé, dans sa colonne : à la largeur de son contenu s'il n'en a pas, à sa place au haut de la page, s'il n'y recouvre
   ni texte ni image. */
static void fixe_placer(struct Page *p, const struct ElementOuvert *e, struct Rangee *r)
{
    int a, b, g, d, dx = 0;
    long h = r->nb_colonnes == 1 ? r->haut_col[0] : 0;
    if (h <= 0 || h > 200 || !rangee_etendue(r, 0, &a, &b)) return;
    g = e->fond_x;
    d = e->fond_d;
    if (!e->largeur_css) {                               /* autour de son contenu, avec ses remplissages */
        int large = b - a + (r->col_g[0] - g) + (d - r->col_d[0]);
        if (large > d - g) large = d - g;
        dx = (e->fixe == 2 ? d - large : g) + (r->col_g[0] - g) - a;
        if (e->fixe == 2) g = d - large;
        else d = g + large;
    }
    if (mep_occupe(&p->mep, e->fixe_haut, h, g, d)) return;
    rangee_decaler(r, 0, dx, g, d);
    rangee_en_haut(r, e->fixe_haut);
}

static void styles_rendre(struct Page *p, const struct ElementOuvert *e)
{
    p->gras = e->gras_avant;
    p->italique = e->italique_avant;
    p->souligne = e->souligne_avant;
    if (p->pre != e->pre_avant) p->pre = e->pre_avant, IL_CHANGE(p);
    p->sans_marque = e->sans_marque_avant;
    p->casse = e->casse_avant;                           /* RF29 */
}

/* Le parent des colonnes se ferme (RF4). */
static void rangee_du_parent(struct Page *p, const struct ElementOuvert *e)
{
    /* RF25 : un élément en ligne (le lien autour d'une vignette) ne borne pas ses flottants : comme dans Chrome,
       la suite les contourne */
    if (categorie((enum Balise)e->balise) == C_EN_LIGNE && !(e->effets & F_EN_LIGNE)) sortir_de_rangee(p);
    /* RF45 : un bloc qui n'a contenu que des flottants à gauche (sans boîte qui les contienne) : la rangée lui
       survit, au niveau de son parent ; un flottant qui suit la continue */
    else if (p->rg->cote == 1 && !p->rg->franchie && !p->rg->r.flux && !p->rg->r.directe &&
             p->rg->r.nb_colonnes > 0 && p->profondeur > 0 && !(e->effets & F_CONTIENT) && !e->fond &&   /* RF76 : un
                                                              bloc à fond les contient (un clearfix, en pratique) */
             !(e->effets & (F_GRILLE | F_FLEX)) && !p->cache) {
        p->rg->niveau = p->profondeur - 1;
        p->rg->franchie = 1;
    } else
        fin_rangee(p);
}

static void depiler(struct Page *p)
{
    struct ElementOuvert *e = &p->pile[--p->profondeur];
    if (e->court) {                                      /* S200 : rien que ses styles à défaire */
        const unsigned long f = e->effets;
        if (e->trait_h && !p->cache && e->trait.m == mep_courante(p))   /* RF87 */
            mep_trait_sous(e->trait.m, &e->trait, e->trait_couleur, e->trait_x, e->trait_l, e->trait_h, e->trait_dy);
        if (p->rg->niveau == p->profondeur) rangee_du_parent(p, e);
        if (f) {
            if (f & F_LIEN) p->lien = e->lien_avant;
            if (f & F_COULEUR) p->couleur = e->couleur_avant;
            if (f & F_CSS) styles_rendre(p, e);
            else if (f & (F_GRAS | F_ITALIQUE | F_SOULIGNE)) {
                if (f & F_GRAS) p->gras--;
                if (f & F_ITALIQUE) p->italique--;
                if (f & F_SOULIGNE) p->souligne--;
            }
            if (f & F_CACHE) p->cache--;
        }
        if (e->voulue_dite) p->voulue = e->voulue_avant;
        if (e->court == 2) {
            IL_CHANGE(p);
            p->taille = e->taille_avant;
            p->police = e->police_avant;
            p->famille = e->famille_avant;
            p->espacement = e->espacement_avant;
            p->interligne = e->interligne_avant;
        }
        return;
    }
    if (p->coupe == p->profondeur) p->coupe = e->coupe_avant;   /* S200 */
    if ((e->effets & F_BOUTON_MENU) && p->produits == e->produits_avant && !p->cache && !p->bouton) {   /* RF83 */
        static const char menu[2] = {(char)SYMBOLE_MENU, (char)(SYMBOLE_MENU + 1)};
        unsigned numero = lien_nouveau(p, PAGE_MENU), lien = p->lien;
        if (numero) {
            p->lien = numero;
            texte_tel(p, menu, 2);
            p->lien = lien;
            p->boutons_menu++;
        }
    }
    if (e->trait_h && !p->cache && e->trait.m == mep_courante(p))   /* RF87 */
        mep_trait_sous(e->trait.m, &e->trait, e->trait_couleur, e->trait_x, e->trait_l, e->trait_h, e->trait_dy);
    if (p->bouton == p->profondeur + 1) {              /* RF73 */
        if (!p->bouton_n && p->bouton_nom[0]) {        /* RF84 */
            int n = 0, taille = p->taille;
            while (p->bouton_nom[n]) n++;
            p->taille = 3;                             /* en petit : il tient la place d'une icône */
            IL_CHANGE(p);
            texte_tel(p, p->bouton_nom, n);
            p->taille = taille;
            IL_CHANGE(p);
        }
        if (AU_PIXEL(p)) {
            if (p->bouton_n >= 0 && p->bouton_marque.m == mep_courante(p))
                mep_bouton(p->bouton_marque.m, &p->bouton_marque, e->fond, p->bouton_marge, p->bouton_droite, p->bouton_haut, p->bouton_rayon,
                           p->bouton_coins);
        }
        else if (p->bouton_n > 0) mep_bande_derriere(mep_courante(p), e->fond, p->bouton_marge);
        e->fond = 0;                                   /* elle ne vaut que pour lui */
        p->bouton = 0;
    }
    if (e->insecable) tableau_insecable(&p->tab, 0);
    if (p->rg->niveau == p->profondeur) rangee_du_parent(p, e);
    if (p->case_flottante == p->profondeur) {          /* RF13 : la rangée de tableau finit, ses colonnes aussi */
        mep_degager(&p->mep, p->marge, p->droite);
        p->case_flottante = -1;
    }
    if (e->balise == B_TR && en_grille(p)) {
        if (!dans_transparent(p, p->profondeur)) tableau_fin_rangee(&p->tab);   /* RF23 */
    } else if (e->balise == B_TR && e->contenu_vu && e->nb_droites && e->numero) retenir_rangee(p, e);   /* RF16 */
    if (e->balise == B_LI && p->puce_li == p->profondeur) puce_ecrire(p);   /* <li> vide : sa puce seule */
    if (!AU_PIXEL(p) && e->fond >= PAGE_COULEURS && p->fonds[e->fond - PAGE_COULEURS].haut_css && !p->cache && !en_grille(p) &&
        mep_courante(p) == &p->mep) {                    /* RF81 : une bannière garde sa hauteur, même sans texte */
        const struct FondImage *f = &p->fonds[e->fond - PAGE_COULEURS];
        const struct Ligne *l;
        long reste;
        mep_bloc(&p->mep, 0, p->marge);
        l = p->mep.nb_lignes > f->ligne ? page_ligne(p, f->ligne) : 0;
        reste = f->haut_css / (p->g->hauteur_pixel == 2 ? 2 : 1) - (l ? p->mep.y - l->y : 0);
        for (; reste > 0 && !p->mep.pleine; reste -= 255) mep_ligne_cale(&p->mep, reste > 255 ? 255 : (int)reste);
    }
    if (e->balise == B_TABLE && p->grille == p->profondeur) {
        tableau_fin(&p->tab);
        p->grille = -1;
        p->tab.page = &p->mep;                         /* RF4 : il a pu être mis en page dans une colonne */
    }
    if (e->balise == B_TABLE && !p->cache) {           /* RF23 : ses rangées comptent pour le tableau qui l'entoure */
        int t = tableau_de(p, p->profondeur);
        int r = e->rangs > (unsigned)e->droites[0] ? (int)e->rangs : e->droites[0];
        if (t >= 0 && r > p->pile[t].droites[0]) p->pile[t].droites[0] = (short)r;
        if (e->numero && ((e->contenu_vu && e->rangs >= 2 && e->droites[0] == 1) || grille_gardee(p, e->numero)))
            retenir_grille(p, e);
    }
    if (e->effets & F_GRAS) p->gras--;
    if (e->effets & F_ITALIQUE) p->italique--;
    if (e->effets & F_SOULIGNE) p->souligne--;
    if (e->effets & F_PRE) p->pre--;
    if (e->effets & F_CSS) styles_rendre(p, e);        /* après les effets de la balise elle-même (RC5) */
    if (e->effets & F_CACHE) p->cache--;
    if (e->balise == B_OPTION && p->choix.option) {      /* RF47 : la première option lue */
        p->choix.option = 0;
        p->choix.pris = 1;
    }
    if (e->balise == B_SELECT && p->choix.niveau == p->profondeur) {   /* RF47 : le menu, fermé */
        menu_deroulant(p);
        p->choix.niveau = -1;
    }
    if (e->effets & F_TITRE) p->entete--;
    if (e->effets & F_LIEN) p->lien = e->lien_avant;
    if (e->effets & F_MARGE) p->marge = e->marge_avant;
    if (e->effets & F_COULEUR) p->couleur = e->couleur_avant;
    if (e->voulue_dite) p->voulue = e->voulue_avant;
    if (e->effets & F_FORMULAIRE) p->formulaire = -1;
    if (e->effets & F_TAILLE) p->taille = e->taille_avant;
    IL_CHANGE(p);
    p->police = e->police_avant;
    p->famille = e->famille_avant;                       /* RF85 */
    p->espacement = e->espacement_avant;
    p->interligne = e->interligne_avant;               /* RF11 */
    p->ligne_bloc = e->ligne_bloc_avant;
    if ((e->effets & F_ALIGNE) && !(e->effets & F_BLOC) && !p->cache && !en_grille(p))
        bloc(p, 0, p->marge);                          /* la dernière ligne d'une case déroulée, alignée (S52) */
    if (e->balise == B_Q && !e->sans_guillemets) texte(p, "\"", 1);
    if (e->justifie && e->repere_mep && !(e->effets & F_EN_LIGNE) && !p->cache && e->repere_mep == mep_courante(p))
        mep_pousser(e->repere_mep, e->repere_ligne, e->repere_x, e->justifie == 3);   /* RF20 : son dernier enfant à
                                                          droite, s'il est encore sur sa ligne */
    if (e->justifie >= 4 && e->repere_mep && !p->cache && e->repere_mep == mep_courante(p)) {
        mep_pousser_plage(e->repere_mep, e->repere_ligne, e->repere_x);   /* RF30 : le flottant à droite, au bord */
        if (e->justifie == 4) mep_droite_au_bout(e->repere_mep);   /* RF58 */
        if (e->justifie == 5) mep_joindre_dessus(e->repere_mep);   /* RF48 : seul sur sa ligne, à celle du dessus */
    }
    if (e->remb_bas && !(e->effets & (F_BLOC | F_EN_LIGNE)) && !p->cache && !en_grille(p))
        mep_ecart(mep_courante(p), e->remb_bas);         /* RF57 : la marge droite d'un élément en ligne */
    if (e->cadre && !p->cache && !en_grille(p)) {       /* RF60 : son cadre, s'il tient sur sa ligne */
        struct MiseEnPage *mc = mep_courante(p);
        unsigned long l;
        mep_repere(mc, &l);
        if (l == e->cadre_ligne) mep_cadre(mc, e->cadre_l, (int)rangs(p, e->cadre & 7), e->cadre >> 3, e->cadre_h);
        bloc(p, 0, p->marge);
    }
    if (e->effets & F_EN_LIGNE) {                      /* RF4 : un blanc entre deux entrées */
        if (!e->ouvert) p->dans_ligne--;
        if (AU_PIXEL(p) && !p->cache && !en_grille(p)) {     /* RF90 */
            if (e->boite_large && e->trait.m == mep_courante(p)) mep_largeur_min(e->trait.m, &e->trait, e->largeur_css, e->texte_centre);
            if (e->cale && !e->trait_h) mep_haut_ligne(mep_courante(p), e->cale);
            if (e->droites[3] > 0) mep_ecart(mep_courante(p), e->droites[3]);
        } else if (!p->cache && !e->cadre) texte(p, "\xA0 ", 2);
        if (!AU_PIXEL(p) && e->droites[3] > chasse_espace(p) && !p->cache && !en_grille(p))   /* RF33 : sa marge droite */
            mep_blanc(mep_courante(p), e->droites[3] - chasse_espace(p));
        if (e->flotte_g && !p->cache && !en_grille(p)) mep_flottant_en_ligne(mep_courante(p), 0);   /* RF58 */
    }
    if (AU_PIXEL(p) && e->bord_bas && e->remb_bas && (e->effets & F_BLOC) && !p->cache && !en_grille(p)) {   /* RF90 : au-dessus du trait */
        mep_ligne_cale(mep_courante(p), e->remb_bas);
        e->remb_bas = 0;
    }
    /* RF15 : un trait sous un titre bordé en bas, ou sous l'élément bordé en bas qui commence par un titre
       (Wikipédia : div.mw-heading), comme Chrome ; plus de trait d'office sous h1 et h2 (S17). Pas dans une case de
       tableau. */
    /* RF44 : et sous tout bloc à bordure épaisse (3 pixels et plus : le menu de l'en-tête de hackaday.com) */
    if (e->bord_bas && ((e->balise >= B_H1 && e->balise <= B_H6) || e->titre_premier ||
                        ((e->bord_bas & 7) >= 3 && (e->effets & F_BLOC))) && !p->cache && !en_grille(p))
        trait_bordure(p, e->bord_bas);                   /* RF43 : à son épaisseur et dans sa couleur */
    else if (e->separe && (e->effets & F_BLOC) && !p->cache && !en_grille(p)) {   /* RF51 : un filet, sa ligne */
        sortir_de_rangee(p);
        mep_separateur(mep_courante(p), AU_PIXEL(p) ? (int)rangs(p, e->bord_bas & 7) : e->bord_bas & 7, e->bord_bas >> 3, AU_PIXEL(p) ? (int)rangs(p, e->separe) : e->separe);
    }
    if (AU_PIXEL(p) && (e->effets & F_CONTIENT) && e->mep_boite && !p->cache && !en_grille(p) &&
        mep_nb_flottants(mep_courante(p)) != (unsigned short)e->droites[2])
        mep_degager(mep_courante(p), p->marge, p->droite);   /* RF90 : son fond va jusqu'au bas des flottants qu'il contient */
    if ((e->effets & F_BLOC) && !p->cache && e->remb_bas && !en_grille(p) && (mep_courante(p) == &p->mep || AU_PIXEL(p)))
        mep_ligne_cale(mep_courante(p), e->remb_bas);    /* RF55 : son remplissage bas */
    if (e->effets & F_BOITE_CASE) {
        tableau_fin_boite(&p->tab, e->remb_bas);
        e->remb_bas = 0;
    }
    if ((e->effets & F_ENFERME) && !p->cache && !en_grille(p)) mep_ordonnee(mep_courante(p));
    if (e->mep_boite) boite_fermer(e);                   /* RF90 */
    if ((e->effets & F_BLOC) && !p->cache)
        bloc(p, e->espace_apres >= 0 ? e->espace_apres : espace_bloc(p, (enum Balise)e->balise, 0), p->marge);
    if (e->effets & F_GRILLE) p->nb_grilles--;
    if (e->effets & F_CENTRE_BLOCS) p->centre_blocs--;
    /* RF32 : les flottants nés en lui (pas ceux d'avant, qu'il contourne : le titre à côté de l'image de l'article à la
       une de hackaday.com) finissent avant sa fin */
    if ((e->effets & F_CONTIENT) && !p->cache && !en_grille(p) &&
        mep_nb_flottants(mep_courante(p)) != (unsigned short)e->droites[2])
        mep_degager(mep_courante(p), p->marge, p->droite);
    if (e->effets & F_COLONNE) {                       /* RF4 : après sa dernière ligne */
        struct Rangee *rc = &p->niv[e->niveau_col].r;
        while (p->rg > &p->niv[e->niveau_col] && p->rg->niveau >= 0)
            fin_rangee(p);                             /* RF17, RF19 : celles qu'il contenait finissent avec lui */
        if (e->droites[1] > 0 && !AU_PIXEL(p)) rangee_hauteur_min(rc, e->droites[1]);   /* RF25 : sa hauteur CSS, au moins */
        rangee_fin_colonne(rc);
        if (e->fixe) fixe_placer(p, e, rc);              /* RF92 */
    }
    if (e->effets & F_ZONE) {                          /* RF4 : après sa dernière ligne */
        p->droite = e->droite_avant;
        mep_largeur(mep_courante(p), p->droite);
    }
    if (e->effets & F_LARGE) mep_largeur(&p->mep, p->corps_droite);   /* après sa dernière ligne (S56) */
    if (e->effets & F_ALIGNE) {                        /* après sa dernière ligne (S52) */
        p->alignement = e->alignement_avant;
        p->alignement_html = e->alignement_html_avant;
        p->aligne_css = e->aligne_css_avant;
        mep_aligner(mep_courante(p), p->alignement);
        if (AU_PIXEL(p) && en_grille(p) && e->balise != B_TD && e->balise != B_TH && e->balise != B_TR)   /* S200 */
            tableau_aligner(&p->tab, p->alignement == ALIGNE_CENTRE ? MEP_CENTRE : p->alignement == ALIGNE_DROITE ? MEP_DROITE : 0);
    }
    if (e->fond) fond_actualiser(p);                   /* après la dernière ligne de l'élément (S26) */
    /* La colonne à gauche (S28). */
    if ((e->balise == B_TD || e->balise == B_TH) && p->profondeur == p->colonne_td) {
        if (p->colonne == COLONNE_DE_COTE) {
            p->colonne = mep_fin_de_cote(&p->mep) ? COLONNE_ATTENTE : COLONNE_RIEN;
        } else if (p->colonne == COLONNE_POSEE) {
            mep_fin_colonne(&p->mep);
            p->colonne = COLONNE_RIEN;
        }
    }
    if ((e->balise == B_TR || e->balise == B_TABLE) && p->colonne == COLONNE_ATTENTE) colonne_abandon(p);
    if (e->effets & F_MENU_MONTRE) p->cache = e->cache_avant;   /* RF83 */
    if (p->nav == p->profondeur) p->nav = -1;
}

static int trouver(const struct Page *p, enum Balise b, enum Balise arret1, enum Balise arret2)
{
    int i;
    for (i = p->profondeur - 1; i >= 0; i--) {
        if (p->pile[i].balise == b) return i;
        if (p->pile[i].balise == arret1 || p->pile[i].balise == arret2) return -1;
    }
    return -1;
}

static void fermer_jusqua(struct Page *p, int indice)
{
    while (p->profondeur > indice) depiler(p);
}

static void fermetures_implicites(struct Page *p, enum Balise b)
{
    int i;
    if (categorie(b) == C_BLOC && p->profondeur && p->pile[p->profondeur - 1].balise == B_P) depiler(p);
    switch (b) {
    case B_LI:
        if ((i = trouver(p, B_LI, B_UL, B_OL)) >= 0) fermer_jusqua(p, i);
        break;
    case B_DT: case B_DD:
        if ((i = trouver(p, B_DT, B_DL, B_DL)) >= 0) fermer_jusqua(p, i);
        if ((i = trouver(p, B_DD, B_DL, B_DL)) >= 0) fermer_jusqua(p, i);
        break;
    case B_TD: case B_TH:
        if ((i = trouver(p, B_TD, B_TR, B_TABLE)) >= 0) fermer_jusqua(p, i);
        if ((i = trouver(p, B_TH, B_TR, B_TABLE)) >= 0) fermer_jusqua(p, i);
        break;
    case B_TR:
        if ((i = trouver(p, B_TR, B_TABLE, B_TABLE)) >= 0) fermer_jusqua(p, i);
        break;
    case B_OPTION:
        if ((i = trouver(p, B_OPTION, B_SELECT, B_SELECT)) >= 0) fermer_jusqua(p, i);
        break;
    default:
        break;
    }
}

/* RF4 : la zone d'un bloc dans celle de son parent, de p->marge à p->droite : ses marges et ses retraits gauche et
   droit, sa largeur (ou celle d'un <table width>), sa largeur maximale ; centré par deux marges auto, ou par <center>
   (et align=center) s'il a une largeur ; à droite par une marge gauche auto. Pose p->marge et p->droite et rend 1
   si elle change. La largeur est celle du contenu (box-sizing: content-box). */
static int zone(struct Page *p, const struct Jeton *j, enum Balise b, int base)
{
    int W = p->droite - p->marge, pose = j->css_boite_pose, auto_g = 0, auto_d = 0, centre, bord;
    /* RF14 : les pour-cent se rapportent au conteneur (base), pas à la place qui reste à côté des colonnes */
    int Wp = base > 0 ? base : W;
    long pf = p->profondeur >= 2 ? (long)p->pile[p->profondeur - 2].effets : 0;
    long mg = 0, md = 0, rg = 0, rd = 0, w = CSS_AUTO, wmax = CSS_AUTO, L, R, bw;
#define DONNEE(k) ((pose >> (k)) & 1)
    p->boite_voulue = 0;                             /* RF18 : sans largeur voulue, neutre */
    p->bord_d = p->droite;                           /* RF57 */
    if (W <= 0) return 0;
    if (DONNEE(JB_MARGE_G)) {
        if (j->css_boite[JB_MARGE_G] == CSS_AUTO) auto_g = 1;
        else mg = css_px(j->css_boite[JB_MARGE_G], Wp);
    }
    if (DONNEE(JB_MARGE_D)) {
        if (j->css_boite[JB_MARGE_D] == CSS_AUTO) auto_d = 1;
        else md = css_px(j->css_boite[JB_MARGE_D], Wp);
    }
    if (DONNEE(JB_REMB_G) && j->css_boite[JB_REMB_G] != CSS_AUTO) rg = css_px(j->css_boite[JB_REMB_G], Wp);
    if (DONNEE(JB_REMB_D) && j->css_boite[JB_REMB_D] != CSS_AUTO) rd = css_px(j->css_boite[JB_REMB_D], Wp);
    if (rg < 0) rg = 0;
    if (rd < 0) rd = 0;
    if (b != B_TABLE && (pose >> JB_CADRE & 1)) rg += cadre_px(p, j), rd += cadre_px(p, j);   /* S200 : sa bordure */
    if (DONNEE(JB_LARGEUR)) w = css_px(j->css_boite[JB_LARGEUR], Wp);
    else if (b == B_TABLE && j->largeur > 0) w = j->largeur;
    else if (b == B_TABLE && j->largeur_pc > 0) w = (long)W * j->largeur_pc / 100;
    if (DONNEE(JB_LARGEUR_MAX)) wmax = css_px(j->css_boite[JB_LARGEUR_MAX], Wp);
    if (w == CSS_AUTO && wmax == CSS_AUTO && !mg && !md && !rg && !rd) return 0;
    if (w != CSS_AUTO && w < 0) w = 0;
    if (j->css_flotte) auto_g = auto_d = 0;          /* RF32 : les marges auto d'un flottant valent zéro (CSS 2.1,
                                                        10.3.5 ; le logo du pied de page de hackaday.com : margin:
                                                        0 auto, puis float: left) */
    bord = DONNEE(JB_BORD_COMPRIS) && BOITE_COMPRIS(j->css_boite[JB_BORD_COMPRIS]);   /* border-box : retraits compris */
    bw = w != CSS_AUTO ? (bord ? w : w + rg + rd) : W - mg - md;   /* la largeur de la boîte, retraits compris */
    if (wmax != CSS_AUTO && bw > (bord ? wmax : wmax + rg + rd)) bw = bord ? wmax : wmax + rg + rd;
    if (DONNEE(JB_LARGEUR_MIN) && j->css_boite[JB_LARGEUR_MIN] != CSS_AUTO) {   /* RF77 : elle l'emporte */
        long wmin = css_px(j->css_boite[JB_LARGEUR_MIN], Wp);
        if (!bord) wmin += rg + rd;
        if (wmin > 0 && bw < wmin && (w != CSS_AUTO || wmax != CSS_AUTO)) bw = wmin < W - mg - md ? wmin : W - mg - md;
    }
    {                                                /* RF18 : la largeur voulue, dans le conteneur (base) */
        long bv = w != CSS_AUTO ? bw : Wp - mg - md;
        if (wmax != CSS_AUTO && bv > (bord ? wmax : wmax + rg + rd)) bv = bord ? wmax : wmax + rg + rd;
        p->boite_voulue = (int)(bv + mg + md);
    }
    if (bw > W) bw = W;
    /* S200 : des retraits faits pour une page plus large (les places de deux colonnes latérales, sur un écran de 640 pixels) : s'ils prennent plus de la moitié d'une grande boîte
       et laissent moins de 300 pixels au texte, il la prend toute. */
    if (AU_PIXEL(p) && bw * 2 > p->g->largeur && (rg + rd) * 2 > bw && bw - rg - rd < 300) rg = rd = 0;
    centre = (auto_g && auto_d) ||
             ((w != CSS_AUTO || b == B_TABLE) && p->centre_blocs > 0 && !(b == B_TABLE &&
                                                                         j->alignement != ALIGNE_ABSENT)) ||
             (b == B_TABLE && j->alignement == ALIGNE_CENTRE) ||
             ((pf & F_FLEX) && (pf & F_FLEX_CENTRE)) ||   /* RF14 : l'enfant d'une rangée flex centrée */
             (pf & F_CENTRE_ENFANTS);                     /* RF78 */
    if (w == CSS_AUTO && wmax == CSS_AUTO) {             /* sans largeur : les marges (auto vaut 0) */
        L = p->marge + mg;
        R = p->droite - md;
    } else {
        if (centre) L = p->marge + (W - bw) / 2;
        else if (auto_g || (b == B_TABLE && j->alignement == ALIGNE_DROITE) || j->css_flotte == CSS_F_DROITE)
            L = p->droite - md - bw;
        else L = p->marge + mg;
        R = L + bw;
    }
    if (AU_PIXEL(p) && j->css_flotte && L < 0) {         /* S200 : une colonne que sa marge négative mettait dans les retraits du parent : à sa largeur, au bord */
        R -= L;
        L = mg = 0;
    }
    if (AU_PIXEL(p) && j->css_flotte && md < 0) md = 0;
    p->boite_g = (int)(L - mg);
    p->boite_d = (int)(R + md);
    p->bord_g = (int)(L < 0 ? 0 : L);
    p->bord_d = (int)(R > p->g->largeur && R > p->droite ? p->droite > p->g->largeur ? p->droite : p->g->largeur : R);
    L += rg;
    R -= rd;
    if (L < 0) L = 0;
    if (R > p->g->largeur && R > p->droite) R = p->droite > p->g->largeur ? p->droite : p->g->largeur;
    if (R - L < 8 * chasse_espace(p) || (L == p->marge && R == p->droite)) return 0;
    p->marge = (int)L;
    p->droite = (int)R;
    return 1;
#undef DONNEE
}

/* RF4 : une grille CSS s'ouvre (display: grid, des pistes données) : retenue avec sa zone, pour ses enfants. */
static int grille_ouvrir(struct Page *p, const struct Jeton *j)
{
    struct GrilleCss *g;
    int k;
    if (p->nb_grilles == PAGE_GRILLES || !((j->css_boite_pose >> JB_PISTES1) & 1)) return 0;
    g = &p->grilles[p->nb_grilles];
    g->pistes[0] = (unsigned short)(j->css_boite[JB_PISTES1] >> 16);
    g->pistes[1] = (unsigned short)j->css_boite[JB_PISTES1];
    g->pistes[2] = (j->css_boite_pose >> JB_PISTES2) & 1 ? (unsigned short)(j->css_boite[JB_PISTES2] >> 16) : 0;
    g->pistes[3] = (j->css_boite_pose >> JB_PISTES2) & 1 ? (unsigned short)j->css_boite[JB_PISTES2] : 0;
    for (g->nb = 0; g->nb < 4 && g->pistes[g->nb]; g->nb++) {}
    if (!g->nb) return 0;
    g->egales = 0;
    g->niveau = (short)(p->profondeur - 1);
    g->marge = (short)p->marge;
    g->largeur = (short)(p->droite - p->marge);
    g->ecart = 0;
    if ((j->css_boite_pose >> JB_ECART) & 1) {
        long e = css_px(j->css_boite[JB_ECART], g->largeur);
        if (e > 0 && e != CSS_AUTO && e < g->largeur) g->ecart = (short)e;
    }
    if ((g->pistes[0] & CSS_PISTE_EGALES) == CSS_PISTE_EGALES) {   /* S200 */
        long n = g->pistes[0] & 63;
        if (g->pistes[0] & CSS_PISTE_REMPLIR) n = (g->largeur + g->ecart) / ((g->pistes[0] & (CSS_PISTE_REMPLIR - 1)) + g->ecart);
        g->egales = g->nb = (short)(n < 1 ? 1 : n > 24 ? 24 : n);
        for (k = 0; k < 4; k++) g->zones[k] = 0;
        g->suivante = 1;
        g->contenu = g->milieu = 0;
        p->nb_grilles++;
        return 1;
    }
    for (k = 0; k < 4; k++)
        g->zones[k] = (j->css_boite_pose >> (JB_ZONES1 + k)) & 1 ? (unsigned long)j->css_boite[JB_ZONES1 + k] : 0;
    g->suivante = 1;
    {                                                    /* RF80 */
        int fr = 0, contenu = 0;
        for (k = 0; k < g->nb; k++) {
            fr |= g->pistes[k] & CSS_PISTE_FR;
            contenu |= !(g->pistes[k] & CSS_PISTE_FR) && (g->pistes[k] & CSS_PISTE_CONTENU);
            g->col[k] = 0;
        }
        g->contenu = (unsigned char)(!contenu || g->nb < 2 ? 0 : fr ? 1 : ((j->css_boite_pose >> JB_JUSTIFIE) & 1) &&
                                     j->css_boite[JB_JUSTIFIE] == 1 ? 2 : 0);
        g->milieu = (unsigned char)CSS_T_MILIEU(j->css_texte);
    }
    p->nb_grilles++;
    return 1;
}

/* RF4 : un enfant d'une grille prend la zone de ses colonnes : par le nom de sa zone (grid-area), par des numéros
   (grid-column), sinon la suivante. Les pistes en fr se partagent la place que laissent les pistes en pixels et les
   écarts ; celles de contenu (auto, min-content) n'ont que ce qui reste sans piste en fr. */
static int place_grille(struct Page *p, const struct Jeton *j, int *colonne, int *toutes, int *derniere)
{
    struct GrilleCss *g = p->nb_grilles ? &p->grilles[p->nb_grilles - 1] : 0;
    long w[4], fixe = 0, fr = 0, contenu = 0, libre, pl, x = 0, l = 0;
    int k, debut = 0, fin = 0, n;
    if (!g || g->niveau != p->profondeur - 2) return 0;
    n = g->nb;
    for (k = 0; k < n && !g->egales; k++) {
        unsigned v = g->pistes[k];
        w[k] = 0;
        if (v & CSS_PISTE_FR) fr += v & 0x3FFF;
        else if (v & CSS_PISTE_CONTENU) contenu++;
        else fixe += w[k] = (long)v - 1;
    }
    libre = g->largeur - fixe - (long)g->ecart * (n - 1);
    if (libre < 0) libre = 0;
    for (k = 0; k < n && !g->egales; k++) {
        unsigned v = g->pistes[k];
        if (v & CSS_PISTE_FR) w[k] = libre * (long)(v & 0x3FFF) / fr;
        else if ((v & CSS_PISTE_CONTENU) && !fr) w[k] = libre / contenu;
    }
    pl = (j->css_boite_pose >> JB_PLACE) & 1 ? j->css_boite[JB_PLACE] : 0;
    if (g->egales && !pl && (g->largeur + g->ecart) / n - g->ecart < 64) {   /* une douzaine de pistes qui ne servent qu'à placer : sa place n'a pas été lue ; toute la rangée */
        g->suivante = 1;
        return 0;
    }
    if (g->contenu && !pl) {                             /* RF80 : avec la place que laissent les pistes d'avant */
        int de[4], d = g->suivante - 1;
        long total;
        if (!d) for (k = 0; k < n; k++) g->col[k] = 0;
        pistes_largeurs(&p->rg->r, g, w, de);
        for (k = 0; k < d; k++) {
            if ((g->pistes[d] & CSS_PISTE_CONTENU) && (g->pistes[k] & CSS_PISTE_FR)) w[k] = piste_contenu(&p->rg->r, g, k, &de[k]);
            x += w[k] + g->ecart;
        }
        total = g->largeur - x;
        l = g->pistes[d] & CSS_PISTE_CONTENU ? total : w[d] < total ? w[d] : total;
        if (d && (g->pistes[d] & CSS_PISTE_FR) && (g->contenu == 1)) {
            for (k = d + 1; k < n && (g->pistes[k] & CSS_PISTE_CONTENU); k++) {}
            if (k == n && d == n - 1) l = total;         /* la dernière va jusqu'au bord */
        }
        g->suivante = (short)(d + 2 > n ? 1 : d + 2);
        if (l < 8 * chasse_espace(p)) return 0;
        *colonne = d + 1;
        *toutes = *derniere = 0;
        p->marge = (int)(g->marge + x);
        p->droite = (int)(g->marge + x + l);
        g->zone_g[d] = (short)p->marge;
        g->zone_d[d] = (short)p->droite;
        return 1;
    }
    g->contenu = 0;
    if (pl && !(pl & CSS_PLACE_NUMEROS)) {
        for (k = 0; k < 4; k++)
            if (g->zones[k] && (long)(g->zones[k] >> 16) == (pl & 0xFFFF)) {
                debut = (int)((g->zones[k] >> 8) & 255);
                fin = (int)(g->zones[k] & 255);
            }
    } else if (pl) {
        int d = (int)(pl & 255), f = (int)((pl >> 8) & 255), e = (int)((pl >> 16) & 255);
        debut = d;
        fin = f == 255 ? n : f ? f - 1 : 0;
        if (e) {
            if (!debut) debut = g->suivante;
            fin = debut + e - 1;
        }
        if (debut && !fin) fin = debut;
        if (!debut && fin) debut = fin;
    }
    if (!debut) debut = fin = g->suivante;
    if (g->egales && fin > n && fin - debut < n && !(pl & 255)) fin -= debut - 1, debut = 1;   /* elle ne tient plus sur la ligne : la suivante */
    if (debut > n) debut = n;
    if (fin > n) fin = n;
    if (fin < debut) fin = debut;
    g->suivante = (short)(fin + 1 > n ? 1 : fin + 1);
    if (g->egales) {
        const long tout = g->largeur + g->ecart;
        x = tout * (debut - 1) / n;
        l = tout * fin / n - x - g->ecart;
    } else {
        for (k = 0; k < debut - 1; k++) x += w[k] + g->ecart;
        for (k = debut - 1; k < fin; k++) l += w[k] + (k > debut - 1 ? g->ecart : 0);
    }
    if (l < 8 * chasse_espace(p)) return 0;
    *colonne = debut;
    *toutes = debut == 1 && fin == n;
    *derniere = 1;                                       /* ne la suivent que des pistes de contenu (ou aucune) */
    if (g->egales) *derniere = fin == n;
    else
        for (k = fin; k < n; k++)
            if (!(g->pistes[k] & CSS_PISTE_CONTENU)) *derniere = 0;
    p->marge = (int)(g->marge + x);
    p->droite = (int)(g->marge + x + l);
    return 1;
}

/* RF82 : la marge haute d'un bloc avant toute ligne de la page : posée au pixel, sur le fond de la page ; 0 si ce n'est pas
   le cas (sauter_vides ignore les lignes vides en haut de la page). Moins de MARGE_TETE pixels : rien. */
#define MARGE_TETE 12
static int marge_de_tete(struct Page *p, const struct Jeton *j)
{
    const struct MiseEnPage *m = &p->mep;
    int hp = p->g->hauteur_pixel == 2 ? 2 : 1;
    long px = css_px(j->css_boite[JB_MARGE_H], p->g->largeur), reste;
    if (AU_PIXEL(p)) return 0;                           /* RF90 : une marge comme les autres */
    if (px == CSS_AUTO || px < MARGE_TETE || px > 600 || p->cache || en_grille(p) || mep_courante(p) != m || j->css_flotte ||
        CSS_T_ABSOLU(j->css_texte) || CSS_T_ABS_DROITE(j->css_texte) || m->nb_lignes != p->tete_lignes || m->nb_morceaux ||
        m->n_mot || m->nb_bande || m->nb_droite || m->nb_colonne || m->fond)
        return 0;
    px /= hp;
    for (reste = px - p->tete_px; reste > 0 && !m->pleine; reste -= 255) mep_ligne_cale(&p->mep, reste > 255 ? 255 : (int)reste);
    if (px > p->tete_px) p->tete_px = (int)px;
    p->tete_lignes = m->nb_lignes;
    return 1;
}

/* S200 : le contenu d'un bloc à hauteur maximale (max-height, ou height qui cache ce qui dépasse) s'arrête là où Chrome le coupe : le sommaire de Wikipédia sans scripts,
   200 pixels au lieu de cinq écrans. Celui d'une boîte qui défile, Caravelle le montre en entier, sauf une navigation ; et tout, une fois les menus ouverts (☰). */
static void coupe_ouvrir(struct Page *p, struct ElementOuvert *e, const struct Jeton *j, int bloc_vrai)
{
    long h = j->css_boite[JB_HAUTEUR_MAX];
    struct MiseEnPage *m;
    if (h < 0 && (p->nav >= 0 || CSS_T_NAVIGATION(j->css_texte))) h = -h;
    if (!bloc_vrai || h <= 0 || p->menus || p->cache || en_grille(p) || e->balise == B_BODY || e->balise == B_HTML) return;
    m = mep_courante(p);
    e->coupe_mep = m;
    e->coupe_y = m->y + (m->posees ? (long)m->espace_avant * (AU_PIXEL(p) ? 1 : m->g->hauteur_ligne) : 0) + rangs(p, h);
    e->coupe_avant = (signed char)p->coupe;
    p->coupe = p->profondeur - 1;
}

/* S200 : un bloc dans une case d'un tableau en colonnes : son fond, ses remplissages et ses marges de côté. */
static void boite_de_case(struct Page *p, struct ElementOuvert *e, const struct Jeton *j)
{
    if (j->css_fond < 0 && !(j->css_boite_pose & (1 << JB_REMB_H | 1 << JB_REMB_B | 1 << JB_REMB_G | 1 << JB_REMB_D))) return;
    const int haut = remb_px(p, j, JB_REMB_H), bas = remb_px(p, j, JB_REMB_B), rg = remb_px(p, j, JB_REMB_G), rd = remb_px(p, j, JB_REMB_D);
    const int fond = j->css_fond >= 0 ? couleur_indice(p, j->css_fond) : 0;
    if (!fond && !haut && !bas && !rg && !rd) return;
    tableau_boite(&p->tab, fond, (j->css_boite_pose >> JB_BORD_COMPRIS) & 1 ? BOITE_RAYON(j->css_boite[JB_BORD_COMPRIS]) | BOITE_COINS(j->css_boite[JB_BORD_COMPRIS]) << 5 : 0,
                  haut, p->marge, rd);
    e->effets |= F_BOITE_CASE;
    e->remb_bas = (unsigned char)bas;
    if (fond) e->fond = (unsigned char)fond;             /* ce que ses couleurs de texte ont derrière elles */
    if (rg && !(j->balise == B_UL || j->balise == B_OL)) {
        p->marge += rg;
        e->effets |= F_MARGE;
        bloc(p, 0, p->marge);
    }
}

/* La ligne à venir est-elle sous le bas de l'un d'eux ? Le reste de son contenu ne se voit pas. */
static void couper(struct Page *p)
{
    const struct MiseEnPage *m = mep_courante(p);
    int i;
    for (i = p->coupe; i >= 0; i = p->pile[i].coupe_avant)
        if (p->pile[i].coupe_mep == m && m->y >= p->pile[i].coupe_y && !m->nb_morceaux) {
            p->pile[i].effets |= F_CACHE;
            p->cache++;
            return;
        }
}

/* Les tailles (S44) : h1 et h2 très grand, h3 grand, h4 à h6 normal ; <font size> 1 à 3 normal, 4 et 5 grand,
   6 et 7 très grand ; <big> une taille de plus, <small> normal. */
#define BOITE_LETTRES (1 << JB_TAILLE_POLICE | 1 << JB_INTERLIGNE | 1 << JB_BORD_COMPRIS)
#define LETTRES(j, b) (((j)->css_boite_pose & BOITE_LETTRES) || CSS_T_FAMILLE((j)->css_texte) || (sortes[b] & S_LETTRES))
static void lettres(struct Page *p, struct ElementOuvert *e, const struct Jeton *j, enum Balise b)
{
    int t = -1;
    IL_CHANGE(p);
    if (b == B_H1 || b == B_H2) t = 2;
    else if (b == B_H3) t = 1;
    else if (b == B_H4 || b == B_H5 || b == B_H6 || b == B_SMALL) t = 0;
    else if (b == B_BIG) t = p->taille == 3 ? 0 : p->taille < 2 ? p->taille + 1 : 2;   /* 3 : la petite (RF7) */
    else if (b == B_FONT && j->taille_police) t = j->taille_police >= 6 ? 2 : j->taille_police >= 4 ? 1 : 0;
    if (t >= 0) {
        p->taille = t;
        e->effets |= F_TAILLE;
    }
    /* RF5 : la taille de police en pixels, comme Chrome : celle des balises, puis celle du CSS (em et % du
       parent) ; une taille du CSS choisit la taille de Caravelle (moins de 18 pixels : normal ; moins de 23 :
       grand ; sinon très grand). */
    {
        static const short font_px[8] = {0, 100, 130, 160, 180, 240, 320, 480};
        long f = p->police, parent = p->police;
        if (b == B_H1) f = f * 2;
        else if (b == B_H2) f = f * 3 / 2;
        else if (b == B_H3) f = f * 117 / 100;
        else if (b == B_H5 || b == B_SMALL) f = f * 83 / 100;
        else if (b == B_H6) f = f * 67 / 100;
        else if (b == B_BIG) f = f * 6 / 5;
        else if (b == B_FONT && j->taille_police >= 1 && j->taille_police <= 7) f = font_px[j->taille_police];
        if ((j->css_boite_pose >> JB_TAILLE_POLICE) & 1) {
            long v = j->css_boite[JB_TAILLE_POLICE];
            f = CSS_EST_PC(v) ? parent * (v - CSS_PC(0)) / 10000 : v;   /* em et % : du parent */
            if (f < 10) f = 10;
            p->taille = TAILLE_DE_PX(f);
            e->effets |= F_TAILLE;
        } else if (t >= 0) {
            p->taille = TAILLE_DE_PX(f);             /* RF7 : celle des balises aussi, de leurs pixels (h3 sous
                                                        une racine à 90 % : 16,8 pixels, normal) */
        }
        p->police = (int)(f > 30000 ? 30000 : f);
        if (b == B_CODE || b == B_KBD || b == B_SAMP || b == B_TT || b == B_PRE || b == B_TEXTAREA) p->famille = LISSE_MONO;
        if (CSS_T_FAMILLE(j->css_texte)) p->famille = (unsigned char)(CSS_T_FAMILLE(j->css_texte) - 1);   /* RF85 */
        if (((j->css_boite_pose >> JB_BORD_COMPRIS) & 1) && (j->css_boite[JB_BORD_COMPRIS] & BOITE_ESPACE)) {
            long v = BOITE_ESPACEMENT(j->css_boite[JB_BORD_COMPRIS]);
            if (v >= CSS_ESPACE_EM) v = ((v & ~CSS_ESPACE_EM) - 1000) * p->police * 64 / 10000;
            p->espacement = (int)(v < -512 ? -512 : v > 2048 ? 2048 : v);
        }
    }
    /* RF11 : line-height, après la taille de l'élément : un nombre reste un facteur (ses enfants le reprennent
       de leur taille) ; em et % deviennent des pixels de cette taille-ci, comme chez Chrome. */
    if ((j->css_boite_pose >> JB_INTERLIGNE) & 1) {
        long v = j->css_boite[JB_INTERLIGNE];
        p->interligne = CSS_EST_PC(v) ? p->police * (v - CSS_PC(0)) / 10000 : v;
    }
}

/* S200 : l'alignement d'une case : le sien (CSS, puis align), sinon celui dont elle hérite de sa rangée, de son tableau et d'autour ; un <th> qui n'hérite de rien est au milieu. */
static int alignement_case(const struct Page *p, const struct Jeton *j)
{
    if ((j->css_boite_pose >> JB_ALIGNE) & 1) return (int)j->css_boite[JB_ALIGNE];
    if (j->alignement != ALIGNE_ABSENT) return j->alignement;
    return p->alignement != ALIGNE_ABSENT ? p->alignement : j->balise == B_TH ? ALIGNE_CENTRE : ALIGNE_GAUCHE;
}

/* Les styles de texte d'avant e, que sa fermeture remettra (F_CSS). */
static void styles_garder(const struct Page *p, struct ElementOuvert *e)
{
    e->gras_avant = (signed char)p->gras;
    e->italique_avant = (signed char)p->italique;
    e->souligne_avant = (signed char)p->souligne;
    e->pre_avant = (signed char)p->pre;
    e->sans_marque_avant = (signed char)p->sans_marque;
    e->casse_avant = (unsigned char)p->casse;            /* RF29 */
}

/* css_texte d'un élément simple : graisse, italique, souligné, blancs, marque, casse, famille, et ce qui ne regarde que les boîtes (overflow, clear, flex-grow…). */
#define TEXTE_SIMPLE (0xFFF | 1 << 12 | 1 << 14 | 1 << 15 | 1 << 21 | 3 << 22 | 1 << 26 | 1 << 28)

static void ouvrir(struct Page *p, const struct Jeton *j)
{
    enum Balise b = j->balise;
    enum Categorie cat = categorie(b);
    struct Jeton voile, nav;
    int cache_avant = -1, est_nav = CSS_T_NAVIGATION(j->css_texte) && cat == C_BLOC;
    fermetures_implicites(p, b);
    if (p->cache && !p->menus && (sortes[b] & S_MUETTE)) {   /* S200 : caché : il n'est là que pour sa fermante */
        struct ElementOuvert *e;
        if (cat == C_VIDE || j->auto_fermante) return;
        if (p->profondeur >= PAGE_PROFONDEUR) {
            p->trop_profond++;
            return;
        }
        e = &p->pile[p->profondeur++];
        e->balise = (unsigned char)b;
        e->court = 1;
        e->effets = 0;
        e->zeros = (struct ElementZeros){0};
        if (b == B_TABLE) p->nb_tableaux++;              /* leurs numéros ne dépendent pas de ce qui se voit */
        if (j->masque || cache(b)) {
            p->cache++;
            e->effets = F_CACHE;
        }
        return;
    }
    if (est_nav && p->menus && (p->cache || j->masque) && p->profondeur < PAGE_PROFONDEUR) {   /* RF83 : un menu caché, montré */
        nav = *j;
        nav.masque = 0;
        nav.css_flotte = 0;                              /* là où il est écrit, sur toute la largeur */
        nav.css_boite_pose = 0;
        j = &nav;
        cache_avant = p->cache;
        p->cache = 0;
    }
    if (b == B_A && p->nav >= 0 && j->href && j->href[0] && !p->cache) {   /* le premier lien d'un menu : déjà montré ailleurs ? */
        unsigned long e = page_empreinte(j->href);
        int k;
        for (k = 0; k < p->nb_navs && p->navs[k] != e; k++) {}
        if (k < p->nb_navs && (p->pile[p->nav].effets & F_MENU_MONTRE)) p->cache = 1;   /* rendu à sa fermeture */
        else if (k == p->nb_navs && k < PAGE_NAVS) p->navs[p->nb_navs++] = e;
        p->nav = -1;
    }
    if (j->css_fond > 0xFFFFFFL || j->css_couleur > 0xFFFFFFL) {   /* RF79 */
        voile = *j;
        voile.css_fond = mele(j->css_fond, fond_courant(p));
        voile.css_couleur = mele(j->css_couleur, voile.css_fond >= 0 ? voile.css_fond : fond_courant(p));
        j = &voile;
    }
    /* Une première case en attente : seule une case de la même rangée peut en faire une colonne (S28). */
    if (p->colonne == COLONNE_ATTENTE &&
        !((b == B_TD || b == B_TH) && trouver(p, B_TR, B_TABLE, B_TABLE) == p->colonne_tr))
        colonne_abandon(p);
    if (p->puce_li >= 0 && !p->cache) {
        if (b == B_A && autre_langue(p, j->hreflang)) {
            /* le <li> commence par un lien vers une autre langue : il est sauté en entier (S18) */
            p->pile[p->puce_li].effets |= F_CACHE;
            p->cache++;
            p->puce_li = -1;
        } else if (b == B_UL || b == B_OL || b == B_DL || b == B_BLOCKQUOTE || b == B_DD || b == B_TABLE ||
                   b == B_HR || b == B_BR || b == B_LI) {
            puce_ecrire(p);                           /* la puce avant ce qui change la marge ou la ligne */
        }
    }
    if (b == B_HTML && j->langue) {
        int i;
        for (i = 0; j->langue[i] && i < (int)sizeof(p->langue) - 1; i++) p->langue[i] = j->langue[i];
        p->langue[i] = 0;
    }
    int transparent = 0;
    if (b == B_TABLE && !p->cache && en_grille(p)) {   /* un tableau dans une case : l'englobant est déroulé */
        if (grille_gardee(p, p->pile[p->grille].numero)) {
            transparent = 1;                           /* RF23 : sauf s'il garde ses colonnes */
        } else {
            p->pile[p->grille].contenu_vu = 1;         /* RF23 : déroulé par un tableau intérieur */
            derouler(p);
            p->grille = -1;
        }
    }

    /* RF32 : une image qui flotte avec une largeur CSS est un bloc flottant qui la contient (le logo du pied de page
       de hackaday.com : float: left, width et margin-right) : empilée comme un bloc, l'image posée dans sa colonne,
       puis refermée aussitôt. */
    /* RF41 : de même une image en position absolue à largeur CSS (le logo de l'en-tête de hackaday.com), un flottant à
       gauche qui ne repousse pas le texte */
    int image_absolue = b == B_IMG && !j->css_flotte && CSS_T_ABSOLU(j->css_texte);
    int image_flottante = b == B_IMG && (j->css_flotte || image_absolue) && ((j->css_boite_pose >> JB_LARGEUR) & 1) &&
                          j->css_boite[JB_LARGEUR] != CSS_AUTO && !p->dans_ligne && !p->cache && !j->masque &&
                          !en_grille(p);
    if (image_flottante) cat = C_BLOC;
    /* RF69 : un bloc en ligne à largeur (<li> d'une rangée de vignettes) va à côté des autres comme un flottant à gauche ;
       dans une bande qui défile (nowrap et overflow), ceux qui n'y tiennent plus ne sont pas montrés, au lieu de passer à
       la ligne. */
    struct Jeton tuile;
    if (cat == C_BLOC && j->css_display == CSS_D_BLOC_EN_LIGNE && !j->css_flotte && p->profondeur > 0 &&
        ((j->css_boite_pose >> JB_LARGEUR) & 1) && j->css_boite[JB_LARGEUR] != CSS_AUTO && !p->dans_ligne && !p->cache &&
        !j->masque && !en_grille(p) && !(p->pile[p->profondeur - 1].effets & F_FLEX) && p->alignement != ALIGNE_CENTRE) {
        long W = p->droite - p->marge, w = css_px(j->css_boite[JB_LARGEUR], (int)W), reste = W;
        int k;
        for (k = 0; k < PAGE_NIVEAUX; k++)
            if (p->niv[k].niveau == p->profondeur - 1) reste = p->niv[k].droite - p->niv[k].gauche;
        if (w >= 40 && w < W) {
            tuile = *j;
            tuile.css_flotte = CSS_F_GAUCHE;
            if (p->pile[p->profondeur - 1].effets & F_BANDE) {
                long mg = ((j->css_boite_pose >> JB_MARGE_G) & 1) ? css_px(j->css_boite[JB_MARGE_G], (int)W) : 0;
                long md = ((j->css_boite_pose >> JB_MARGE_D) & 1) ? css_px(j->css_boite[JB_MARGE_D], (int)W) : 0;
                if (mg == CSS_AUTO || mg < 0) mg = 0;
                if (w + mg > reste) tuile.masque = 1;
                else if (md != CSS_AUTO && w + mg + md > reste) tuile.css_boite[JB_MARGE_D] = reste - w - mg;   /* la dernière */
            }
            j = &tuile;
        }
    }
    /* RF72 : dans une rangée flex, le premier enfant à order positif et à largeur se range à droite : ceux qui le suivent
       dans la page, d'ordre moindre, prennent la gauche (la colonne des rayons de micromiga.com). */
    if (cat == C_BLOC && j != &tuile && ((j->css_boite_pose >> JB_ORDRE) & 1) && j->css_boite[JB_ORDRE] > 0 &&
        !j->css_flotte && p->profondeur > 0 && (p->pile[p->profondeur - 1].effets & F_FLEX) &&
        !p->pile[p->profondeur - 1].enfants && !p->cache && !j->masque && !p->dans_ligne && !en_grille(p)) {
        int large = ((j->css_boite_pose >> JB_LARGEUR) & 1) && j->css_boite[JB_LARGEUR] != CSS_AUTO, W = p->droite - p->marge;
        long w = CSS_AUTO;
        if (large) w = css_px(j->css_boite[JB_LARGEUR], W);
        if (((j->css_boite_pose >> JB_LARGEUR_MAX) & 1) && j->css_boite[JB_LARGEUR_MAX] != CSS_AUTO &&
            css_px(j->css_boite[JB_LARGEUR_MAX], W) < w)
            w = css_px(j->css_boite[JB_LARGEUR_MAX], W);
        if (w > 0 && w < W) {
            tuile = *j;
            tuile.css_flotte = CSS_F_DROITE;
            tuile.css_boite[JB_LARGEUR] = w;
            tuile.css_boite_pose |= 1 << JB_LARGEUR;
            j = &tuile;
        }
    }
    /* Éléments vides : un effet immédiat, rien à empiler. */
    if ((cat == C_VIDE || j->auto_fermante) && !image_flottante) {
        if (p->cache || j->masque) return;           /* <img hidden>, <div hidden/> : rien */
        switch (b) {
        case B_BR: saut(p); break;
        case B_HR: regle(p); break;
        case B_INPUT: champ(p, j); break;
        case B_ICONE: icone(p, j); break;                /* RF87 */
        case B_IMG:
            image_ou_alt(p, j);
            if (p->profondeur && p->pile[p->profondeur - 1].images < 255) p->pile[p->profondeur - 1].images++;
            break;
        default: break;
        }
        if (cat == C_VIDE) return;
        /* <div/> et autres fausses auto-fermantes : traitées comme ouvertes puis fermées aussitôt */
    }
    if (b == B_TITLE) {
        p->dans_titre = 1;
        return;
    }
    if (p->profondeur >= PAGE_PROFONDEUR) {
        p->trop_profond++;
        return;
    }
    int saute = j->masque;                           /* hidden, display:none… ; la navigation n'est plus sautée (RC5) */
    struct ElementOuvert *e = &p->pile[p->profondeur++];
    int css_d = j->css_display, en_ligne = 0, en_bloc = 0;
    e->balise = (unsigned char)b;
    /* S200 : un élément en ligne qui n'a que des styles de texte (un lien, du gras) : quatre sur dix. Rien de ce qui suit, jusqu'à ses effets, n'est pour lui. */
    if ((sortes[b] & S_SIMPLE) && !saute && !p->cache && !css_d && !j->css_flotte && j->css_fond < 0 && !(j->css_boite_pose & ~BOITE_LETTRES) &&
        !(j->css_texte & ~TEXTE_SIMPLE) && !j->auto_fermante && !(p->profondeur >= 2 && (p->pile[p->profondeur - 2].effets & F_FLEX))) {
        struct ElementOuvert *par = p->profondeur >= 2 ? &p->pile[p->profondeur - 2] : 0;
        e->court = 1;
        e->effets = 0;
        e->zeros = (struct ElementZeros){0};
        if (par) {
            par->texte_apres = 0;
            if (par->enfants < 255) par->enfants++;
        }
        e->couleur_avant = (unsigned char)p->couleur;
        if (LETTRES(j, b)) {
            e->court = 2;
            e->police_avant = (short)p->police;
            e->famille_avant = p->famille;
            e->espacement_avant = (short)p->espacement;
            e->interligne_avant = p->interligne;
            e->taille_avant = (unsigned char)p->taille;
            if (b == B_FONT && j->couleur >= 0) {
                p->couleur = couleur_indice(p, j->couleur);
                e->effets |= F_COULEUR;
            }
            lettres(p, e, j, b);
        }
        if (j->css_texte) styles_garder(p, e);
        e->lien_avant = (unsigned short)p->lien;
        goto effets;
    }
    e->court = 0;
    e->effets = transparent ? F_TRANSPARENT : 0;
    if (cache_avant >= 0) {                          /* RF83 */
        e->effets |= F_MENU_MONTRE;
        e->cache_avant = cache_avant;
    }
    if (est_nav && !p->cache) p->nav = p->profondeur - 1;
    e->produits_avant = p->produits;
    if (CSS_T_BOUTON_MENU(j->css_texte) && !p->cache && !j->masque && !en_grille(p)) e->effets |= F_BOUTON_MENU;
    e->marge_avant = (short)p->marge;
    e->droite_avant = (short)p->droite;
    e->fond_x = (short)p->marge;
    e->fond_d = (short)p->droite;
    e->police_avant = (short)p->police;
    e->famille_avant = p->famille;                       /* RF85 */
    e->espacement_avant = (short)p->espacement;
    e->interligne_avant = p->interligne;
    e->ligne_bloc_avant = (short)p->ligne_bloc;
    e->espace_apres = -1;
    e->zeros = (struct ElementZeros){0};                 /* S200 */
    e->posees = ~0UL;                                    /* RF90 */
    if (p->profondeur >= 2) p->pile[p->profondeur - 2].texte_apres = 0;
    e->texte_centre = ((j->css_boite_pose >> JB_ALIGNE) & 1) && j->css_boite[JB_ALIGNE] == ALIGNE_CENTRE;
    if (AU_PIXEL(p) && ((j->css_boite_pose >> JB_LARGEUR) & 1) && j->css_boite[JB_LARGEUR] > 0 && j->css_boite[JB_LARGEUR] < 400)
        e->largeur_css = (short)j->css_boite[JB_LARGEUR];
    if (CSS_T_HORS_FLUX(j->css_texte)) e->effets |= F_HORS_FLUX;
    e->lien_avant = (unsigned short)p->lien;
    e->compteur = b == B_OL ? 1 : 0;
    e->couleur_avant = (unsigned char)p->couleur;
    e->taille_avant = (unsigned char)p->taille;
    e->alignement_avant = (unsigned char)p->alignement;
    e->alignement_html_avant = (unsigned char)p->alignement_html;
    e->aligne_css_avant = (unsigned char)p->aligne_css;
    if (j->css_texte) styles_garder(p, e);
    /* RF15 : sa bordure du bas, et s'il est le premier enfant de son parent et un titre */
    if (((j->css_boite_pose >> JB_BORD_BAS) & 1) && (j->css_boite[JB_BORD_BAS] & 1)) {   /* RF43 : épaisseur, couleur */
        long v = j->css_boite[JB_BORD_BAS];
        int ep = (int)((v >> 1) & 31), ci = 0;
        if (ep < 1) ep = 1;
        if (ep > 7) ep = 7;
        if ((ep > 1 || AU_PIXEL(p)) && ((v >> 30) & 1) && !p->cache && !j->masque) ci = couleur_indice(p, (v >> 6) & 0xFFFFFFL);   /* S200 : au pixel, un trait fin aussi */
        e->bord_bas = (unsigned char)(ep | ci << 3);
        if (ep <= 2 && ((v >> 30) & 1) && !(b >= B_H1 && b <= B_H6) && !p->cache && !j->masque) {   /* RF51 */
            long h = ep, r;
            int k;
            for (k = JB_REMB_H; k <= JB_REMB_B; k++)
                if (((j->css_boite_pose >> k) & 1) && (r = j->css_boite[k]) != CSS_AUTO && !CSS_EST_PC(r) && r > 0 &&
                    r < 60)
                    h += r;
            if (ep == 1) e->bord_bas = (unsigned char)(1 | couleur_indice(p, (v >> 6) & 0xFFFFFFL) << 3);
            e->separe = (unsigned char)(h > 60 ? 60 : h);
        }
    }
    /* RF60 : un bloc en ligne à bordure complète et à largeur CSS : un cadre autour de sa ligne */
    if (((j->css_boite_pose >> JB_CADRE) & 1) && (j->css_boite[JB_CADRE] & 1) && j->css_display == CSS_D_BLOC_EN_LIGNE &&
        ((j->css_boite_pose >> JB_LARGEUR) & 1) && j->css_boite[JB_LARGEUR] != CSS_AUTO && !p->cache && !j->masque &&
        !en_grille(p) && p->g->interligne_css) {
        long v = j->css_boite[JB_CADRE], w = css_px(j->css_boite[JB_LARGEUR], p->droite - p->marge), r, h;
        int ep = (int)((v >> 1) & 31), ci = 0, k;
        struct MiseEnPage *mc;
        if (ep < 1) ep = 1;
        if (ep > 7) ep = 7;
        if (w >= 40 && w <= p->droite - p->marge) {
            if ((v >> 30) & 1) ci = couleur_indice(p, (v >> 6) & 0xFFFFFFL);
            bloc(p, 0, p->marge);
            mc = mep_courante(p);
            for (h = 2 * ep, k = JB_REMB_H; k <= JB_REMB_B; k++)
                if (((j->css_boite_pose >> k) & 1) && (r = j->css_boite[k]) != CSS_AUTO && !CSS_EST_PC(r) && r > 0 &&
                    r < 60)
                    h += r;
            h = mc->g->hauteur_ligne + rangs(p, h);
            e->cadre = (unsigned char)(ep | ci << 3);
            e->cadre_h = (unsigned char)(h > 120 ? 120 : h);
            e->cadre_l = (short)w;
            mep_repere(mc, &e->cadre_ligne);
        }
    }
    if (p->profondeur >= 2) {
        struct ElementOuvert *par = &p->pile[p->profondeur - 2];
        if (!par->enfants && b >= B_H1 && b <= B_H6) par->titre_premier = 1;
        if (par->enfants < 255) par->enfants++;
    }
    if (saute) {                                     /* sans autre effet : ni bloc, ni marque, ni lien */
        if (!p->cache) boite(p, j);                  /* RF50 : sauf une boîte de couleur */
        p->cache++;
        e->effets = F_CACHE;
        e->bord_bas = e->separe = e->cadre = 0;      /* S200 : à sa fin, rien de lui ne se voit non plus */
        return;
    }

    if (b == B_SELECT && !p->cache && !en_grille(p) && p->choix.niveau < 0) {   /* RF47 : un menu déroulant */
        p->choix.niveau = p->profondeur - 1;
        p->choix.option = p->choix.pris = p->choix.n = 0;
        p->choix.fond = j->css_fond;
        p->choix.encre = j->css_couleur;
        p->choix.boite_pose = 0;
        {
            int k;
            for (k = 0; k < 7; k++)
                if ((j->css_boite_pose >> boites_choix[k]) & 1) {
                    p->choix.boite[k] = j->css_boite[boites_choix[k]];
                    p->choix.boite_pose |= (unsigned char)(1 << k);
                }
        }
        copier_en(p->choix.nom, sizeof(p->choix.nom), j->nom);
        p->choix.valeur[0] = p->choix.texte[0] = 0;
    } else if (b == B_OPTION && p->choix.niveau >= 0 && !p->choix.pris) {   /* sa première option */
        p->choix.option = 1;
        if (j->valeur) copier_en(p->choix.valeur, sizeof(p->choix.valeur), j->valeur);
    }
    if (cache(b)) { p->cache++; e->effets |= F_CACHE; }
    /* Les couleurs (S26). */
    if (b == B_BODY || b == B_HTML) {
        long f = j->fond >= 0 && b == B_BODY ? j->fond : j->css_fond;   /* bgcolor, ou le fond du CSS (RC5) */
        if (f >= 0) p->mep.fond_page = p->fond_page = couleur_indice(p, f);
        p->fond_page = fond_image(p, j, p->fond_page, 1);   /* RF81 : sur elle, tout fond se voit, même de sa couleur */
        if (p->fond_page >= PAGE_COULEURS) p->mep.fond_page = -1;
    }
    if (b == B_BODY) {
        p->bord_a_bord = ((j->css_boite_pose >> JB_MARGE_G) & 1) && ((j->css_boite_pose >> JB_MARGE_D) & 1) &&
                         !j->css_boite[JB_MARGE_G] && !j->css_boite[JB_MARGE_D];   /* RF57 : <body> sans marge */
        if (j->couleur_lien >= 0) p->couleur_lien = couleur_indice(p, j->couleur_lien);
    }
    if ((b == B_BODY || b == B_FONT) && j->couleur >= 0) {
        p->couleur = couleur_indice(p, j->couleur);
        e->effets |= F_COULEUR;
    }
    if (LETTRES(j, b)) lettres(p, e, j, b);
    if (b == B_TABLE || b == B_TR || b == B_TD || b == B_TH)
        e->fond = (unsigned char)couleur_indice(p, j->fond >= 0 ? j->fond : j->css_fond);   /* ou du CSS (RC5) */
    if (b == B_TABLE && !p->cache && !en_grille(p)) e->fond = (unsigned char)fond_image(p, j, e->fond, 0);   /* RF81 */

    /* RF25 : un élément en ligne (<a>, <span>) qui flotte avec une largeur est un bloc (CSS 2.1, 9.7 ; la vignette
       des articles de la colonne de droite de hackaday.com, un lien) */
    if (cat == C_EN_LIGNE && j->css_flotte && ((j->css_boite_pose >> JB_LARGEUR) & 1) &&
        j->css_boite[JB_LARGEUR] != CSS_AUTO && !p->dans_ligne && !p->cache)
        cat = C_BLOC;
    /* RF4 : display. Un bloc en ligne (inline, inline-block, enfant d'une boîte flex en rangée, flottant sans
       largeur) va bout à bout avec ses voisins, comme les entrées d'un menu ; un élément en ligne en display: block
       passe à la ligne. Pas pour les éléments des tableaux, ni html et body. */
    {
        int parent_flex = p->profondeur >= 2 && (p->pile[p->profondeur - 2].effets & F_FLEX);
        int tableau_ou_corps = b == B_TABLE || b == B_TR || b == B_TD || b == B_TH || b == B_CAPTION ||
                               b == B_THEAD || b == B_TBODY || b == B_TFOOT || b == B_HTML || b == B_BODY;
        int large = ((j->css_boite_pose >> JB_LARGEUR) & 1) && j->css_boite[JB_LARGEUR] != CSS_AUTO;
        if (AU_PIXEL(p) && parent_flex && e->largeur_css && e->largeur_css <= 8) large = 0;   /* RF90 : un filet entre deux enfants */
        /* un enfant de boîte flex à largeur (ou largeur maximale) reste un bloc, avec sa zone */
        int boite = large || ((j->css_boite_pose >> JB_LARGEUR_MAX) & 1);
        /* RF49 : un flottant à gauche sans largeur après une rangée franchie reste un bloc (une colonne sous elle) */
        int sous_rangee = j->css_flotte == CSS_F_GAUCHE && !large && p->rg->niveau == p->profondeur - 2 &&
                          p->rg->franchie && !p->rg->r.en_colonne && !p->rg->r.flux && !p->rg->r.directe &&
                          p->rg->r.nb_colonnes >= 2 && p->rg->r.nb_colonnes < RANGEE_COLONNES;
        if (AU_PIXEL(p) && parent_flex && large && (cat == C_EN_LIGNE || cat == C_BLOC) && b != B_IMG && !p->dans_ligne && !p->cache && !en_grille(p)) {   /* S200 : un enfant de boîte flex est un bloc */
            cat = C_BLOC;
            css_d = css_d == CSS_D_FLEX_EN_LIGNE ? CSS_D_FLEX : css_d == CSS_D_GRILLE_EN_LIGNE ? CSS_D_GRILLE : css_d == CSS_D_EN_LIGNE || css_d == CSS_D_BLOC_EN_LIGNE ? CSS_D_BLOC : css_d;
        }
        if (!p->cache && !tableau_ou_corps && cat != C_VIDE) {
            /* RF24 : un flottant à largeur est un bloc, même déclaré inline (CSS 2.1, 9.7 ; le contenu de hackaday.com) */
            en_ligne = (!(j->css_flotte && large) &&
                        (css_d == CSS_D_EN_LIGNE || css_d == CSS_D_BLOC_EN_LIGNE || css_d == CSS_D_FLEX_EN_LIGNE ||
                         css_d == CSS_D_GRILLE_EN_LIGNE)) || (parent_flex && !boite) ||
                       (j->css_flotte && !large && !sous_rangee) ||
                       (p->dans_ligne && cat == C_BLOC);   /* dans un bloc en ligne, tout reste en ligne */
            if (cat == C_EN_LIGNE && !en_ligne && !p->dans_ligne)
                en_bloc = css_d == CSS_D_BLOC || css_d == CSS_D_FLEX || css_d == CSS_D_GRILLE ||
                          css_d == CSS_D_TABLEAU || css_d == CSS_D_ELEMENT_LISTE;
            if (cat == C_EN_LIGNE && en_ligne && css_d != CSS_D_BLOC_EN_LIGNE && !parent_flex &&
                !(AU_PIXEL(p) && (css_d == CSS_D_FLEX_EN_LIGNE || css_d == CSS_D_GRILLE_EN_LIGNE)))   /* RF90 : une boîte aussi */
                en_ligne = 0;
            if (AU_PIXEL(p) && en_bloc && !CSS_T_ABS_DROITE(j->css_texte)) cat = C_BLOC, en_bloc = 0;   /* RF90 : une boîte comme les autres */
            if (AU_PIXEL(p) && en_ligne && css_d == CSS_D_BLOC_EN_LIGNE && large && !parent_flex && !p->dans_ligne && !j->css_flotte &&
                CSS_EST_PC(j->css_boite[JB_LARGEUR]) && j->css_boite[JB_LARGEUR] >= CSS_PC(9500))
                cat = C_BLOC, en_ligne = 0;              /* large comme sa place : seul sur sa ligne */
        }
        if (CSS_T_CENTRE_ENFANTS(j->css_texte)) e->effets |= F_CENTRE_ENFANTS;   /* RF78 */
        if ((css_d == CSS_D_FLEX || css_d == CSS_D_FLEX_EN_LIGNE) &&
            !(((j->css_boite_pose >> JB_SENS) & 1) && j->css_boite[JB_SENS])) {
            e->effets |= F_FLEX;
            if ((j->css_boite_pose >> JB_ECART) & 1) {       /* RF90 : gap */
                long v = css_px(j->css_boite[JB_ECART], p->droite - p->marge);
                e->ecart_flex = (short)(v > 0 && v < 256 ? v : 0);
            }
            if (((j->css_boite_pose >> JB_JUSTIFIE) & 1) && j->css_boite[JB_JUSTIFIE] == 1)
                e->effets |= F_FLEX_CENTRE;                /* RF14 */
            else if (((j->css_boite_pose >> JB_JUSTIFIE) & 1) && j->css_boite[JB_JUSTIFIE] >= 2)
                e->justifie = (unsigned char)j->css_boite[JB_JUSTIFIE];   /* RF20 */
        } else if (css_d == CSS_D_FLEX) e->effets |= F_FLEX_COLONNE;
    }
    if (cat == C_BLOC && !en_ligne && b != B_BODY && b != B_HTML && b != B_TABLE && b != B_TR && b != B_TD &&
        b != B_TH && !p->cache && !en_grille(p)) {
        if (j->css_fond >= 0) e->fond = (unsigned char)couleur_indice(p, j->css_fond);   /* RF5 : le fond d'un bloc */
        if (!j->css_flotte || !(((j->css_boite_pose >> JB_FOND_TAILLE) & 1) && (j->css_boite[JB_FOND_TAILLE] & FOND_DE_STYLE)))
            e->fond = (unsigned char)fond_image(p, j, e->fond, 0);   /* RF81 ; la vignette d'un flottant : RF35 */
    }
    /* RF57 : les marges gauche et droite d'un élément en ligne ; celle de droite dans remb_bas (libre hors d'un bloc) */
    if (cat == C_EN_LIGNE && !en_ligne && !en_bloc && (!j->css_flotte || AU_PIXEL(p)) && !p->cache && !en_grille(p) && b != B_IMG) {   /* S200 : un lien flottant (un menu) aussi */
        int W = p->droite - p->marge, m[2], k;
        for (k = 0; k < 2; k++) {
            int q = k ? JB_MARGE_D : JB_MARGE_G;
            long v = ((j->css_boite_pose >> q) & 1) && j->css_boite[q] != CSS_AUTO ? css_px(j->css_boite[q], W) : 0;
            if (AU_PIXEL(p) && j->css_fond < 0) v += remb_px(p, j, k ? JB_REMB_D : JB_REMB_G);   /* RF90 ; un bouton : sa boîte */
            m[k] = v > 0 && v < 256 && v < W / 2 ? (int)v : 0;
        }
        if (m[0]) mep_ecart(mep_courante(p), m[0]);
        e->remb_bas = (unsigned char)m[1];
    }
    /* RF58 : un bloc va commencer : à côté d'un flottant à droite seul sur la ligne en cours (hackaday.com : « 3
       Comments », puis « By … » à sa hauteur) */
    if (cat == C_BLOC && !en_ligne && !j->css_flotte && !p->cache && !en_grille(p) && mep_detacher_droite(mep_courante(p)) && AU_PIXEL(p) &&
        p->profondeur >= 2 && p->pile[p->profondeur - 2].posees == mep_courante(p)->posees && (p->pile[p->profondeur - 2].effets & F_BLOC)) {
        /* RF90 : rien avant lui dans son parent : la marge haute de ce bloc est aussi celle du parent, et descend le flottant */
        int avant = (j->css_boite_pose >> JB_MARGE_H) & 1 ? lignes_de_marge(p, j->css_boite[JB_MARGE_H]) : espace_bloc(p, b, 1);
        mep_descendre_droite(mep_courante(p), avant - mep_courante(p)->espace_avant);
    }
    if (CSS_T_STANDARD(j->css_texte)) p->standard = 1;   /* RF90 */
    if (AU_PIXEL(p) && p->standard && (cat == C_BLOC || en_ligne || b == B_TD || b == B_TH)) {   /* RF90 : ses lignes, au moins */
        IL_CHANGE(p);
        p->ligne_bloc = 0;
        p->ligne_bloc = interligne_px(p);
    }
    if (en_ligne) {
        if (j->css_flotte == CSS_F_GAUCHE && !p->cache && !en_grille(p)) {   /* RF58 */
            e->flotte_g = 1;
            mep_flottant_en_ligne(mep_courante(p), 1);
        }
        e->effets |= F_EN_LIGNE;
        /* S200 : « display: inline » n'enferme rien (CSS 2.1, 9.2.1.1) : les blocs qu'il contient restent des blocs (la colonne principale de hackaday.com) ; un bloc en ligne,
           un flottant sans largeur ou l'enfant d'une rangée flex, eux, gardent tout sur leur ligne. */
        e->ouvert = cat == C_BLOC && css_d == CSS_D_EN_LIGNE && !j->css_flotte && !p->dans_ligne && !(p->profondeur >= 2 && (p->pile[p->profondeur - 2].effets & F_FLEX));
        if (!e->ouvert) p->dans_ligne++;
        if (AU_PIXEL(p) && !p->cache && !en_grille(p)) {     /* RF90 : pas de blanc entre deux enfants d'une rangée flex */
            struct ElementOuvert *f = p->profondeur >= 2 ? &p->pile[p->profondeur - 2] : 0;
            if (f && (f->effets & F_FLEX)) {
                mep_sans_blanc(mep_courante(p));
                if (f->ecart_flex && f->enfants + f->images > 1) mep_ecart(mep_courante(p), f->ecart_flex);
                else if (cat == C_BLOC && p->dans_ligne > 1 && f->enfants > 1) texte(p, " ", 1);   /* des blocs aplatis : pas collés */
            }
        } else if (!AU_PIXEL(p) || (css_d != CSS_D_BLOC_EN_LIGNE && css_d != CSS_D_FLEX_EN_LIGNE && css_d != CSS_D_GRILLE_EN_LIGNE))
            texte(p, " ", 1);                                /* RF87 : autour d'un inline-block, seul celui du source */
        /* RF33 : ses marges gauche et droite en pixels (pour-cent de la zone) : un blanc avant lui ; celle de droite,
           gardée dans droites[3] (libre pour un bloc en ligne), après lui (le menu de hackaday.com : margin-right:
           3.5%) */
        e->droites[3] = 0;
        if (!p->cache && !en_grille(p)) {
            long W = p->droite - p->marge, mg = 0, md = 0;
            if (((j->css_boite_pose >> JB_MARGE_G) & 1) && j->css_boite[JB_MARGE_G] != CSS_AUTO)
                mg = css_px(j->css_boite[JB_MARGE_G], (int)W);
            if (((j->css_boite_pose >> JB_MARGE_D) & 1) && j->css_boite[JB_MARGE_D] != CSS_AUTO)
                md = css_px(j->css_boite[JB_MARGE_D], (int)W);
            if (AU_PIXEL(p)) {                           /* RF90 : au pixel, remplissages compris (ceux d'un bouton : sa boîte) */
                int rv = remb_px(p, j, JB_REMB_H) + remb_px(p, j, JB_REMB_B);
                long hv = (j->css_boite_pose >> JB_HAUTEUR) & 1 && j->css_boite[JB_HAUTEUR] < 200 ? rangs(p, j->css_boite[JB_HAUTEUR]) : 0;
                if (rv || hv > 0) {                      /* RF92 : sa hauteur, sur la ligne */
                    int il = interligne_px(p);
                    if (!il || css_d == CSS_D_FLEX_EN_LIGNE || css_d == CSS_D_FLEX)   /* une boîte flex : celle de ses enfants */
                        il = ligne_normale(p);
                    if (hv > il + (BOITE_COMPRIS((j->css_boite_pose >> JB_BORD_COMPRIS) & 1 ? j->css_boite[JB_BORD_COMPRIS] : 0) ? rv : 0))
                        il = (int)hv - (BOITE_COMPRIS((j->css_boite_pose >> JB_BORD_COMPRIS) & 1 ? j->css_boite[JB_BORD_COMPRIS] : 0) ? rv : 0);
                    e->cale = (short)(il + rv);
                }
                if (j->css_fond < 0 || !(b == B_A || cat == C_EN_LIGNE) || p->bouton) {
                    mg += remb_px(p, j, JB_REMB_G);
                    md += remb_px(p, j, JB_REMB_D);
                }
                if (mg > 0 && mg < W / 2) mep_ecart(mep_courante(p), (int)mg);
                mg = 0;
            }
            if (mg > 0 && mg < W / 2) mep_blanc(mep_courante(p), (int)mg);
            if (AU_PIXEL(p) && e->largeur_css > 8 && e->largeur_css < W && css_d == CSS_D_BLOC_EN_LIGNE && !e->trait_h) {   /* RF90 */
                e->boite_large = 1;
                mep_marquer(mep_courante(p), &e->trait);
            }
            if (md > 0 && md < W / 2) e->droites[3] = (short)md;
        }
        if (AU_PIXEL(p) && !p->cache && !en_grille(p) && e->largeur_css && e->largeur_css <= 8 && j->css_fond >= 0 && cat == C_BLOC)
            mep_filet(mep_courante(p), couleur_indice(p, j->css_fond), e->largeur_css, e->cale ? e->cale : (int)rangs(p, p->police / 10));
        if (AU_PIXEL(p) && p->profondeur >= 2 && (p->pile[p->profondeur - 2].effets & F_FLEX) && !p->cache) {   /* S200 : l'enfant qui grandit repousse au bord droit ceux qui le suivent */
            struct ElementOuvert *f = &p->pile[p->profondeur - 2];
            if (CSS_T_CROIT(j->css_texte)) f->croit = 1, f->justifie = 3, f->repere_mep = 0;
            else if (f->croit == 1) f->croit = 2;
        }
        if (p->profondeur >= 2 && p->pile[p->profondeur - 2].justifie && p->pile[p->profondeur - 2].croit != 1 && !p->cache) {   /* RF20 : l'enfant d'une rangée
                                                          flex justifiée : où il commence sur la ligne */
            struct ElementOuvert *f = &p->pile[p->profondeur - 2];
            unsigned long ligne = f->repere_ligne;
            int x = mep_repere(mep_courante(p), &ligne);
            if (!AU_PIXEL(p) || f->justifie != 3 || f->repere_mep != mep_courante(p) || f->repere_ligne != ligne) {   /* RF90 : flex-end : du premier */
                f->repere_mep = mep_courante(p);
                f->repere_x = (short)x;
                f->repere_ligne = ligne;
            }
        }
    } else if (en_bloc) {
        e->effets |= F_BLOC;
        bloc(p, 0, p->marge);
    }
    /* RF30 : un flottant à droite sans largeur, en ligne (hackaday.com : « N Comments », la date de l'en-tête) : où il
       commence ; à sa fin, il va au bord droit de la ligne s'il y est encore (comme flex-end, RF20) */
    /* RF31 : de même un élément en ligne en position absolue accrochée à droite (hackaday.com : « See all blog
       entries », position: absolute; right: 0) ; un bloc ainsi placé reste un bloc */
    if (((j->css_flotte == CSS_F_DROITE && !(((j->css_boite_pose >> JB_LARGEUR) & 1) && j->css_boite[JB_LARGEUR] !=
          CSS_AUTO) && (cat == C_EN_LIGNE || en_ligne)) || (CSS_T_ABS_DROITE(j->css_texte) && cat == C_EN_LIGNE)) &&
        !p->cache && !en_grille(p) && !e->justifie) {
        e->justifie = CSS_T_ABS_DROITE(j->css_texte) && j->css_flotte != CSS_F_DROITE ? 5 : 4;   /* RF48 : 5, RF31 */
        e->repere_mep = mep_courante(p);
        e->repere_x = (short)mep_repere(e->repere_mep, &e->repere_ligne);
    }
    if (cat == C_BLOC && !en_ligne) {
        e->effets |= F_BLOC;
        int retrait = 0;
        if (b == B_UL || b == B_OL || b == B_BLOCKQUOTE || b == B_DD) retrait = AU_PIXEL(p) ? 40 : 2 * chasse_espace(p);
        /* RF26 : le CSS donne le retrait (padding-left d'une liste, margin-left de blockquote et dd, comme les
           valeurs par défaut de Chrome) : le sien seul (hackaday.com : ul { padding: 0 }) */
        if (retrait && (((b == B_UL || b == B_OL) && ((j->css_boite_pose >> JB_REMB_G) & 1)) ||
                        ((b == B_BLOCKQUOTE || b == B_DD) && ((j->css_boite_pose >> JB_MARGE_G) & 1))))
            retrait = 0;
        if (retrait) { p->marge += retrait; e->effets |= F_MARGE; }
        if (b == B_PRE) { p->pre++; e->effets |= F_PRE; IL_CHANGE(p); }
        int grille = !p->cache && en_grille(p);
        /* RF4 : sa zone, hors d'un tableau en colonnes et d'une colonne à gauche (S28). */
        if (!p->cache && !grille && p->colonne == COLONNE_RIEN) {
            if (b == B_BODY && AU_PIXEL(p)) {            /* RF91 */
                corps_ouvrir(p, j);
                e->effets |= F_MARGE | F_ZONE;
            }
            if (AU_PIXEL(p) && CSS_T_DEGAGE(j->css_texte) && !p->rg->r.en_colonne && p->profondeur >= 2 && !(p->rg->niveau >= 0 && p->rg->absolue) &&
                !(mep_courante(p)->flot_absolu && mep_courante(p)->cote == 1) &&
                !(p->pile[p->profondeur - 2].effets & (F_GRILLE | F_FLEX))) {   /* RF90 ; sans effet dans une grille ou une boîte flex */
                long y0;
                fin_rangee(p);
                y0 = mep_courante(p)->y;
                mep_degager(mep_courante(p), -30000, 30000);
                e->sous_flottant = mep_courante(p)->y > y0;   /* sa marge haute est absorbée */
            }
            /* RF92 : un bloc fixé au haut de la fenêtre, écrit après du contenu : mis en page à part ; à sa fin, il va au haut de
               la page s'il y a la place (fixe_placer), sinon il reste ici. */
            if (AU_PIXEL(p) && CSS_T_FIXE(j->css_texte) && b != B_BODY && b != B_HTML && b != B_TABLE && p->mep.posees && !p->dans_ligne &&
                mep_courante(p) == &p->mep) {
                fin_rangee(p);
                e->fixe = ((j->css_boite_pose >> JB_MARGE_G) & 1) && j->css_boite[JB_MARGE_G] == CSS_AUTO ? 2 : 1;
                e->fixe_haut = (short)rangs(p, j->css_boite[JB_MARGE_H]);
                p->marge = 0;
                p->droite = p->g->largeur;
            }
            descendre(p);                                /* RF17 : une rangée dans une colonne */
            int col = 0, toutes = 1, derniere = 0, parent = p->profondeur - 2, colonne;
            int en_grille_css = place_grille(p, j, &col, &toutes, &derniere);   /* enfant d'une grille */
            int z = en_grille_css, ecart = 0;
            const struct Jeton *jz = j;                  /* S200 : lui, ou sa copie élargie */
            static struct Jeton elargi;
            int flottant = (j->css_flotte || image_absolue) && ((j->css_boite_pose >> JB_LARGEUR) & 1) &&
                           j->css_boite[JB_LARGEUR] != CSS_AUTO;
            /* RF49 : un flottant à gauche sans largeur après une rangée franchie (RF45) : sous sa dernière colonne */
            int sous = !flottant && j->css_flotte == CSS_F_GAUCHE && !en_grille_css && p->rg->niveau == parent &&
                       p->rg->franchie && !p->rg->r.en_colonne && !p->rg->r.flux && !p->rg->r.directe &&
                       p->rg->r.nb_colonnes >= 2 && p->rg->r.nb_colonnes < RANGEE_COLONNES;
            /* RF14 : l'enfant d'une rangée flex qui n'est pas centrée, plus étroit qu'elle (width ou max-width) : une
               colonne, comme un flottant à gauche (la grille de Bootstrap : .col-lg-7 et .col-lg-5 côte à côte) */
            if (!flottant && parent >= 0 && (p->pile[parent].effets & F_FLEX) &&
                !(p->pile[parent].effets & F_FLEX_CENTRE)) {
                int W0 = p->droite - p->marge;
                long l = CSS_AUTO;                     /* la plus petite de width et max-width (Bootstrap : width
                                                          100 %, max-width 58,33 %) */
                if (((j->css_boite_pose >> JB_LARGEUR) & 1) && j->css_boite[JB_LARGEUR] != CSS_AUTO)
                    l = css_px(j->css_boite[JB_LARGEUR], W0);
                if (((j->css_boite_pose >> JB_LARGEUR_MAX) & 1) && j->css_boite[JB_LARGEUR_MAX] != CSS_AUTO) {
                    long m = css_px(j->css_boite[JB_LARGEUR_MAX], W0);
                    if (l == CSS_AUTO || m < l) l = m;
                }
                flottant = l != CSS_AUTO && l > 0 && l < W0;
                if (AU_PIXEL(p) && flottant) {           /* S200 : gap ; et ceux qui grandissent se partagent la rangée, autant qu'il en tient */
                    ecart = p->pile[parent].ecart_flex;
                    if (CSS_T_CROIT(j->css_texte) && ((j->css_boite_pose >> JB_LARGEUR) & 1) && !CSS_EST_PC(j->css_boite[JB_LARGEUR]) && l == j->css_boite[JB_LARGEUR]) {
                        const int n = (int)((W0 + ecart) / (l + ecart));
                        long m = (W0 + ecart) / (n < 1 ? 1 : n) - ecart;
                        if (((j->css_boite_pose >> JB_LARGEUR_MAX) & 1) && j->css_boite[JB_LARGEUR_MAX] != CSS_AUTO && css_px(j->css_boite[JB_LARGEUR_MAX], W0) < m)
                            m = css_px(j->css_boite[JB_LARGEUR_MAX], W0);
                        if (n >= 2 && m > l) {
                            elargi = *j;
                            elargi.css_boite[JB_LARGEUR] = m;
                            elargi.css_boite_pose |= 1 << JB_BORD_COMPRIS;
                            elargi.css_boite[JB_BORD_COMPRIS] = (((j->css_boite_pose >> JB_BORD_COMPRIS) & 1) ? j->css_boite[JB_BORD_COMPRIS] : 0) | 1;
                            jz = &elargi;
                        }
                    }
                }
            }
            /* Un flottant à largeur se range à côté des flottants d'avant de la rangée (à gauche ou à droite) ; s'il
               n'y tient pas, une autre rangée commence sous elle. */
            if (sous) {                                  /* RF49 : du bord gauche de la dernière colonne au bord */
                int g = p->rg->r.col_g[p->rg->r.nb_colonnes - 1];
                if (g < p->rg->droite) {
                    p->marge = g;
                    p->droite = p->rg->droite;
                }
                z = zone(p, j, b, 0) | 1;
            } else if (flottant && !en_grille_css && !p->rg->r.en_colonne) {
                int marge0 = p->marge, droite0 = p->droite, dans_rangee = p->rg->niveau == parent;
                if (dans_rangee) {
                    p->marge = p->rg->gauche + ecart;
                    p->droite = p->rg->droite;
                }
                int tient = zone(p, jz, b, droite0 - marge0);
                if (dans_rangee && ecart && (!tient || p->boite_voulue > p->rg->droite - p->rg->gauche - ecart)) {   /* S200 : Chrome la resserrerait de l'écart */
                    p->marge = p->rg->gauche;
                    p->droite = p->rg->droite;
                    tient = zone(p, jz, b, droite0 - marge0);
                }
                int pleine = dans_rangee && p->rg->r.nb_colonnes >= RANGEE_COLONNES;   /* RF18 : une autre rangée */
                /* RF14 : une boîte qui remplit juste la place qui reste ne change pas la zone, mais elle tient */
                if (!tient && dans_rangee && p->droite > p->marge && p->boite_g == p->marge && p->boite_d == p->droite &&
                    p->boite_voulue <= p->droite - p->marge + 1)   /* RF18 : pas une boîte trop large ramenée */
                    tient = 1;
                if (!tient || pleine || (dans_rangee && (p->boite_g < p->rg->gauche ||
                                               p->boite_d > p->rg->droite))) {
                    p->marge = marge0;
                    p->droite = droite0;
                    if (dans_rangee) {                    /* ne tient pas : sous la rangée */
                        fin_rangee(p);
                        descendre(p);                     /* RF18 : la suivante au même niveau */
                    }
                    z |= zone(p, jz, b, 0);
                } else {
                    z = 1;
                }
            } else {
                z |= zone(p, j, b, 0);                   /* puis sa boîte */
            }
            if (z) {
                e->effets |= F_MARGE | F_ZONE;
                e->fond_x = (short)(p->bord_g < p->marge ? p->bord_g : p->marge);   /* RF5 : sa boîte, retraits compris */
                e->fond_d = (short)(p->bord_d > p->droite ? p->bord_d : p->droite);
            }
            /* Une colonne : un enfant de grille qui n'en prend pas toutes les colonnes, ou un flottant à largeur
               donnée, hors d'une colonne d'une rangée (pas de rangée dans une colonne). */
            colonne = !p->rg->r.en_colonne && ((en_grille_css && !toutes) || (flottant && z) || sous) &&
                      parent >= 0;                       /* RF7 : à la racine (sans <body>), le niveau -1 de la
                                                            rangée voudrait dire « aucune » : ses lignes étaient
                                                            perdues ; le bloc s'empile */
            if (p->rg->niveau >= 0 && parent == p->rg->niveau && !p->rg->r.en_colonne) {
                if (!colonne) sortir_de_rangee(p);       /* un voisin qui n'est pas une colonne : il contourne */
                else if (en_grille_css && col <= p->rg->colonne) {   /* une autre ligne */
                    fin_rangee(p);
                    descendre(p);                         /* RF18 : au même niveau */
                }
            }
            if (colonne && en_grille_css && derniere && p->rg->niveau != parent) colonne = 0;   /* seule */
            if (e->fixe) colonne = parent >= 0;          /* RF92 */
            /* RF32 : un flottant à gauche se range à droite d'un flottant à gauche encore actif, s'il y tient (le menu
               du pied de page de hackaday.com, à côté du logo) : sa zone glisse jusqu'au bord de celui-ci */
            if (colonne && p->rg->niveau < 0 && flottant && !en_grille_css && j->css_flotte == CSS_F_GAUCHE) {
                int bord = mep_flottant_gauche(p->rg->r.page), dx = bord - p->boite_g;
                if (bord >= 0 && dx > 0 && p->boite_d + dx <= e->droite_avant) {
                    p->marge += dx;
                    p->droite += dx;
                    p->boite_g += dx;
                    p->boite_d += dx;
                    e->fond_x = (short)(e->fond_x + dx);
                    e->fond_d = (short)(e->fond_d + dx);
                }
            }
            if (colonne && p->rg->niveau < 0)          /* un flottant de la page (RF25 : de la colonne) dans sa place */
                mep_degager(p->rg->r.page, flottant && !en_grille_css ? p->boite_g : e->marge_avant,
                            flottant && !en_grille_css ? p->boite_d : e->droite_avant);
            if (colonne && p->rg->niveau < 0 && rangee_debut(&p->rg->r)) {
                p->rg->niveau = parent;
                p->rg->grille = 0;                     /* RF80 */
                p->rg->franchie = 0;                   /* RF45 */
                p->rg->colonne = 0;
                p->rg->cote = !flottant || en_grille_css ? 3 : j->css_flotte == CSS_F_DROITE ? 2 : 1;
                p->rg->gauche = e->marge_avant;        /* la zone du parent */
                p->rg->droite = e->droite_avant;
            }
            /* La dernière colonne d'une ligne de grille, après d'autres : celles-ci deviennent un flottant de la page
               et elle va à la page, où ses propres flottants et rangées restent possibles. */
            if (colonne && en_grille_css && derniere && p->rg->niveau == parent &&
                rangee_en_cote(&p->rg->r, p->marge, p->droite)) {
                if (AU_PIXEL(p)) mep_ordonnee(p->rg->r.page);   /* RF90 : la marge de son premier enfant reste dans la colonne */
                p->rg->niveau = -1;
                remonter(p);                           /* RF17 */
            }
            else if (colonne && en_grille_css && derniere && p->rg->niveau == parent && !p->rg->r.nb_colonnes)
                ;                                        /* seule : sa zone suffit */
            else if (colonne && p->rg->niveau == parent) {
                rangee_colonne(&p->rg->r, p->marge, p->droite);
                if (en_grille_css && p->nb_grilles) {    /* RF80 */
                    struct GrilleCss *g = &p->grilles[p->nb_grilles - 1];
                    if (g->contenu) g->col[col - 1] = (short)p->rg->r.nb_colonnes;
                    if (g->contenu || g->milieu) p->rg->grille = g;
                }
                mep_aligner(&p->rg->r.colonne, p->alignement == ALIGNE_CENTRE ? MEP_CENTRE
                                               : p->alignement == ALIGNE_DROITE ? MEP_DROITE : 0);   /* RF74 */
                p->rg->absolue = image_absolue;          /* RF90 : clear ne la voit pas */
                if (sous)                                /* RF49 : après les rangs de la colonne d'avant */
                    rangee_sauter(&p->rg->r, rangee_rangs(&p->rg->r, p->rg->r.nb_colonnes - 2));
                p->rg->colonne = col;
                if (flottant && j->css_flotte == CSS_F_DROITE) p->rg->droite = p->boite_g;
                else if (flottant && !image_absolue) p->rg->gauche = p->boite_d;   /* RF41 : l'absolue laisse la place */
                if (!flottant || en_grille_css || (j->css_flotte == CSS_F_DROITE ? 2 : 1) != p->rg->cote)
                    p->rg->cote = 3;
                e->effets |= F_COLONNE;
                e->niveau_col = (unsigned char)(p->rg - p->niv);   /* RF17, RF19 */
                /* RF25 : un flottant à hauteur (en pixels) la garde, même vide (les vignettes de hackaday.com, des
                   <div> sans contenu, l'image en fond) : ses lignes, gardées dans droites[1] (libre hors des
                   rangées de tableau) et complétées à sa fermeture. */
                e->droites[1] = 0;
                if (flottant && ((j->css_boite_pose >> JB_HAUTEUR) & 1) && j->css_boite[JB_HAUTEUR] != CSS_AUTO &&
                    j->css_boite[JB_HAUTEUR] > 0 && j->css_boite[JB_HAUTEUR] < 4000) {
                    long h = p->g->hauteur_ligne > 0 ? p->g->hauteur_ligne : 1;
                    e->droites[1] = (short)((j->css_boite[JB_HAUTEUR] + h - 1) / h);
                    if (b != B_IMG && j->src && !p->cache && (!((j->css_boite_pose >> JB_FOND_TAILLE) & 1) ||
                                                              (j->css_boite[JB_FOND_TAILLE] & FOND_DE_STYLE)))   /* RF35 : son image de fond, à la taille de sa boîte */
                    {
                        image_fond(p, j, p->droite - p->marge, j->css_boite[JB_HAUTEUR]);
                        e->image_posee = 1;              /* RF90 : elle a déjà la hauteur de la boîte */
                    }
                    p->rg->r.marge_bas = 0;              /* RF38 : sa marge basse, si elle finit en vignette */
                    if ((j->css_boite_pose >> JB_MARGE_B) & 1) {
                        long mb = css_px(j->css_boite[JB_MARGE_B], p->droite - p->marge);
                        if (mb != CSS_AUTO && mb > 0 && mb < 4000) p->rg->r.marge_bas = (int)rangs(p, mb);
                    }
                }
                /* RF27 : un flottant descend d'une grande marge haute (en pixels, trois lignes au moins ; hackaday.com :
                   la colonne de droite, 650 pixels) : des rangs vides en haut de sa colonne, à la ligne la plus
                   proche. Une petite reste sans effet en haut de la colonne, comme celle d'un bloc en haut d'une
                   zone. */
                if (flottant && !AU_PIXEL(p) && ((j->css_boite_pose >> JB_MARGE_H) & 1) && j->css_boite[JB_MARGE_H] > 0 &&
                    j->css_boite[JB_MARGE_H] < 4000) {
                    long h = p->g->hauteur_ligne > 0 ? p->g->hauteur_ligne : 1;
                    if (j->css_boite[JB_MARGE_H] >= 3 * h)
                        rangee_sauter_px(&p->rg->r, j->css_boite[JB_MARGE_H]);   /* RF37 : en pixels */
                }
            }
            if ((j->css_display == CSS_D_GRILLE || j->css_display == CSS_D_GRILLE_EN_LIGNE) && grille_ouvrir(p, j))
                e->effets |= F_GRILLE;
            remonter(p);                                 /* RF17 */
        }
        {                                                /* RF5 : margin-top et margin-bottom en lignes */
            int avant = espace_bloc(p, b, 1);
            if ((j->css_boite_pose >> JB_MARGE_H) & 1) avant = lignes_de_marge(p, j->css_boite[JB_MARGE_H]);
            if (e->fixe || e->sous_flottant) avant = 0;  /* RF92, RF90 */
            if (AU_PIXEL(p)) e->espace_apres = (short)espace_bloc(p, b, 0);   /* RF90 : à la taille de ses lettres */
            if ((j->css_boite_pose >> JB_MARGE_B) & 1)
                e->espace_apres = (short)lignes_de_marge(p, j->css_boite[JB_MARGE_B]);
            if (((j->css_boite_pose >> JB_MARGE_H) & 1) && marge_de_tete(p, j)) avant = 0;
            if (AU_PIXEL(p) && b == B_BODY) {            /* RF91 */
                avant += (int)rangs(p, marge_corps(j, JB_MARGE_H));
                e->espace_apres = (short)(e->espace_apres + rangs(p, marge_corps(j, JB_MARGE_B)));
            }
            if (!p->cache && !(grille && (b == B_TR || b == B_CAPTION))) {
                const int cadre = (j->css_boite_pose >> JB_CADRE & 1) && b != B_BODY && b != B_HTML && b != B_TABLE && b != B_TR ? (int)rangs(p, cadre_px(p, j)) : 0;   /* S200 */
                bloc(p, avant, p->marge);
                if (AU_PIXEL(p) && en_grille(p) && b != B_TR && b != B_TD && b != B_TH && b != B_TABLE && b != B_CAPTION && b != B_BODY && b != B_HTML)
                    boite_de_case(p, e, j);
                if (AU_PIXEL(p) && !en_grille(p) && b != B_BODY && b != B_HTML && b != B_TABLE && b != B_TR && b != B_TD && b != B_TH)
                    boite_ouvrir(p, e, j, remb_px(p, j, JB_REMB_H) + remb_px(p, j, JB_REMB_B) + 2 * cadre);   /* RF90 */
                if (AU_PIXEL(p) && !en_grille(p) && (CSS_T_CONTIENT(j->css_texte) || (p->profondeur >= 2 && p->pile[p->profondeur - 2].effets & (F_FLEX | F_FLEX_COLONNE))) &&
                    b != B_BODY && b != B_HTML && b != B_TABLE && b != B_TR && b != B_TD && b != B_TH) {
                    mep_ordonnee(mep_courante(p));
                    e->effets |= F_ENFERME;
                }
                if (!en_grille(p) && (mep_courante(p) == &p->mep || AU_PIXEL(p)) && !e->separe) {   /* RF55 : ses remplissages */
                    int h = remb_px(p, j, JB_REMB_H) + cadre;
                    /* RF71 : une marge haute négative remonte le bloc : elle se retranche de son remplissage (les ancres de
                       canalplus.com : margin-top: -100px; padding-top: 100px) */
                    if (h && ((j->css_boite_pose >> JB_MARGE_H) & 1) && j->css_boite[JB_MARGE_H] < 0)
                        h = h + j->css_boite[JB_MARGE_H] > 0 ? (int)(h + j->css_boite[JB_MARGE_H]) : 0;
                    if (h && e->fond) fond_actualiser(p);   /* RF57 : le remplissage est dans son fond */
                    if (h) mep_ligne_cale(mep_courante(p), h);
                    e->remb_bas = (unsigned char)(remb_px(p, j, JB_REMB_B) + cadre);
                }
            }
        }
        if (AU_PIXEL(p)) e->posees = mep_courante(p)->posees;
        if (e->effets & F_ZONE) mep_largeur(mep_courante(p), p->droite);
        if (b == B_BODY) p->corps_droite = p->droite;
        /* L'alignement des lignes (S52) : <center> ; align sur p, div, h1 à h6, td et th ; th centré sans align
           (S41). Il vaut pour le contenu, et revient à l'ancien à la fermeture (depiler). */
        {
            const int px = AU_PIXEL(p);
            int css = (j->css_boite_pose >> JB_ALIGNE) & 1 && (!grille || px) && p->colonne == COLONNE_RIEN &&
                      ((b != B_TR && b != B_TABLE) || px) && b != B_TD && b != B_TH && b != B_CENTER;   /* RF5, hors tableau ; S200 : au pixel, dedans aussi */
            int a = b == B_CENTER ? ALIGNE_CENTRE
                    : b == B_TABLE && !(px && (css || (p->standard && p->aligne_css))) ? px ? ALIGNE_ABSENT : ALIGNE_GAUCHE   /* un tableau repart à gauche : en mode quirks, ou d'un align */
                    : css ? (int)j->css_boite[JB_ALIGNE]
                    : px && (b == B_TR || b == B_TBODY || b == B_THEAD || b == B_TFOOT) && j->alignement != ALIGNE_ABSENT ? j->alignement
                    : (b == B_P || b == B_DIV || b == B_H1 || b == B_H2 || b == B_H3 || b == B_H4 || b == B_H5 ||
                       b == B_H6) && j->alignement != ALIGNE_ABSENT ? j->alignement : -1;
            if (a >= 0) {
                if (!css) p->alignement_html = a;
                p->aligne_css = css;
                p->alignement = a;
                mep_aligner(mep_courante(p), a == ALIGNE_CENTRE ? MEP_CENTRE : a == ALIGNE_DROITE ? MEP_DROITE : 0);
                if (px && grille) tableau_aligner(&p->tab, a == ALIGNE_CENTRE ? MEP_CENTRE : a == ALIGNE_DROITE ? MEP_DROITE : 0);   /* S200 */
                e->effets |= F_ALIGNE;
            }
            if (b == B_CENTER || (j->alignement == ALIGNE_CENTRE && (b == B_DIV || b == B_P))) {
                p->centre_blocs++;
                e->effets |= F_CENTRE_BLOCS;
            }
        }
        if (grille && b == B_TR && !dans_transparent(p, p->profondeur - 1)) {
            tableau_rangee(&p->tab, e->fond);
            if (AU_PIXEL(p)) tableau_pixels(&p->tab, haut_demande(p, j), 0, 0);   /* RF90 */
        }
        if (b == B_TR) p->valign_rangee = j->valign;     /* celui de ses cases sans valign (S54) */
        if (grille && b == B_CAPTION) {
            tableau_rangee(&p->tab, 0);
            tableau_case(&p->tab, 0, AU_PIXEL(p) && j->css_fond >= 0 ? couleur_indice(p, j->css_fond) : 0, 0, AU_PIXEL(p) ? ALIGNE_CENTRE : 0, 0);   /* S200 : son fond, au milieu */
        }
        if (b == B_LI && !p->cache) {
            int i = trouver(p, B_OL, B_UL, B_UL);
            /* trouver s'arrête sur <ul> : i < 0 pour une liste à puces ou un <li> hors liste */
            if (i >= 0) {
                char marque[8];
                unsigned v = p->pile[i].compteur++, k = 0, chiffres[5], nb = 0;
                do { chiffres[nb++] = v % 10; v /= 10; } while (v && nb < 5);
                while (nb) marque[k++] = (char)('0' + chiffres[--nb]);
                marque[k++] = '.';
                marque[k++] = ' ';
                for (nb = 0; nb < k; nb++) p->puce[nb] = marque[nb];
                p->n_puce = (int)k;
            } else {
                p->puce[0] = (char)0xB7;
                p->puce[1] = ' ';
                p->n_puce = 2;
            }
            p->puce_li = p->profondeur - 1;           /* écrite avec le premier contenu (S18) */
            /* list-style-type: none, sur le <li> ou hérité de sa liste (RC5) : ni puce ni numéro. */
            if (CSS_T_MARQUE(j->css_texte) ? CSS_T_MARQUE(j->css_texte) == CSS_T_NON : p->sans_marque) {
                p->n_puce = 0;
                p->puce_li = -1;
            }
        }
    }
    if (((unsigned)j->css_boite_pose >> JB_HAUTEUR_MAX) & 1) coupe_ouvrir(p, e, j, cat == C_BLOC && !en_ligne);
effets:
    switch (b) {
    case B_B: case B_STRONG: case B_TH:
        p->gras++; e->effets |= F_GRAS; break;
    case B_H1: case B_H2: case B_H3: case B_H4: case B_H5: case B_H6:
        p->gras++; p->entete++; e->effets |= F_GRAS | F_TITRE; break;
    case B_I: case B_EM: case B_CITE: case B_DFN: case B_VAR:     /* comme Chrome : pas les légendes (RF5) */
        p->italique++; e->effets |= F_ITALIQUE; break;
    case B_U: case B_INS:
        p->souligne++; e->effets |= F_SOULIGNE; break;
    case B_A:
        if (j->href && j->href[0] && !p->cache) {
            unsigned numero = lien_nouveau(p, j->href);
            if (numero) { p->lien = numero; e->effets |= F_LIEN; }
            /* body link, ou le bleu des liens de Chrome (RF5 ; la touche C garde ceux de Rivage) (S26) */
            if (!p->couleur_lien) p->couleur_lien = couleur_indice(p, 0x0000EEL);
            p->couleur = p->couleur_lien;
            if (AU_PIXEL(p) && rvb_indice(p, p->couleur_lien) == 0x0000EEL && !contraste(0x0000EEL, fond_courant(p), 6) && !sur_image(p))
                p->couleur = couleur_indice(p, 0x9E9EFFL);   /* S200 : sur un fond sombre, le bleu clair de Chrome */
            e->effets |= F_COULEUR;
        }
        break;
    case B_BUTTON:
        if (!p->cache && (j->type_champ == TYPE_ABSENT || j->type_champ == TYPE_BOUTON || j->type_champ == TYPE_AUTRE)) {
            unsigned numero = lien_envoi(p, j);
            if (numero) {
                p->lien = numero;
                e->effets |= F_LIEN;
                if (!p->couleur) p->couleur = couleur_indice(p, 0L), e->effets |= F_COULEUR;
            }
        }
        break;
    case B_Q:
        e->sans_guillemets = (unsigned char)CSS_T_GUILLEMETS(j->css_texte);
        if (!e->sans_guillemets) texte(p, "\"", 1);
        break;
    case B_FORM:
        if (!p->cache) {
            formulaire(p, j);
            e->effets |= F_FORMULAIRE;
        }
        break;
    default:
        break;
    }
    if ((b == B_TD || b == B_TH) && !p->cache && dans_transparent(p, p->profondeur - 1))
        texte(p, " ", 1);                              /* RF23 : un blanc entre les cases d'un tableau transparent */
    if ((b == B_TD || b == B_TH) && !p->cache && !dans_transparent(p, p->profondeur - 1)) {   /* RF23 */
        if (en_grille(p)) {
            tableau_case(&p->tab, j->colspan & 0xFF, e->fond, j->sans_coupure || (AU_PIXEL(p) && CSS_T_NOWRAP(j->css_texte)),
                         AU_PIXEL(p) ? alignement_case(p, j) : j->alignement == ALIGNE_ABSENT && b == B_TH ? ALIGNE_CENTRE : j->alignement,   /* S41 */
                         j->valign != VALIGNE_ABSENT ? j->valign : p->valign_rangee);   /* S54 */
            if (AU_PIXEL(p)) {                           /* RF90 : sa hauteur, ses remplissages (le CSS, sinon cellpadding) */
                const long w = largeur_case(p, j, p->droite - p->marge);
                const int t = tableau_de(p, p->profondeur - 1), pc = t >= 0 ? p->pile[t].marge_cases : 1, c = (int)rangs(p, pc);
                const int rg = (j->css_boite_pose >> JB_REMB_G) & 1 ? remb_px(p, j, JB_REMB_G) : pc, rd = (j->css_boite_pose >> JB_REMB_D) & 1 ? remb_px(p, j, JB_REMB_D) : pc;
                e->large_case = (short)(w > 0 && w < 4000 ? w : 0);
                tableau_largeur(&p->tab, w > 0 && !(((j->css_boite_pose >> JB_BORD_COMPRIS) & 1) && BOITE_COMPRIS(j->css_boite[JB_BORD_COMPRIS])) ? w + rg + rd : w, rg, rd, j->colspan >> 8 & 0xFF);
                tableau_pixels(&p->tab, haut_demande(p, j), (j->css_boite_pose >> JB_REMB_H) & 1 ? remb_px(p, j, JB_REMB_H) : c,
                               (j->css_boite_pose >> JB_REMB_B) & 1 ? remb_px(p, j, JB_REMB_B) : c);
            }
        } else {
            bloc(p, 0, p->marge);                     /* tableau déroulé : une case après l'autre */
            int tr = p->profondeur - 2;
            struct ElementOuvert *rg = tr >= 0 && p->pile[tr].balise == B_TR ? &p->pile[tr] : 0;
            if (rg && rg->contenu_vu && !p->cache) {  /* RF16 : une case à largeur après le contenu, retenue */
                long w = largeur_case(p, j, p->droite - p->marge);
                if (w > 0 && w <= (p->droite - p->marge) / 2 && rg->nb_droites < 4) rg->droites[rg->nb_droites++] = (short)w;
            }
            int fait = 0;
            descendre(p);                             /* RF17 : une rangée dans une colonne */
            long propre_case = largeur_case(p, j, p->droite - p->marge);
            if (rg && !rg->contenu_vu && !p->cache &&    /* RF22 : une case d'au plus la moitié n'est pas le contenu
                                                          (RF13 en fait une colonne à gauche) */
                (propre_case <= 0 || propre_case > (p->droite - p->marge) / 2) && contenu_en_colonne(p, j, e, rg)) {
                rg->contenu_vu = 1;                   /* RF16 : à la relecture, le contenu en colonne */
                fait = 1;
            } else {
                fait = case_en_colonne(p, j, e);      /* RF13 : une case à largeur, une colonne à gauche */
            }
            remonter(p);
            if (!fait) {
                if (rg) rg->contenu_vu = 1;           /* RF16 : la case de contenu de sa rangée */
                /* RF13 : une case sans largeur à côté des colonnes de sa rangée : elle les contourne */
                if (p->rg->niveau >= 0 && p->rg->niveau == p->profondeur - 2 && !p->rg->r.en_colonne) {
                    int x = p->rg->gauche;           /* le bord droit des colonnes */
                    p->case_flottante = p->rg->niveau;
                    sortir_de_rangee(p);
                    if (p->rg->niveau < 0 && x > p->marge && x < p->droite) {
                        p->marge = x;                   /* sa zone, à côté d'elles : ses tableaux y tiennent */
                        e->effets |= F_MARGE;
                        mep_bloc(mep_courante(p), 0, p->marge);
                    }
                }
                if (!p->rg->r.en_colonne && p->rg->niveau < 0) colonne_case(p, j, e);
            }
        }
        /* Son alignement vaut aussi pour la page (S52) : case déroulée, ou contenu venu après un déroulement. */
        int a = AU_PIXEL(p) ? alignement_case(p, j) : j->alignement != ALIGNE_ABSENT ? j->alignement : b == B_TH ? ALIGNE_CENTRE : ALIGNE_GAUCHE;
        p->alignement = p->alignement_html = a;
        p->aligne_css = AU_PIXEL(p) && ((j->css_boite_pose >> JB_ALIGNE & 1) || (j->alignement == ALIGNE_ABSENT && p->aligne_css));   /* S200 */
        mep_aligner(mep_courante(p), a == ALIGNE_CENTRE ? MEP_CENTRE : a == ALIGNE_DROITE ? MEP_DROITE : 0);
        e->effets |= F_ALIGNE;
    }
    if (b == B_TABLE) {                                  /* son numéro, pour sa mesure retenue (S56) */
        p->nb_tableaux++;
        e->numero = (unsigned short)p->nb_tableaux;       /* RF16 : et celui de ses rangées */
        e->rangs = 0;
        e->contenu_vu = 0;                               /* RF23 : déroulé par un tableau intérieur */
        e->droites[0] = 0;                               /* RF23 : le plus de rangées de ses tableaux intérieurs */
    }
    if (b == B_TR) {                                     /* RF16 : son rang dans son tableau */
        int t;
        for (t = p->profondeur - 2; t >= 0 && p->pile[t].balise != B_TABLE; t--) {}
        e->numero = t >= 0 ? p->pile[t].numero : 0;
        e->rang = t >= 0 ? p->pile[t].rangs++ : 0;
        e->contenu_vu = e->nb_droites = 0;
    }
    if (b == B_TABLE && !p->cache && !(e->effets & F_TRANSPARENT)) {   /* sa place : son align, sinon celui de son
                                                                       conteneur (S53) */
        int a = j->alignement != ALIGNE_ABSENT ? j->alignement : e->alignement_html_avant;   /* RF5 : pas text-align */
        /* La page élargie par un tableau qui déborde (S56) : tout tableau de premier niveau va jusqu'à son bord. */
        if (p->largeur_page > p->g->largeur && p->mep.droite == p->corps_droite) {
            mep_largeur(&p->mep, p->largeur_page);
            e->effets |= F_LARGE;
        }
        /* RF4 : un tableau dans une colonne d'une rangée est mis en page dans la colonne ; ailleurs, un flottant de
           la page finit d'abord seul (le tableau ne le contourne pas). */
        p->tab.page = mep_courante(p);                   /* RF17 : la colonne la plus profonde ; S200 : ou la page, même après un tableau resté dans une colonne finie */
        mep_degager(mep_courante(p), p->marge, p->droite);   /* RF25 : ceux d'une colonne aussi */
        if (!tableau_a_rangees(p, p->nb_tableaux) &&     /* RF16 : déroulé d'emblée à la relecture */
            tableau_debut(&p->tab, p->marge, e->fond, a == ALIGNE_CENTRE ? MEP_CENTRE : a == ALIGNE_DROITE ? MEP_DROITE : 0)) {
            if (AU_PIXEL(p)) {                           /* RF90 : cellpadding et cellspacing, 1 et 2 pixels par défaut */
                int m = (j->colspan >> 8) & 0xFF, s = (j->colspan >> 16) & 0xFF;
                long v = (j->css_boite_pose >> JB_ECART) & 1 ? css_px(j->css_boite[JB_ECART], 0) : s ? s - 1 : 2;
                e->marge_cases = (unsigned char)(m ? m - 1 : 1);
                tableau_ecart(&p->tab, (int)rangs(p, v >= 0 && v < 100 ? v : 2), (int)(v >= 0 && v < 100 ? v : 2));
            }
            p->grille = p->profondeur - 1;
            if (e->effets & F_ZONE || (AU_PIXEL(p) && (j->css_boite_pose >> JB_LARGEUR & 1) && j->css_boite[JB_LARGEUR] != CSS_AUTO &&
                                       css_px(j->css_boite[JB_LARGEUR], p->droite - p->marge) >= p->droite - p->marge))   /* S200 : « width: 100% » du CSS, sans zone à lui */
                tableau_cible(&p->tab, 0, 100, p->nb_tableaux);   /* RF4 : sa zone entière */
            else tableau_cible(&p->tab, j->largeur > 0 ? j->largeur : 0, j->largeur_pc, p->nb_tableaux);
        }
    }
    /* Le CSS (RC5), après les effets de la balise : ses styles de texte, et sa couleur si elle se lit. */
    if (j->css_texte) {
        int t = j->css_texte;
        if (CSS_T_GRAS(t)) p->gras = CSS_T_GRAS(t) == CSS_T_HERITE ? e->gras_avant          /* RF5 */
                                     : CSS_T_GRAS(t) == CSS_T_OUI ? (p->gras > 0 ? p->gras : 1) : 0;
        if (CSS_T_ITALIQUE(t)) p->italique = CSS_T_ITALIQUE(t) == CSS_T_HERITE ? e->italique_avant
                                             : CSS_T_ITALIQUE(t) == CSS_T_OUI ? (p->italique > 0 ? p->italique : 1) : 0;
        if (CSS_T_SOULIGNE(t)) p->souligne = CSS_T_SOULIGNE(t) == CSS_T_OUI ? (p->souligne > 0 ? p->souligne : 1) : 0;
        if (CSS_T_PRE(t)) p->pre = CSS_T_PRE(t) == CSS_T_OUI ? (p->pre > 0 ? p->pre : 1) : 0, IL_CHANGE(p);
        if (CSS_T_MARQUE(t)) p->sans_marque = CSS_T_MARQUE(t) == CSS_T_NON;
        if (CSS_T_CASSE(t)) p->casse = (unsigned char)(CSS_T_CASSE(t) - 1);   /* RF29 */
        if (CSS_T_CONTIENT(t) && cat == C_BLOC && !en_ligne && b != B_TABLE && b != B_TR && b != B_TD && b != B_TH) {
            e->effets |= F_CONTIENT;                   /* RF32 : les flottants posés jusqu'ici, dans droites[2] */
            if (CSS_T_NOWRAP(j->css_texte)) e->effets |= F_BANDE;   /* RF69 */
            e->droites[2] = (short)mep_nb_flottants(mep_courante(p));
        }
        if (CSS_T_NOWRAP(t) && AU_PIXEL(p) && !p->cache && en_grille(p) && b != B_TABLE && b != B_TR && b != B_TD && b != B_TH && !j->auto_fermante) {   /* S200 */
            tableau_insecable(&p->tab, 1);
            e->insecable = 1;
        }
        e->effets |= F_CSS;
    }
    if ((b == B_A || (AU_PIXEL(p) && cat == C_EN_LIGNE && b != B_IMG)) && !e->fond && j->css_fond >= 0 && !p->cache && !en_grille(p) && !p->bouton && !p->pre &&
        (j->css_couleur < 0 || lisible_ici(j, j->css_fond))) {   /* RF73 */
        if (en_bloc) {
            e->fond = (unsigned char)couleur_indice(p, j->css_fond);   /* toute sa zone, comme un bloc (RF57) */
        } else if ((css_d == CSS_D_BLOC_EN_LIGNE || css_d == CSS_D_FLEX_EN_LIGNE || AU_PIXEL(p)) &&
                   (e->fond = (unsigned char)couleur_indice(p, j->css_fond)) != 0) {
            long r = ((j->css_boite_pose >> JB_REMB_G) & 1) ? j->css_boite[JB_REMB_G] : 0;
            p->bouton = p->profondeur;
            p->bouton_n = p->bouton_blanc = 0;
            p->bouton_nom[0] = 0;                        /* RF84 */
            if (j->indication && longueur(j->indication) < sizeof(p->bouton_nom))
                copier_en(p->bouton_nom, sizeof(p->bouton_nom), j->indication);
            p->bouton_marge = r != CSS_AUTO && r >= 0 && r <= 30 ? (int)r : 6;
            if (AU_PIXEL(p)) {                           /* RF90 */
                int il = interligne_px(p), hr = remb_px(p, j, JB_REMB_H) + remb_px(p, j, JB_REMB_B);
                long h = (j->css_boite_pose >> JB_HAUTEUR) & 1 ? rangs(p, j->css_boite[JB_HAUTEUR]) : 0;
                if (!il) il = ligne_normale(p);
                p->bouton_marge = remb_px(p, j, JB_REMB_G);
                p->bouton_droite = remb_px(p, j, JB_REMB_D);
                p->bouton_haut = h > 0 && h < 200 ? (int)h + (BOITE_COMPRIS((j->css_boite_pose >> JB_BORD_COMPRIS) & 1 ?
                                                              j->css_boite[JB_BORD_COMPRIS] : 0) ? 0 : hr) : il + hr;
                p->bouton_rayon = (j->css_boite_pose >> JB_BORD_COMPRIS) & 1 ? BOITE_RAYON(j->css_boite[JB_BORD_COMPRIS]) : 0;
                p->bouton_coins = p->bouton_rayon ? BOITE_COINS(j->css_boite[JB_BORD_COMPRIS]) : 0;
                mep_marquer(mep_courante(p), &p->bouton_marque);
                mep_ecart(mep_courante(p), p->bouton_marge);
            }
        }
    }
    if (j->css_couleur >= 0 && (sur_image(p) || lisible_ici(j, fond_courant(p)))) {
        p->couleur = couleur_indice(p, j->css_couleur);
        e->effets |= F_COULEUR;
        if (p->voulue >= 0) vouloir(p, e, -1);
    } else if (j->css_couleur >= 0) {
        vouloir(p, e, j->css_couleur);               /* S200 : un bloc à l'intérieur aura peut-être un fond où elle se lit */
    } else if (j->css_couleur == CSS_COULEUR_HERITEE && (e->effets & F_COULEUR)) {
        p->couleur = e->couleur_avant;               /* RF10 : color: inherit, celle du parent (un lien aussi) */
    } else if (p->voulue >= 0 && e->fond && !p->lien && contraste(p->voulue, fond_courant(p), 6)) {   /* le voici */
        p->couleur = couleur_indice(p, p->voulue);
        e->effets |= F_COULEUR;
        vouloir(p, e, -1);
    }
    if ((e->fond && p->bouton != p->profondeur && !e->mep_boite) || b == B_TABLE) fond_actualiser(p);   /* une case ou une rangée à fond déroulée ; un tableau (S26) */
    if (image_flottante) {                           /* RF32 : l'image dans sa colonne, puis la fin du bloc */
        image_ou_alt(p, j);
        if (!j->auto_fermante) depiler(p);
    }
    if (j->auto_fermante) depiler(p);
}

static void fermer(struct Page *p, enum Balise b)
{
    if (b == B_TITLE) {
        p->dans_titre = 0;
        return;
    }
    if (b == B_BR) {                   /* </br> est lu comme <br>, comme le font les navigateurs */
        if (!p->cache) saut(p);
        return;
    }
    if (p->trop_profond) {
        p->trop_profond--;
        return;
    }
    int i = trouver(p, b, B_NOMBRE, B_NOMBRE);
    if (i >= 0) fermer_jusqua(p, i);
}

/* RF86 : le caractère simple d'un signe de lisse.h. */
static char signe_simple(char c)
{
    static const char simples[] = "--''\"\"*Oo.*,\"<>-";
    unsigned char u = (unsigned char)c;
    return u >= SIGNE_TIRET && u < SIGNE_FIN ? simples[u - SIGNE_TIRET] : u == SIGNE_EURO ? 'E' : c;
}

static void recevoir(void *ctx, const struct Jeton *j)
{
    struct Page *p = (struct Page *)ctx;
    if (p->journal) journal_ecrire(p->journal, j);       /* pour la relecture (S64) */
    if (p->mep.pleine) return;
    if (p->coupe >= 0 && !p->cache && j->type != JETON_FERMANTE) couper(p);
    switch (j->type) {
    case JETON_TEXTE:
        if (p->choix.niveau >= 0 && p->choix.option) {   /* RF47 : le texte de la première option */
            int i;
            for (i = 0; i < j->longueur && p->choix.n < (int)sizeof(p->choix.texte) - 1; i++) {
                char c = j->texte[i];
                if (c == '\n' || c == '\t' || c == '\r') c = ' ';
                if (c == ' ' && (!p->choix.n || p->choix.texte[p->choix.n - 1] == ' ')) continue;
                p->choix.texte[p->choix.n++] = c;
            }
            p->choix.texte[p->choix.n] = 0;
        } else if (p->dans_titre) {
            int i;
            for (i = 0; i < j->longueur && p->n_titre < PAGE_TITRE - 1; i++) {
                char c = j->texte[i];
                if (c == '\n' || c == '\t') c = ' ';
                c = signe_simple(c);                     /* RF86 : la police du cadre n'a que le Latin-1 */
                if (c == ' ' && (!p->n_titre || p->titre[p->n_titre - 1] == ' ')) continue;
                p->titre[p->n_titre++] = c;
            }
            p->titre[p->n_titre] = 0;
        } else {
            texte(p, j->texte, j->longueur);
        }
        break;
    case JETON_OUVRANTE:
        ouvrir(p, j);
        break;
    case JETON_FERMANTE:
        fermer(p, j->balise);
        break;
    }
}

void page_ouvrir(struct Page *p, const struct Gabarit *g, Allouer allouer, Liberer liberer, void *ctx,
                 unsigned long budget)
{
    unsigned i;
    p->g = g;
    reserve_ouvrir(&p->reserve, allouer, liberer, ctx, budget);
    html_ouvrir(&p->lecteur, recevoir, p);
    html_css(&p->lecteur, &p->reserve, g->largeur);   /* les <style> (RC5) */
    p->lecteur.css->pseudo = g->lisse ? 1 : g->au_pixel ? 2 : 0;   /* RF87, S200 */
    p->voulue = -1;
    mep_ouvrir(&p->mep, g, &p->reserve);
    mep_hauteurs_images(&p->mep, hauteur_image, largeur_image, p);
    p->moteur = 0;
    p->profondeur = 0;
    p->trop_profond = 0;
    p->gras = p->italique = p->souligne = p->pre = p->cache = p->entete = 0;
    p->sans_marque = 0;
    p->casse = 0;                                    /* RF29 */
    p->bouton = p->bouton_n = p->bouton_blanc = p->bouton_marge = 0;   /* RF73 */
    p->casse_mot = 1;
    p->lien = 0;
    p->dans_titre = 0;
    p->titre[0] = 0;
    p->n_titre = 0;
    p->marge = 0;
    p->droite = g->largeur;
    if (AU_PIXEL(p)) {                                   /* RF91 : les 8 pixels de <body>, chez Chrome ; corps_ouvrir les remplace */
        p->marge = CORPS;
        p->droite -= CORPS;
        mep_largeur(&p->mep, p->droite);
        mep_bloc(&p->mep, CORPS, p->marge);
    }
    p->corps_droite = p->droite;
    p->nb_grilles = 0;
    p->rg = &p->niv[0];                              /* RF17 : le premier niveau de rangée */
    for (i = 0; i < PAGE_NIVEAUX; i++) p->niv[i].niveau = -1, p->niv[i].franchie = 0, p->niv[i].grille = 0;
    p->choix.niveau = -1;                            /* RF47 */
    p->dans_ligne = 0;
    p->police = 160;
    p->famille = LISSE_SERIF;                            /* RF85 : la police de Chrome quand rien n'en donne une */
    p->espacement = 0;
    p->lecteur.signes = g->lisse != 0;                   /* RF86 */
    p->interligne = CSS_IL_NORMAL;                   /* RF11 */
    p->ligne_bloc = p->standard = 0;
    IL_CHANGE(p);
    p->case_flottante = -1;                          /* RF13 */
    p->centre_blocs = 0;
    tableau_ouvrir(&p->tab, &p->mep, &p->reserve);
    rangee_ouvrir(&p->niv[0].r, &p->mep, &p->reserve);
    for (i = 1; i < PAGE_NIVEAUX; i++)               /* RF17, RF19 : dans une colonne de celui d'au-dessus */
        rangee_ouvrir(&p->niv[i].r, &p->niv[i - 1].r.colonne, &p->reserve);
    p->grille = -1;
    p->langue[0] = 0;
    p->puce_li = -1;
    p->n_puce = 0;
    for (i = 0; i < PAGE_IMAGES_PAQUETS; i++) p->images[i] = 0;
    p->nb_images = 0;
    for (i = 0; i < PAGE_LIENS_PAQUETS; i++) p->liens[i] = 0;
    p->nb_liens = 0;
    p->octets = 0;
    p->journal = 0;
    p->nb_couleurs = 0;
    p->couleur = p->couleur_lien = p->fond_page = p->bord_a_bord = 0;
    p->menus = p->boutons_menu = p->nb_navs = 0;         /* RF83 */
    p->coupe = -1;                                       /* S200 */
    p->nav = -1;
    p->produits = 0;
    p->tete_px = 0;                                      /* RF82 */
    p->tete_lignes = 0;
    p->fonds = 0;                                        /* RF81 */
    p->nb_fonds = p->nb_fonds_images = 0;
    /* RF8 : le fond blanc et l'encre noire de Chrome tant que la page n'en donne pas (bgcolor ou fond du CSS de
       <html> ou <body> ; text ou color), comme le bleu de ses liens (RF5). La touche C garde ceux de Rivage. */
    p->mep.fond_page = p->fond_page = couleur_indice(p, 0xFFFFFFL);
    p->couleur = couleur_indice(p, 0x000000L);
    p->colonne = COLONNE_RIEN;
    p->colonne_tr = p->colonne_td = -1;
    p->nb_formulaires = p->nb_champs = 0;
    p->formulaire = -1;
    p->taille = 0;
    p->alignement = p->alignement_html = ALIGNE_ABSENT;
    p->aligne_css = 0;
    p->valign_rangee = VALIGNE_ABSENT;
    p->nb_tableaux = 0;
    p->largeur_page = 0;
    p->taille_image = 0;
    p->ctx_taille = 0;
    p->nb_sans_taille = 0;
}

void page_tailles(struct Page *p, TailleImage taille, void *ctx)
{
    p->taille_image = taille;
    p->ctx_taille = ctx;
}

unsigned page_nb_sans_taille(const struct Page *p) { return p->nb_sans_taille; }

int page_nb_mesures(const struct Page *p) { return p->tab.nb_retenues; }

const struct MesureTableau *page_mesure(const struct Page *p, int i)
{
    return i >= 0 && i < p->tab.nb_retenues ? &p->tab.retenues[i] : 0;
}

void page_mesures_connues(struct Page *p, const struct MesureTableau *m, int nb, int largeur, int sures)
{
    tableau_connues(&p->tab, m, nb, sures);
    p->largeur_page = largeur;
}

int page_a_relire(const struct Page *p)
{
    int servie = p->largeur_page > p->g->largeur ? p->largeur_page : p->g->largeur;
    return p->tab.differences > 0 || p->tab.droite_max > servie;
}

int page_largeur(const struct Page *p)
{
    if (p->moteur) return p->moteur->pret ? p->moteur->affiche.largeur : p->g->largeur;
    int l = p->g->largeur;
    if (p->tab.droite_max > l) l = p->tab.droite_max;
    if (p->largeur_page > l) l = p->largeur_page;
    return l;
}

const struct SansTaille *page_sans_taille(const struct Page *p, unsigned i)
{
    return i < p->nb_sans_taille ? &p->sans_taille[i] : 0;
}

int page_type(struct Page *p, const char *t)
{
    int i;
    for (i = 0; t && t[i]; i++) {
        const char *m = "charset=";
        int k = 0;
        while (m[k] && (t[i + k] == m[k] || t[i + k] == m[k] - ('a' - 'A'))) k++;
        if (!m[k]) {
            const char *v = t + i + k;
            int n = 0;
            while (v[n] && v[n] != ';' && v[n] != ' ') n++;
            int codage = codage_nomme(v, n);
            if (codage < 0) return 0;
            html_codage(&p->lecteur, codage);
            if (p->moteur) arbre_codage(&p->moteur->arbre, codage);
            return 1;
        }
    }
    return 0;
}

void page_moteur(struct Page *p, struct Moteur *m) { p->moteur = m; }

unsigned long page_lire(struct Page *p, const unsigned char *octets, unsigned long n)
{
    if (p->moteur) {
        moteur_lire(p->moteur, octets, n);
        p->octets += n;
        return n;
    }
    unsigned long k = p->mep.pleine ? n : html_lire(&p->lecteur, octets, n);
    p->octets += k;
    return k;
}

const char *page_feuille(const struct Page *p)
{
    return html_feuille(&p->lecteur);
}

void page_reprendre(struct Page *p)
{
    html_reprendre(&p->lecteur);
}

unsigned long page_feuille_lire(struct Page *p, const char *texte, unsigned long n)
{
    return css_lire(p->lecteur.css, texte, n);
}

void page_feuille_finie(struct Page *p)
{
    css_finir(p->lecteur.css);
}

void page_css(struct Page *p, struct Css *c, int relu)
{
    c->pseudo = p->g->lisse ? 1 : p->g->au_pixel ? 2 : 0;   /* RF87, S200 */
    html_css_externe(&p->lecteur, c, relu);
}

void page_journal(struct Page *p, struct Journal *j)
{
    p->journal = j;
}

unsigned long page_rejouer(struct Page *p, struct LectureJournal *l, unsigned long max)
{
    return journal_rejouer(l, recevoir, p, max);
}

void page_rejoue(struct Page *p, unsigned long octets, int codage)
{
    p->octets = octets;
    html_codage(&p->lecteur, codage);
}

int page_codage(const struct Page *p)
{
    return p->lecteur.decodeur.codage;
}

void page_menus(struct Page *p, int montrer) { p->menus = montrer; }

int page_boutons_menu(const struct Page *p) { return p->boutons_menu; }

void page_terminer(struct Page *p)
{
    if (p->moteur) {
        moteur_terminer(p->moteur);
        p->lecteur.decodeur.codage = p->moteur->arbre.codage;
        return;
    }
    html_terminer(&p->lecteur);
    while (p->profondeur) depiler(p);
    fin_rangee(p);
    if (p->colonne == COLONNE_DE_COTE) mep_fin_de_cote(&p->mep);
    if (p->colonne == COLONNE_POSEE) mep_fin_colonne(&p->mep);
    mep_poser(&p->mep);
    p->colonne = COLONNE_RIEN;
    mep_fin_flottant(&p->mep);                           /* RF7 : les lignes des flottants qui restent (une rangée
                                                            basculée en flottant plus longue que la suite) */
    mep_terminer(&p->mep);
    fonds_poser(p);                                      /* RF81 */
}

void page_fermer(struct Page *p)
{
    unsigned i;
    if (p->moteur) moteur_fermer(p->moteur);
    p->moteur = 0;
    reserve_vider(&p->reserve);
    for (i = 0; i < PAGE_LIENS_PAQUETS; i++) p->liens[i] = 0;
    p->nb_liens = 0;
    for (i = 0; i < PAGE_IMAGES_PAQUETS; i++) p->images[i] = 0;
    p->nb_images = 0;
    p->fonds = 0;                                        /* RF81 : dans la réserve, vidée */
    p->nb_fonds = 0;
    p->nb_sans_taille = 0;                               /* leurs adresses étaient dans la réserve (S47) */
    p->nb_tableaux = 0;
    mep_ouvrir(&p->mep, p->g, &p->reserve);
    mep_hauteurs_images(&p->mep, hauteur_image, largeur_image, p);
    tableau_ouvrir(&p->tab, &p->mep, &p->reserve);
    rangee_ouvrir(&p->niv[0].r, &p->mep, &p->reserve);
    for (i = 1; i < PAGE_NIVEAUX; i++)               /* RF17, RF19 : dans une colonne de celui d'au-dessus */
        rangee_ouvrir(&p->niv[i].r, &p->niv[i - 1].r.colonne, &p->reserve);
    p->rg = &p->niv[0];
    for (i = 0; i < PAGE_NIVEAUX; i++) p->niv[i].niveau = -1, p->niv[i].franchie = 0, p->niv[i].grille = 0;
    p->choix.niveau = -1;                            /* RF47 */
    p->grille = -1;
}

unsigned long page_nb_lignes(const struct Page *p) { return p->mep.nb_lignes; }   /* 0 avec le moteur d'Horizon : il n'a pas de lignes à lui */
const struct Ligne *page_ligne(const struct Page *p, unsigned long i) { return mep_ligne(&p->mep, i); }
unsigned long page_ligne_a(const struct Page *p, long y) { return mep_ligne_a(&p->mep, y); }
long page_hauteur(const struct Page *p) { return p->moteur ? p->moteur->pret ? p->moteur->affiche.hauteur : 0 : mep_hauteur(&p->mep); }
const char *page_titre(const struct Page *p) { return p->moteur ? p->moteur->arbre.titre : p->titre; }
const char *page_refresh(const struct Page *p) { return p->moteur ? p->moteur->arbre.refresh : p->lecteur.a_refresh ? p->lecteur.refresh : 0; }
int page_tronquee(const struct Page *p) { return p->moteur ? p->moteur->doc.epuisee || p->moteur->boites.epuisee : p->mep.pleine || p->reserve.epuisee; }
unsigned long page_memoire(const struct Page *p) { return p->reserve.pris + (p->moteur ? p->moteur->doc.pris + p->moteur->boites.pris + p->moteur->liste.pris : 0); }

unsigned page_nb_images(const struct Page *p) { return p->moteur ? p->moteur->nb_images : p->nb_images; }

const struct ImagePage *page_image(const struct Page *p, unsigned numero)
{
    if (p->moteur) return numero && numero <= p->moteur->nb_images ? &p->moteur->images[numero]->ip : 0;
    if (!numero || numero > p->nb_images) return 0;
    numero--;
    return &p->images[numero / PAGE_IMAGES_PAQUET][numero % PAGE_IMAGES_PAQUET];
}

const char *page_lien(const struct Page *p, unsigned numero)
{
    if (p->moteur) return numero && numero <= p->moteur->d.nb_liens ? p->moteur->d.liens[(numero - 1) / LIENS_BLOC][(numero - 1) % LIENS_BLOC] : 0;
    if (!numero || numero > p->nb_liens) return 0;
    numero--;
    return p->liens[numero / PAGE_LIENS_PAQUET][numero % PAGE_LIENS_PAQUET];
}

const struct BandeFond *page_bandes(const struct Page *p) { return p->mep.bandes; }
int page_au_pixel(const struct Page *p) { return p->moteur || p->mep.pixels; }
int page_inserees(const struct Page *p) { return p->mep.inserees; }
int page_nb_couleurs(const struct Page *p) { return p->nb_couleurs; }

long page_couleur(const struct Page *p, int indice)
{
    if (indice < 1 || indice > p->nb_couleurs) return -1;
    return ((long)p->couleurs[indice][0] << 16) | ((long)p->couleurs[indice][1] << 8) | p->couleurs[indice][2];
}

int page_fond(const struct Page *p) { return p->fond_page; }

int page_nb_champs(const struct Page *p) { return p->nb_champs; }

struct Champ *page_champ(struct Page *p, int k) { return k >= 0 && k < p->nb_champs ? &p->champs[k] : 0; }

const struct Champ *page_champ_lu(const struct Page *p, int k) { return k >= 0 && k < p->nb_champs ? &p->champs[k] : 0; }

const struct Formulaire *page_formulaire(const struct Page *p, int f)
{
    return f >= 0 && f < p->nb_formulaires ? &p->formulaires[f] : 0;
}

int page_champ_de_lien(const struct Page *p, unsigned lien)
{
    int k;
    if (!lien) return -1;
    for (k = 0; k < p->nb_champs; k++)
        if (p->champs[k].lien == lien) return k;
    return -1;
}

/* Un octet codé comme application/x-www-form-urlencoded à la position n de s : lettres, chiffres et « *-._ »
   tels quels, l'espace en « + », le reste en %XX. Rend la nouvelle position, ou -1 s'il n'y a plus la place. */
static int coder_octet(char *s, int n, int max, unsigned char c)
{
    static const char hexa[] = "0123456789ABCDEF";
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '*' || c == '-' ||
        c == '.' || c == '_') {
        if (n >= max - 1) return -1;
        s[n++] = (char)c;
    } else if (c == ' ') {
        if (n >= max - 1) return -1;
        s[n++] = '+';
    } else {
        if (n >= max - 3) return -1;
        s[n++] = '%';
        s[n++] = hexa[c >> 4];
        s[n++] = hexa[c & 15];
    }
    return n;
}

/* Un texte Latin-1 codé à la suite ; en UTF-8 d'abord si utf8 (un caractère au-delà de 127 fait deux octets). */
static int coder(char *s, int n, int max, const char *t, int utf8)
{
    for (; *t && n >= 0; t++) {
        unsigned char c = (unsigned char)*t;
        if (c == '\n') {                                 /* une fin de ligne en fait deux dans un envoi */
            n = coder_octet(s, n, max, '\r');
            if (n >= 0) n = coder_octet(s, n, max, c);
        } else if (utf8 && c >= 0x80) {
            n = coder_octet(s, n, max, (unsigned char)(0xC0 | (c >> 6)));
            if (n >= 0) n = coder_octet(s, n, max, (unsigned char)(0x80 | (c & 0x3F)));
        } else {
            n = coder_octet(s, n, max, c);
        }
    }
    return n;
}

int page_formulaire_adresse(const struct Page *p, int k, char *s, int max)
{
    const struct Champ *c = page_champ_lu(p, k);
    return c ? page_formulaire_envoyer(p, c->formulaire, "", s, max) : -1;
}

/* Les « nom=valeur » d'un formulaire, à la position n de s : la nouvelle position, ou -1. */
static int coder_champs(const struct Page *p, int formulaire, const char *bouton, char *s, int n, int max)
{
    int i, premier = 1, utf8 = (p->moteur ? p->moteur->arbre.codage : p->lecteur.decodeur.codage) == CODAGE_UTF8;
    for (i = 0; i < p->nb_champs && n >= 0; i++) {
        const struct Champ *d = &p->champs[i];
        if (d->formulaire != formulaire || !d->nom[0] || ((d->genre == CHAMP_CASE || d->genre == CHAMP_RADIO) && !d->coche)) continue;
        if (!premier) {
            if (n >= max - 1) return -1;
            s[n++] = '&';
        }
        premier = 0;
        n = coder(s, n, max, d->nom, utf8);
        if (n < 0 || n >= max - 1) return -1;
        s[n++] = '=';
        n = coder(s, n, max, d->valeur, utf8);
    }
    if (*bouton && n >= 0) {                             /* « nom=valeur » : le premier « = » les sépare */
        char mot[2] = {0, 0};
        int egal = 0;
        if (n >= max - 2) return -1;
        if (!premier) s[n++] = '&';
        for (; *bouton && n >= 0 && n < max - 1; bouton++) {
            if (*bouton == '=' && !egal) {
                s[n++] = '=';
                egal = 1;
                continue;
            }
            mot[0] = *bouton;
            n = coder(s, n, max, mot, utf8);
        }
    }
    if (n >= 0) s[n] = 0;
    return n;
}

int page_formulaire_envoyer(const struct Page *p, int formulaire, const char *bouton, char *s, int max)
{
    const struct Formulaire *f;
    const char *a;
    int n = 0;
    if (max < 2) return -1;
    f = page_formulaire(p, formulaire == 255 ? -1 : formulaire);
    if (!f) return -1;
    for (a = f->action; *a && *a != '?' && *a != '#'; a++) {   /* une requête dans l'action est remplacée */
        if (n >= max - 1) return -1;
        s[n++] = *a;
    }
    if (n >= max - 1) return -1;
    s[n++] = '?';
    n = coder_champs(p, formulaire, bouton, s, n, max);
    return n < 0 ? -1 : f->post ? PAGE_POST : n;
}

int page_formulaire_corps(const struct Page *p, int formulaire, const char *bouton, char *s, int max)
{
    return max < 2 || !page_formulaire(p, formulaire == 255 ? -1 : formulaire) ? -1 : coder_champs(p, formulaire, bouton, s, 0, max);
}

unsigned long page_formulaire_taille(const struct Page *p, int formulaire, const char *bouton)
{
    unsigned long n = 6 * longueur(bouton) + 8;          /* un octet : six au plus (deux en UTF-8, ou une fin de ligne) */
    int i;
    for (i = 0; i < p->nb_champs; i++)
        if (p->champs[i].formulaire == formulaire) n += 6 * (longueur(p->champs[i].nom) + longueur(p->champs[i].valeur)) + 2;
    return n;
}

int page_cocher(struct Page *p, int k)
{
    struct Champ *c = page_champ(p, k), *d;
    int i, n;
    if (!c || c->fixe) return 0;
    if (c->genre == CHAMP_CASE) {
        c->coche = !c->coche;
        return 1;
    }
    if (c->genre != CHAMP_RADIO || c->coche) return 0;
    for (i = 0; i < p->nb_champs; i++) {
        d = &p->champs[i];
        if (d->genre != CHAMP_RADIO || d->formulaire != c->formulaire) continue;
        for (n = 0; d->nom[n] && d->nom[n] == c->nom[n]; n++) {}
        if (d->nom[n] == c->nom[n]) d->coche = 0;
    }
    c->coche = 1;
    return 1;
}

int page_etiquette(const char *a)
{
    int k = 0;
    if (!a || *a != PAGE_ETIQUETTE) return -1;
    while (*++a >= '0' && *a <= '9') k = k * 10 + *a - '0';
    return k;
}
