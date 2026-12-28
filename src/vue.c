/* vue.c : la fenêtre de Caravelle et le dessin des lignes d'une page (vue.h). */
#include <exec/memory.h>
#include <proto/exec.h>
#include <graphics/text.h>
#include <graphics/view.h>
#include <intuition/sghooks.h>
#include <libraries/gadtools.h>
#include <utility/hooks.h>
#include <proto/diskfont.h>
#include <proto/dos.h>
#include <proto/gadtools.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/layers.h>

/* L'abscisse dans la fenêtre du bord gauche de la page : décalée quand la vue défile sur le côté (S57). */
#define XP(v) ((LONG)(v)->gauche + (v)->marge - (v)->decalage)
#include <math.h>
#include "vue.h"
#include "moteur.h"
#include "symboles.h"
#include "langue.h"
#include "image.h"

#define MARGE 8

extern struct Library *GadToolsBase;   /* ouverte par main.c, ou NULL : pas de barre d'adresse */
extern struct Library *DiskfontBase;   /* ouverte par main.c, ou NULL : la police de l'écran (S29) */

/* Le cadre au style de Rivage (18/12) : dessiné par Rivage UI (include/rivage, la révision du socle dans REVISION),
   en unités logiques de 640 × 256. Une seule vue : son échelle et l'édition du champ d'adresse sont gardées ici. */
static int vue_echelle = 1;
#define SCALE vue_echelle
#define DEPTH 8
#include "rivage_ui.h"
#include "rivage_crystal.h"
#if !RIVAGE_UI_HAS_SCROLL || !RIVAGE_UI_HAS_SCROLL_EXTENT
#error "Caravelle demande les barres de défilement de Rivage UI 0.98.3 publiée (rivage_scroll.h, ui_scroll_extent)"
#endif
#include "rivage_scroll.h"
#include "horizon.h"
static ULONG rvb_stylo(const struct Vue *v, LONG stylo);
static void horizon_disposer(struct Vue *v);
#include "alize.h"
static UiCrystal crystal;
/* Les barres de défilement (S69) : une par axe, et leur disposition dans la zone cliente. */
static UiScroll barre_v, barre_h;
static UiScrollLayout disposition;
static int glisse;                       /* un bouton de barre a été tenu depuis la dernière fois que la page a suivi */
static Gui ui;
static UiEdit edition;
enum { OUTILS = 5, OUTIL_PAS = UI_CRYSTAL_STEP, JAUGE = 80 };

static int taille(const char *t)
{
    int n = 0;
    while (t[n]) n++;
    return n;
}

/* Un écran en couleurs vraies, de plus de 8 plans : Rivage Horizon et les écrans RTG de 16 ou 32 bits (G3, S76).
   Classic et Studio (AGA, 8 plans) n'en sont pas. */
int vue_couleurs_vraies(const struct Screen *s)
{
    return GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH) > 8;
}

/* Un écran Rivage conforme, comme pour Beacon : 640 × 256·échelle, 8 plans, et quatre couleurs témoins de la
   palette Brume. Les stylos de l'écran ne sont ni pris ni changés. */
static int rivage_conforme(struct Screen *s, int echelle)
{
    static const UBYTE temoins[4][4] = {{78, 183, 194, 212}, {28, 10, 20, 41}, {232, 30, 30, 30}, {233, 212, 212, 212}};
    int k;
    if (s->Width != 640 || s->Height != 256 * echelle || s->RastPort.BitMap->Depth != 8) return 0;
    for (k = 0; k < 4; k++) {
        ULONG rgb[3];
        GetRGB32(s->ViewPort.ColorMap, temoins[k][0], 1, rgb);
        if (rgb[0] >> 24 != temoins[k][1] || rgb[1] >> 24 != temoins[k][2] || rgb[2] >> 24 != temoins[k][3]) return 0;
    }
    return 1;
}

/* --- Les outils et la bande d'état aux stylos de l'écran (S166), à côté du gadget d'adresse : écrans de 8 plans ou moins, ou mémoire courte. En pixels de
   la fenêtre. --- */
enum { BOUTON_L = 26, BOUTON_PAS = 28 };

/* Un cadre en relief, ou en creux, d'un pixel ; deux sur les côtés, comme les gadgets de GadTools en haute résolution. */
static void relief(const UWORD *s, Rect r, int creux, int fond)
{
    int haut = s[creux ? SHADOWPEN : SHINEPEN], bas = s[creux ? SHINEPEN : SHADOWPEN];
    gui_pixels(&ui, r.x, r.y, r.w, r.h, fond);
    gui_pixels(&ui, r.x, r.y, r.w, 1, haut);
    gui_pixels(&ui, r.x, r.y, 2, r.h, haut);
    gui_pixels(&ui, r.x + r.w - 2, r.y, 2, r.h, bas);
    gui_pixels(&ui, r.x, r.y + r.h - 1, r.w, 1, bas);
}

/* Un pictogramme de Rivage UI (rivage_tools.h), une rangée valant vue_echelle lignes. */
static void glyphe_poser(int x, int y, int glyphe, int stylo)
{
    int j, i, k;
    for (j = 0; j < UI_GLYPH_H; j++)
        for (i = 0; i < UI_GLYPH_W; i = k) {
            unsigned bits = ui_glyph_rows[glyphe][j];
            for (k = i + 1; k < UI_GLYPH_W && !(bits & (0x2000 >> k)) == !(bits & (0x2000 >> i)); k++) {}
            if (bits & (0x2000 >> i)) gui_pixels(&ui, x + i, y + j * vue_echelle, k - i, vue_echelle, stylo);
        }
}

static void bouton_dessiner(struct Vue *v, Rect r, int glyphe, int presse, int actif)
{
    const UWORD *s = v->boutons;
    int gx = r.x + (r.w - UI_GLYPH_W) / 2, gy = r.y + (r.h - UI_GLYPH_H * vue_echelle) / 2;
    presse = presse && actif;
    if (actif) relief(s, r, presse, s[presse ? FILLPEN : BACKGROUNDPEN]);
    else gui_pixels(&ui, r.x, r.y, r.w, r.h, s[BACKGROUNDPEN]);   /* rien à faire : à plat, comme sur Horizon */
    glyphe_poser(gx, gy, glyphe, s[presse ? FILLTEXTPEN : actif ? TEXTPEN : SHINEPEN]);
}

/* La jauge au bout de la bande d'état ; sans total connu, un segment qui avance. */
static void bouton_jauge(struct Vue *v)
{
    const UWORD *s = v->boutons;
    int h = 5 * vue_echelle, x = v->gauche + v->cadre_largeur - JAUGE - 8, l = JAUGE - 4, d = 0;
    Rect r = {(short)x, (short)(v->etat_haut + (v->etat_hauteur + 1 - h) / 2), JAUGE, (short)h};
    relief(s, r, 1, s[BACKGROUNDPEN]);
    if (!v->progres_total) return;
    if (v->progres_total > 0) l = ui_meter_width(l, v->progres, v->progres_total);
    else d = (int)((ULONG)v->progres * 6 % (ULONG)(l - 16)), l = 16;
    if (l > 0) gui_pixels(&ui, x + 2 + d, r.y + 1, l, h - 2, s[FILLPEN]);
}

static Rect outil_rect(const struct Vue *v, int id)
{
    if (v->rvb) return horizon_outil(id - VUE_OUTIL_PRECEDENT);
    if (v->boutons) return (Rect){(short)(v->gauche + 4 + BOUTON_PAS * (id - VUE_OUTIL_PRECEDENT)), (short)(v->fenetre->BorderTop + 2), BOUTON_L,
                                  (short)(v->haut - v->onglets_haut - v->fenetre->BorderTop - 4)};
    Rect r = {(short)(v->ui_x + 6 + OUTIL_PAS * (id - VUE_OUTIL_PRECEDENT)), v->ui_outils, UI_TOOL_W, UI_TOOL_H};
    return r;
}

static Rect champ_rect(const struct Vue *v)
{
    if (v->rvb) return horizon_champ();
    short x = (short)(v->ui_x + 6 + OUTIL_PAS * OUTILS + 4);
    Rect r = {x, v->ui_outils, (short)(v->gauche + v->cadre_largeur - 6 - x), UI_TOOL_H};
    return r;
}

/* Le bouton du menu : trois traits, que Rivage UI n'a pas parmi ses pictogrammes. */
static void menu_dessiner(struct Vue *v, Rect r, int presse)
{
    int k;
    if (v->boutons) {
        const UWORD *s = v->boutons;
        int y = r.y + (r.h - 8 * vue_echelle) / 2;
        relief(s, r, presse, s[presse ? FILLPEN : BACKGROUNDPEN]);
        for (k = 0; k < 3; k++) gui_pixels(&ui, r.x + (r.w - 14) / 2, y + 3 * k * vue_echelle, 14, vue_echelle, s[presse ? FILLTEXTPEN : TEXTPEN]);
        return;
    }
    ui_tool(&ui, r, UI_GLYPHS, presse, 1, 0);            /* un bouton vide */
    for (k = 0; k < 3; k++) gui_box(&ui, r.x + (r.w - 14) / 2, r.y + (r.h - 7) / 2 + 3 * k, 14, 1, 1);
}

static void outil_dessiner(struct Vue *v, int id)
{
    if (v->rvb) {                                    /* Horizon : la rangée entière, ses cartes et ses icônes */
        horizon_outils(v->outil_presse ? v->outil_presse - VUE_OUTIL_PRECEDENT + 1 : 0, v->peut_reculer,
                       v->peut_avancer, v->en_cours);
        return;
    }
    if (id == VUE_OUTIL_MENU) {
        menu_dessiner(v, outil_rect(v, id), v->outil_presse == id);
        return;
    }
    int glyphe = id == VUE_OUTIL_PRECEDENT ? UI_GLYPH_BACK : id == VUE_OUTIL_SUIVANT ? UI_GLYPH_FORWARD
                 : id == VUE_OUTIL_ACCUEIL ? UI_GLYPH_HOME : v->en_cours ? UI_GLYPH_STOP : UI_GLYPH_RELOAD;
    int actif = id == VUE_OUTIL_PRECEDENT ? v->peut_reculer : id == VUE_OUTIL_SUIVANT ? v->peut_avancer : 1;
    if (v->boutons) {
        bouton_dessiner(v, outil_rect(v, id), glyphe, v->outil_presse == id, actif);
        return;
    }
    ui_crystal_tool(&crystal, &ui, outil_rect(v, id), glyphe, v->outil_presse == id, actif, 0);
}

static void champ_dessiner(struct Vue *v)
{
    if (v->rvb) {
        horizon_champ_dessiner(&edition, v->saisie, v->saisie_active);
        return;
    }
    ui_crystal_field(&crystal, &ui, champ_rect(v), v->saisie, taille(v->saisie), v->saisie_active ? &edition : NULL);
}

/* L'onglet rang dans sa rangée, en pixels : tous de la même largeur, sans dépasser une largeur commode. */
static Rect onglet_rect(const struct Vue *v, int rang)
{
    int l = (v->cadre_largeur - 12 - 4 * (v->nb_onglets - 1)) / v->nb_onglets, large = v->rvb ? 240 : 176;
    if (l > large) l = large;
    Rect r = {(short)(v->gauche + 6 + (l + 4) * rang), (short)(v->haut - v->onglets_haut + 1), (short)l, (short)(v->onglets_haut - 1)};
    return r;
}

enum { CROIX = 10, CROIX_ZONE = 22 };                    /* le côté de la croix, et ce qui y répond au bout de l'onglet */

/* Une croix : carrée en vraies couleurs, où les pixels le sont ; ailleurs, une rangée vaut vue_echelle lignes. */
static void croix_dessiner(struct Vue *v, int x, int y, ULONG couleur)
{
    int k, n = v->rvb ? CROIX - 1 : CROIX / 2;
    for (k = 0; k < n; k++) {
        if (v->rvb) {
            horizon_remplir((Rect){(short)(x + k), (short)(y + k), 2, 1}, couleur);
            horizon_remplir((Rect){(short)(x + CROIX - 2 - k), (short)(y + k), 2, 1}, couleur);
        } else {
            gui_pixels(&ui, x + 2 * k, y + k * vue_echelle, 2, vue_echelle, (int)couleur);
            gui_pixels(&ui, x + CROIX - 2 - 2 * k, y + k * vue_echelle, 2, vue_echelle, (int)couleur);
        }
    }
}

/* La rangée d'onglets, dès le deuxième : un titre coupé à sa place et une croix ; celui qui est montré touche la page. */
static void onglets_dessiner(struct Vue *v)
{
    int k, n, haut = v->haut - v->onglets_haut;
    if (!v->onglets_haut) return;
    Rect rangee = {v->gauche, (short)haut, (short)(v->cadre_largeur - (v->horizon ? 2 * v->gauche : 0)), v->onglets_haut};   /* Horizon refuse ce qui dépasse */
    if (v->rvb) horizon_remplir(rangee, horizon_pixels()->paper);
    else {
        gui_pixels(&ui, rangee.x, haut, rangee.w, rangee.h, v->boutons ? v->boutons[BACKGROUNDPEN] : MIST_BASE);
        gui_pixels(&ui, rangee.x, v->haut - 1, rangee.w, 1, v->boutons ? v->boutons[SHADOWPEN] : 68);
    }
    for (k = 0; k < v->nb_onglets; k++) {
        Rect r = onglet_rect(v, k);
        int montre = k == v->onglet - 1, place = r.w - 8 - CROIX_ZONE, x = r.x + 8, croix = r.x + r.w - CROIX - 6;
        const char *t = v->onglets[k];
        if (v->rvb) {
            const UiHorizonSurface *s = horizon_pixels();
            horizon_remplir(r, montre ? 0xffffffUL : v->horizon ? s->soft : s->selected);     /* sur le Workbench, soft est la couleur d'une bande sombre */
            if (montre) horizon_remplir((Rect){r.x, r.y, r.w, 3}, s->accent);
            horizon_lettre(t, x, r.y + r.h / 2 + 1, place, s->title);
            croix_dessiner(v, croix, r.y + (r.h - CROIX) / 2 + 1, s->title);
        } else if (v->boutons) {
            int encre = v->boutons[montre ? FILLTEXTPEN : TEXTPEN];
            r.h--;
            relief(v->boutons, r, 0, v->boutons[montre ? FILLPEN : BACKGROUNDPEN]);
            for (n = taille(t); n > 0 && TextLength(ui.rp, (CONST_STRPTR)t, n) > place; n--) {}
            SetAPen(ui.rp, encre);
            Move(ui.rp, x, r.y + 2 + v->base);
            Text(ui.rp, (CONST_STRPTR)t, n);
            croix_dessiner(v, croix, r.y + (r.h - 5 * vue_echelle) / 2, (ULONG)encre);
        } else {
            int y = (haut + vue_echelle - 1) / vue_echelle + 2;
            gui_pixels(&ui, r.x, r.y, r.w, r.h - !montre, montre ? MIST_GLINT : MIST_CARD);
            gui_pixels(&ui, r.x, r.y, r.w, vue_echelle, montre ? gui_accent(&ui) : MIST_EDGE);
            gui_text(&ui, x, y, t, MIST_INK, place / 8);
            croix_dessiner(v, croix, (y + 1) * vue_echelle, MIST_INK);
        }
    }
    if (v->rvb) horizon_presenter(rangee);
}

/* La bande du haut : son fond, les outils et le champ, puis les onglets. */
static void cadre_dessiner(struct Vue *v)
{
    int id, bas = v->haut - v->onglets_haut;
    onglets_dessiner(v);
    if (v->rvb) {                                    /* le titre, la rangée d'outils et le champ */
        horizon_titre(v->titre[0] ? v->titre : "Caravelle");
        outil_dessiner(v, VUE_OUTIL_PRECEDENT);
        champ_dessiner(v);
        return;
    }
    if (v->boutons) {                                    /* le gadget d'adresse se redessine lui-même */
        gui_pixels(&ui, v->gauche, v->fenetre->BorderTop, 4 + BOUTON_PAS * OUTILS, bas - v->fenetre->BorderTop, v->boutons[BACKGROUNDPEN]);
        for (id = VUE_OUTIL_PRECEDENT; id <= VUE_OUTIL_MENU; id++) outil_dessiner(v, id);
        return;
    }
    gui_pixels(&ui, v->gauche, v->fenetre->BorderTop, v->cadre_largeur, bas - v->fenetre->BorderTop, MIST_BASE);
    gui_pixels(&ui, v->gauche, bas - 1, v->cadre_largeur, 1, 68);
    for (id = VUE_OUTIL_PRECEDENT; id <= VUE_OUTIL_MENU; id++) outil_dessiner(v, id);
    champ_dessiner(v);
}

/* La ligne logique du texte de la bande d'état, centrée dans sa hauteur. */
static int etat_ligne(const struct Vue *v)
{
    return (v->etat_haut + vue_echelle - 1) / vue_echelle + (v->etat_hauteur / vue_echelle - 8) / 2;
}

/* La jauge, à droite de la bande d'état : fait / total si un total est connu ; sans total (S68), le segment de
   ui_activity, dont seules les extrémités changent d'une phase à la suivante ; son emplacement au fond de la bande
   sinon. entiere : tout redessiner (la bande vient d'être repeinte, ou la jauge change de sorte). */
static void jauge_dessiner(struct Vue *v, int entiere)
{
    if (v->rvb) {                                    /* Horizon : la bande entière, texte, cadenas et jauge */
        horizon_etat(v->etat_texte, v->https, v->progres, v->progres_total, (int)v->progres);
        return;
    }
    int x = v->gauche + v->cadre_largeur - JAUGE - 12, y = etat_ligne(v) + 2;
    if (entiere) {
        gui_box(&ui, x - 3, y, JAUGE + 6, 4, 64);
        v->activite = -1;
    }
    if (v->progres_total > 0) ui_meter(&ui, x, y, JAUGE, v->progres, v->progres_total, 0);
    else if (v->progres_total < 0) v->activite = ui_activity(&ui, x, y, JAUGE, (unsigned)v->progres, v->activite);
}

/* Ouvre la police « nom/hauteur » : PROGDIR:Fonts/nom.font, sinon nom.font dans FONTS: (S29). */
static struct TextFont *ouvrir_police(const char *demande)
{
    char nom[96];
    struct TextAttr ta = {0};
    int i = 0, k, hauteur = 0;
    const char *chemins[2] = {"PROGDIR:Fonts/", ""};
    if (!demande || !DiskfontBase) return NULL;
    while (demande[i] && demande[i] != '/') i++;
    if (demande[i] != '/' || i == 0 || i > 40) return NULL;
    for (k = i + 1; demande[k] >= '0' && demande[k] <= '9'; k++) hauteur = hauteur * 10 + demande[k] - '0';
    if (!hauteur || demande[k]) return NULL;
    for (k = 0; k < 2; k++) {
        int n = 0, j;
        for (j = 0; chemins[k][j]; j++) nom[n++] = chemins[k][j];
        for (j = 0; j < i; j++) nom[n++] = demande[j];
        for (j = 0; ".font"[j]; j++) nom[n++] = ".font"[j];
        nom[n] = 0;
        ta.ta_Name = (STRPTR)nom;
        ta.ta_YSize = (UWORD)hauteur;
        struct TextFont *f = OpenDiskFont(&ta);
        if (f && f->tf_YSize == hauteur) return f;
        if (f) CloseFont(f);
    }
    return NULL;
}

/* RF85 : les lettres lissées de Rivage Horizon : PROGDIR:Fonts/lisses/CaravelleL0 à L11, chargées au premier besoin. */
static struct Lisse lisse;
static UBYTE *faces[2 * LISSE_FACES];                    /* puis les étendues (LISSE_ETENDUE) */

