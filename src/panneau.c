/* panneau.c : la liste posée par-dessus la page (panneau.h). */
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include "vue.h"
#include "panneau.h"
#define SCALE 1
#define DEPTH 8
#include "rivage_ui.h"
#include "horizon.h"

#define TEXTE_MAX 120
static struct {
    PanneauLigne ligne;
    void *ctx;
    int x, y, l, h, pas, nb, visibles, haut, choix;
    int molette;                                         /* défilée à la souris : le choix peut sortir de la vue */
} p;

int panneau_ouvert(void) { return p.nb > 0; }
void panneau_fermer(void) { p.nb = 0; }

static void suivre_choix(void)
{
    if (p.choix < p.haut) p.haut = p.choix;
    if (p.choix >= p.haut + p.visibles) p.haut = p.choix - p.visibles + 1;
    if (p.haut > p.nb - p.visibles) p.haut = p.nb - p.visibles;
    if (p.haut < 0) p.haut = 0;
}

int panneau_ouvrir(struct Vue *v, int x, int y, int l, int h, PanneauLigne ligne, void *ctx, int choix)
{
    char t[TEXTE_MAX];
    int n, large = l, dessous, dessus, droite = v->gauche + v->largeur, bas = v->haut + v->page_hauteur, car = v->rvb ? 9 : v->fenetre->RPort->TxWidth;
    p.nb = 0;
    for (n = 0; n < 2000 && ligne(ctx, n, t, sizeof(t)); n++) {
        int k = 0;
        while (t[k]) k++;
        if (k * car + 28 > large) large = k * car + 28;
    }
    if (!n) return 0;
    p.ligne = ligne;
    p.ctx = ctx;
    p.pas = v->rvb ? 24 : v->fenetre->RPort->TxHeight + 3;
    dessous = bas - (y + h) - 2;
    dessus = y - v->haut - 2;
    p.visibles = n;
    if (n * p.pas + 4 > dessous) {
        int place = dessous >= dessus || n * p.pas + 4 <= dessous ? dessous : dessus;
        if (place < 6 * p.pas) place = v->page_hauteur - 4;   /* un champ au milieu d'une petite fenêtre : toute la hauteur */
        p.visibles = (place - 4) / p.pas < n ? (place - 4) / p.pas : n;
        if (p.visibles < 1) p.visibles = 1;
        p.y = place == dessous ? y + h : place == dessus ? y - (p.visibles * p.pas + 4) : v->haut + 2;
    } else {
        p.y = y + h;
    }
    if (large > v->largeur - 8) large = v->largeur - 8;
    p.x = x + large > droite - 4 ? droite - 4 - large : x;
    if (p.x < v->gauche + 4) p.x = v->gauche + 4;
    if (p.y < v->haut) p.y = v->haut;
    p.l = large;
    p.h = p.visibles * p.pas + 4;
    p.nb = n;
    p.haut = 0;
    p.choix = choix >= 0 && choix < n ? choix : 0;
    p.molette = 0;
    suivre_choix();
    panneau_dessiner(v);
    return 1;
}

/* Une bande à droite montre où l'on est dans une liste plus longue que la vue. */
static void repere(int *y, int *h)
{
    *h = p.h * p.visibles / p.nb;
    if (*h < 8) *h = 8;
    *y = p.y + (p.nb > p.visibles ? (p.h - *h) * p.haut / (p.nb - p.visibles) : 0);
}

