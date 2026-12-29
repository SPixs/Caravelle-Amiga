/* cadre.c : le cadre en vraies couleurs d'une fenêtre d'Intuition (cadre.h). Les fonctions suivent le contrat d'UiHorizonAPI ; celles que horizon.c n'emploie
 * qu'avec Rivage Horizon (sa fenêtre, ses messages, son titre) ne font rien ici. */
#include <proto/exec.h>
#include <proto/graphics.h>
#define SCALE 1
#define DEPTH 8
#include "rivage_ui.h"
#include "horizon.h"
#include "cadre.h"
#include "rvb.h"
#include "icones_cadre.h"

#define PAPIER 0xF1F5F9UL
#define BANDE_FOND 0x142E47UL
#define ENCRE 0x183049UL
#define VIF 0x009391UL                                   /* le turquoise, sur un fond clair ; CLAIR : sur un fond sombre */
#define CLAIR 0x5CE1D0UL
#define BORD 0xB0B9C6UL
#define CHOIX 0xB5E0E4UL
#define RAYON 6

static struct Window *fenetre;
static struct Peintre peintre;                           /* pour les lettres */
static struct PoliceDessin repli;
static UBYTE coins[RAYON][RAYON];                        /* la part couverte du coin en haut à gauche d'un rectangle arrondi, sur 16 */

static int longueur(const char *t)
{
    int n = 0;
    while (t[n]) n++;
    return n;
}

static struct Rvb rvb(ULONG c)
{
    struct Rvb r = {(UBYTE)(c >> 16), (UBYTE)(c >> 8), (UBYTE)c};
    return r;
}

/* r, coupé par l'intérieur de la fenêtre ; 0 s'il n'en reste rien. */
static int couper(Rect *r)
{
    int x0 = r->x, y0 = r->y, x1 = x0 + r->w, y1 = y0 + r->h;
    if (x0 < fenetre->BorderLeft) x0 = fenetre->BorderLeft;
    if (y0 < fenetre->BorderTop) y0 = fenetre->BorderTop;
    if (x1 > fenetre->Width - fenetre->BorderRight) x1 = fenetre->Width - fenetre->BorderRight;
    if (y1 > fenetre->Height - fenetre->BorderBottom) y1 = fenetre->Height - fenetre->BorderBottom;
    if (x0 >= x1 || y0 >= y1) return 0;
    *r = (Rect){(short)x0, (short)y0, (short)(x1 - x0), (short)(y1 - y0)};
    return 1;
}

static void remplir(Rect r, ULONG c)
{
    UBYTE *d, *p;
    LONG pas = rvb_pas();
    int k;
    if (!couper(&r)) return;
    p = d = rvb_pixels() + r.y * pas + 3L * r.x;
    for (k = 0; k < r.w; k++) *p++ = (UBYTE)(c >> 16), *p++ = (UBYTE)(c >> 8), *p++ = (UBYTE)c;
    for (k = 1; k < r.h; k++) CopyMem(d, d + k * pas, 3UL * (ULONG)r.w);
}

/* Le pixel (x, y), de part / sur dans la couleur c. */
static void meler(int x, int y, ULONG c, int part, int sur)
{
    UBYTE *p;
    int k;
    if (x < fenetre->BorderLeft || y < fenetre->BorderTop || x >= fenetre->Width - fenetre->BorderRight || y >= fenetre->Height - fenetre->BorderBottom) return;
    p = rvb_pixels() + y * rvb_pas() + 3L * x;
    for (k = 16; k >= 0; k -= 8, p++) *p = (UBYTE)(*p + ((int)((c >> k) & 255) - *p) * part / sur);
}

static void arrondi(Rect r, ULONG c)
{
    int i, j;
    if (r.w < 2 * RAYON || r.h < 2 * RAYON) {
        remplir(r, c);
        return;
    }
    remplir((Rect){(short)(r.x + RAYON), r.y, (short)(r.w - 2 * RAYON), RAYON}, c);
    remplir((Rect){r.x, (short)(r.y + RAYON), r.w, (short)(r.h - 2 * RAYON)}, c);
    remplir((Rect){(short)(r.x + RAYON), (short)(r.y + r.h - RAYON), (short)(r.w - 2 * RAYON), RAYON}, c);
    for (j = 0; j < RAYON; j++)
        for (i = 0; i < RAYON; i++) {
            int a = coins[j][i];
            meler(r.x + i, r.y + j, c, a, 16);
            meler(r.x + r.w - 1 - i, r.y + j, c, a, 16);
            meler(r.x + i, r.y + r.h - 1 - j, c, a, 16);
            meler(r.x + r.w - 1 - i, r.y + r.h - 1 - j, c, a, 16);
        }
}