static const unsigned char *face_lire(void *ctx, int face, unsigned long *n)
{
    char nom[] = "PROGDIR:Fonts/lisses/CaravelleL00";
    BPTR f;
    LONG taille;
    (void)ctx;
    if (face >= LISSE_ETENDUE) nom[30] = 'X', face -= LISSE_ETENDUE;
    if (face >= 10) nom[31] = '1', nom[32] = (char)('0' + face - 10);
    else nom[31] = (char)('0' + face), nom[32] = 0;
    if (nom[30] == 'X') face += LISSE_FACES;
    if (!(f = Open((CONST_STRPTR)nom, MODE_OLDFILE))) return NULL;
    Seek(f, 0, OFFSET_END);
    taille = Seek(f, 0, OFFSET_BEGINNING);
    if (taille > 0 && taille < 400000 && (faces[face] = (UBYTE *)AllocVec(taille, MEMF_ANY)) &&
        Read(f, faces[face], taille) != taille) {
        FreeVec(faces[face]);
        faces[face] = NULL;
    }
    Close(f);
    *n = (unsigned long)taille;
    return faces[face];
}

static void *lisse_allouer(unsigned long n, void *ctx)
{
    (void)ctx;
    return AllocMem(n, MEMF_ANY);
}

static void lisse_liberer(void *p, unsigned long n, void *ctx)
{
    (void)ctx;
    FreeMem(p, n);
}

void vue_lettres_oublier(struct Vue *v)
{
    if (v->g && v->g->lisse && (lisse.nb > LISSE_SORTES * 3 / 4 || lisse.octets > 1500000UL)) lisse_vider(&lisse);
}

/* Un lien n'est souligné que s'il est choisi au clavier ; la couleur suffit à le distinguer (S17). */
static ULONG style_amiga(int style, int choisi)
{
    ULONG r = 0;
    if (style & STYLE_GRAS) r |= FSF_BOLD;
    if (style & STYLE_ITALIQUE) r |= FSF_ITALIC;
    if ((style & STYLE_SOULIGNE) || ((style & STYLE_LIEN) && choisi)) r |= FSF_UNDERLINED;
    return r;
}

/* La couleur des titres : rouge sombre sur un fond clair, orange clair sur un fond sombre ; la couleur du texte si
   l'écran n'en donne pas. */
static void couleur_titres(struct Vue *v, struct Screen *s)
{
    ULONG rgb[3];
    v->couleurs = s->ViewPort.ColorMap;
    GetRGB32(v->couleurs, v->fond, 1, rgb);
    ULONG lumiere = (rgb[0] >> 24) * 3 + (rgb[1] >> 24) * 6 + (rgb[2] >> 24);
    BOOL clair = lumiere > 1275;
    v->titre_obtenu = ObtainBestPen(v->couleurs, clair ? 0x99999999UL : 0xFFFFFFFFUL,
                                    clair ? 0x22222222UL : 0xAAAAAAAAUL, clair ? 0x11111111UL : 0x55555555UL,
                                    OBP_Precision, PRECISION_GUI, TAG_END);
    v->titre_stylo = v->titre_obtenu >= 0 ? (UBYTE)v->titre_obtenu : v->texte;
}

/* Les barres de défilement (S69) : celles de Rivage UI 0.98.3, dans la zone cliente, à la place des deux gadgets
   proportionnels de S58. Le coin entre les deux prend la surface du cadre ; une barre dont l'image n'est plus sûre
   (ouverture, rafraîchissement) est redessinée en entier à son prochain dessin. */
static void barres_effacer(struct Vue *v)
{
    if (v->rvb) {                                    /* le coin ; les rails en entier au prochain dessin */
        horizon_remplir(disposition.corner, horizon_pixels()->paper);
        horizon_presenter(disposition.corner);
        barre_v.painted = barre_h.painted = 0;
        return;
    }
    Rect c = disposition.corner;
    gui_pixels(&ui, c.x, c.y, c.w, c.h, v->barres_stylos ? v->barres_stylos[BACKGROUNDPEN] : MIST_BASE);
    barre_v.painted = barre_h.painted = 0;
}

/* Le total vertical, en pixels : la partie visible plus la butée de vue_defiler, arrondie à une ligne entière
   (vue_position_max), sans dépasser 2 147 483 647. */
static LONG barres_total(const struct Vue *v, LONG max_v)
{
    return max_v > 0x7FFFFFFFL - v->hauteur ? 0x7FFFFFFFL : v->hauteur + max_v;
}

/* Les barres redonnées : position (haut, gauche), partie visible, total et pas de chaque axe, en pixels. Pendant un
   glissement, la barre garde la place du pointeur. */
static void barres_regler(struct Vue *v, LONG max_v, LONG large, LONG haut, LONG gauche)
{
    if (v->rvb) {                                    /* les rails de 24 pixels d'Horizon, même modèle */
        horizon_barre_regler(&barre_v, disposition.vertical, UI_SCROLL_VERTICAL, (int)haut, v->hauteur, (int)barres_total(v, max_v), v->hligne);
        horizon_barre_regler(&barre_h, disposition.horizontal, UI_SCROLL_HORIZONTAL, (int)gauche, v->g->largeur, (int)large, 40);
        return;
    }
    ui_scroll_set(&barre_v, disposition.vertical, UI_SCROLL_VERTICAL, (int)haut, v->hauteur,
                  (int)barres_total(v, max_v), v->hligne);
    ui_scroll_set(&barre_h, disposition.horizontal, UI_SCROLL_HORIZONTAL, (int)gauche, v->g->largeur, (int)large,
                  40);                                   /* une flèche : le pas des touches ← et → (S57) */
}

/* Les deux barres, en entier après barres_effacer, sinon seulement ce qui a changé. */
static void barres_dessiner(struct Vue *v)
{
    if (v->rvb) {                                    /* force 1 : dessinées puis présentées ; 0 : ce qui change */
        int fv = !barre_v.painted, fh = !barre_h.painted;
        horizon_barre(&barre_v, fv);
        horizon_barre(&barre_h, fh);
        if (fv) horizon_presenter(barre_v.box);
        if (fh) horizon_presenter(barre_h.box);
        return;
    }
    ui_scroll_draw(&barre_v, &ui, v->barres_stylos, 0);
    ui_scroll_draw(&barre_h, &ui, v->barres_stylos, 0);
}

/* Fin de tout suivi (fermeture) : les ticks empruntés et le suivi de la souris rendus. */
static void barres_lacher(struct Vue *v)
{
    int tenue = barre_v.held || barre_h.held;
    ui_scroll_end(&barre_v, v->fenetre);
    ui_scroll_end(&barre_h, v->fenetre);
    if (tenue && !v->horizon) ReportMouse(FALSE, v->fenetre);   /* Horizon garde le sien */
}

/* RF62 : la police grasse d'une taille de CaravelleC (« CaravelleC/23 » : « CaravelleD/23 »), ou NULL. */
static struct TextFont *police_grasse(const char *nom)
{
    static const char maigre[] = "CaravelleC/";
    char gras[32];
    int k;
    if (!nom) return NULL;
    for (k = 0; maigre[k]; k++)
        if (nom[k] != maigre[k]) return NULL;
    for (k = 0; nom[k] && k < (int)sizeof(gras) - 1; k++) gras[k] = nom[k];
    gras[k] = 0;
    gras[9] = 'D';
    return ouvrir_police(gras);
}

static struct Hook champ_crochet;                        /* défini avec les champs */

/* Les barres de Rivage UI (S69) entre ce qui précède la page (l'adresse, les onglets) et la bande d'état : 18 colonnes à droite, 9 unités en bas. La page dans
   ce qu'elles laissent, en lignes entières ; le reste de sa hauteur prend le fond de la page. */
static void page_disposer(struct Vue *v)
{
    Rect zone = {v->gauche, v->haut, v->cadre_largeur, (short)(v->etat_haut - v->haut)};
    disposition = ui_scroll_layout(zone);
    v->largeur = disposition.page.w;
    v->page_hauteur = disposition.page.h;
    v->hauteur = v->page_hauteur / v->hligne * v->hligne;
}

BOOL vue_ouvrir(struct Vue *v, const struct Ecran *e, struct Gabarit *g, ULONG idcmp, const char *demande,
                const char *const *grandes)
{
    struct Screen *s = e->ecran;
    int t;
    v->police = ouvrir_police(demande);
    struct TextFont *police = v->police ? v->police : e->dri->dri_Font;
    for (t = 0; t < 4; t++)                              /* les grandes tailles (S43), la petite (RF7), le titre */
        v->grandes[t] = v->police && grandes && grandes[t] ? ouvrir_police(grandes[t]) : NULL;
    if (!v->grandes[3]) v->grandes[3] = v->grandes[1];   /* RF39 : sans sa police, le titre est très grand */
    v->grandes[4] = v->grandes[3];                       /* RF40 : le géant, le titre, sauf sous Horizon */
    v->grandes[5] = v->police && grandes && grandes[5] ? ouvrir_police(grandes[5]) : NULL;   /* RF61 */
    if (!v->grandes[5]) v->grandes[5] = v->grandes[1];   /* sans sa police, l'intertitre est très grand */
    for (t = 0; t < 4; t++) v->geantes[t] = NULL;
    for (t = 0; t < 7; t++) v->gras[t] = NULL;
    WORD dessus = s->BarHeight + 1;
    v->ligne_prete = 0;                                   /* avant tout échec : vue_fermer s'y fie */
    v->brouillon = NULL;
    v->brouillon_taille = 0;
    /* Rivage Horizon (G5, S78) : sa fenêtre si le bureau offre un service compatible ; sinon Intuition (L5). */
    v->horizon = 0;
    v->boutons = NULL;
    v->outil_presse = v->peut_reculer = v->peut_avancer = v->en_cours = v->https = 0;
    v->progres = v->progres_total = 0;
    v->onglets_haut = 0;
    v->fenetre = horizon_ouvrir(idcmp, s->Width * 9 / 10, s->Height - 44 - 150);   /* le Dock reste dégagé */
    v->rvb = v->horizon = v->fenetre != NULL;
    if (!v->horizon) v->fenetre = OpenWindowTags(NULL, WA_PubScreen, (ULONG)s, WA_Left, 0, WA_Top, dessus,
                                WA_Width, s->Width, WA_Height, s->Height - dessus, WA_Title, (ULONG)"Caravelle",
                                WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SmartRefresh, TRUE,
                                WA_Activate, TRUE, WA_IDCMP, idcmp, TAG_END);
    if (!v->fenetre) return FALSE;
    struct Window *f = v->fenetre;
    if (!v->horizon) v->rvb = horizon_dans(f);           /* un écran RTG : la page (S165) et le cadre (S166) en vraies couleurs */
    v->rp = f->RPort;
    /* Le texte préformaté garde la police de l'écran (S31) : une seule hauteur de ligne et une seule ligne de base
       pour les deux, assez pour le plus haut dessin au-dessus et au-dessous de la ligne de base. */
    struct TextFont *pre = e->dri->dri_Font;
    v->texte_police = police;
    v->pre_police = pre;
    SetFont(v->rp, pre);
    v->pre_styles = AskSoftStyle(v->rp);
    if (v->rvb && v->police && grandes && grandes[4]) {   /* RF40 : le géant, en quatre parties */
        char nom[64];
        const char *g = grandes[4], *barre = g;
        int n;
        while (*barre && *barre != '/') barre++;
        n = (int)(barre - g);
        if (n > 0 && n < 40 && *barre) {
            for (t = 0; t < 4; t++) {
                int k;
                for (k = 0; k < n; k++) nom[k] = g[k];
                nom[n] = (char)('1' + t);
                for (k = 0; barre[k] && n + 1 + k < (int)sizeof(nom) - 1; k++) nom[n + 1 + k] = barre[k];
                nom[n + 1 + k] = 0;
                v->geantes[t] = ouvrir_police(nom);
            }
        }
        if (v->geantes[0] && v->geantes[1] && v->geantes[2] && v->geantes[3]) v->grandes[4] = v->geantes[0];
        else
            for (t = 0; t < 4; t++) {
                if (v->geantes[t]) CloseFont(v->geantes[t]);
                v->geantes[t] = NULL;
            }
    }
    if (v->rvb && v->police)                             /* RF62 : le vrai gras de chaque taille */
        for (t = 0; t < 7; t++) v->gras[t] = police_grasse(!t ? demande : grandes ? grandes[t - 1] : NULL);
    for (t = 0; t < 6; t++)
        if (v->grandes[t]) {
            SetFont(v->rp, v->grandes[t]);
            v->grandes_styles[t] = AskSoftStyle(v->rp);
        }
    SetFont(v->rp, police);
    SetDrMd(v->rp, JAM1);
    v->styles = AskSoftStyle(v->rp);
    v->base = police->tf_Baseline > pre->tf_Baseline ? police->tf_Baseline : pre->tf_Baseline;
    WORD dessous = police->tf_YSize - police->tf_Baseline, dessous_pre = pre->tf_YSize - pre->tf_Baseline;
    int vraies = vue_couleurs_vraies(s);
    /* RF12 (au plus près de Chrome) : sur un écran en couleurs vraies, plus
       d'interligne ajouté (1,15 fois la police depuis G3, un pixel avant) ; une ligne a la hauteur de ses polices, ou
       celle que demande la page (RF11). */
    v->hligne = v->base + (dessous > dessous_pre ? dessous : dessous_pre) + (vraies ? 0 : 1);
    WORD interieur = 0;
    if (v->rvb) {                                        /* le cadre de Rivage UI 0.99, ou le nôtre (S166) : outils, champ, bande */
        vue_echelle = 1;                                 /* tout y est en pixels */
        v->rivage = 1;                                   /* la vue gère ses outils, son champ et sa bande */
        v->ui_police = NULL;
        v->gadgets = v->adresse = NULL;
        v->visuel = !v->horizon && GadToolsBase ? GetVisualInfo(s, TAG_END) : NULL;   /* un champ de page sans le moteur en arbre */
        v->saisie[0] = v->adresse_page[0] = 0;
        v->saisie_active = v->outil_presse = 0;
        v->peut_reculer = v->peut_avancer = v->en_cours = v->https = 0;
        v->progres = v->progres_total = 0;
        v->activite = v->bande = -1;
        ui_place(&edition, 0, 0, 0);
        edition.offset = 0;
        horizon_disposer(v);
        v->barres_stylos = NULL;
    } else {
    v->gauche = f->BorderLeft;
    v->cadre_largeur = f->Width - f->BorderLeft - f->BorderRight;
    interieur = f->Height - f->BorderTop - f->BorderBottom;
    /* Le cadre au style de Rivage (18/12), sur un écran conforme où Rivage.font s'ouvre à 8 × 8·échelle. */
    v->rivage = 0;
    v->ui_police = NULL;
    if (DiskfontBase && rivage_conforme(s, e->facteur)) {
        struct TextAttr ta = {(STRPTR)"Rivage.font", (UWORD)(8 * e->facteur), FS_NORMAL, FPF_DISKFONT};
        v->ui_police = OpenDiskFont(&ta);
        if (v->ui_police && (v->ui_police->tf_XSize != 8 || v->ui_police->tf_YSize != 8 * e->facteur)) {
            CloseFont(v->ui_police);
            v->ui_police = NULL;
        }
        v->rivage = v->ui_police != NULL;
    }
    /* La barre d'adresse, en haut de la fenêtre (étape « Interface utilisable », I1). */
    WORD barre = 0;
    v->gadgets = v->adresse = NULL;
    v->visuel = GadToolsBase ? GetVisualInfo(s, TAG_END) : NULL;
    /* Rivage UI dessine dans une copie du RastPort de la fenêtre : les barres de défilement partout (S69), le cadre
       sur un écran Rivage. Une unité verticale y vaut facteur lignes. */
    vue_echelle = e->facteur;
    v->ui_rp = *f->RPort;
    SetDrMd(&v->ui_rp, JAM1);
    ui.rp = &v->ui_rp;
    ui.warm = ui.flat = 0;
    if (v->rivage) {
        /* Les outils et le champ de Rivage UI, dessinés par la vue : la même hauteur que la barre d'adresse de
           GadTools (la page ne bouge pas), ou plus si les outils (14 unités et leurs marges) ne tiennent pas. */
        ui_crystal_open(&crystal);
        SetWindowTitles(f, (CONST_STRPTR)~0, (CONST_STRPTR)"Rivage  /  Caravelle");
        SetFont(&v->ui_rp, v->ui_police);
        barre = police->tf_YSize + 10;
        if (barre < (UI_TOOL_H + 4) * vue_echelle) barre = (UI_TOOL_H + 4) * vue_echelle;
        v->ui_x = f->BorderLeft;
        v->ui_outils = (WORD)((f->BorderTop + vue_echelle - 1) / vue_echelle + (barre / vue_echelle - UI_TOOL_H) / 2);
        v->saisie[0] = v->adresse_page[0] = 0;
        v->saisie_active = v->outil_presse = 0;
        v->peut_reculer = v->peut_avancer = v->en_cours = v->https = 0;
        v->progres = v->progres_total = 0;
        v->activite = v->bande = -1;
        ui_place(&edition, 0, 0, 0);
        edition.offset = 0;
    } else if (v->visuel) {
        struct NewGadget ng = {0};
        struct Gadget *g = CreateContext(&v->gadgets);
        int bords = 4 + BOUTON_PAS * OUTILS + 4;
        ng.ng_LeftEdge = f->BorderLeft + bords;
        ng.ng_TopEdge = f->BorderTop + 2;
        ng.ng_Width = v->cadre_largeur - bords - 4;
        ng.ng_Height = police->tf_YSize + 6;
        ng.ng_TextAttr = s->Font;
        ng.ng_VisualInfo = v->visuel;
        ng.ng_GadgetID = VUE_ID_ADRESSE;
        if (g) v->adresse = CreateGadget(STRING_KIND, g, &ng, GTST_MaxChars, VUE_ADRESSE_MAX,
                                               GTST_EditHook, (ULONG)&champ_crochet, TAG_END);
        if (v->adresse) {
            AddGList(f, v->gadgets, -1, -1, NULL);
            RefreshGList(v->gadgets, f, NULL, -1);
            GT_RefreshWindow(f, NULL);
            barre = ng.ng_Height + 4;
            v->boutons = e->dri->dri_Pens;
        }
    }
    v->haut = f->BorderTop + barre;
    interieur -= barre;
    v->etat_hauteur = v->hligne + 2;
    if (v->rivage && v->etat_hauteur < 12 * vue_echelle) v->etat_hauteur = 12 * vue_echelle;   /* la bande de Rivage */
    v->etat_haut = v->haut + interieur - v->etat_hauteur;
    page_disposer(v);
    v->barres_stylos = v->rivage ? NULL : e->dri->dri_Pens;
    }
    barre_v = barre_h = (UiScroll){0};
    glisse = 0;
    v->marge = MARGE;
    v->defilement = 0;
    v->texte = (UBYTE)e->dri->dri_Pens[TEXTPEN];
    v->fond = (UBYTE)e->dri->dri_Pens[BACKGROUNDPEN];
    v->lien = (UBYTE)e->dri->dri_Pens[HIGHLIGHTTEXTPEN];
    v->trait = (UBYTE)e->dri->dri_Pens[SHADOWPEN];
    v->choix_fond = (UBYTE)e->dri->dri_Pens[FILLPEN];
    v->choix_texte = (UBYTE)e->dri->dri_Pens[FILLTEXTPEN];
    v->champ_fond = (UBYTE)e->dri->dri_Pens[SHINEPEN];
    v->champ_liste = v->champ_gadget = NULL;
    v->champ_lien = 0;
    couleur_titres(v, s);
    v->etat_texte[0] = 0;
    if (v->rvb) {                                        /* les couleurs de ses stylos, peintes en RVB */
        v->h_teintes[0] = rvb_stylo(v, v->fond);
        v->h_teintes[1] = rvb_stylo(v, v->texte);
        v->h_teintes[2] = rvb_stylo(v, v->lien);
        v->h_teintes[3] = rvb_stylo(v, v->titre_stylo);
        v->h_teintes[4] = rvb_stylo(v, v->trait);
        v->h_teintes[5] = rvb_stylo(v, v->choix_fond);
        v->h_teintes[6] = rvb_stylo(v, v->choix_texte);
        v->h_teintes[7] = rvb_stylo(v, v->champ_fond);
    }
    v->images = NULL;
    v->nb_images = 0;
    v->nb_stylos_images = 0;
    v->images_servies = 0;
    v->nb_stylos_page = 0;
    v->lien_choisi = 0;
    v->couleurs_page = 0;
    v->palette = NULL;
    vue_couleurs_oublier(v);
    v->g = g;
    v->titre[0] = 0;

    /* Le gabarit : la chasse de chaque caractère dans chaque style, mesurée avec la police de la fenêtre. */
    int st, c;
    g->largeur = v->largeur - 2 * v->marge;
    g->hauteur_ligne = v->hligne;
    for (t = 0; t < MEP_TAILLES; t++) {                  /* la hauteur de ligne de chaque taille (S43) */
        struct TextFont *gr = t ? v->grandes[t - 1] : NULL;
        g->ligne_taille[t] = gr ? gr->tf_YSize + (vraies ? 0 : 1) : v->hligne;
        /* RF12 : le texte normal, sa propre police (le préformaté et les lignes vides gardent hauteur_ligne) */
        if (!t && vraies) g->ligne_taille[0] = police->tf_YSize;
    }
    g->hauteur_pixel = e->facteur == 1 ? 2 : 1;      /* écran non entrelacé : pixels deux fois plus hauts (S21) */
    g->interligne_css = vraies;                      /* RF11 : le line-height de Chrome sur Horizon */
    for (st = 0; st < MEP_TABLES; st++) {
        /* 0 à 3 : la police de la page ; 4 à 7 : celle de l'écran (S31) ; 8 à 11 et 12 à 15 : les grandes tailles,
           ou la police de la page si elles manquent (S43) ; 16 à 19 : la petite (RF7) ; 20 à 23 : le titre (RF39) ;
           24 à 27 : le géant (RF40), chaque caractère dans sa partie. */
        int taille = st < 8 ? 0 : (st - 4) / 4;
        struct TextFont *grande = taille ? v->grandes[taille - 1] : NULL;
        /* RF62 : le gras, dans sa police (st 0 à 3 : le texte courant ; le préformaté et le géant n'en ont pas) */
        struct TextFont *gras = (st & STYLE_GRAS) && (st < 4 || taille) ? v->gras[taille] : NULL;
        SetFont(v->rp, gras ? gras : grande ? grande : (st & 4) && !taille ? v->pre_police : v->texte_police);
        SetSoftStyle(v->rp, style_amiga(gras ? st & 3 & ~STYLE_GRAS : st & 3, 0),
                     grande ? v->grandes_styles[taille - 1] : (st & 4) && !taille ? v->pre_styles : v->styles);
        for (c = 0; c < 256; c++) {
            UBYTE ch = (UBYTE)c;
            WORD w = TextLength(v->rp, (CONST_STRPTR)&ch, 1);
            g->chasse[st][c] = (unsigned char)(w < 0 ? 0 : (w > 255 ? 255 : w));
        }
    }
    g->lisse = NULL;                                     /* RF85 : avec les polices de Caravelle, pas une police demandée */
    if (v->rvb && v->police && demande && demande[0] == 'C' && demande[9] == 'C' && demande[10] == '/' &&
        lisse_ouvrir(&lisse, face_lire, lisse_allouer, lisse_liberer, NULL))
    {
        g->lisse = &lisse;
        v->marge = 0;                                    /* RF91 : la marge est celle de <body> */
        g->largeur = v->largeur;
    }
    gabarit_symboles(g);                                 /* RF2 : les symboles dessinés, à la chasse du « 0 » */
    SetFont(v->rp, v->texte_police);
    SetSoftStyle(v->rp, 0, v->styles);
    if (v->rvb) {                                        /* le cadre, la zone vide, les rails, la bande */
        Rect zone = {v->gauche, v->haut, v->largeur, v->page_hauteur};
        if (!v->horizon) horizon_lettres(g, v->pre_police);
        cadre_dessiner(v);
        horizon_remplir(zone, v->h_teintes[0]);
        horizon_presenter(zone);
        jauge_dessiner(v, 1);
        barres_effacer(v);
        barres_regler(v, 0, 0, 0, 0);
        barres_dessiner(v);
        return TRUE;
    }
    SetAPen(v->rp, v->fond);
    RectFill(v->rp, v->gauche, v->haut, v->gauche + v->largeur - 1, v->haut + interieur - 1);
    if (v->rivage || v->boutons) cadre_dessiner(v);
    barres_effacer(v);                                   /* les barres, vides avant la première page (S69) */
    barres_regler(v, 0, 0, 0, 0);
    barres_dessiner(v);
    return TRUE;
}