void panneau_dessiner(struct Vue *v)
{
    char t[TEXTE_MAX];
    int k, ry, rh, long_ = p.nb > p.visibles;
    if (!p.nb) return;
    repere(&ry, &rh);
    if (v->rvb) {
        Rect tout = {(short)p.x, (short)p.y, (short)p.l, (short)p.h}, fond = {(short)(p.x + 1), (short)(p.y + 1), (short)(p.l - 2), (short)(p.h - 2)};
        horizon_remplir(tout, 0x808890);
        horizon_remplir(fond, 0x1C2733);
        for (k = 0; k < p.visibles && p.ligne(p.ctx, p.haut + k, t, sizeof(t)); k++) {
            int y = p.y + 2 + k * p.pas;
            Rect r = {(short)(p.x + 2), (short)y, (short)(p.l - 4 - (long_ ? 8 : 0)), (short)p.pas};
            if (p.haut + k == p.choix) horizon_remplir(r, 0x2F6FB3);
            horizon_lettre(t, p.x + 12, y + p.pas / 2, p.l - 24, 0xFFFFFF);
        }
        if (long_) {
            Rect r = {(short)(p.x + p.l - 8), (short)ry, 6, (short)rh};
            horizon_remplir(r, 0xA0A8B0);
        }
        horizon_presenter(tout);
        return;
    }
    {
        struct RastPort *rp = v->fenetre->RPort;
        struct DrawInfo *di = GetScreenDrawInfo(v->fenetre->WScreen);
        const UWORD *stylos = di ? di->dri_Pens : NULL;
        LONG fond = stylos ? stylos[BACKGROUNDPEN] : 0, encre = stylos ? stylos[TEXTPEN] : 1, pris = stylos ? stylos[FILLPEN] : 3, sur = stylos ? stylos[FILLTEXTPEN] : 2;
        v->rangs_surs = 0;                               /* la page ne sait plus ce qu'elle a à l'écran (vue.h) */
        SetDrMd(rp, JAM1);
        SetAPen(rp, encre);
        RectFill(rp, p.x, p.y, p.x + p.l - 1, p.y + p.h - 1);
        SetAPen(rp, fond);
        RectFill(rp, p.x + 1, p.y + 1, p.x + p.l - 2, p.y + p.h - 2);
        for (k = 0; k < p.visibles && p.ligne(p.ctx, p.haut + k, t, sizeof(t)); k++) {
            int y = p.y + 2 + k * p.pas, choisi = p.haut + k == p.choix, n = 0;
            struct TextExtent te;
            while (t[n]) n++;
            if (choisi) {
                SetAPen(rp, pris);
                RectFill(rp, p.x + 2, y, p.x + p.l - 3 - (long_ ? 8 : 0), y + p.pas - 1);
            }
            SetAPen(rp, choisi ? sur : encre);
            Move(rp, p.x + 8, y + 1 + rp->TxBaseline);
            n = (int)TextFit(rp, t, (ULONG)n, &te, NULL, 1, (ULONG)(p.l - 20), (ULONG)p.pas);
            if (n) Text(rp, t, (ULONG)n);
        }
        if (long_) {
            SetAPen(rp, encre);
            RectFill(rp, p.x + p.l - 7, ry, p.x + p.l - 3, ry + rh - 1);
        }
        if (di) FreeScreenDrawInfo(v->fenetre->WScreen, di);
    }
}

static int minuscule(int c) { return (c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7) ? c + 32 : c; }

int panneau_message(struct Vue *v, ULONG classe, UWORD code, int x, int y)
{
    int choix = p.choix, haut = p.haut;
    if (!p.nb || (classe != IDCMP_MOUSEBUTTONS && classe != IDCMP_RAWKEY && classe != IDCMP_VANILLAKEY)) return PANNEAU_AILLEURS;
    if (classe == IDCMP_MOUSEBUTTONS) {
        int k;
        if (code != SELECTDOWN) return code == MENUDOWN ? PANNEAU_LAISSE : PANNEAU_GARDE;
        if (x < p.x || x >= p.x + p.l || y < p.y || y >= p.y + p.h) return PANNEAU_LAISSE;
        k = p.haut + (y - p.y - 2) / p.pas;
        if (p.nb > p.visibles && x >= p.x + p.l - 14) {  /* la bande de droite : une vue plus haut ou plus bas */
            int ry, rh;
            repere(&ry, &rh);
            p.haut += y < ry ? -p.visibles : y >= ry + rh ? p.visibles : 0;
            p.molette = 1;
        } else {
            return k < 0 ? 0 : k >= p.nb ? p.nb - 1 : k;
        }
    } else if (classe == IDCMP_RAWKEY) {
        if (code == 0x4C) p.choix--;
        else if (code == 0x4D) p.choix++;
        else if (code == 0x7A) p.haut -= 3, p.molette = 1;
        else if (code == 0x7B) p.haut += 3, p.molette = 1;
        else return PANNEAU_GARDE;
    } else if (classe == IDCMP_VANILLAKEY) {
        if (code == 27) return PANNEAU_LAISSE;
        if (code == 13 || code == ' ') return p.choix;
        if (code > ' ') {                                /* une lettre : la ligne suivante qui commence par elle */
            char t[TEXTE_MAX];
            int k;
            for (k = 1; k <= p.nb; k++)
                if (p.ligne(p.ctx, (p.choix + k) % p.nb, t, sizeof(t)) && minuscule((UBYTE)t[0]) == minuscule(code)) {
                    p.choix = (p.choix + k) % p.nb;
                    break;
                }
        }
    }
    if (p.choix < 0) p.choix = 0;
    if (p.choix >= p.nb) p.choix = p.nb - 1;
    if (p.choix != choix) p.molette = 0;
    if (!p.molette) suivre_choix();
    if (p.haut > p.nb - p.visibles) p.haut = p.nb - p.visibles;
    if (p.haut < 0) p.haut = 0;
    if (p.choix != choix || p.haut != haut) panneau_dessiner(v);
    return PANNEAU_GARDE;
}
