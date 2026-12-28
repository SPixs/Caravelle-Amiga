/* geometrie.c : la place et le style des éléments numérotés d'une page disposée (geometrie.h). */
#include "geometrie.h"

/* Par numéro : vu, puis x0, y0, x1, y1 en 64es de pixel. Un élément en ligne : l'union de ses morceaux. Par paquets, pris quand un de leurs numéros se montre : un morceau de page n'en
   demande qu'un ou deux, et aucun ne veut un grand bloc de mémoire d'un seul tenant. */
#define PAR_PAQUET 200
struct Releve { int nombre, **paquets, manque; struct Reserve *r; };

static int *place_de(struct Releve *r, int k, int prendre)
{
    int **p = r->paquets + k / PAR_PAQUET, i;
    if (!*p) {
        if (!prendre) return 0;
        if (!(*p = (int *)reserve_prendre(r->r, 5UL * PAR_PAQUET * sizeof(int)))) {
            r->manque = 1;
            return 0;
        }
        for (i = 0; i < PAR_PAQUET; i++) (*p)[5 * i] = 0;
    }
    return *p + 5 * (k % PAR_PAQUET);
}

static int numero_de(const struct Noeud *n, int max)
{
    const char *v = n && n->genre == N_ELEMENT ? noeud_valeur(n, AT_CVL) : 0;
    int k = 0;
    if (!v) return 0;
    for (; *v >= '0' && *v <= '9' && k <= max; v++) k = k * 10 + *v - '0';
    return k <= max ? k : 0;
}

static void joindre(struct Releve *r, const struct Noeud *n, int x0, int y0, int x1, int y1)
{
    int k = numero_de(n, r->nombre), *p;
    if (!k || !(p = place_de(r, k, 1))) return;
    if (!p[0]) {
        p[0] = 1, p[1] = x0, p[2] = y0, p[3] = x1, p[4] = y1;
        return;
    }
    if (x0 < p[1]) p[1] = x0;
    if (y0 < p[2]) p[2] = y0;
    if (x1 > p[3]) p[3] = x1;
    if (y1 > p[4]) p[4] = y1;
}

static void parcourir(const struct Disposition *d, struct Releve *r, const struct Boite *b, int x, int y, int prof)
{
    const struct Boite *k;
    if (prof > 400) return;
    x += b->x;
    y += b->y;
    if (b->n && !b->n->boite && b->genre != G_RANGEE && b->remplace != R_ICONE) b->n->boite = (struct Boite *)b;   /* celle dont geometrie_ecrire dira les marges */
    if (b->n) joindre(r, b->n, x, y, x + b->l, y + b->h);
    if (b->n && !b->hors_flux && !b->s->flotte) {        /* un bloc dans un élément en ligne compte pour lui aussi */
        const struct Noeud *p = b->n->parent;
        for (; p && p->genre == N_ELEMENT && p->style && p->style->affiche == D_EN_LIGNE; p = p->parent) joindre(r, p, x, y, x + b->l, y + b->h);
    }
    y += b->dy_contenu;
    if (b->genre == G_LIGNES) {
        const struct Item *i;
        const struct LigneB *l;
        int cx = x + b->b[3] + b->r[3], cy = y + b->b[0] + b->r[0];
        for (l = b->u.f.lignes; l; l = l->suivante) {
            const struct Frag *f;
            const struct Deco *e;
            for (e = l->decos; e; e = e->suivant) {      /* un élément à fond, ou à bords */
                const struct LisseSorte *s = &d->lisse->sortes[e->item->sorte];
                int base = cy + l->y + l->base + e->dy;
                joindre(r, e->item->n, cx + l->dx + e->x, base - s->montee * PX, cx + l->dx + e->x + e->l, base + s->descente * PX);
            }
            for (f = l->frags; f; f = f->suivant) {
                const struct LisseSorte *s = &d->lisse->sortes[f->item->sorte];
                const struct Noeud *n = f->item->n;
                int x0 = cx + l->dx + f->x, base = cy + l->y + l->base + f->dy, y0 = base - s->montee * PX, y1 = base + s->descente * PX;
                if (f->item->b) y0 = y + f->item->b->y, y1 = y0 + f->item->b->h, n = n ? n->parent : 0;
                for (; n && n->genre == N_ELEMENT && !(b->n && n == b->n) && n->style && n->style->affiche == D_EN_LIGNE; n = n->parent) joindre(r, n, x0, y0, x0 + f->l, y1);
            }
        }
        for (i = b->u.f.items; i; i = i->suivant) {
            if (i->genre == I_OUVRE && i->n) {           /* vide : là, sans surface */
                const int c = numero_de(i->n, r->nombre), *p = c ? place_de(r, c, 0) : 0;
                if (c && (!p || !p[0])) joindre(r, i->n, cx, cy, cx, cy);
            }
            if (i->b) parcourir(d, r, i->b, x, y, prof + 1);
        }
    }
    for (k = b->premiere; k; k = k->suivante) parcourir(d, r, k, x, y, prof + 1);
}