void vue_fermer(struct Vue *v)
{
    int fl;
    FreeVec(v->choisies);
    v->choisies = NULL;
    v->choisi = 0;
    if (v->g && v->g->lisse) {                           /* RF85 */
        lisse_vider(&lisse);
    }
    for (fl = 0; fl < 2 * LISSE_FACES; fl++) {
        if (faces[fl]) FreeVec(faces[fl]);
        faces[fl] = NULL;
    }
    if (v->fenetre && v->titre_obtenu >= 0) ReleasePen(v->couleurs, (ULONG)v->titre_obtenu);
    v->titre_obtenu = -1;
    if (v->fenetre) {
        int k;
        for (k = 0; k < v->nb_stylos_images; k++) ReleasePen(v->couleurs, (ULONG)v->stylos_images[k]);
        for (k = 0; k < v->nb_stylos_page; k++) ReleasePen(v->couleurs, (ULONG)v->stylos_page[k]);
    }
    v->nb_stylos_images = 0;
    v->nb_stylos_page = 0;
    if (v->ligne_prete) {
        int k;
        for (k = 0; k < v->ligne_bm.Depth; k++)
            if (v->ligne_bm.Planes[k]) FreeRaster(v->ligne_bm.Planes[k], v->ligne_largeur, 1);
        v->ligne_prete = 0;
    }
    if (v->brouillon) FreeVec(v->brouillon);
    v->brouillon = NULL;
    v->brouillon_taille = 0;
    vue_champ_fermer(v);
    if (v->fenetre) barres_lacher(v);                /* une barre tenue rend la souris et les ticks (S69) */
    if (v->fenetre && v->adresse) RemoveGList(v->fenetre, v->gadgets, -1);
    if (v->fenetre && v->rvb) horizon_fermer();          /* Rivage UI ferme sa fenêtre (G5) */
    if (v->fenetre && !v->horizon) CloseWindow(v->fenetre);
    v->horizon = v->rvb = 0;
    if (v->police) CloseFont(v->police);
    v->police = NULL;
    ui_crystal_close(&crystal);
    if (v->ui_police) CloseFont(v->ui_police);
    v->ui_police = NULL;
    v->rivage = 0;
    {                                                    /* RF40 : le géant, ses parties (grandes[4] n'est à lui) */
        int q;
        for (q = 0; q < 4; q++) {
            if (v->geantes[q]) CloseFont(v->geantes[q]);
            v->geantes[q] = NULL;
        }
    }
    {                                                    /* RF62 : le vrai gras */
        int q;
        for (q = 0; q < 7; q++) {
            if (v->gras[q]) CloseFont(v->gras[q]);
            v->gras[q] = NULL;
        }
    }
    v->grandes[4] = NULL;
    if (v->grandes[5] && v->grandes[5] != v->grandes[1]) CloseFont(v->grandes[5]);   /* RF61 : pas deux fois */
    v->grandes[5] = NULL;
    if (v->grandes[3] && v->grandes[3] != v->grandes[1]) CloseFont(v->grandes[3]);   /* RF39 : pas deux fois */
    if (v->grandes[0]) CloseFont(v->grandes[0]);
    if (v->grandes[1]) CloseFont(v->grandes[1]);
    if (v->grandes[2]) CloseFont(v->grandes[2]);
    v->grandes[0] = v->grandes[1] = v->grandes[2] = v->grandes[3] = NULL;
    if (v->gadgets) FreeGadgets(v->gadgets);
    if (v->visuel) FreeVisualInfo(v->visuel);
    v->fenetre = NULL;
    v->gadgets = v->adresse = NULL;
    v->visuel = NULL;
}

static void copier_adresse(char *d, const char *t)
{
    int k;
    for (k = 0; t[k] && k < VUE_ADRESSE_MAX; k++) d[k] = t[k];
    d[k] = 0;
}

void vue_adresse(struct Vue *v, const char *texte)
{
    if (v->rivage) {                                     /* le champ de Rivage UI garde ce qu'on y tape */
        copier_adresse(v->adresse_page, texte);
        if (!v->saisie_active) {
            copier_adresse(v->saisie, texte);
            champ_dessiner(v);
        }
        return;
    }
    if (v->adresse) GT_SetGadgetAttrs(v->adresse, v->fenetre, NULL, GTST_String, (ULONG)texte, TAG_END);
}

/* Ctrl-L : le champ prend le clavier, tout son texte choisi (ce qu'on tape le remplace, comme le champ vidé de
   GadTools). */
void vue_activer_adresse(struct Vue *v)
{
    if (v->rivage) {
        v->saisie_active = 1;
        edition.anchor = 0;
        edition.cursor = taille(v->saisie);
        champ_dessiner(v);
        return;
    }
    if (!v->adresse) return;
    GT_SetGadgetAttrs(v->adresse, v->fenetre, NULL, GTST_String, (ULONG)"", TAG_END);
    ActivateGadget(v->adresse, v->fenetre, NULL);
}

const char *vue_texte_adresse(const struct Vue *v)
{
    if (v->rivage) return v->saisie;
    return v->adresse ? (const char *)((struct StringInfo *)v->adresse->SpecialInfo)->Buffer : "";
}

int vue_outil_x(const struct Vue *v, int id)
{
    return v->rivage || v->boutons ? outil_rect(v, id).x : v->gauche;
}

int vue_outil_a(const struct Vue *v, WORD x, WORD y)
{
    int id, ly = v->boutons ? y : widget_y(y);
    if (!v->rivage && !v->boutons) return 0;
    for (id = VUE_OUTIL_PRECEDENT; id <= VUE_OUTIL_MENU; id++)
        if (inside(outil_rect(v, id), x, ly)) return id;
    return !v->boutons && inside(champ_rect(v), x, ly) ? VUE_OUTIL_CHAMP : 0;
}

void vue_outil_presser(struct Vue *v, int id)
{
    int avant = v->outil_presse;
    if ((!v->rivage && !v->boutons) || avant == id) return;
    v->outil_presse = id;
    if (avant) outil_dessiner(v, avant);
    if (id) outil_dessiner(v, id);
}

void vue_outils(struct Vue *v, int peut_reculer, int peut_avancer, int en_cours)
{
    int r = v->peut_reculer != peut_reculer, a = v->peut_avancer != peut_avancer, c = v->en_cours != en_cours;
    v->peut_reculer = peut_reculer;
    v->peut_avancer = peut_avancer;
    v->en_cours = en_cours;
    if (!v->rivage && !v->boutons) return;
    if (r) outil_dessiner(v, VUE_OUTIL_PRECEDENT);
    if (a) outil_dessiner(v, VUE_OUTIL_SUIVANT);
    if (c) outil_dessiner(v, VUE_OUTIL_RECHARGER);
}

void vue_adresse_clic(struct Vue *v, WORD x)
{
    if (!v->rivage) return;
    v->saisie_active = 1;
    if (v->rvb) horizon_champ_pointer(&edition, v->saisie, x);
    else ui_crystal_point(&crystal, champ_rect(v), &edition, x, taille(v->saisie));
    champ_dessiner(v);
}

void vue_adresse_quitter(struct Vue *v)
{
    if (!v->rivage || !v->saisie_active) return;
    v->saisie_active = 0;
    copier_adresse(v->saisie, v->adresse_page);
    champ_dessiner(v);
}

int vue_adresse_touche(struct Vue *v, ULONG classe, UWORD code, UWORD qualif)
{
    int n = taille(v->saisie);
    if (!v->rivage || !v->saisie_active) return VUE_SAISIE_NON;
    if (classe == IDCMP_RAWKEY) {                        /* ← et → : le curseur ; avec Maj, le choix s'étend */
        if (code != 0x4F && code != 0x4E) return VUE_SAISIE_NON;
        ui_move(&edition, n, code == 0x4E, (qualif & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0);
        if (v->rvb) champ_dessiner(v);
        else ui_field(&ui, ui_crystal_entry(&crystal, champ_rect(v)), v->saisie, n, &edition);
        return VUE_SAISIE_GARDEE;
    }
    if (code == 13) {                                    /* Entrée : l'adresse tapée ; le champ rend le clavier */
        v->saisie_active = 0;
        champ_dessiner(v);
        return VUE_SAISIE_ALLER;
    }
    if (code == 27 || code == 9) {                       /* Échap, Tab : l'adresse de la page revient */
        vue_adresse_quitter(v);
        return VUE_SAISIE_FINIE;
    }
    if (code == 15) {                                    /* Ctrl-O (S167) : pour la fenêtre */
        vue_adresse_quitter(v);
        return VUE_SAISIE_NON;
    }
    if (code == 12) code = 1;                            /* Ctrl-L dans le champ : tout choisir */
    if (ui_edit(&edition, v->saisie, n, VUE_ADRESSE_MAX, code) != UI_IGNORED) {
        if (v->rvb) champ_dessiner(v);
        else ui_field(&ui, ui_crystal_entry(&crystal, champ_rect(v)), v->saisie, taille(v->saisie), &edition);
    }
    return VUE_SAISIE_GARDEE;
}

void vue_cadre(struct Vue *v)
{
    if (v->rivage || v->boutons) cadre_dessiner(v);
    v->bande = -1;                                       /* et la bande d'état, au prochain vue_etat (S68) */
    barres_effacer(v);                                   /* et les barres, en entier au prochain dessin (S69) */
}

void vue_securite(struct Vue *v, int https)
{
    v->https = https;
}

void vue_progres(struct Vue *v, LONG fait, LONG total)
{
    /* Une autre sorte de jauge (sans, à total, sans total connu) : tout redessiner ; sinon, ce qui change. */
    int sorte = (total > 0) - (total < 0) != (v->progres_total > 0) - (v->progres_total < 0);
    if (v->progres == fait && v->progres_total == total) return;
    v->progres = fait;
    v->progres_total = total;
    if (v->rivage) jauge_dessiner(v, sorte);
    else if (v->boutons) bouton_jauge(v);
}

void vue_fond_rvb(const struct Vue *v, unsigned char *rvb)
{
    ULONG c[3];
    GetRGB32(v->couleurs, v->fond, 1, c);
    rvb[0] = (unsigned char)(c[0] >> 24);
    rvb[1] = (unsigned char)(c[1] >> 24);
    rvb[2] = (unsigned char)(c[2] >> 24);
}

void vue_fond_image(const struct Vue *v, const struct Page *p, unsigned numero, unsigned char *rvb)
{
    const struct ImagePage *im = p && numero ? page_image(p, numero) : NULL;
    ULONG c;
    long k;
    if (!v->rvb) {
        vue_fond_rvb(v, rvb);
        return;
    }
    c = v->h_teintes[0];                                 /* comme couleur_page dans core/peinture.c */
    if (v->couleurs_page && p && (k = page_fond_couleur(p, page_fond(p))) > 0 && k < PAGE_COULEURS && page_couleur(p, (int)k) >= 0)
        c = (ULONG)page_couleur(p, (int)k);
    if (v->couleurs_page && im && im->fond && page_couleur(p, im->fond) >= 0)   /* RF57 : le fond de son bloc */
        c = (ULONG)page_couleur(p, im->fond);
    rvb[0] = (unsigned char)(c >> 16);
    rvb[1] = (unsigned char)(c >> 8);
    rvb[2] = (unsigned char)c;
    if (v->couleurs_page && im && im->sur) {             /* RF81 : la couleur moyenne de l'image qui est derrière */
        const struct FondImage *f = page_fond_image(p, im->sur);
        const struct ImagePage *fi = f && f->numero ? page_image(p, f->numero) : NULL;
        if (fi && v->images && f->numero <= v->nb_images && v->images[f->numero - 1].pixels)
            peinture_moyenne(v->images[f->numero - 1].pixels, IMAGE_RANGEE_RVB(fi->largeur), fi->largeur, fi->hauteur, rvb);
    }
}

/* --- La vue décrite pour les essais (SORTIE.vue, sonde S77) : de quoi peindre la page sur le PC exactement comme
   graphics.library l'a dessinée ici (core/peinture.h). --- */
struct Decrire {
    void (*ecrire)(void *, const char *, int);
    void *ctx;
    char ligne[96];
    int n;
};

static void d_texte(struct Decrire *d, const char *t)
{
    while (*t && d->n < (int)sizeof(d->ligne) - 1) d->ligne[d->n++] = *t++;
}

static void d_nombre(struct Decrire *d, long x)
{
    char t[12];
    int k = 0;
    unsigned long u = x < 0 ? (unsigned long)-x : (unsigned long)x;
    if (x < 0) d_texte(d, "-");
    do t[k++] = (char)('0' + u % 10); while ((u /= 10) && k < 11);
    while (k--) {
        char c[2] = {t[k], 0};
        d_texte(d, c);
    }
}

static void d_fin(struct Decrire *d)
{
    d->ligne[d->n++] = '\n';
    d->ecrire(d->ctx, d->ligne, d->n);
    d->n = 0;
}

static void d_stylo(struct Decrire *d, const struct Vue *v, const char *nom, LONG stylo)
{
    ULONG c[3];
    GetRGB32(v->couleurs, (ULONG)stylo, 1, c);
    d_texte(d, nom);
    d_texte(d, " ");
    d_nombre(d, (long)(c[0] >> 24));
    d_texte(d, " ");
    d_nombre(d, (long)(c[1] >> 24));
    d_texte(d, " ");
    d_nombre(d, (long)(c[2] >> 24));
    d_fin(d);
}

static void d_rvb(struct Decrire *d, const char *nom, ULONG c)
{
    d_texte(d, nom);
    d_texte(d, " ");
    d_nombre(d, (long)(c >> 16 & 255));
    d_texte(d, " ");
    d_nombre(d, (long)(c >> 8 & 255));
    d_texte(d, " ");
    d_nombre(d, (long)(c & 255));
    d_fin(d);
}

static void d_police(struct Decrire *d, const char *role, const struct TextFont *f)
{
    if (!f) return;
    const char *nom = f->tf_Message.mn_Node.ln_Name;
    int k = 0;
    d_texte(d, "POLICE ");
    d_texte(d, role);
    d_texte(d, " ");
    while (nom && nom[k] && !(nom[k] == '.' && nom[k + 1] == 'f')) {
        char c[2] = {nom[k++], 0};
        d_texte(d, c);
    }
    d_texte(d, "/");
    d_nombre(d, f->tf_YSize);
    d_fin(d);
}

void vue_decrire(const struct Vue *v, const struct Page *p, void (*ecrire)(void *, const char *, int), void *ctx)
{
    static struct Decrire d;
    static const char *const champs[] = {"ZONE", "MARGE", "BASE", "HLIGNE", "DEFILEMENT", "DECALAGE",
                                         "COULEURS_PAGE", "LIEN_CHOISI"};
    long valeurs[8];
    unsigned k;
    int i;
    d.ecrire = ecrire;
    d.ctx = ctx;
    d.n = 0;
    d_texte(&d, "CARAVELLE-VUE 1");
    d_fin(&d);
    d_texte(&d, champs[0]);                              /* la zone de la page, en pixels de l'écran */
    d_texte(&d, " ");
    d_nombre(&d, v->fenetre->LeftEdge + v->gauche);
    d_texte(&d, " ");
    d_nombre(&d, v->fenetre->TopEdge + v->haut);
    d_texte(&d, " ");
    d_nombre(&d, v->largeur);
    d_texte(&d, " ");
    d_nombre(&d, v->hauteur);
    d_texte(&d, " ");
    d_nombre(&d, v->page_hauteur);
    d_fin(&d);
    valeurs[1] = v->marge;
    valeurs[2] = v->base;
    valeurs[3] = v->hligne;
    valeurs[4] = v->defilement;
    valeurs[5] = v->decalage;
    valeurs[6] = v->couleurs_page;
    valeurs[7] = (long)v->lien_choisi;
    for (i = 1; i < 8; i++) {
        d_texte(&d, champs[i]);
        d_texte(&d, " ");
        d_nombre(&d, valeurs[i]);
        d_fin(&d);
    }
    d_police(&d, "TEXTE", v->texte_police);
    d_police(&d, "PRE", v->pre_police);
    d_police(&d, "GRANDE1", v->grandes[0]);
    d_police(&d, "GRANDE2", v->grandes[1]);
    d_police(&d, "PETITE", v->grandes[2]);
    d_police(&d, "GRANDE3", v->grandes[3]);              /* RF39 : le titre */
    {                                                    /* RF62 : le vrai gras */
        static const char *const roles[7] = {"GRAS0", "GRAS1", "GRAS2", "GRAS3", "GRAS4", "GRAS5", "GRAS6"};
        int q;
        for (q = 0; q < 7; q++) d_police(&d, roles[q], v->gras[q]);
    }
    d_police(&d, "GRANDE4", v->grandes[5]);              /* RF61 : l'intertitre */
    if (v->geantes[0] && v->grandes[4] == v->geantes[0]) {   /* RF40 : le géant, ses quatre parties */
        d_police(&d, "GEANTE1", v->geantes[0]);
        d_police(&d, "GEANTE2", v->geantes[1]);
        d_police(&d, "GEANTE3", v->geantes[2]);
        d_police(&d, "GEANTE4", v->geantes[3]);
    }
    if (v->rvb) {                                        /* les couleurs peintes, exactes (S78) */
        static const char *const noms[8] = {"TEINTE FOND", "TEINTE ENCRE", "TEINTE LIEN", "TEINTE TITRE",
                                            "TEINTE TRAIT", "TEINTE CHOIX_FOND", "TEINTE CHOIX_TEXTE",
                                            "TEINTE CHAMP_FOND"};
        unsigned char f[3];
        for (i = 0; i < 8; i++) d_rvb(&d, noms[i], v->h_teintes[i]);
        vue_fond_image(v, p, 0, f);                      /* sous les pixels transparents des images (S81) */
        d_rvb(&d, "FOND_IMAGES", ((ULONG)f[0] << 16) | ((ULONG)f[1] << 8) | f[2]);
        for (i = 1; p && v->couleurs_page && i < PAGE_COULEURS; i++)
            if (page_couleur(p, i) >= 0) {
                d_texte(&d, "COULEUR ");
                d_nombre(&d, i);
                d_rvb(&d, "", (ULONG)page_couleur(p, i));
            }
    } else {
    d_stylo(&d, v, "TEINTE FOND", v->fond);
    d_stylo(&d, v, "TEINTE ENCRE", v->texte);
    d_stylo(&d, v, "TEINTE LIEN", v->lien);
    d_stylo(&d, v, "TEINTE TITRE", v->titre_stylo);
    d_stylo(&d, v, "TEINTE TRAIT", v->trait);
    d_stylo(&d, v, "TEINTE CHOIX_FOND", v->choix_fond);
    d_stylo(&d, v, "TEINTE CHOIX_TEXTE", v->choix_texte);
    d_stylo(&d, v, "TEINTE CHAMP_FOND", v->champ_fond);
    for (i = 1; i < PAGE_COULEURS; i++)                  /* les couleurs de la page telles que dessinées */
        if (v->stylo_couleur[i] >= 0) {
            d_texte(&d, "COULEUR ");
            d_nombre(&d, i);
            d_stylo(&d, v, "", v->stylo_couleur[i]);
        }
    }
    for (k = 0; v->images && k < v->nb_images; k++) {
        d_texte(&d, "IMAGE ");
        d_nombre(&d, (long)k + 1);
        d_texte(&d, " ");
        d_nombre(&d, v->images[k].etat == IMAGE_PRETE ? 1 : v->images[k].etat == IMAGE_ECHEC ? 2 : 0);
        d_fin(&d);
    }
}

/* Oublie les stylos des couleurs de la page et rend ceux obtenus pour elle (S35). */
void vue_couleurs_oublier(struct Vue *v)
{
    int i;
    for (i = 0; i < PAGE_COULEURS; i++) v->stylo_couleur[i] = -1;
    for (i = 0; i < v->nb_stylos_page; i++) ReleasePen(v->couleurs, (ULONG)v->stylos_page[i]);
    v->nb_stylos_page = 0;
}

void vue_couleurs(struct Vue *v, int page, struct Palette *palette)
{
    v->couleurs_page = page;
    v->palette = palette;
    vue_couleurs_oublier(v);
}

/* Une composante sRVB (0 à 255) en lumière linéaire, puis la fonction de CIELAB. */
static double lineaire(int c)
{
    double x = c / 255.0;
    return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4);
}