/* --- les lettres --- */

static int taille_de(LONG police) { return police == UI_H_SMALL ? 13 : police == UI_H_HEADING ? 20 : 15; }

static int sorte(LONG police) { return lisse_sorte(peintre.g->lisse, 10 * taille_de(police), LISSE_SANS, 0); }

static int chasse(LONG police, const char *t, int n)
{
    int i, w = 0;
    if (peintre.g->lisse) return (int)((lisse_largeur(peintre.g->lisse, sorte(police), police == UI_H_BOLD ? STYLE_GRAS : 0, 0, t, n) + 32) >> 6);
    for (i = 0; i < n; i++) w += peintre.g->chasse[0][(UBYTE)t[i]];
    return w;
}

/* n lettres depuis x, centrées en hauteur sur cy, coupées à x + limite. */
static void ecrire(LONG police, const char *t, int n, int x, int cy, int limite, ULONG c)
{
    Rect r = {(short)x, fenetre->BorderTop, (short)limite, (short)(fenetre->Height - fenetre->BorderTop - fenetre->BorderBottom)};
    if (limite < 1 || !couper(&r)) return;
    peintre.s.pixels = rvb_pixels();
    peintre.s.pas = rvb_pas();
    peintre.s.largeur = fenetre->Width;
    peintre.s.hauteur = fenetre->Height;
    peintre.gauche = peintre.decoupe_x = r.x;
    peintre.haut = peintre.decoupe_y = r.y;
    peintre.largeur = peintre.decoupe_l = r.w;
    peintre.hauteur = peintre.page_hauteur = peintre.decoupe_h = r.h;
    if (peintre.g->lisse) peindre_lisse(&peintre, sorte(police), x, cy + (taille_de(police) * 36 + 50) / 100, t, n, police == UI_H_BOLD ? STYLE_GRAS : 0, rvb(c));
    else peindre_texte(&peintre, &repli, x, cy - repli.hauteur / 2 + repli.base, t, n, 0, rvb(c));
}

/* --- le contrat d'UiHorizonAPI --- */

static __stdargs LONG surface(UiHorizonWindow *w, UiHorizonSurface *s)
{
    (void)w;
    s->pixels = rvb_pixels();
    s->stride = rvb_pas();
    s->width = fenetre->Width - fenetre->BorderRight;
    s->height = fenetre->Height - fenetre->BorderBottom;
    s->title = s->rail = BANDE_FOND;
    s->active = 0x24496AUL;
    s->accent = VIF;
    s->light = CLAIR;
    s->selected = 0xD3E9EDUL;
    s->soft = 0x24496AUL;
    s->paper = PAPIER;
    return 0;
}

static __stdargs void presenter(UiHorizonWindow *w, Rect r)
{
    (void)w;
    if (couper(&r)) rvb_presenter(fenetre->RPort, r.x, r.y, r.x, r.y, r.w, r.h);
}

static __stdargs void titre(UiHorizonWindow *w, const char *t) { (void)w; (void)t; }
static __stdargs void fond(UiHorizonWindow *w, Rect r, ULONG c) { (void)w; remplir(r, c); }
static __stdargs void carte(UiHorizonWindow *w, Rect r, ULONG c) { (void)w; arrondi(r, c); }
static __stdargs void fermer(UiHorizonWindow *w) { (void)w; }

/* Ses deux couleurs dépendent de ce qui est dessous : clair dans la rangée du haut, sombre dans la bande d'état. */
static __stdargs void icone(UiHorizonWindow *w, LONG id, LONG x, LONG y)
{
    const UBYTE *p = icones[id], *d = rvb_pixels() + (y + ICONE_COTE / 2) * rvb_pas() + 3 * x;
    int sombre = d[0] < 128, i, j;
    (void)w;
    for (j = 0; j < ICONE_COTE; j++)
        for (i = 0; i < ICONE_COTE; i++, p++)
            if (*p & 127) meler((int)x + i, (int)y + j, *p & 128 ? (sombre ? CLAIR : VIF) : sombre ? 0xFFFFFFUL : ENCRE, *p & 127, 127);
}

static __stdargs LONG mesurer(LONG police, const char *t) { return chasse(police, t, longueur(t)); }