struct Ligne { char t[520]; int n; };
static void entier(struct Ligne *l, long v)
{
    char c[12];
    int k = 0;
    if (l->n > (int)sizeof(l->t) - 20) return;
    l->t[l->n++] = ' ';
    if (v < 0) l->t[l->n++] = '-', v = -v;
    do c[k++] = (char)('0' + v % 10); while ((v /= 10) != 0 && k < 11);
    while (k) l->t[l->n++] = c[--k];
}
static void longueur(struct Ligne *l, int v)             /* des 64es de pixel, au centième */
{
    int s = v < 0, c = (int)(((long long)(s ? -v : v) * 100 + 32) / 64);
    if (l->n > (int)sizeof(l->t) - 24) return;
    entier(l, s ? -(c / 100) : c / 100);
    if (s && c < 100 && c) l->t[l->n - 1] = '-', l->t[l->n++] = '0';
    if (c % 100) l->t[l->n++] = '.', l->t[l->n++] = (char)('0' + c % 100 / 10), l->t[l->n++] = (char)('0' + c % 10);
}
static void quatre(struct Ligne *l, const struct Lg *v, int base) { int k; for (k = 0; k < 4; k++) longueur(l, LG_SPECIALE(v[k]) ? 0 : lg(v[k], base)); }

static void maximum(struct Ligne *l, struct Lg v)        /* max-width, max-height : des pixels ; -1 : none ; en deçà de -1, des pour-cent */
{
    longueur(l, LG_SPECIALE(v) ? -PX : v.pc ? -PX - (int)((long long)v.pc * 100 * PX / LG_UN) : v.px);
}

/* 1 : sa largeur vient de ce qu'elle contient, ou d'un flottant qui la gêne. Hors du flux : 2, sa place en largeur est celle qu'elle aurait dans le flux ; 4, en hauteur ; 8, sa place
   en hauteur dépend de celle de sa boîte de référence. 16 : dans le flux, un flottant en dépasse. */
static int ajustee(const struct Boite *b)
{
    const struct Style *s = b->s;
    const int dite = !LG_SPECIALE(s->l);
    if (b->hors_flux) {
        const int haut = !LG_SPECIALE(s->cote[0]), bas = !LG_SPECIALE(s->cote[2]);
        return (LG_SPECIALE(s->cote[1]) && LG_SPECIALE(s->cote[3]) ? 2 : 0) + (!haut && !bas ? 4 : haut && !s->cote[0].pc && !bas ? 0 : 8);
    }
    if (b->parent && b->parent->genre == G_RANGEE) return 1;
    if (b->parent && b->parent->genre == G_FLEX) return !dite && LG_SPECIALE(s->base) && b->parent->s->sens < 2;
    if (s->flotte || b->niveau_ligne) return !dite;
    return (b->gene & 1 || (!dite && s->l.px != LG_AUTO)) + (b->gene & 2 ? 16 : 0);
}