static double f_lab(double t)
{
    return t > 216.0 / 24389.0 ? pow(t, 1.0 / 3.0) : (24389.0 / 27.0 * t + 16.0) / 116.0;
}

static void lab(int r, int g, int b, double *l)
{
    double R = lineaire(r), G = lineaire(g), B = lineaire(b);
    double fx = f_lab((0.4124 * R + 0.3576 * G + 0.1805 * B) / 0.95047), fy = f_lab(0.2126 * R + 0.7152 * G + 0.0722 * B);
    double fz = f_lab((0.0193 * R + 0.1192 * G + 0.9505 * B) / 1.08883);
    l[0] = 116.0 * fy - 16.0;
    l[1] = 500.0 * (fx - fy);
    l[2] = 200.0 * (fy - fz);
}

/* L'écart visible entre deux couleurs : ΔE CIE76 ; à 2,3 près, l'œil ne les distingue pas (S35). */
#define ECART_VISIBLE 2.3
static double ecart(int r, int g, int b, const UBYTE *autre)
{
    double a[3], c[3];
    lab(r, g, b, a);
    lab(autre[0], autre[1], autre[2], c);
    return sqrt((a[0] - c[0]) * (a[0] - c[0]) + (a[1] - c[1]) * (a[1] - c[1]) + (a[2] - c[2]) * (a[2] - c[2]));
}

/* Le stylo d'une couleur de la page (S26), au premier dessin qui l'emploie : le plus proche de la palette des images
   ou des stylos déjà obtenus pour la page ; s'il est à un écart visible, un stylo libre à la couleur exacte (S35),
   tant qu'il en reste. defaut avec les couleurs de Rivage, sans couleur, ou sans palette. */
static UBYTE stylo_page(struct Vue *v, const struct Page *p, int indice, UBYTE defaut)
{
    if (!v->couleurs_page || !v->palette || indice <= 0 || indice >= PAGE_COULEURS) return defaut;
    if (v->stylo_couleur[indice] < 0) {
        long rvb = page_couleur(p, indice);
        if (rvb < 0) return defaut;
        int r = (int)((rvb >> 16) & 255), g = (int)((rvb >> 8) & 255), b = (int)(rvb & 255), j;
        int k = palette_proche(v->palette, r, g, b);
        LONG stylo = v->palette->stylo[k];
        double e = ecart(r, g, b, v->palette->rvb[k]);
        for (j = 0; j < v->nb_stylos_page; j++) {
            double ej = ecart(r, g, b, v->stylos_page_rvb[j]);
            if (ej < e) {
                e = ej;
                stylo = v->stylos_page[j];
            }
        }
        if (e > ECART_VISIBLE && v->nb_stylos_page < 8) {
            LONG pris = ObtainBestPen(v->couleurs, (ULONG)r * 0x01010101UL, (ULONG)g * 0x01010101UL,
                                      (ULONG)b * 0x01010101UL, OBP_Precision, PRECISION_EXACT, OBP_FailIfBad, TRUE,
                                      TAG_END);
            if (pris >= 0) {
                v->stylos_page[v->nb_stylos_page] = pris;
                v->stylos_page_rvb[v->nb_stylos_page][0] = (UBYTE)r;
                v->stylos_page_rvb[v->nb_stylos_page][1] = (UBYTE)g;
                v->stylos_page_rvb[v->nb_stylos_page][2] = (UBYTE)b;
                v->nb_stylos_page++;
                stylo = pris;
            }
        }
        v->stylo_couleur[indice] = (WORD)stylo;
    }
    return (UBYTE)v->stylo_couleur[indice];
}

/* Le fond de la zone de la page : celui de la page (body bgcolor, sinon le blanc de Chrome, RF8) ou celui de Rivage
   (touche C) (S26). */
static UBYTE fond_vue(struct Vue *v, const struct Page *p)
{
    return stylo_page(v, p, page_fond_couleur(p, page_fond(p)), v->fond);
}

/* Les stylos libres de l'écran : ObtainPen exclusif réussit sur eux ; ils sont rendus aussitôt, à la même couleur.
   ajouter : les autres entrent dans la palette. Rend le nombre de stylos libres. Seulement ceux que l'écran affiche : la table
   d'un écran de 8 ou 16 couleurs en a 32, celles du pointeur comprises, et le stylo 28 y sortirait comme le 12 (S163). */
static int stylos_libres(const struct Screen *s, struct Palette *p, int ajouter)
{
    struct ColorMap *cm = s->ViewPort.ColorMap;
    ULONG plans = GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH);
    int n, libres = 0, nb = plans < 8 ? 1 << plans : 256;
    for (n = 0; n < nb && n < cm->Count; n++) {
        ULONG rgb[3];
        GetRGB32(cm, n, 1, rgb);
        LONG pris = ObtainPen(cm, n, rgb[0], rgb[1], rgb[2], PEN_EXCLUSIVE);   /* même couleur : rien ne change */
        if (pris == n) {                                 /* un stylo libre : sa couleur peut changer, on l'écarte */
            ReleasePen(cm, n);
            libres++;
            continue;
        }
        if (ajouter) palette_ajouter(p, n, (int)(rgb[0] >> 24), (int)(rgb[1] >> 24), (int)(rgb[2] >> 24));
    }
    return libres;
}

void vue_palette(struct Vue *v, struct Palette *p)
{
    palette_ouvrir(p);
    stylos_libres(v->fenetre->WScreen, p, 1);
}

/* Les stylos de toutes les couleurs de la page, de haut en bas, comme si elle était dessinée en entier (S35) :
   appelé avant que les images ne prennent les stylos libres qui restent. Sans cela, les couleurs des lignes pas
   encore dessinées n'en trouvaient plus (sur Aminet, les gris des rangées sous le premier écran). */
void vue_couleurs_reserver(struct Vue *v, const struct Page *p)
{
    unsigned long i;
    unsigned k;
    if (!v->couleurs_page || !v->palette) return;
    stylo_page(v, p, page_fond_couleur(p, page_fond(p)), v->fond);
    for (i = 0; i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        for (k = 0; k < l->nb; k++)
            if (!(l->morceaux[k].style & STYLE_IMAGE)) stylo_page(v, p, MORCEAU_COULEUR(&l->morceaux[k]), v->texte);
    }
}

void vue_palette_images(struct Vue *v, struct Palette *p)
{
    struct ColorMap *cm = v->couleurs;
    int libres, k;
    if (v->images_servies) return;
    v->images_servies = 1;
    libres = stylos_libres(v->fenetre->WScreen, p, 0);               /* ceux que la page n'a pas pris (S35) */
    UBYTE ajout[8][3];
    int na = palette_combler(p, libres > 8 ? 8 : libres, ajout);
    for (k = 0; k < na && v->nb_stylos_images < 8; k++) {
        LONG pris = ObtainBestPen(cm, (ULONG)ajout[k][0] * 0x01010101UL, (ULONG)ajout[k][1] * 0x01010101UL,
                                  (ULONG)ajout[k][2] * 0x01010101UL, OBP_Precision, PRECISION_EXACT, TAG_END);
        if (pris < 0) continue;
        v->stylos_images[v->nb_stylos_images++] = pris;
        palette_ajouter(p, (int)pris, ajout[k][0], ajout[k][1], ajout[k][2]);
    }
}

/* Ce que WritePixelArray8 demande (notice du NDK), au premier besoin : une bande d'une ligne en mémoire Chip,
   dans un RastPort neuf (copier celui de la fenêtre est déconseillé : son masque fausse les couleurs), et un
   brouillon où recopier la tranche, car la conversion se fait sur place et détruit le tableau lu. */
static int bande(struct Vue *v, ULONG brouillon)
{
    int k;
    if (!v->ligne_prete) {
        UBYTE prof = v->rp->BitMap->Depth;
        v->ligne_largeur = (UWORD)IMAGE_RANGEE(v->largeur);
        InitBitMap(&v->ligne_bm, prof, v->ligne_largeur, 1);
        for (k = 0; k < prof; k++) {
            v->ligne_bm.Planes[k] = AllocRaster(v->ligne_largeur, 1);
            if (!v->ligne_bm.Planes[k]) {
                while (k-- > 0) FreeRaster(v->ligne_bm.Planes[k], v->ligne_largeur, 1);
                return 0;
            }
        }
        InitRastPort(&v->ligne_rp);
        v->ligne_rp.BitMap = &v->ligne_bm;
        v->ligne_prete = 1;
    }
    if (brouillon > v->brouillon_taille) {
        if (v->brouillon) FreeVec(v->brouillon);
        v->brouillon_taille = 0;
        if (!(v->brouillon = AllocVec(brouillon, MEMF_ANY))) return 0;
        v->brouillon_taille = brouillon;
    }
    return 1;
}

/* Une tranche d'image (S21) : ses pixels s'ils sont arrivés, sinon un cadre et, en haut, le texte de remplacement.
   Le morceau porte le numéro de l'image et celui de la tranche (S24). */
static void dessiner_image(struct Vue *v, const struct Page *p, const struct Morceau *m, WORD y, WORD h)
{
    struct RastPort *rp = v->rp;
    const struct ImagePage *im = page_image(p, m->n);
    if (!im) return;
    LONG haut = (LONG)m->reserve_ * v->hligne, lignes = im->hauteur - haut;
    if (lignes > v->hligne) lignes = v->hligne;
    if (lignes <= 0) return;
    WORD x0 = (WORD)(XP(v) + m->x), x1 = (WORD)(x0 + im->largeur - 1);
    const struct ImageVue *iv = v->images && m->n <= v->nb_images ? &v->images[m->n - 1] : NULL;
    if (im->hauteur < h) y = (WORD)(y + (h - im->hauteur) / 2);   /* centrée dans sa ligne (S36, S46) */
    ULONG rangee = IMAGE_RANGEE(im->largeur);
    if (iv && iv->pixels && im->largeur <= v->largeur && bande(v, rangee * (ULONG)v->hligne)) {
        /* Coupée par un bord de la vue (S57) : seulement la partie visible. */
        WORD a = x0 < v->gauche ? v->gauche : x0, b = x1 > v->gauche + v->largeur - 1 ? v->gauche + v->largeur - 1 : x1;
        if (a > b) return;
        if (a != x0 || b != x1) {
            ULONG r2 = IMAGE_RANGEE(b - a + 1), k;
            for (k = 0; k < (ULONG)lignes; k++)
                CopyMem((APTR)(iv->pixels + (haut + k) * rangee + (a - x0)), v->brouillon + k * r2, (ULONG)(b - a + 1));
            InitBitMap(&v->ligne_bm, v->ligne_bm.Depth, (UWORD)r2, 1);
            WritePixelArray8(rp, (UWORD)a, (UWORD)y, (UWORD)b, (UWORD)(y + lignes - 1), v->brouillon, &v->ligne_rp);
            return;
        }
        /* la bande a la largeur de ce dessin arrondie à 16 pixels (les plans restent ceux de la plus large) */
        InitBitMap(&v->ligne_bm, v->ligne_bm.Depth, (UWORD)rangee, 1);
        CopyMem((APTR)(iv->pixels + haut * rangee), v->brouillon, rangee * (ULONG)lignes);
        WritePixelArray8(rp, (UWORD)x0, (UWORD)y, (UWORD)x1, (UWORD)(y + lignes - 1), v->brouillon, &v->ligne_rp);
        return;
    }
    SetAPen(rp, v->trait);
    Move(rp, x0, y);
    Draw(rp, x0, (WORD)(y + lignes - 1));
    Move(rp, x1, y);
    Draw(rp, x1, (WORD)(y + lignes - 1));
    if (m->reserve_ == 0) {
        Move(rp, x0, y);
        Draw(rp, x1, y);
    }
    if (haut + lignes >= im->hauteur) {
        Move(rp, x0, (WORD)(y + lignes - 1));
        Draw(rp, x1, (WORD)(y + lignes - 1));
    }
    if (m->reserve_ == 0 && lignes >= v->hligne) {   /* le texte de remplacement, ou l'état, dans le cadre */
        const char *t = im->alt[0] ? im->alt : "[image]";
        WORD n = 0;
        while (t[n]) n++;
        while (n > 0 && TextLength(rp, (CONST_STRPTR)t, n) > im->largeur - 6) n--;
        SetSoftStyle(rp, 0, v->styles);                  /* un morceau gras a pu la précéder sur la ligne */
        SetAPen(rp, iv && iv->etat == IMAGE_ECHEC ? v->trait : v->texte);
        Move(rp, (WORD)(x0 + 3), (WORD)(y + 1 + v->base));
        Text(rp, (CONST_STRPTR)t, n);
    }
}

/* RF81 : l'image du fond k (indice de fond) dans le rectangle [x0, x1] × [y, y + h[, par-dessus sa couleur : la partie qu'elle
   couvre, recopiée carreau par carreau dans le brouillon, tranche par tranche. */
static void dessiner_fond_image(struct Vue *v, const struct Page *p, int k, LONG x0, LONG x1, LONG y, LONG h)
{
    const struct FondImage *f = page_fond_image(p, k);
    const struct ImagePage *im = f && f->numero ? page_image(p, f->numero) : NULL;
    const struct ImageVue *iv = im && v->images && f->numero <= v->nb_images ? &v->images[f->numero - 1] : NULL;
    LONG ox, oy, y1 = y + h - 1, r, large;
    ULONG rangee, r2;
    if (!v->couleurs_page || !iv || !iv->pixels) return;
    ox = XP(v) + f->x + f->dx;
    oy = v->haut + f->y + f->dy - v->defilement;
    if (x0 < v->gauche) x0 = v->gauche;
    if (x1 > v->gauche + v->largeur - 1) x1 = v->gauche + v->largeur - 1;
    if (y < v->haut) y = v->haut;
    if (y1 > v->haut + v->page_hauteur - 1) y1 = v->haut + v->page_hauteur - 1;
    if (!(f->repete & 1)) {
        if (x0 < ox) x0 = ox;
        if (x1 > ox + im->largeur - 1) x1 = ox + im->largeur - 1;
    }
    if (!(f->repete & 2)) {
        if (y < oy) y = oy;
        if (y1 > oy + im->hauteur - 1) y1 = oy + im->hauteur - 1;
    }
    if (x0 > x1 || y > y1) return;
    large = x1 - x0 + 1;
    rangee = IMAGE_RANGEE(im->largeur);
    r2 = IMAGE_RANGEE(large);
    if (!bande(v, r2 * (ULONG)v->hligne)) return;
    while (y <= y1) {
        LONG n = y1 - y + 1;
        if (n > v->hligne) n = v->hligne;
        for (r = 0; r < n; r++) {
            LONG ty = (y + r - oy) % im->hauteur, tx = (x0 - ox) % im->largeur, x = 0;
            const UBYTE *s;
            UBYTE *d = v->brouillon + (ULONG)r * r2;
            if (ty < 0) ty += im->hauteur;
            if (tx < 0) tx += im->largeur;
            s = iv->pixels + (ULONG)ty * rangee;
            while (x < large) {
                LONG q = im->largeur - tx;
                if (q > large - x) q = large - x;
                CopyMem((APTR)(s + tx), d + x, (ULONG)q);
                x += q;
                tx = 0;
            }
        }
        InitBitMap(&v->ligne_bm, v->ligne_bm.Depth, (UWORD)r2, 1);
        WritePixelArray8(v->rp, (UWORD)x0, (UWORD)y, (UWORD)x1, (UWORD)(y + n - 1), v->brouillon, &v->ligne_rp);
        y += n;
    }
}