static __stdargs void etiquette(UiHorizonWindow *w, LONG police, const char *t, LONG x, LONG cy, LONG limite, ULONG c)
{
    int n = longueur(t), l = chasse(police, t, n);
    (void)w;
    if (l > limite) {                                    /* coupée avant la limite, trois points */
        int points = chasse(police, "...", 3);
        while (n > 0 && (l = chasse(police, t, n)) + points > limite) n--;
        ecrire(police, "...", 3, (int)x + l, (int)cy, (int)limite - l, c);
    }
    ecrire(police, t, n, (int)x, (int)cy, (int)limite, c);
}

#define RETRAIT 12                                       /* du bord du champ à son texte */

/* Le champ, son texte et, s'il a le clavier, son curseur ou ce qui y est choisi. e->offset : la première lettre montrée, avancée pour voir le curseur. */
static __stdargs void champ(UiHorizonWindow *w, Rect r, UiEdit *e, char *t, LONG n, LONG actif)
{
    int x = r.x + RETRAIT, place = r.w - 2 * RETRAIT, cy = r.y + r.h / 2, debut = 0, b = actif ? 2 : 1, w0;
    (void)w;
    remplir(r, PAPIER);
    arrondi(r, actif ? VIF : BORD);
    arrondi((Rect){(short)(r.x + b), (short)(r.y + b), (short)(r.w - 2 * b), (short)(r.h - 2 * b)}, 0xFFFFFFUL);
    if (actif) {
        if (e->offset > e->cursor) e->offset = e->cursor;
        for (w0 = chasse(UI_H_BODY, t + e->offset, e->cursor - e->offset); w0 > place - 2; e->offset++) w0 -= chasse(UI_H_BODY, t + e->offset, 1);
        while (e->offset > 0 && chasse(UI_H_BODY, t + e->offset - 1, (int)n - e->offset + 1) <= place - 2) e->offset--;   /* un texte raccourci */
        debut = e->offset;
        if (e->anchor != e->cursor) {
            int p = ui_first(e), d = ui_last(e), x0, x1;
            if (p < debut) p = debut;
            x0 = chasse(UI_H_BODY, t + debut, p - debut);
            x1 = chasse(UI_H_BODY, t + debut, d - debut);
            if (x1 > place) x1 = place;
            remplir((Rect){(short)(x + x0), (short)(cy - 10), (short)(x1 - x0), 20}, CHOIX);
        }
    }
    ecrire(UI_H_BODY, t + debut, (int)n - debut, x, cy, place, ENCRE);
    if (actif && e->anchor == e->cursor)
        remplir((Rect){(short)(x + chasse(UI_H_BODY, t + debut, e->cursor - debut)), (short)(cy - 9), 2, 18}, VIF);
}

/* x : depuis le début du texte. La lettre dont le bord est le plus près. */
static __stdargs void pointer(UiEdit *e, const char *t, LONG n, LONG x)
{
    int k = e->offset > n ? 0 : e->offset, avant = 0, w = 0;
    const char *d = t + k;
    while (k < n) {
        w = chasse(UI_H_BODY, d, (int)(t + k + 1 - d));
        if ((avant + w) / 2 > x) break;
        avant = w;
        k++;
    }
    ui_place(e, k, (int)n, 0);
}

static __stdargs void jauge(UiHorizonWindow *w, Rect r, ULONG fait, ULONG total, ULONG c)
{
    (void)w;
    remplir(r, 0x3A5873UL);
    if (!total) return;
    while (total > 0xFFFFFFUL) total >>= 8, fait >>= 8;  /* le produit tient dans 32 bits */
    r.w = (short)(fait >= total ? (ULONG)r.w : (ULONG)r.w * fait / total);
    remplir(r, c);
}

/* Une pointe de flèche : sens 0 haut, 1 bas, 2 gauche, 3 droite ; un trait de deux pixels, adouci. */
static void pointe(int cx, int cy, int sens, ULONG c)
{
    int k, j;
    for (k = -4; k <= 4; k++)
        for (j = 0; j < 3; j++) {
            int a = k < 0 ? -k : k, u = a - 2 + j, part = j == 1 ? 16 : 7;
            if (sens & 1) u = -u;
            if (sens < 2) meler(cx + k, cy + u, c, part, 16);
            else meler(cx + u, cy + k, c, part, 16);
        }
}