/* Ce qu'il faut pour la remplacer par une boîte solide (disposer.h), en 64es ; rien d'un élément remplacé. */
static void boite_ecrire(struct Ligne *l, const struct Boite *b)
{
    const int fin = b->base_fin >= 0 ? 4 : b->base >= 0 ? 3 : b->maxi >= 0 ? 2 : 0, dy = b->dy_contenu, haut = b->parent && b->parent->genre == G_BLOC && !b->hors_flux ? b->haut_pos + b->haut_neg : b->m[0];
    int k;
    entier(l, ajustee(b));
    entier(l, b->contenu_h), entier(l, haut), entier(l, b->bas_pos + b->bas_neg);
    for (k = 0; k < fin; k++) entier(l, k == 0 ? b->mini : k == 1 ? b->maxi : k == 2 ? (b->base < 0 ? -1 : b->base - dy) : b->base_fin - dy);
}

int geometrie_ecrire(const struct Disposition *d, int nombre, struct Reserve *reserve, void (*sortie)(void *ctx, const char *t, int n), void *ctx)
{
    static const unsigned char affiches[] = {0, 2, 3, 4, 6, 7, 8, 9, 1, 5, 2, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19};   /* D_… vers les noms de dom.js */
    struct Releve r;
    const struct Noeud *n;
    long k;
    int nb = 0;
    r.nombre = nombre;
    r.manque = 0;
    r.r = reserve;
    if (!(r.paquets = (int **)reserve_grand(reserve, (nombre / PAR_PAQUET + 1L) * sizeof(int *)))) return -1;
    for (k = 0; k <= nombre / PAR_PAQUET; k++) r.paquets[k] = 0;
    if (!d->racine) return 0;
    parcourir(d, &r, d->racine, 0, 0, 0);
    if (r.manque) return -1;
    for (n = d->c->arbre->racine; n;) {
        int c = numero_de(n, nombre);
        const struct Style *s = n->genre == N_ELEMENT ? n->style : 0;
        const int *p = c && s ? place_de(&r, c, 0) : 0;
        if (p && p[0]) {
            struct Ligne l;
            int base = n->boite && n->boite->parent ? n->boite->parent->l : p[3] - p[1], q;
            l.n = 0;
            entier(&l, c);
            l.t[0] = '\n';
            longueur(&l, p[1]), longueur(&l, p[2]), longueur(&l, p[3] - p[1]), longueur(&l, p[4] - p[2]);
            q = s->affiche < (int)sizeof(affiches) ? s->affiche : D_BLOC;
            if (q == D_EN_LIGNE && n->boite && n->boite->genre != G_REMPLACE) q = D_BLOC;   /* l'enfant d'un flex ou d'une grille */
            entier(&l, affiches[q]);
            entier(&l, s->position), entier(&l, s->cache);
            longueur(&l, s->opacite * 64 / 255);
            entier(&l, s->flotte), entier(&l, s->deborde_x || s->deborde_y);
            longueur(&l, s->corps);
            entier(&l, (long)(s->couleur & 0xFFFFFF)), entier(&l, s->couleur_a), entier(&l, (long)(s->fond & 0xFFFFFF)), entier(&l, s->fond_a);
            quatre(&l, s->marge, base);
            entier(&l, s->bord_compris), entier(&l, s->poids * 10);
            for (q = 0; q < 4; q++) longueur(&l, s->bord[q]);
            entier(&l, s->z_auto ? -99999 : s->z);
            quatre(&l, s->remb, base);
            longueur(&l, s->genre_interligne == IL_NORMAL ? -PX : s->genre_interligne == IL_FACTEUR ? (int)((long long)s->corps * s->interligne / 1000000) : s->interligne);   /* S182 : line-height, -1 : normal */
            maximum(&l, s->l_max), maximum(&l, s->h_max);
            if (n->boite && n->boite->n == n && n->boite->genre != G_REMPLACE && n->boite->genre != G_RANGEE) boite_ecrire(&l, n->boite);
            sortie(ctx, l.t, l.n);
            nb++;
        }
        if (n->premier) {
            n = n->premier;
            continue;
        }
        while (n && !n->suivant) n = n->parent;
        if (n) n = n->suivant;
    }
    return nb;
}