/* Un champ de la page (S38) : un cadre clair à bord gris de la largeur de son morceau, et sa valeur (des « * » pour
   un mot de passe), la fin si elle ne tient pas ; le bord dans la couleur du choix s'il est choisi au clavier. */
static void dessiner_champ(struct Vue *v, const struct Page *p, const struct Morceau *m, WORD y, WORD h,
                           const struct Champ *c, int choisi)
{
    static char etoiles[CHAMP_MAX + 1];
    struct RastPort *rp = v->rp;
    LONG w = 0;
    unsigned i;
    w += mep_largeur_morceau(v->g, m);
    if (c->largeur > 0) w = c->largeur;                  /* RF59 : sa boîte CSS, au milieu de la ligne */
    WORD x0 = (WORD)(XP(v) + m->x), x1 = (WORD)(x0 + w - 1), y0 = (WORD)(y + 1),
         y1 = (WORD)(y + v->hligne - 2), r = 3;
    if (w < 6) return;
    if (c->haut) {
        WORD hb = (WORD)(c->haut < h ? c->haut : h);
        y0 = (WORD)(y + (h - hb) / 2);
        y1 = (WORD)(y0 + hb - 1);
        y = (WORD)(y + (h - v->hligne) / 2);
        r = 8;                                           /* un remplissage à gauche */
    }
    /* RF46 : les couleurs de son CSS (avec celles de la page), son bord de la couleur de son texte */
    UBYTE fond = v->couleurs_page && c->fond ? stylo_page(v, p, c->fond, v->champ_fond) : v->champ_fond;
    UBYTE encre = v->couleurs_page && c->fond && c->encre ? stylo_page(v, p, c->encre, v->texte) : v->texte;
    SetAPen(rp, fond);
    RectFill(rp, x0, y0, x1, y1);
    SetAPen(rp, choisi ? v->choix_fond : v->couleurs_page && c->fond ? encre : v->trait);
    Move(rp, x0, y0);
    Draw(rp, x1, y0);
    Draw(rp, x1, y1);
    Draw(rp, x0, y1);
    Draw(rp, x0, y0);
    const char *t = c->valeur;
    WORD n = 0, debut = 0;
    while (t[n]) n++;
    if (c->genre == CHAMP_MOTDEPASSE) {
        if (n > CHAMP_MAX) n = CHAMP_MAX;                /* la valeur donnée par la page peut être plus longue */
        for (i = 0; i < (unsigned)n; i++) etoiles[i] = '*';
        t = etoiles;
    }
    SetSoftStyle(rp, 0, v->styles);
    if (c->genre == CHAMP_CHOIX) {                       /* RF47 : un menu déroulant : son option, une flèche */
        WORD k, xf = (WORD)(x1 - 12), yf = (WORD)(y0 + (y1 - y0) / 2 - 2);
        t = c->indication ? c->indication : "";
        n = 0;
        while (t[n]) n++;
        while (n > 0 && TextLength(rp, (CONST_STRPTR)t, n) > w - 19 - r) n--;
        SetAPen(rp, encre);
        Move(rp, (WORD)(x0 + r), (WORD)(y + v->base));
        Text(rp, (CONST_STRPTR)t, n);
        for (k = 0; k < 4; k++) RectFill(rp, (WORD)(xf + k), (WORD)(yf + k), (WORD)(xf + 7 - k), (WORD)(yf + k));
        return;
    }
    if (!n && c->indication) {                           /* RF46 : vide, son texte d'aide, du gris des traits */
        t = c->indication;
        while (t[n]) n++;
        while (n > 0 && TextLength(rp, (CONST_STRPTR)t, n) > w - 2 * r) n--;
        SetAPen(rp, v->trait);
        Move(rp, (WORD)(x0 + r), (WORD)(y + v->base));
        Text(rp, (CONST_STRPTR)t, n);
        return;
    }
    while (debut < n && TextLength(rp, (CONST_STRPTR)t + debut, n - debut) > w - 2 * r) debut++;
    SetAPen(rp, encre);
    Move(rp, (WORD)(x0 + r), (WORD)(y + v->base));
    Text(rp, (CONST_STRPTR)t + debut, n - debut);
}

/* Le texte d'un morceau, et ses symboles (RF2, core/symboles.h) dessinés dans leur case, de y à y + h - 1 : chaque
   suite de caractères par Text, à l'abscisse que lui donne le gabarit. */
static void texte_symboles(struct Vue *v, struct RastPort *rp, LONG x, WORD y, WORD h, WORD base,
                           const struct Morceau *m, int table)
{
    unsigned i = 0, d;
    while (i < m->n) {
        LONG x0 = x;
        for (d = i; i < m->n && !EST_SYMBOLE(m->texte[i]); i++) x += v->g->chasse[table][(UBYTE)m->texte[i]];
        if (i > d) {
            Move(rp, x0, y + base);
            Text(rp, (CONST_STRPTR)m->texte + d, i - d);
        }
        for (; i < m->n && EST_SYMBOLE(m->texte[i]); i++) {
            struct SymboleTrait t[SYMBOLE_TRAITS_MAX];
            int w = v->g->chasse[table][(UBYTE)m->texte[i]], k, n = symbole_traits((UBYTE)m->texte[i], w, h, t);
            for (k = 0; k < n; k++) {
                if (t[k].segment) {
                    Move(rp, x + t[k].x0, y + t[k].y0);
                    Draw(rp, x + t[k].x1, y + t[k].y1);
                } else {
                    RectFill(rp, x + t[k].x0, y + t[k].y0, x + t[k].x1, y + t[k].y1);
                }
            }
            x += w;
        }
    }
}

#define PARTS_CHOISIES 512

/* Ce qui se montre par-dessus la page : le texte choisi autour de la vue, sinon le mot trouvé. */
static const struct Part *vue_marques(struct Vue *v, const struct Page *p, int *nb)
{
    if (!v->choisi) {
        *nb = v->trouve.nb;
        return v->trouve.parts;
    }
    if (v->choisies_a != v->defilement) {
        v->choisies_a = v->defilement;
        v->nb_choisies = page_choisir(p, v->g, &v->choisi_a, &v->choisi_b, v->defilement - v->hauteur, v->defilement + 2 * v->hauteur, v->choisies, PARTS_CHOISIES);
    }
    *nb = v->nb_choisies;
    return v->choisies;
}

static void dessiner_ligne(struct Vue *v, const struct Page *p, const struct Ligne *l)
{
    int nb_marques;
    const struct Part *marques = vue_marques(v, p, &nb_marques);
    struct RastPort *rp = v->rp;
    WORD y = (WORD)(v->haut + (l->y - v->defilement));
    unsigned k;
    WORD h = (WORD)(l->hauteur ? l->hauteur : v->hligne);   /* la hauteur de la ligne (S42) */
    SetAPen(rp, fond_vue(v, p));
    RectFill(rp, v->gauche, y, v->gauche + v->largeur - 1, y + h - 1);
    if (page_fond(p) >= PAGE_COULEURS) dessiner_fond_image(v, p, page_fond(p), v->gauche, v->gauche + v->largeur - 1, y, h);
    for (k = 0; k < l->nb; k++) {                        /* les bandes de fond d'abord (S26) */
        const struct Morceau *m = &l->morceaux[k];
        LONG x0, x1;
        if (!(m->style & STYLE_FOND) || !m->n || (!v->couleurs_page && !m->interligne)) continue;
        x0 = XP(v) + m->x;
        x1 = x0 + m->n - 1;
        if (!m->interligne && m->lien) {                 /* RF57 : jusqu'aux bords de la vue */
            x0 -= v->marge;
            x1 += v->marge;
        }
        if (x0 < v->gauche) x0 = v->gauche;
        if (x1 > v->gauche + v->largeur - 1) x1 = v->gauche + v->largeur - 1;
        if (x1 < x0) continue;
        if (m->interligne & 0x80) {                      /* RF60 : un cadre de toute la ligne, même sans les couleurs */
            WORD e = (WORD)(m->interligne & 7);
            LONG g = XP(v) + m->x, d = g + m->n - 1;
            SetAPen(rp, v->couleurs_page && m->reserve_ ? stylo_page(v, p, m->reserve_, v->trait) : v->trait);
            RectFill(rp, x0, y, x1, (WORD)(y + e - 1));
            RectFill(rp, x0, (WORD)(y + h - e), x1, (WORD)(y + h - 1));
            if (g >= x0) RectFill(rp, (WORD)g, y, (WORD)(g + e - 1), (WORD)(y + h - 1));
            if (d <= x1) RectFill(rp, (WORD)(d - e + 1), y, (WORD)d, (WORD)(y + h - 1));
            continue;
        }
        if (m->interligne) {                             /* RF43 : un trait épais, centré, même sans les couleurs */
            WORD e = (WORD)(m->interligne < h ? m->interligne : h), y0 = (WORD)(y + (h - e) / 2);
            SetAPen(rp, v->couleurs_page && m->reserve_ ? stylo_page(v, p, m->reserve_, v->trait) : v->trait);
            RectFill(rp, x0, y0, x1, y0 + e - 1);
            continue;
        }
        SetAPen(rp, stylo_page(v, p, page_fond_couleur(p, m->reserve_), fond_vue(v, p)));
        RectFill(rp, x0, y, x1, y + h - 1);
        if (m->reserve_ >= PAGE_COULEURS) dessiner_fond_image(v, p, m->reserve_, x0, x1, y, h);   /* RF81 */
    }
    if (l->type == LIGNE_REGLE) {
        SetAPen(rp, v->trait);
        Move(rp, v->gauche + v->marge, y + h / 2);
        Draw(rp, v->gauche + v->largeur - v->marge - 1, y + h / 2);
        return;
    }
    struct TextFont *actuelle = v->texte_police;         /* celle du RastPort entre deux lignes */
    /* La ligne de base commune : celle de la plus grande taille de la ligne (S44). */
    WORD base = v->base;
    for (k = 0; k < l->nb; k++) {
        const struct Morceau *m = &l->morceaux[k];
        int t = m->style & (STYLE_FOND | STYLE_IMAGE | STYLE_PRE) ? 0 : MORCEAU_TAILLE(m);
        if (t && v->grandes[t - 1] && v->grandes[t - 1]->tf_Baseline > base) base = v->grandes[t - 1]->tf_Baseline;
    }
    for (k = 0; k < l->nb; k++) {
        const struct Morceau *m = &l->morceaux[k];
        if (m->style & STYLE_FOND) continue;
        int taille = m->style & (STYLE_IMAGE | STYLE_PRE) ? 0 : MORCEAU_TAILLE(m);
        if (v->bande_d > v->bande_g) {                   /* seulement ceux qui touchent la bande (S59) */
            LONG w = 0;
            if (m->x >= v->bande_d) continue;
            if (m->x < v->bande_g) {
                if (m->style & STYLE_IMAGE) {
                    const struct ImagePage *im = page_image(p, m->n);
                    w = im ? im->largeur : 0;
                } else {
                    w += mep_largeur_morceau(v->g, m);
                }
                if (m->x + w <= v->bande_g) continue;
            }
        }
        v->dessines++;
        struct TextFont *voulue = (m->style & STYLE_PRE) && !(m->style & STYLE_IMAGE) ? v->pre_police
                                  : taille && v->grandes[taille - 1] ? v->grandes[taille - 1] : v->texte_police;
        if (voulue != actuelle) SetFont(rp, actuelle = voulue);   /* le préformaté (S31), la taille (S44) */
        if (m->style & STYLE_IMAGE) {                    /* une tranche d'image, seule ou dans une rangée (S24) */
            dessiner_image(v, p, m, y, h);
            continue;
        }
        int choisi = m->lien && m->lien == v->lien_choisi;
        int champ = m->lien ? page_champ_de_lien(p, m->lien) : -1;
        if (champ >= 0) {                                /* un champ (S38), sous son gadget s'il est en saisie */
            dessiner_champ(v, p, m, y, h, page_champ_lu(p, champ), choisi);
            if (v->champ_gadget && m->lien == v->champ_lien) RefreshGList(v->champ_gadget, v->fenetre, NULL, 1);
            continue;
        }
        /* Un titre sans couleur : la couleur de titre avec celles de Rivage (S17), celle du texte avec celles de la
           page, comme un navigateur (S40). */
        UBYTE stylo = m->lien ? v->lien : (m->style & STYLE_TITRE) && !v->couleurs_page ? v->titre_stylo : v->texte;
        SetSoftStyle(rp, style_amiga(m->style, choisi), actuelle == v->pre_police ? v->pre_styles
                                                         : actuelle == v->grandes[0] ? v->grandes_styles[0]
                                                         : actuelle == v->grandes[1] ? v->grandes_styles[1]
                                                         : actuelle == v->grandes[2] ? v->grandes_styles[2]
                                                         : actuelle == v->grandes[3] ? v->grandes_styles[3]
                                                         : actuelle == v->grandes[4] ? v->grandes_styles[4]
                                                         : actuelle == v->grandes[5] ? v->grandes_styles[5] : v->styles);
        SetAPen(rp, stylo_page(v, p, MORCEAU_COULEUR(m), stylo));
        if (choisi) {                                    /* le lien choisi au clavier (I4) */
            LONG w = 0;
            w += mep_largeur_morceau(v->g, m);
            SetAPen(rp, v->choix_fond);
            RectFill(rp, XP(v) + m->x, y, XP(v) + m->x + w - 1, y + h - 1);
            SetAPen(rp, v->choix_texte);
        }
        texte_symboles(v, rp, XP(v) + m->x, y, h, base, m, MEP_TABLE_T(m->style, taille));
        const struct Part *q;
        int i;
        for (i = 0; (q = trouve_part(marques, nb_marques, m->texte, m->n, i)); i++) {   /* le mot trouvé, par-dessus */
            struct Morceau mot = *m;
            mot.x = (short)q->x;
            mot.texte = (char *)q->t;
            mot.n = (unsigned short)q->n;
            SetAPen(rp, v->choix_fond);
            RectFill(rp, XP(v) + q->x, y, XP(v) + q->x + q->l - 1, y + h - 1);
            SetAPen(rp, v->choix_texte);
            texte_symboles(v, rp, XP(v) + q->x, y, h, base, &mot, MEP_TABLE_T(m->style, taille));
        }
    }
    if (actuelle != v->texte_police) SetFont(rp, v->texte_police);
    SetSoftStyle(rp, 0, v->styles);
}

/* La page est-elle plus large que la vue (S56) ? Ses lignes sont alors dessinées dans la région de découpe. */
static int deborde(const struct Vue *v, const struct Page *p)
{
    return page_largeur(p) > v->g->largeur;
}

static int visible(const struct Vue *v, const struct Ligne *l)
{
    return l->y >= v->defilement && l->y + (l->hauteur ? l->hauteur : v->hligne) <= v->defilement + v->hauteur;
}

/* --- Rivage Horizon (G5, S78) : la page peinte par le cœur (core/peinture.h) dans la surface de la fenêtre. Les
   polices sont celles de la fenêtre ; les couleurs, celles de ses stylos (h_teintes) et, avec les couleurs de la
   page, les siennes exactement ; les images, en couleurs vraies (S81). --- */
static struct PoliceDessin h_polices[18];
static struct {
    struct Vue *v;
    const struct Page *p;
} h_ctx;

static struct Rvb rvb_de(ULONG c)
{
    struct Rvb r = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c};
    return r;
}

static int h_couleur(void *ctx, int indice, struct Rvb *rvb)
{
    long c = page_couleur((const struct Page *)ctx, indice);
    if (c < 0) return 0;
    *rvb = rvb_de((ULONG)c);
    return 1;
}

static int h_image(void *ctx, unsigned numero, const unsigned char **pixels, long *rangee, const struct Rvb **table)
{
    struct Vue *v = h_ctx.v;
    const struct ImagePage *im = page_image(h_ctx.p, numero);
    const struct ImageVue *iv = v->images && numero >= 1 && numero <= v->nb_images ? &v->images[numero - 1] : NULL;
    (void)ctx;
    *pixels = NULL;
    *rangee = 0;
    *table = NULL;
    if (!im || !iv) return PEINTURE_IMAGE_ABSENTE;
    if (iv->pixels) {                                     /* en couleurs vraies, sans trame (S81) */
        *pixels = IMAGE_EN_BANDES(iv->pixels) ? (const unsigned char *)IMAGE_BANDES(iv->pixels) : iv->pixels;
        *rangee = IMAGE_EN_BANDES(iv->pixels) ? -(long)IMAGE_RANGEE_RVB(im->largeur) : (long)IMAGE_RANGEE_RVB(im->largeur);
        return PEINTURE_IMAGE_PRETE;
    }
    return iv->etat == IMAGE_ECHEC ? PEINTURE_IMAGE_ECHEC : PEINTURE_IMAGE_ABSENTE;
}

static const char *champ_saisie_texte(int *debut, int *curseur);

static void peintre_horizon(struct Vue *v, const struct Page *p, struct Peintre *pt)
{
    static const struct Peintre zero;
    const UiHorizonSurface *t = horizon_pixels();
    int k;
    *pt = zero;
    pt->s.pixels = t->pixels;
    pt->s.largeur = (int)t->width;
    pt->s.hauteur = (int)t->height;
    pt->s.pas = t->stride;
    pt->gauche = pt->decoupe_x = v->gauche;
    pt->haut = pt->decoupe_y = v->haut;
    pt->largeur = pt->decoupe_l = v->largeur;
    pt->hauteur = v->hauteur;
    pt->page_hauteur = pt->decoupe_h = v->page_hauteur;
    pt->defilement = v->defilement;
    pt->decalage = (int)v->decalage;
    pt->marge = v->marge;
    pt->base = v->base;
    pt->hligne = v->hligne;
    pt->g = v->g;
    horizon_police(&h_polices[0], v->texte_police);
    horizon_police(&h_polices[1], v->pre_police);
    pt->texte = &h_polices[0];
    pt->pre = &h_polices[1];
    for (k = 0; k < 4; k++)
        if (v->grandes[k]) {
            horizon_police(&h_polices[2 + k], v->grandes[k]);
            pt->grandes[k] = &h_polices[2 + k];
        }
    for (k = 0; k < 7; k++)                              /* RF62 : le vrai gras */
        if (v->gras[k]) {
            horizon_police(&h_polices[11 + k], v->gras[k]);
            pt->gras[k] = &h_polices[11 + k];
        }
    pt->grandes[4] = pt->grandes[3];                     /* RF40 : le géant, ses parties chaînées ; sinon le titre */
    if (v->geantes[0] && v->grandes[4] == v->geantes[0]) {
        for (k = 0; k < 4; k++) horizon_police(&h_polices[6 + k], v->geantes[k]);
        for (k = 0; k < 3; k++) h_polices[6 + k].suite = &h_polices[7 + k];
        pt->grandes[4] = &h_polices[6];
    }
    pt->grandes[5] = pt->grandes[1];                     /* RF61 : l'intertitre ; sans sa police, le très grand */
    if (v->grandes[5] && v->grandes[5] != v->grandes[1]) {
        horizon_police(&h_polices[10], v->grandes[5]);
        pt->grandes[5] = &h_polices[10];
    }
    pt->fond = rvb_de(v->h_teintes[0]);
    pt->encre = rvb_de(v->h_teintes[1]);
    pt->lien = rvb_de(v->h_teintes[2]);
    pt->titre = rvb_de(v->h_teintes[3]);
    pt->trait = rvb_de(v->h_teintes[4]);
    pt->choix_fond = rvb_de(v->h_teintes[5]);
    pt->choix_texte = rvb_de(v->h_teintes[6]);
    pt->champ_fond = rvb_de(v->h_teintes[7]);
    pt->couleurs_page = v->couleurs_page;
    pt->lien_choisi = v->lien_choisi;
    pt->marques = vue_marques(v, p, &pt->nb_marques);
    pt->saisie = champ_saisie_texte(&pt->saisie_debut, &pt->saisie_curseur);
    pt->saisie_lien = v->champ_lien;
    pt->couleur = h_couleur;
    pt->image = h_image;
    pt->ctx = (void *)p;
    h_ctx.v = v;
    h_ctx.p = p;
}