/* Une barre, dans le modèle UiScroll : son rail, son bouton arrondi, ses deux flèches au bout. force : tout peindre, sans montrer ; sinon, ce qui change. */
static __stdargs void barre(UiHorizonWindow *w, UiScroll *s, LONG force)
{
    Rect r = s->box;
    int h = s->horizontal, n = ui_scroll_track(s), unite = ui_scroll_unit(s), max = ui_scroll_max(s), i;
    if (n < unite) return;
    UiScrollImage ici, avant = s->old;
    ici.size = ui_scroll_size(s);
    ici.start = gui_ratio(n - ici.size, s->position, max, 0);
    ici.enabled = max > 0 ? 1 + (s->held == UI_SCROLL_THUMB) : 0;
    ici.less = s->position > 0 ? 1 + (s->hot && s->held == UI_SCROLL_LESS) : 0;
    ici.more = s->position < max ? 1 + (s->hot && s->held == UI_SCROLL_MORE) : 0;
    int tout = force || !s->painted;
    if (tout) remplir(r, PAPIER);
    if (tout || avant.start != ici.start || avant.size != ici.size || avant.enabled != ici.enabled) {
        int de = 0, a = n;
        if (!tout) {
            de = avant.start < ici.start ? avant.start : ici.start;
            a = avant.start + avant.size > ici.start + ici.size ? avant.start + avant.size : ici.start + ici.size;
        }
        Rect zone = h ? (Rect){(short)(r.x + de), r.y, (short)(a - de), r.h} : (Rect){r.x, (short)(r.y + de), r.w, (short)(a - de)};
        remplir(zone, PAPIER);
        if (ici.enabled) {
            Rect b = h ? (Rect){(short)(r.x + ici.start + 1), (short)(r.y + 3), (short)(ici.size - 2), (short)(r.h - 6)}
                       : (Rect){(short)(r.x + 3), (short)(r.y + ici.start + 1), (short)(r.w - 6), (short)(ici.size - 2)};
            arrondi(b, ici.enabled == 2 ? VIF : 0x8295A8UL);
        }
        if (!tout) presenter(w, zone);
    }
    for (i = 0; i < 2; i++) {
        int etat = i ? ici.more : ici.less, d = n + i * unite;
        if (!tout && etat == (i ? avant.more : avant.less)) continue;
        Rect z = h ? (Rect){(short)(r.x + d), r.y, (short)unite, r.h} : (Rect){r.x, (short)(r.y + d), r.w, (short)unite};
        remplir(z, PAPIER);
        if (etat == 2) arrondi((Rect){(short)(z.x + 1), (short)(z.y + 1), (short)(z.w - 2), (short)(z.h - 2)}, 0xD3E9EDUL);
        pointe(z.x + z.w / 2, z.y + z.h / 2, 2 * h + i, etat ? ENCRE : BORD);
        if (!tout) presenter(w, z);
    }
    s->old = ici;
    s->painted = 1;
}

const UiHorizonAPI *cadre_ouvrir(struct Window *f, UiHorizonWindow **poignee)
{
    static UiHorizonAPI api;
    int i, j, u, v;
    fenetre = f;
    for (j = 0; j < RAYON; j++)
        for (i = 0; i < RAYON; i++) {
            int dedans = 0;
            for (v = 0; v < 4; v++)                      /* seize points par pixel, en huitièmes */
                for (u = 0; u < 4; u++) {
                    int x = 8 * (RAYON - i) - 2 * u - 1, y = 8 * (RAYON - j) - 2 * v - 1;
                    dedans += x * x + y * y <= 64 * RAYON * RAYON;
                }
            coins[j][i] = (UBYTE)dedans;
        }
    /* Le contrat de Rivage : ses fonctions prennent leurs paramètres sur la pile, les nôtres aussi (outils/contrat_pile.py). */
    api.magic = UI_HORIZON_MAGIC;
    api.abi = UI_HORIZON_ABI;
    api.bytes = sizeof(api);
    api.close = fermer;
    api.surface = surface;
    api.present = presenter;
    api.title = titre;
    api.fill = fond;
    api.card = carte;
    api.icon = icone;
    api.measure = mesurer;
    api.label = etiquette;
    api.field = champ;
    api.point = pointer;
    api.meter = jauge;
    api.scroll = barre;
    *poignee = (UiHorizonWindow *)&fenetre;
    return &api;
}

void cadre_lettres(const struct Gabarit *g, const struct TextFont *f)
{
    peintre.g = g;
    horizon_police(&repli, f);
}