/* S160 : les rectangles de la page où des images sont arrivées, à peindre ensemble. */
#define SALES 12
static struct { LONG x0, y0, x1, y1; } sales[SALES];
static int nb_sales;

/* Toute la zone de la page, puis présentée. */
static void horizon_page(struct Vue *v, const struct Page *p)
{
    struct Peintre pt;
    Rect r = {v->gauche, v->haut, v->largeur, v->page_hauteur};
    nb_sales = 0;
    peintre_horizon(v, p, &pt);
    peindre_page(&pt, p);
    horizon_presenter(r);
}

/* Une ligne, coupée par la zone, puis présentée. */
static void horizon_ligne(struct Vue *v, const struct Page *p, const struct Ligne *l)
{
    struct Peintre pt;
    LONG h = l->hauteur ? l->hauteur : v->hligne, y0 = v->haut + (l->y - v->defilement), y1 = y0 + h;
    if (y1 <= v->haut || y0 >= v->haut + v->page_hauteur) return;
    if (y0 < v->haut) y0 = v->haut;
    if (y1 > v->haut + v->page_hauteur) y1 = v->haut + v->page_hauteur;
    peintre_horizon(v, p, &pt);
    peindre_ligne(&pt, p, l);
    Rect r = {v->gauche, (short)y0, v->largeur, (short)(y1 - y0)};
    horizon_presenter(r);
}

/* La géométrie du cadre en vraies couleurs : la zone de la page entre la rangée d'outils et la bande d'état, moins les rails. */
static void horizon_disposer(struct Vue *v)
{
    const UiHorizonSurface *s = horizon_pixels();
    disposition = horizon_disposition();
    v->gauche = disposition.page.x;
    v->haut = disposition.page.y;
    v->cadre_largeur = (WORD)(s->width - (v->horizon ? 0 : v->gauche));
    v->largeur = disposition.page.w;
    v->page_hauteur = disposition.page.h;
    v->hauteur = v->page_hauteur / v->hligne * v->hligne;
    v->etat_hauteur = (WORD)horizon_bande();
    v->etat_haut = (WORD)(s->height - v->etat_hauteur);
}

static ULONG rvb_stylo(const struct Vue *v, LONG stylo)
{
    ULONG c[3];
    GetRGB32(v->couleurs, (ULONG)stylo, 1, c);
    return (c[0] >> 24) << 16 | (c[1] >> 24) << 8 | c[2] >> 24;
}

/* Dessine la ligne si elle est dans la vue ; coupée par un bord, dans une région de découpe limitée à la vue, posée
   pour elle seule (S48 : avant, elle restait vide jusqu'au défilement suivant). */
static void dessiner_dans_vue(struct Vue *v, const struct Page *p, const struct Ligne *l)
{
    struct Region *r, *avant;
    struct Rectangle zone;
    LONG bas = l->y + (l->hauteur ? l->hauteur : v->hligne);
    if (v->rvb) {
        horizon_ligne(v, p, l);
        return;
    }
    if (visible(v, l) && !deborde(v, p)) {
        dessiner_ligne(v, p, l);
        return;
    }
    if (bas <= v->defilement || l->y >= v->defilement + v->hauteur) return;   /* hors de la vue */
    if (!LayersBase || v->rafraichissement || !(r = NewRegion())) return;
    zone.MinX = (WORD)v->gauche;
    zone.MinY = (WORD)v->haut;
    zone.MaxX = (WORD)(v->gauche + v->largeur - 1);
    zone.MaxY = (WORD)(v->haut + v->hauteur - 1);
    if (OrRectRegion(r, &zone)) {
        avant = InstallClipRegion(v->fenetre->WLayer, r);
        dessiner_ligne(v, p, l);
        InstallClipRegion(v->fenetre->WLayer, avant);
    }
    DisposeRegion(r);
}

/* L'image que porte un morceau : sa tranche, ou celle de son fond (RF81) ; 0 sans. */
static unsigned image_du_morceau(const struct Page *p, const struct Morceau *m)
{
    const struct FondImage *f;
    if (m->style & STYLE_IMAGE) return m->n;
    if (!(m->style & STYLE_FOND) || m->interligne) return 0;
    f = page_fond_image(p, m->reserve_);
    return f ? f->numero : 0;
}

static void page_dessiner(struct Vue *v, const struct Page *p);

/* La ligne porte-t-elle l'image numero (0 : n'importe quelle image) ? */
static int porte_image(const struct Page *p, const struct Ligne *l, unsigned numero)
{
    unsigned k;
    const struct FondImage *f = page_fond_image(p, page_fond(p));
    if (f && f->numero && (!numero || f->numero == numero)) return 1;
    if (l->type == LIGNE_REGLE) return 0;
    for (k = 0; k < l->nb; k++) {
        unsigned i = image_du_morceau(p, &l->morceaux[k]);
        if (i && (!numero || i == numero)) return 1;
    }
    return 0;
}

/* Les lignes dont le haut est dans [de, a), en ordonnées de page. */
static void dessiner_bande(struct Vue *v, const struct Page *p, LONG de, LONG a)
{
    unsigned long i;
    for (i = page_ligne_a(p, de); i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        if (l->y >= a) break;
        dessiner_dans_vue(v, p, l);
    }
}

/* RF90 : l'image numero (0 : une image quelconque) est-elle dans le fond d'un bloc à l'écran ? */
static int fond_a_l_ecran(struct Vue *v, const struct Page *p, unsigned numero, int noter)
{
    const struct BandeFond *b;
    int vu = 0;
    for (b = page_bandes(p); b; b = b->suivante) {
        const struct FondImage *f = page_fond_image(p, b->couleur);
        if (!f || !f->numero || (numero && f->numero != numero) || b->y >= v->defilement + v->page_hauteur ||
            b->y + b->h <= v->defilement)
            continue;
        vu = 1;
        if (noter && f->numero <= v->nb_images) v->images[f->numero - 1].visible = 1;
    }
    return vu;
}

static LONG plus_petit(LONG a, LONG b) { return a < b ? a : b; }
static LONG plus_grand(LONG a, LONG b) { return a > b ? a : b; }

static void salir(LONG x0, LONG y0, LONG x1, LONG y1)
{
    int k, mieux = -1;
    LONG perte = 0x7FFFFFFF;
    for (k = 0; k < nb_sales; k++) {                     /* avec celui qui coûte le moins de points en plus ; seul s'il en coûterait et qu'il reste une place */
        LONG a = plus_petit(sales[k].x0, x0), b = plus_petit(sales[k].y0, y0), c = plus_grand(sales[k].x1, x1), d = plus_grand(sales[k].y1, y1);
        LONG p = (c - a) * (d - b) - (sales[k].x1 - sales[k].x0) * (sales[k].y1 - sales[k].y0) - (x1 - x0) * (y1 - y0);
        if (p < perte) perte = p, mieux = k;
    }
    if (mieux < 0 || (perte > 0 && nb_sales < SALES)) {
        mieux = nb_sales++;
        sales[mieux].x0 = x0;
        sales[mieux].y0 = y0;
        sales[mieux].x1 = x1;
        sales[mieux].y1 = y1;
        return;
    }
    sales[mieux].x0 = plus_petit(sales[mieux].x0, x0);
    sales[mieux].y0 = plus_petit(sales[mieux].y0, y0);
    sales[mieux].x1 = plus_grand(sales[mieux].x1, x1);
    sales[mieux].y1 = plus_grand(sales[mieux].y1, y1);
}

static void moteur_image(struct Vue *v, const struct Page *p, unsigned numero)
{
    const struct Affiche *a = &p->moteur->affiche;
    LONG de = v->defilement, jusqu = de + v->page_hauteur;
    int q, k;
    if (!p->moteur->pret) return;
    for (q = 0; q < a->nb_paquets; q++) {
        if (a->paquets[q]->y1 <= de || a->paquets[q]->y0 >= jusqu) continue;
        for (k = 0; k < a->paquets[q]->nb; k++) {
            const struct Op *o = &a->paquets[q]->op[k];
            LONG x0 = o->x, y0 = o->y, x1 = o->x + o->l, y1 = o->y + o->h;
            if ((o->genre != OP_IMAGE && o->genre != OP_FOND_IMAGE && o->genre != OP_MASQUE) || o->n != (int)numero) continue;
            if (o->coupe) {
                const struct Coupe *c = &a->coupes[o->coupe];
                x0 = plus_grand(x0, c->x0);
                y0 = plus_grand(y0, c->y0);
                x1 = plus_petit(x1, c->x1);
                y1 = plus_petit(y1, c->y1);
            }
            x0 = plus_grand(x0, v->decalage);
            y0 = plus_grand(y0, de);
            x1 = plus_petit(x1, v->decalage + v->largeur);
            y1 = plus_petit(y1, jusqu);
            if (x0 < x1 && y0 < y1) salir(x0, y0, x1, y1);
        }
    }
}

int vue_police_avancer(struct Vue *v)
{
    static const unsigned char faces_courantes[] = {LISSE_SANS * 4, LISSE_SANS * 4 + 1, LISSE_SERIF * 4, LISSE_SANS * 4 + 2};
    unsigned k;
    if (v->g && v->g->lisse) for (k = 0; k < sizeof(faces_courantes); k++) if (lisse_avancer(&lisse, faces_courantes[k])) return 1;
    return 0;
}

int vue_a_peindre(const struct Vue *v) { (void)v; return nb_sales; }

void vue_peindre_images(struct Vue *v, const struct Page *p)
{
    int k;
    if (!p->moteur || !p->moteur->pret) nb_sales = 0;
    for (k = 0; k < nb_sales; k++) {                     /* le défilement a pu changer depuis : vue_dessiner a alors tout refait */
        struct Peintre pt;
        LONG x0 = plus_grand(sales[k].x0 - v->decalage, 0), x1 = plus_petit(sales[k].x1 - v->decalage, v->largeur);
        LONG y0 = plus_grand(sales[k].y0 - v->defilement, 0), y1 = plus_petit(sales[k].y1 - v->defilement, v->page_hauteur);
        if (x0 >= x1 || y0 >= y1) continue;
        peintre_horizon(v, p, &pt);
        pt.decoupe_x += x0;
        pt.decoupe_l = x1 - x0;
        peindre_zone(&pt, p, v->defilement + y0, v->defilement + y1);
        Rect r = {(short)(v->gauche + x0), (short)(v->haut + y0), (short)(x1 - x0), (short)(y1 - y0)};
        horizon_presenter(r);
    }
    nb_sales = 0;
}

void vue_dessiner_image(struct Vue *v, const struct Page *p, unsigned numero)
{
    unsigned long i;
    if (p->moteur) {
        moteur_image(v, p, numero);
        return;
    }
    if (page_bandes(p) && fond_a_l_ecran(v, p, numero, 0)) {   /* RF90 : toute la zone */
        page_dessiner(v, p);
        return;
    }
    for (i = page_ligne_a(p, v->defilement); i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        if (l->y >= v->defilement + v->hauteur) break;
        if (porte_image(p, l, numero)) dessiner_dans_vue(v, p, l);
    }
}

void vue_images_visibles(struct Vue *v, const struct Page *p)
{
    unsigned long i;
    unsigned k;
    const struct FondImage *f = page_fond_image(p, page_fond(p));
    for (k = 0; k < v->nb_images; k++) v->images[k].visible = 0;
    if (f && f->numero && f->numero <= v->nb_images) v->images[f->numero - 1].visible = 1;   /* RF81 */
    fond_a_l_ecran(v, p, 0, 1);                          /* RF90 */
    for (i = page_ligne_a(p, v->defilement); i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        if (l->y >= v->defilement + v->hauteur) break;
        if (l->type == LIGNE_REGLE) continue;
        for (k = 0; k < l->nb; k++) {
            unsigned im = image_du_morceau(p, &l->morceaux[k]);
            if (im && im <= v->nb_images) v->images[im - 1].visible = 1;
        }
    }
}

/* Toute la zone de la page, sans les barres : son fond jusqu'aux barres (au-delà des lignes entières aussi), puis les
   lignes visibles. */
static void page_dessiner(struct Vue *v, const struct Page *p)
{
    if (v->rvb) {
        horizon_page(v, p);
        return;
    }
    SetAPen(v->rp, fond_vue(v, p));
    RectFill(v->rp, v->gauche, v->haut, v->gauche + v->largeur - 1, v->haut + v->page_hauteur - 1);
    if (page_fond(p) >= PAGE_COULEURS)                   /* RF81 : sous une page plus courte que la vue */
        dessiner_fond_image(v, p, page_fond(p), v->gauche, v->gauche + v->largeur - 1, v->haut, v->page_hauteur);
    dessiner_bande(v, p, v->defilement, v->defilement + v->hauteur);
}

void vue_dessiner(struct Vue *v, const struct Page *p)
{
    page_dessiner(v, p);
    vue_barres(v, p);                                    /* S58, S69 */
}

void vue_dessiner_lignes(struct Vue *v, const struct Page *p, unsigned long de, unsigned long a)
{
    unsigned long i;
    if (v->rvb && page_au_pixel(p)) {                    /* RF90 : de ce qui est déjà peint au bas de la page, vides et fonds compris */
        LONG y0 = de && v->inserees == page_inserees(p) ? v->peint_bas - 8 : 0, y1 = page_hauteur(p), r0, r1;
        struct Peintre pt;
        v->peint_bas = y1;
        v->inserees = page_inserees(p);
        if (a <= de && y1 <= y0 + 8) return;
        r0 = y0 - v->defilement < 0 ? 0 : y0 - v->defilement;
        r1 = y1 - v->defilement > v->page_hauteur ? v->page_hauteur : y1 - v->defilement;
        if (r1 <= r0) return;
        peintre_horizon(v, p, &pt);
        peindre_zone(&pt, p, y0, y1);
        Rect r = {v->gauche, (short)(v->haut + r0), v->largeur, (short)(r1 - r0)};
        horizon_presenter(r);
        return;
    }
    for (i = de; i < a; i++) {
        const struct Ligne *l = page_ligne(p, i);
        if (!l || l->y >= v->defilement + v->hauteur) break;
        dessiner_dans_vue(v, p, l);
    }
}

/* Une ordonnée calée sur le haut d'une ligne (S44) : y si elle ne coupe aucune ligne ; sinon le haut de la ligne
   qu'elle coupe (vers le haut) ou le bas de cette ligne (vers le bas). Les lignes plus hautes que les autres ne
   tombent plus sur les multiples de la hauteur de ligne : sans cela, la vue en couperait en haut ou en bas. */
static LONG calee(const struct Page *p, LONG y, int vers_le_bas)
{
    if (page_au_pixel(p)) return y;                      /* RF90 */
    const struct Ligne *l = page_ligne(p, page_ligne_a(p, y));
    if (!l || l->y >= y) return y;
    return vers_le_bas ? l->y + l->hauteur : l->y;
}

/* Le décalage sur le côté ramené dans la page (S57). */
static void decalage_borner(struct Vue *v, const struct Page *p)
{
    LONG max = page_largeur(p) - v->g->largeur;
    if (max < 0) max = 0;
    if (v->decalage > max) v->decalage = max;
    if (v->decalage < 0) v->decalage = 0;
}

/* La vue amenée à l'ordonnée n de la page, déjà calée et bornée : le contenu déplacé par ScrollRaster et la seule
   bande découverte redessinée, ou toute la zone pour un saut d'au moins sa hauteur. */
static void page_aller(struct Vue *v, const struct Page *p, LONG n)
{
    LONG d = n - v->defilement;
    if (!d) return;
    if (v->rvb && p->moteur && d < v->page_hauteur && -d < v->page_hauteur) {   /* S160 : les rangées déplacées, la bande découverte peinte */
        const UiHorizonSurface *t = horizon_pixels();
        LONG h = v->page_hauteur - (d > 0 ? d : -d), k, octets = (LONG)v->largeur * 3;
        UBYTE *haut = t->pixels + (LONG)v->haut * t->stride + (LONG)v->gauche * 3;
        struct Peintre pt;
        Rect tout = {v->gauche, v->haut, v->largeur, v->page_hauteur};
        for (k = 0; k < h; k++) {
            LONG i = d > 0 ? k : h - 1 - k;
            UBYTE *a = haut + (d > 0 ? i : i - d) * t->stride;
            CopyMem(haut + (d > 0 ? i + d : i) * t->stride, a, octets);
        }
        v->defilement = n;
        peintre_horizon(v, p, &pt);
        peindre_zone(&pt, p, d > 0 ? n + h : n, d > 0 ? n + v->page_hauteur : n - d);
        horizon_presenter(tout);
        return;
    }
    if (v->rvb || d >= v->hauteur || -d >= v->hauteur) {   /* en RVB : la page repeinte */
        v->defilement = n;
        page_dessiner(v, p);
        return;
    }
    SetBPen(v->rp, fond_vue(v, p));
    ScrollRaster(v->rp, 0, d, v->gauche, v->haut, v->gauche + v->largeur - 1, v->haut + v->hauteur - 1);
    v->defilement = n;
    if (d > 0) dessiner_bande(v, p, n + v->hauteur - d, n + v->hauteur);
    else dessiner_bande(v, p, n, n - d);
}

/* Un défilement de delta pixels : arrondi à des lignes entières (au moins une), borné par la page, calé sur le haut
   d'une ligne (S44). */
static void page_defiler(struct Vue *v, const struct Page *p, LONG delta)
{
    LONG h = v->hligne;
    LONG max = page_hauteur(p) - v->hauteur;
    if (max < 0) max = 0;
    max = (max + h - 1) / h * h;
    LONG pas = delta / h * h;
    if (!pas && delta) pas = delta > 0 ? h : -h;
    LONG n = v->defilement + pas;
    if (n > max) n = max;
    if (n < 0) n = 0;
    page_aller(v, p, calee(p, n, pas > 0));              /* le haut de la vue sur le haut d'une ligne (S44) */
}

/* Un pas sur le côté (S59) : le contenu déplacé par ScrollRaster, puis la seule bande découverte remplie et
   redessinée, dans une région de découpe à sa mesure ; dans chaque ligne, seuls les morceaux qui la touchent. Rend 1
   si la vue a bougé. */
static int page_decaler(struct Vue *v, const struct Page *p, LONG delta)
{
    LONG avant = v->decalage, d;
    struct Region *r;
    struct Rectangle zone;
    unsigned long i;
    v->decalage += delta;
    decalage_borner(v, p);
    d = v->decalage - avant;
    if (!d) return 0;
    if (v->rvb || !LayersBase || v->rafraichissement || d >= v->largeur || -d >= v->largeur || !(r = NewRegion())) {
        page_dessiner(v, p);
        return 1;
    }
    ScrollRaster(v->rp, d, 0, v->gauche, v->haut, v->gauche + v->largeur - 1, v->haut + v->hauteur - 1);
    zone.MinX = (WORD)(d > 0 ? v->gauche + v->largeur - d : v->gauche);
    zone.MaxX = (WORD)(d > 0 ? v->gauche + v->largeur - 1 : v->gauche - d - 1);
    zone.MinY = v->haut;
    zone.MaxY = (WORD)(v->haut + v->hauteur - 1);
    SetAPen(v->rp, fond_vue(v, p));
    RectFill(v->rp, zone.MinX, zone.MinY, zone.MaxX, zone.MaxY);
    if (OrRectRegion(r, &zone)) {
        struct Region *ancienne = InstallClipRegion(v->fenetre->WLayer, r);
        v->bande_g = zone.MinX - XP(v);
        v->bande_d = zone.MaxX + 1 - XP(v);
        for (i = page_ligne_a(p, v->defilement); i < page_nb_lignes(p); i++) {
            const struct Ligne *l = page_ligne(p, i);
            if (l->y >= v->defilement + v->hauteur) break;
            dessiner_ligne(v, p, l);
        }
        v->bande_g = v->bande_d = 0;
        InstallClipRegion(v->fenetre->WLayer, ancienne);
    }
    DisposeRegion(r);
    return 1;
}

LONG vue_position(const struct Vue *v, int id)
{
    return id == VUE_ID_BARRE_V ? v->defilement : v->decalage;
}

LONG vue_position_max(const struct Vue *v, const struct Page *p, int id)
{
    LONG max;
    if (id == VUE_ID_BARRE_H) {
        max = page_largeur(p) - v->g->largeur;
        return max > 0 ? max : 0;
    }
    {                                                    /* celle de vue_defiler : en lignes entières */
        LONG h = v->hligne;
        max = page_hauteur(p) - v->hauteur;
        if (max < 0) max = 0;
        return (max + h - 1) / h * h;
    }
}

/* La page à la place que donnent les barres (S69). Pendant un glissement du bouton vertical, et à son relâchement, la
   page va au haut de la ligne sous la place du bouton, ou à la butée au bout du rail : cette place seule la décide,
   et la page ne bat pas quand elle grandit sous un bouton immobile. Une flèche ou un clic dans le rail fait défiler
   comme les touches (vue_defiler). Le décalage sur le côté suit la barre horizontale au pixel près. */
static void barres_suivre(struct Vue *v, const struct Page *p)
{
    LONG cible = barre_v.position;
    if (cible != v->defilement) {
        if (glisse) {
            LONG max = vue_position_max(v, p, VUE_ID_BARRE_V);
            page_aller(v, p, cible >= max ? max : calee(p, cible, 0));
        } else {
            page_defiler(v, p, cible - v->defilement);
        }
    }
    if (barre_h.position != v->decalage) page_decaler(v, p, barre_h.position - v->decalage);
    if (!barre_v.held && !barre_h.held) glisse = 0;
}

/* Les barres et la page accordées. Après un geste (geste non nul), la position des barres fait foi : un clic dans le
   rail ou une flèche l'a changée, et les barres ne reçoivent que la nouvelle taille de la page (ui_scroll_extent,
   S72), avant que la page ne les suive. Sinon, la position de la page (touches, page qui grandit), sauf pour un
   bouton tenu, qui garde la place du pointeur. Puis les barres prennent la position que la page a vraiment prise, et
   seul ce qui a changé est redessiné. */
static void barres_accorder(struct Vue *v, const struct Page *p, int geste)
{
    LONG max = vue_position_max(v, p, VUE_ID_BARRE_V), large = page_largeur(p);
    if (geste) {
        ui_scroll_extent(&barre_v, v->hauteur, (int)barres_total(v, max));
        ui_scroll_extent(&barre_h, v->g->largeur, (int)large);
    } else {
        barres_regler(v, max, large, v->defilement, v->decalage);
    }
    barres_suivre(v, p);
    barres_regler(v, max, large, v->defilement, v->decalage);
    barres_dessiner(v);
}

void vue_barres(struct Vue *v, const struct Page *p)
{
    barres_accorder(v, p, 0);
}

void vue_barres_suivre(struct Vue *v, const struct Page *p)
{
    barres_accorder(v, p, 1);
}

int vue_barres_message(struct Vue *v, ULONG classe, UWORD code, WORD x, WORD y)
{
    int avant = barre_v.held || barre_h.held, apres, id = 0;
    if (ui_scroll_event(&barre_v, v->fenetre, (int)classe, code, x, y)) id = VUE_ID_BARRE_V;
    else if (ui_scroll_event(&barre_h, v->fenetre, (int)classe, code, x, y)) id = VUE_ID_BARRE_H;
    if (barre_v.held == UI_SCROLL_THUMB || barre_h.held == UI_SCROLL_THUMB) glisse = 1;
    apres = barre_v.held || barre_h.held;
    if (apres != avant && !v->horizon) ReportMouse(apres ? TRUE : FALSE, v->fenetre);   /* les déplacements pendant un suivi */
    return id;
}

void vue_barres_boites(const struct Vue *v, WORD boites[8])
{
    const Rect r[2] = {barre_v.box, barre_h.box};
    int k;
    (void)v;
    for (k = 0; k < 2; k++) {
        boites[4 * k] = r[k].x;
        boites[4 * k + 1] = r[k].y;
        boites[4 * k + 2] = r[k].w;
        boites[4 * k + 3] = r[k].h;
    }
}

int vue_barre_tenue(const struct Vue *v)
{
    (void)v;
    return barre_v.held ? VUE_ID_BARRE_V : barre_h.held ? VUE_ID_BARRE_H : 0;
}

ULONG vue_morceaux_visibles(const struct Vue *v, const struct Page *p)
{
    unsigned long i;
    ULONG n = 0;
    for (i = page_ligne_a(p, v->defilement); i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        unsigned k;
        if (l->y >= v->defilement + v->hauteur) break;
        if (l->type == LIGNE_REGLE) continue;
        for (k = 0; k < l->nb; k++) n += !(l->morceaux[k].style & STYLE_FOND);
    }
    return n;
}

int vue_decaler(struct Vue *v, const struct Page *p, LONG delta)
{
    if (!page_decaler(v, p, delta)) return 0;
    vue_barres(v, p);
    return 1;
}

/* RF59 : la largeur d'un morceau de w pixels de texte : celle de sa boîte si c'est un champ qui en a une. */
static LONG largeur_montree(const struct Page *p, const struct Morceau *m, LONG w)
{
    int k = m->lien ? page_champ_de_lien(p, m->lien) : -1;
    const struct Champ *c = k >= 0 ? page_champ_lu(p, k) : NULL;
    return c && c->largeur > 0 ? c->largeur : w;
}

int vue_montrer_lien(struct Vue *v, const struct Page *p, unsigned numero)
{
    unsigned long i;
    LONG g = -1, d = -1, avant = v->decalage;
    if (!numero || !deborde(v, p)) return 0;
    if (p->moteur) {
        int x, y, l, h;
        if (affiche_lien(&p->moteur->affiche, numero, &x, &y, &l, &h)) g = x, d = x + l;
    } else
    for (i = page_ligne_a(p, v->defilement); i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        unsigned k;
        if (l->y >= v->defilement + v->hauteur) break;
        for (k = 0; k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            LONG w = 0;
            if (m->lien != numero || (m->style & STYLE_FOND)) continue;
            if (m->style & STYLE_IMAGE) {
                const struct ImagePage *im = page_image(p, m->n);
                w = im ? im->largeur : 0;
            } else {
                w += mep_largeur_morceau(v->g, m);
                w = largeur_montree(p, m, w);
            }
            if (g < 0 || m->x < g) g = m->x;
            if (m->x + w > d) d = m->x + w;
        }
    }
    if (g < 0) return 0;
    if (d - v->decalage > v->g->largeur) v->decalage = d - v->g->largeur;
    if (g < v->decalage) v->decalage = g;
    decalage_borner(v, p);
    if (v->decalage == avant) return 0;
    vue_dessiner(v, p);
    return 1;
}

void vue_recaler(struct Vue *v, const struct Page *p)
{
    LONG h = v->hligne, max = page_hauteur(p) - v->hauteur;
    decalage_borner(v, p);                               /* S57 */
    if (max < 0) max = 0;
    max = (max + h - 1) / h * h;
    if (v->defilement > max) v->defilement = max;
    if (v->defilement < 0) v->defilement = 0;
    v->defilement = calee(p, v->defilement, 0);
}

void vue_defiler(struct Vue *v, const struct Page *p, LONG delta)
{
    page_defiler(v, p, delta);
    vue_barres(v, p);                                    /* S58, S69 */
}

/* Alizé shares Crystal's 32-pixel scratch rows. Finish the blit before
   the next toolbar redraw can overwrite them. */
static void voilier_dessiner(int x, int y)
{
    int h = 8 * SCALE;
    if (!crystal.bits || crystal.bitmap.Rows != UI_TOOL_H * SCALE) {
        for (int j = 0; j < 5; j++) {
            gui_box(&ui, x + 7 - j, y + j, j + 1, 1, 2);
            if (j) gui_box(&ui, x + 10, y + j, j + 1, 1, gui_accent(&ui));
        }
        gui_box(&ui, x, y + 6, 17, 1, 2);
        gui_box(&ui, x + 3, y + 7, 11, 1, gui_accent(&ui));
        return;
    }
    for (int p = 0; p < 8; p++) {
        const ULONG *source = SCALE == 1 ? alize_classic[p] : alize_studio[p];
        ULONG *dest = crystal.bits + p * crystal.bitmap.Rows;
        for (int line = 0; line < h; line++) dest[line] = source[line];
    }
    BltBitMapRastPort(&crystal.bitmap, 0, 0, ui.rp, gui_x(&ui, x), y * SCALE, 17, h, 0xc0);
    WaitBlit();
}

void vue_etat(struct Vue *v, const char *texte)
{
    struct RastPort *rp = v->rp;
    WORD n = 0;
    for (n = 0; texte[n] && n < (WORD)sizeof(v->etat_texte) - 1; n++) v->etat_texte[n] = texte[n];
    v->etat_texte[n] = 0;
    n = 0;
    if (v->rvb) {
        jauge_dessiner(v, 1);
        return;
    }
    if (v->rivage) {                                     /* la bande de la barre du bureau de Rivage (18/12) */
        int w = v->cadre_largeur, x = v->gauche, ly = etat_ligne(v), cases = (w - 26 - JAUGE - 24) / 8;
        if (v->bande != v->https) {                      /* la bande entière : ouverture, rafraîchissement, icône */
            ui_strip_pixels(&ui, x, v->etat_haut, w, v->etat_hauteur);
            if (v->https) ui_glyph(&ui, x + 6, ly + 1, UI_GLYPH_LOCK, gui_accent(&ui));
            else voilier_dessiner(x + 4, ly);
            jauge_dessiner(v, 1);
            v->bande = v->https;
        } else {                                         /* le texte seul : l'icône et la jauge ne clignotent pas */
            gui_box(&ui, x + 26, ly, cases * 8, 8, 64);
        }
        gui_text(&ui, x + 26, ly, texte, 2, cases);
        return;
    }
    int x = v->gauche + MARGE + (v->boutons && v->https ? UI_GLYPH_W + 6 : 0), place = v->gauche + v->cadre_largeur - MARGE - x - (v->boutons ? JAUGE + 8 : 0);
    while (texte[n]) n++;
    while (n > 0 && TextLength(rp, (CONST_STRPTR)texte, n) > place) n--;
    SetAPen(rp, v->fond);
    RectFill(rp, v->gauche, v->etat_haut, v->gauche + v->cadre_largeur - 1, v->etat_haut + v->etat_hauteur - 1);
    SetAPen(rp, v->trait);
    Move(rp, v->gauche, v->etat_haut);
    Draw(rp, v->gauche + v->cadre_largeur - 1, v->etat_haut);
    if (v->boutons) {
        if (v->https) glyphe_poser(v->gauche + MARGE, v->etat_haut + (v->etat_hauteur + 1 - UI_GLYPH_H * vue_echelle) / 2, UI_GLYPH_LOCK, v->boutons[TEXTPEN]);
        bouton_jauge(v);
    }
    SetAPen(rp, v->texte);
    Move(rp, x, v->etat_haut + 2 + v->base);
    Text(rp, (CONST_STRPTR)texte, n);
}

void vue_onglet_titre(struct Vue *v, int rang, const char *titre)
{
    char *t = v->onglets[rang], s[3];
    int n = 0, i, k, m;
    if (!titre[0]) titre = TEXTE(ONGLET_VIDE);
    for (i = 0; titre[i]; i++) {
        m = symbole_ascii(titre[i], s);
        if (n + m > VUE_ONGLET_TITRE - 1) break;
        for (k = 0; k < m; k++) t[n++] = s[k];
    }
    t[n] = 0;
}

int vue_onglets(struct Vue *v, int onglet, int nb)
{
    int h = nb < 2 ? 0 : v->rvb ? (v->horizon ? 32 : 26) : v->rivage ? 12 * vue_echelle : v->boutons ? v->hligne + 6 : 0;
    int change = h != v->onglets_haut;
    v->onglet = onglet;
    v->nb_onglets = nb;
    if (change && v->rvb) {
        horizon_onglets(h);
        horizon_disposer(v);
    } else if (change) {
        v->haut += h - v->onglets_haut;
        page_disposer(v);
    }
    v->onglets_haut = (WORD)h;
    vue_titre(v, v->titre_page);
    return change;
}

int vue_onglet_a(const struct Vue *v, WORD x, WORD y, int *ferme)
{
    int k;
    if (!v->onglets_haut) return -1;
    for (k = 0; k < v->nb_onglets; k++) {
        Rect r = onglet_rect(v, k);
        if (!inside(r, x, y)) continue;
        *ferme = x >= r.x + r.w - CROIX_ZONE;
        return k;
    }
    return -1;
}

void vue_titre(struct Vue *v, const char *titre)
{
    static const char debut[] = "Caravelle - ";
    for (int k = 0; titre != v->titre_page && k < PAGE_TITRE; k++) if (!(v->titre_page[k] = titre[k])) break;
    int n = 0, i, debut_titre = sizeof("Caravelle") - 1;
    for (i = 0; debut[i]; i++) v->titre[n++] = debut[i];
    if (v->nb_onglets > 1) {
        v->titre[n++] = (char)('0' + v->onglet);
        v->titre[n++] = '/';
        v->titre[n++] = (char)('0' + v->nb_onglets);
        debut_titre = n;
        v->titre[n++] = ' ';
    }
    for (i = 0; titre[i]; i++) {                         /* RF2 : un symbole en ASCII */
        char s[3];
        int k, m = symbole_ascii(titre[i], s);
        if (n + m > (int)sizeof(v->titre) - 1) break;
        for (k = 0; k < m; k++) v->titre[n++] = s[k];
    }
    /* Pas de titre, ou la page d'accueil, dont le titre est « Caravelle » : « Caravelle » seul. */
    static const char nom[] = "Caravelle";
    for (i = 0; nom[i] && titre[i] == nom[i]; i++) {}
    if (!titre[0] || (!nom[i] && !titre[i])) n = debut_titre;
    v->titre[n] = 0;
    if (v->horizon) horizon_titre(v->titre);
    else SetWindowTitles(v->fenetre, (CONST_STRPTR)v->titre, (CONST_STRPTR)~0);
    if (v->onglets_haut) {
        vue_onglet_titre(v, v->onglet - 1, titre);
        onglets_dessiner(v);
    }
}

unsigned vue_lien_a(const struct Vue *v, const struct Page *p, WORD x, WORD y)
{
    if (x < v->gauche || y < v->haut || y >= v->haut + v->hauteur) return 0;
    LONG py = v->defilement + (y - v->haut);
    unsigned long i;
    LONG xr = x - XP(v);                                   /* décalée sur le côté (S57) */
    if (p->moteur) {                                     /* S160 */
        const struct Op *o = p->moteur->pret ? affiche_a(&p->moteur->affiche, (int)(x - v->gauche + v->decalage), (int)py) : NULL;
        return o ? o->lien : 0;
    }
    unsigned k;
    for (i = page_ligne_a(p, py); i < page_nb_lignes(p); i++) {   /* RF90 : plusieurs lignes peuvent couvrir py */
    const struct Ligne *l = page_ligne(p, i);
    if (l->y > py) break;
    if (l->y + (l->hauteur ? l->hauteur : v->hligne) <= py) continue;
    for (k = 0; k < l->nb; k++) {
        const struct Morceau *m = &l->morceaux[k];
        LONG w = 0;
        if (m->style & STYLE_FOND) continue;              /* une bande de fond (S26) */
        if (m->style & STYLE_IMAGE) {                     /* une image dans un lien : toute sa largeur */
            const struct ImagePage *im = page_image(p, m->n);
            w = im ? im->largeur : 0;
        } else {
            w += mep_largeur_morceau(p->g, m);   /* S44, RF85 */
            w = largeur_montree(p, m, w);
        }
        if (m->lien && xr >= m->x && xr < m->x + w) return m->lien;
    }
    }
    return 0;
}

/* Un mot de passe dans un gadget de saisie : le gadget ne tient que des étoiles, ce qui est tapé est gardé ici. Chaque touche arrive déjà faite dans
   WorkBuffer : la longueur et le curseur disent ce qui a changé. L'annulation d'Intuition (Amiga-Q) rendrait des étoiles : refusée.
   Appelé par la tâche d'Intuition : aucun appel au système. */
static char champ_secret[CHAMP_MAX + 1];

/* Ctrl-C et Ctrl-V (ou Amiga droite) : le gadget les refuserait ; il se termine et GADGETUP porte la touche. Tab aussi : Intuition activerait
   le gadget suivant de la fenêtre, la barre d'adresse, et un mot de passe s'y taperait en clair. */
__attribute__((used)) ULONG champ_touche(struct SGWork *w, ULONG *message)
{
    UWORD code = w->Code;
    if (*message != SGH_KEY) return 0;
    if (w->IEvent && (w->IEvent->ie_Qualifier & IEQUALIFIER_RCOMMAND)) code &= 31;
    else if (code >= 32) return ~0UL;
    if (code == 3 || code == 9 || code == 22) {
        w->Code = code;
        w->Actions = SGA_END;
    }
    return ~0UL;
}

__attribute__((used)) ULONG champ_secret_touche(struct SGWork *w, ULONG *message)
{
    int avant = w->StringInfo->NumChars, apres = w->NumChars, ici = w->BufferPos, i;
    if (!champ_touche(w, message)) return 0;
    if (w->Actions == SGA_END) return ~0UL;
    if (w->EditOp == EO_RESET || w->EditOp == EO_UNDO || w->EditOp == EO_BIGCHANGE) {
        w->Actions = SGA_BEEP;
        return ~0UL;
    }
    if (!(w->Actions & SGA_USE) || avant > CHAMP_MAX || apres > CHAMP_MAX) return ~0UL;
    if (w->EditOp == EO_INSERTCHAR && apres == avant + 1 && ici > 0) {
        for (i = apres; i >= ici; i--) champ_secret[i] = champ_secret[i - 1];
        champ_secret[ici - 1] = w->WorkBuffer[ici - 1];
    } else if (w->EditOp == EO_REPLACECHAR && ici > 0) {
        champ_secret[ici - 1] = w->WorkBuffer[ici - 1];
        champ_secret[apres] = 0;
    } else if (apres < avant) {
        for (i = ici; i <= apres; i++) champ_secret[i] = champ_secret[i + avant - apres];
        champ_secret[apres] = 0;
    }
    for (i = 0; i < apres; i++) w->WorkBuffer[i] = '*';
    return ~0UL;
}
__asm__(".text\n.even\n_champ_entree:\n move.l %a1,-(%sp)\n move.l %a2,-(%sp)\n jsr _champ_touche\n addq.l #8,%sp\n rts\n");
__asm__(".text\n.even\n_champ_secret_entree:\n move.l %a1,-(%sp)\n move.l %a2,-(%sp)\n jsr _champ_secret_touche\n addq.l #8,%sp\n rts\n");
extern ULONG champ_entree(void), champ_secret_entree(void);
static struct Hook champ_crochet = { { NULL, NULL }, champ_entree, NULL, NULL };
static struct Hook champ_secret_crochet = { { NULL, NULL }, champ_secret_entree, NULL, NULL };

static BOOL champ_poser(struct Vue *v, const struct Page *p, unsigned lien, const char *valeur, int max, WORD x, WORD y, WORD l)
{
    const struct Champ *c = page_champ_lu(p, page_champ_de_lien(p, lien));
    BOOL secret = c && c->genre == CHAMP_MOTDEPASSE;
    char etoiles[CHAMP_MAX + 1];
    struct NewGadget ng = {0};
    struct Gadget *g;
    if (secret) {
        int i;
        if (max > CHAMP_MAX) max = CHAMP_MAX;
        for (i = 0; valeur && valeur[i] && i < max; i++) champ_secret[i] = valeur[i], etoiles[i] = '*';
        champ_secret[i] = etoiles[i] = 0;
        valeur = etoiles;
    }
    ng.ng_LeftEdge = x;
    ng.ng_TopEdge = y;
    ng.ng_Width = l;
    ng.ng_Height = (WORD)v->hligne;
    ng.ng_TextAttr = v->fenetre->WScreen->Font;          /* la police de l'écran : elle tient dans une ligne */
    ng.ng_VisualInfo = v->visuel;
    ng.ng_GadgetID = VUE_ID_CHAMP;
    g = CreateContext(&v->champ_liste);
    if (g) g = CreateGadget(STRING_KIND, g, &ng, GTST_String, (ULONG)valeur, GTST_MaxChars, (ULONG)max,
                            GTST_EditHook, (ULONG)(secret ? &champ_secret_crochet : &champ_crochet), TAG_END);
    if (!g) {
        FreeGadgets(v->champ_liste);
        v->champ_liste = NULL;
        return FALSE;
    }
    v->champ_gadget = g;
    v->champ_cache = secret;
    v->champ_lien = lien;
    AddGList(v->fenetre, v->champ_liste, (UWORD)~0, -1, NULL);
    RefreshGList(v->champ_liste, v->fenetre, NULL, -1);
    GT_RefreshWindow(v->fenetre, NULL);
    ActivateGadget(g, v->fenetre, NULL);
    return TRUE;
}

/* S160 : le champ en saisie d'une page d'Horizon : son texte, son curseur ; max à 0 : aucun. */
static struct { char texte[ZONE_MAX + 1]; int max; UiEdit ou; } champ_saisi;

static const char *champ_saisie_texte(int *debut, int *curseur)   /* NULL sans saisie */
{
    *debut = champ_saisi.ou.anchor;
    *curseur = champ_saisi.ou.cursor;
    return champ_saisi.max ? champ_saisi.texte : NULL;
}

static void champ_salir(struct Vue *v, const struct Page *p)
{
    int x, y, l, h;
    if (p->moteur && p->moteur->pret && v->champ_lien && affiche_lien(&p->moteur->affiche, v->champ_lien, &x, &y, &l, &h)) salir(x, y, x + l, y + h);
    vue_peindre_images(v, p);
}

/* Dans une zone de texte : la même colonne, une ligne tapée plus haut ou plus bas. */
static void champ_ligne(int n, int bas, int etendre)
{
    const char *t = champ_saisi.texte;
    int c = champ_saisi.ou.cursor, debut = c, col, d;
    while (debut > 0 && t[debut - 1] != '\n') debut--;
    col = c - debut;
    if (bas) {
        for (d = c; d < n && t[d] != '\n'; d++) {}
        d = d < n ? d + 1 : n;
        if (d == n && (!n || t[n - 1] != '\n')) col = 0;
    } else {
        for (d = debut ? debut - 1 : 0; d > 0 && t[d - 1] != '\n'; d--) {}
        if (!debut) col = 0;
    }
    while (col-- > 0 && d < n && t[d] != '\n') d++;
    ui_place(&champ_saisi.ou, d, n, etendre);
}

int vue_champ_touche(struct Vue *v, const struct Page *p, ULONG classe, UWORD code, UWORD qualif)
{
    int n = taille(champ_saisi.texte), maj = (qualif & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) != 0;
    const struct Champ *c = page_champ_lu(p, page_champ_de_lien(p, v->champ_lien));
    int zone = c && c->genre == CHAMP_ZONE;
    if (!champ_saisi.max) return VUE_SAISIE_NON;
    if (classe == IDCMP_RAWKEY) {
        if (zone && (code == 0x4C || code == 0x4D)) champ_ligne(n, code == 0x4D, maj);
        else if (code != 0x4F && code != 0x4E) return code & 0x80 || (code >= 0x60 && code <= 0x67) ? VUE_SAISIE_GARDEE : VUE_SAISIE_NON;   /* relâchée ; Maj, Alt, Ctrl… */
        else ui_move(&champ_saisi.ou, n, code == 0x4E, maj);
    } else {
        if (code == 13 && zone) {                         /* une fin de ligne prend la place d'un caractère ordinaire */
            if (ui_edit(&champ_saisi.ou, champ_saisi.texte, n, champ_saisi.max, ' ') != UI_EDITED) return VUE_SAISIE_GARDEE;
            champ_saisi.texte[champ_saisi.ou.cursor - 1] = '\n';
            champ_salir(v, p);
            return VUE_SAISIE_GARDEE;
        }
        if (code == 13) return VUE_SAISIE_ALLER;
        if (code == 27 || code == 9) return VUE_SAISIE_FINIE;
        if (ui_edit(&champ_saisi.ou, champ_saisi.texte, n, champ_saisi.max, code) == UI_IGNORED) return VUE_SAISIE_GARDEE;
    }
    champ_salir(v, p);
    return VUE_SAISIE_GARDEE;
}

BOOL vue_champ_ouvrir(struct Vue *v, const struct Page *p, unsigned lien, const char *valeur, int max)
{
    unsigned long i;
    vue_champ_fermer(v);
    if (v->rvb && p->moteur) {
        int n;
        if (max > ZONE_MAX) max = ZONE_MAX;
        for (n = 0; valeur && valeur[n] && n < max; n++) champ_saisi.texte[n] = valeur[n];
        champ_saisi.texte[n] = 0;
        champ_saisi.max = max;
        champ_saisi.ou.anchor = champ_saisi.ou.cursor = n;
        champ_saisi.ou.offset = 0;
        v->champ_lien = lien;
        champ_salir(v, p);
        return TRUE;
    }
    if (!GadToolsBase || !v->visuel) return FALSE;
    if (p->moteur) {
        int x, y, l, h;
        if (!affiche_lien(&p->moteur->affiche, lien, &x, &y, &l, &h)) return FALSE;
        x += (int)(v->gauche - v->decalage);
        y += (int)(v->haut - v->defilement) + (h - v->hligne) / 2;
        if (x < v->gauche || x + l > v->gauche + v->largeur || y < v->haut || y + v->hligne > v->haut + v->page_hauteur) return FALSE;
        return champ_poser(v, p, lien, valeur, max, (WORD)x, (WORD)y, (WORD)(l < 24 ? 24 : l));
    }
    for (i = page_ligne_a(p, v->defilement); i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        unsigned k;
        if (l->y >= v->defilement + v->hauteur) break;
        if (!visible(v, l)) continue;
        for (k = 0; k < l->nb; k++) {
            const struct Morceau *m = &l->morceaux[k];
            WORD gx, gy;
            LONG w = 0;
            if (m->lien != lien || (m->style & (STYLE_FOND | STYLE_IMAGE))) continue;
            w += mep_largeur_morceau(v->g, m);
            w = largeur_montree(p, m, w);
            gx = (WORD)(XP(v) + m->x);
            if (gx < v->gauche || gx + (w < 24 ? 24 : w) > v->gauche + v->largeur) continue;
            gy = (WORD)(v->haut + (l->y - v->defilement));
            if (l->hauteur > v->hligne && page_champ_de_lien(p, lien) >= 0 &&
                page_champ_lu(p, page_champ_de_lien(p, lien))->haut)   /* RF59 : au milieu de sa boîte */
                gy = (WORD)(gy + (l->hauteur - v->hligne) / 2);
            return champ_poser(v, p, lien, valeur, max, gx, gy, (WORD)(w < 24 ? 24 : w));
        }
    }
    return FALSE;
}

const char *vue_champ_texte(const struct Vue *v)
{
    if (champ_saisi.max) return champ_saisi.texte;
    if (v->champ_gadget && v->champ_cache) return champ_secret;
    return v->champ_gadget ? (const char *)((struct StringInfo *)v->champ_gadget->SpecialInfo)->Buffer : NULL;
}

void vue_champ_fermer(struct Vue *v)
{
    if (champ_saisi.max) {
        champ_saisi.max = 0;
        v->champ_lien = 0;
        return;
    }
    if (!v->champ_liste) return;
    if (v->fenetre) RemoveGList(v->fenetre, v->champ_liste, -1);
    FreeGadgets(v->champ_liste);
    v->champ_liste = v->champ_gadget = NULL;
    v->champ_lien = 0;
}

/* S160 : le lien (ou le champ) amené dans la vue ; rend 1 si la zone a été redessinée. */
int vue_amener_lien(struct Vue *v, const struct Page *p, unsigned lien)
{
    int x, y, l, h;
    LONG max = page_hauteur(p) - v->hauteur, d;
    if (!p->moteur || !affiche_lien(&p->moteur->affiche, lien, &x, &y, &l, &h) || (y >= v->defilement && y + h <= v->defilement + v->hauteur)) return 0;
    d = y - v->hauteur / 3;
    if (max < 0) max = 0;
    v->defilement = d < 0 ? 0 : d > max ? max : d;
    vue_dessiner(v, p);
    return 1;
}

void vue_aller(struct Vue *v, const struct Page *p, LONG y)
{
    LONG max = page_hauteur(p) - v->hauteur;
    if (y > max) y = max;
    if (y < 0) y = 0;
    if (y == v->defilement) return;
    v->defilement = y;
    vue_dessiner(v, p);
}

int vue_amener(struct Vue *v, const struct Page *p, unsigned long i)
{
    const struct Ligne *l = page_ligne(p, i);
    if (!l || visible(v, l)) return 0;
    LONG h = v->hligne, max = page_hauteur(p) - v->hauteur;
    LONG d = (l->y - v->hauteur / 3) / h * h;
    if (max < 0) max = 0;
    max = (max + h - 1) / h * h;
    v->defilement = calee(p, d < 0 ? 0 : (d > max ? max : d), 0);   /* sur le haut d'une ligne (S44) */
    vue_dessiner(v, p);
    return 1;
}

int vue_ancre(const struct Vue *v, const struct Page *p, WORD x, WORD y, struct Ancre *a)
{
    if (p->moteur && !p->moteur->pret) return 0;
    return page_ancre(p, v->g, p->moteur ? x - v->gauche + v->decalage : x - XP(v), v->defilement + (y - v->haut), a);
}

/* À redessiner : ce qui est visible du texte d'une place à l'autre. */
static void choix_redessiner(struct Vue *v, const struct Page *p, const struct Ancre *a, const struct Ancre *b)
{
    LONG bas = v->defilement + v->page_hauteur, y0 = bas, y1 = 0;
    int k, nb = page_choisir(p, v->g, a, b, v->defilement, bas, v->choisies, PARTS_CHOISIES);
    for (k = 0; k < nb; k++) {
        const struct Part *q = &v->choisies[k];
        if (p->moteur) salir(q->x - 2, q->y, q->x + q->l + 2, q->y + q->h);
        if (q->y < y0) y0 = q->y;
        if (q->y + q->h > y1) y1 = q->y + q->h;
    }
    v->choisies_a = -1;
    if (p->moteur) {
        vue_peindre_images(v, p);
        return;
    }
    if (!nb) return;
    for (unsigned long i = page_ligne_a(p, v->defilement); i < page_nb_lignes(p); i++) {
        const struct Ligne *l = page_ligne(p, i);
        if (l->y >= y1) break;
        if (l->y + (l->hauteur ? l->hauteur : v->hligne) > y0) dessiner_dans_vue(v, p, l);
    }
}

void vue_choisir(struct Vue *v, const struct Page *p, const struct Ancre *a, const struct Ancre *b)
{
    struct Ancre a0 = v->choisi_a, b0 = v->choisi_b;
    int avant = v->choisi, mot = v->trouve.nb;
    if (a && !v->choisies && !(v->choisies = AllocVec(PARTS_CHOISIES * sizeof(struct Part), MEMF_ANY))) return;
    if ((v->choisi = a != NULL)) {
        v->choisi_a = *a;
        v->choisi_b = *b;
        v->choisies_a = -1;
        v->trouve.nb = 0;
    }
    if (a && mot) {
        vue_dessiner(v, p);
        return;
    }
    if (avant && a && a0.i == a->i && a0.j == a->j && a0.o == a->o) {   /* le choix s'étend : ce qui change seulement */
        choix_redessiner(v, p, &b0, b);
        return;
    }
    if (avant) choix_redessiner(v, p, &a0, &b0);
    if (a) choix_redessiner(v, p, a, b);
}

int vue_saisie_ouverte(const struct Vue *v)
{
    return (v->rivage && v->saisie_active) || champ_saisi.max || v->champ_gadget;
}

int vue_saisie_choisie(const struct Vue *v)
{
    const UiEdit *e = v->rivage && v->saisie_active ? &edition : champ_saisi.max ? &champ_saisi.ou : NULL;
    return e && e->anchor != e->cursor;
}

int vue_saisie_copier(const struct Vue *v, const struct Page *p, char *sortie, int taille_max)
{
    int barre = v->rivage && v->saisie_active, i, de, a;
    const char *t = barre ? v->saisie : champ_saisi.texte;
    const UiEdit *e = barre ? &edition : &champ_saisi.ou;
    const struct Champ *c = barre ? NULL : page_champ_lu(p, page_champ_de_lien(p, v->champ_lien));
    if (!barre && v->champ_gadget && !v->champ_cache) {  /* pas de choix dans un gadget : tout son texte */
        for (t = vue_champ_texte(v), i = 0; t[i] && i < taille_max; i++) sortie[i] = t[i];
        return i;
    }
    if (!barre && (!champ_saisi.max || !c || c->genre == CHAMP_MOTDEPASSE)) return 0;
    de = ui_first(e);
    a = ui_last(e);
    if (de == a) de = 0, a = taille(t);
    for (i = 0; de < a && i < taille_max; ) sortie[i++] = t[de++];
    return i;
}

/* Dans le gadget d'un champ, à son curseur ; une fin de ligne devient une espace. */
static int champ_coller(struct Vue *v, const char *t)
{
    struct StringInfo *si = (struct StringInfo *)v->champ_gadget->SpecialInfo;
    char tout[CHAMP_MAX + 1];
    int ici = si->BufferPos, max = si->MaxChars - 1, n = 0, i;
    const char *avant = vue_champ_texte(v);
    if (max > CHAMP_MAX) max = CHAMP_MAX;
    for (; n < ici && n < max && avant[n]; n++) tout[n] = avant[n];
    for (i = taille(avant + n); *t && n + i < max; t++) {
        int fin = *t == '\n' || *t == '\t';
        if (fin && !t[1]) break;
        if (fin || ((unsigned char)*t & 127) >= 32) tout[n++] = fin ? ' ' : *t;
    }
    for (avant += ici, ici = n; *avant && n < max; ) tout[n++] = *avant++;
    tout[n] = 0;
    if (v->champ_cache) for (i = 0; i <= n; i++) {
        champ_secret[i] = tout[i];
        if (i < n) tout[i] = '*';
    }
    GT_SetGadgetAttrs(v->champ_gadget, v->fenetre, NULL, GTST_String, (ULONG)tout, TAG_END);
    si->BufferPos = (WORD)ici;
    ActivateGadget(v->champ_gadget, v->fenetre, NULL);
    return 1;
}

int vue_saisie_coller(struct Vue *v, const struct Page *p, const char *t)
{
    int barre = v->rivage && v->saisie_active, max = barre ? VUE_ADRESSE_MAX : champ_saisi.max, n, recoller;
    char *d = barre ? v->saisie : champ_saisi.texte;
    UiEdit *e = barre ? &edition : &champ_saisi.ou;
    const struct Champ *c = barre ? NULL : page_champ_lu(p, page_champ_de_lien(p, v->champ_lien));
    while (*t == ' ' || *t == '\n') t++;
    if (!barre && v->champ_gadget) return champ_coller(v, t);
    if (!max) {                                          /* la barre de GadTools : son texte entier */
        char ligne[VUE_ADRESSE_MAX + 1];
        if (v->rivage || !v->adresse) return 0;
        for (n = 0; t[n] && t[n] != ' '; n++) {}
        recoller = !t[n];
        for (n = 0; *t && n < VUE_ADRESSE_MAX; t++) {
            int fin = *t == '\n' || *t == '\t';
            if (!fin || (t[1] && !recoller)) ligne[n++] = fin ? ' ' : *t;
        }
        ligne[n] = 0;
        GT_SetGadgetAttrs(v->adresse, v->fenetre, NULL, GTST_String, (ULONG)ligne, TAG_END);
        ActivateGadget(v->adresse, v->fenetre, NULL);
        return 1;
    }
    for (n = 0; t[n] && t[n] != ' '; n++) {}
    recoller = barre && !t[n];                           /* une adresse coupée en deux lignes */
    for (n = taille(d); *t; t++) {
        int fin = *t == '\n' || *t == '\t', etat;
        if (fin && (!t[1] || recoller)) continue;
        if ((etat = ui_edit(e, d, n, max, fin ? ' ' : (unsigned char)*t)) == UI_FULL) break;
        if (etat != UI_EDITED) continue;
        if (*t == '\n' && c && c->genre == CHAMP_ZONE) d[e->cursor - 1] = '\n';
        n = taille(d);
    }
    if (barre) champ_dessiner(v);
    else champ_salir(v, p);
    return 1;
}

void vue_amener_trouve(struct Vue *v, const struct Page *p)
{
    const struct Part *q = v->trouve.parts;
    if (v->trouve.nb && deborde(v, p) && (q->x < v->decalage || q->x + q->l > v->decalage + v->g->largeur)) {
        v->decalage = q->x + q->l > v->g->largeur ? q->x + q->l - v->g->largeur / 2 : 0;
        decalage_borner(v, p);
    }
    if (v->trouve.nb && (q->y < v->defilement || q->y + q->h > v->defilement + v->hauteur)) {
        LONG d = q->y - v->hauteur / 3, max = page_hauteur(p) - v->hauteur;
        if (!p->moteur && vue_amener(v, p, page_ligne_a(p, q->y))) return;
        if (max < 0) max = 0;
        v->defilement = d < 0 ? 0 : d > max ? max : d;
    }
    vue_dessiner(v, p);
}

/* --- Les messages et la surface (G5, S78) --- */
struct IntuiMessage *vue_message(struct Vue *v, int *suite)
{
    *suite = VUE_MESSAGE_PASSE;
    if (v->horizon) return horizon_message(suite);
    return GadToolsBase ? GT_GetIMsg(v->fenetre->UserPort) : (struct IntuiMessage *)GetMsg(v->fenetre->UserPort);
}

void vue_rendre(struct Vue *v, struct IntuiMessage *m)
{
    if (v->horizon || !GadToolsBase) ReplyMsg((struct Message *)m);
    else GT_ReplyIMsg(m);
}

int vue_surface_changee(struct Vue *v)
{
    if (!v->horizon || !horizon_surface()) return 0;
    horizon_disposer(v);
    barres_effacer(v);
    return 1;
}

void vue_copier(void *v)
{
    if (((struct Vue *)v)->rvb) horizon_tout_presenter();
}

void vue_presenter(struct Vue *v)
{
    if (!v->rvb) return;
    BeginRefresh(v->fenetre);
    horizon_tout_presenter();
    EndRefresh(v->fenetre, TRUE);
}
