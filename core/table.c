/* table.c : les tableaux du moteur de Rivage Horizon (disposer.h, sonde S160) : colonnes d'après leur contenu, comme Chrome. */
#include "disposer.h"

static int max2(int a, int b) { return a > b ? a : b; }
static int min2(int a, int b) { return a < b ? a : b; }

#define COLONNES 512
#define BASE(va) ((va) != VA_HAUT && (va) != VA_MILIEU && (va) != VA_BAS)   /* le reste vaut baseline */

static struct Boite *cases(struct Boite *r) { return r->premiere; }

/* Donne sa colonne à chaque case, d'après les rowspan du dessus ; rend le nombre de colonnes. */
static int numeroter(struct Boite *b, int *nr)
{
    static short prises[COLONNES];                       /* rangées que chaque colonne a encore prises */
    struct Boite *r, *k;
    int c, i, nc = 0, reste = 0;
    for (i = 0; i < COLONNES; i++) prises[i] = 0;
    *nr = 0;
    for (r = b->premiere; r; r = r->suivante) reste += r->genre == G_RANGEE;
    for (r = b->premiere; r; r = r->suivante) {
        if (r->genre != G_RANGEE) continue;
        for (c = 0, k = cases(r); k; k = k->suivante) {
            while (c < COLONNES && prises[c]) c++;
            k->colonne = (short)min2(c, COLONNES - 1);
            if (k->etendue > COLONNES - k->colonne) k->etendue = (short)(COLONNES - k->colonne);
            if (k->rangs <= 0 || k->rangs > reste) k->rangs = (short)reste;
            for (i = 0; i < k->etendue && c < COLONNES; i++, c++) prises[c] = k->rangs;
            nc = max2(nc, k->colonne + k->etendue);
        }
        for (i = 0; i < COLONNES; i++) if (prises[i]) prises[i]--;
        reste--;
        (*nr)++;
    }
    return nc;
}

/* border-collapse: collapse : chaque bord, le plus large des deux voisins ; une case en porte la moitié. */
static void fusionner(struct Boite *b, int nc)
{
    struct Boite *r, *k, *hr = 0;
    static struct Boite *dessus[COLONNES];
    int i, p;
    for (i = 0; i < nc; i++) dessus[i] = 0;
    for (r = b->premiere; r; r = r->suivante) {
        struct Boite *gauche = 0;
        if (r->genre != G_RANGEE) continue;
        for (k = cases(r); k; k = k->suivante) {
            for (p = 0; p < 4; p++) k->b[p] = (k->s0 ? k->s0 : k->s)->bord[p];
            if (!k->colonne) k->b[3] = max2(k->b[3], b->s->bord[3]);
            if (k->colonne + k->etendue >= nc) k->b[1] = max2(k->b[1], b->s->bord[1]);
            if (!hr) k->b[0] = max2(k->b[0], b->s->bord[0]);
            k->b[0] = max2(k->b[0], r->s->bord[0]);
            k->b[2] = max2(k->b[2], r->s->bord[2]);
            if (gauche && gauche->colonne + gauche->etendue == k->colonne) k->b[3] = gauche->b[1] = max2(gauche->b[1], k->b[3]);
            for (i = k->colonne; i < k->colonne + k->etendue && i < nc; i++) {
                if (dessus[i]) k->b[0] = max2(k->b[0], dessus[i]->b[2]);
            }
            for (i = k->colonne; i < k->colonne + k->etendue && i < nc; i++) {
                if (dessus[i]) dessus[i]->b[2] = k->b[0];
            }
            gauche = k;
        }
        for (k = cases(r); k; k = k->suivante) for (i = k->colonne; i < k->colonne + k->etendue && i < nc; i++) dessus[i] = k;
        hr = r;
    }
    for (i = 0; i < nc; i++) if (dessus[i]) dessus[i]->b[2] = max2(dessus[i]->b[2], b->s->bord[2]);
}

static void cadre_table(struct Boite *b, int *ex, int *ey)   /* ses bords et border-spacing */
{
    *ex = b->s->fusion ? 0 : b->s->bords_x;
    *ey = b->s->fusion ? 0 : b->s->bords_y;
}

/* Partage la largeur w entre les colonnes : la plus petite, les pour-cent, les largeurs dites, la plus grande, puis ce qui reste. */
static void partager(struct Colonne *c, int nc, int w)
{
    static int g[4][COLONNES];
    int s[4] = {0, 0, 0, 0}, i, k, t = 0;
    for (i = 0; i < nc; i++) {
        int pc = !LG_SPECIALE(c[i].l) && c[i].l.pc, dit = !LG_SPECIALE(c[i].l) && !c[i].l.pc;
        g[0][i] = c[i].mini;
        g[1][i] = pc ? max2(c[i].mini, lg(c[i].l, w)) : c[i].mini;
        g[2][i] = pc ? g[1][i] : dit ? max2(c[i].mini, c[i].maxi) : c[i].mini;
        g[3][i] = pc ? g[1][i] : c[i].maxi;
        for (k = 0; k < 4; k++) s[k] += g[k][i];
    }
    if (w <= s[0]) {
        for (i = 0; i < nc; i++) c[i].lf = g[0][i];
        return;
    }
    for (k = 0; k < 3; k++)
        if (w <= s[k + 1]) {                             /* entre deux essais : à proportion de ce que chacune y gagne */
            int ecart = s[k + 1] - s[k], donne = 0, dernier = -1;
            for (i = 0; i < nc; i++) {
                int part = ecart ? (int)((long long)(g[k + 1][i] - g[k][i]) * (w - s[k]) / ecart) : 0;
                c[i].lf = g[k][i] + part;
                donne += part;
                if (g[k + 1][i] > g[k][i]) dernier = i;
            }
            if (dernier >= 0) c[dernier].lf += w - s[k] - donne;
            return;
        }
    {                                                    /* plus que tout : aux colonnes sans largeur, sinon à toutes */
        int libre = w - s[3], donne = 0, dernier = -1, genre;
        long long poids = 0;
        for (genre = 0; genre < 3 && !poids; genre++)
            for (i = t = 0; i < nc; i++) {
                int pc = !LG_SPECIALE(c[i].l) && c[i].l.pc, dit = !LG_SPECIALE(c[i].l) && !c[i].l.pc;
                if (genre == (pc ? 2 : dit ? 1 : 0)) poids += genre == 2 ? c[i].l.pc : c[i].maxi, t++;
            }
        genre--;
        for (i = 0; i < nc; i++) {
            int pc = !LG_SPECIALE(c[i].l) && c[i].l.pc, dit = !LG_SPECIALE(c[i].l) && !c[i].l.pc, part = 0;
            if (genre == (pc ? 2 : dit ? 1 : 0) && poids) part = (int)((long long)libre * (genre == 2 ? c[i].l.pc : c[i].maxi) / poids), dernier = i;
            else if (!poids) part = libre / nc, dernier = i;
            c[i].lf = g[3][i] + part;
            donne += part;
        }
        if (dernier >= 0) c[dernier].lf += libre - donne;
    }
}

/* table-layout: fixed et une largeur dite : les <col> et la première rangée décident des colonnes, jamais ce qu'il y a dans les cases. */
static int fixe(const struct Boite *b)
{
    return b->s->tableau_fixe && !LG_SPECIALE(b->s->l);
}

static struct Boite *premiere_rangee(const struct Boite *b)
{
    struct Boite *r = b->premiere;
    while (r && r->genre != G_RANGEE) r = r->suivante;
    return r;
}

static int case_dite(const struct Boite *k, int base)    /* la largeur que dit une case de la première rangée ; -1 : aucune */
{
    return LG_SPECIALE(k->s->l) || (k->s->l.pc && base < 0) ? -1 : lg(k->s->l, base) + (k->s->bord_compris ? 0 : cadre_l(k));
}

/* La plus petite et la plus grande largeur de chaque colonne ; en % ou en pixels dits. */
static struct Colonne *mesurer(struct Disposition *d, struct Boite *b, int *nbc, int ex, int *pc_total)
{
    struct Boite *r, *k;
    struct Colonne *c;
    int nr, nc = numeroter(b, &nr), i, tour;
    if (b->u.t.nb > nc && nr) nc = b->u.t.nb > COLONNES ? COLONNES : b->u.t.nb;
    *nbc = nc;
    if (!nc || !(c = (struct Colonne *)d_prendre(d, (unsigned long)nc * sizeof(struct Colonne)))) return 0;
    for (i = 0; i < nc; i++) {
        c[i].l.px = LG_AUTO;
        c[i].l.pc = c[i].mini = c[i].maxi = c[i].x = c[i].lf = 0;
        if (i < b->u.t.nb) {
            c[i].l = b->u.t.col[i].l;
            if (!LG_SPECIALE(c[i].l) && !c[i].l.pc) c[i].maxi = c[i].lf = c[i].l.px;
        }
    }
    if (b->s->fusion) fusionner(b, nc);
    *pc_total = 0;
    if (fixe(b)) {
        for (r = premiere_rangee(b), k = r ? cases(r) : 0; k; k = k->suivante) {
            int v;
            if (!b->s->fusion) bords(k, 0);
            v = case_dite(k, -1);
            for (i = k->colonne; v >= 0 && i < k->colonne + k->etendue && i < nc; i++) if (LG_SPECIALE(c[i].l)) c[i].mini = c[i].maxi = v / k->etendue;
        }
        for (i = 0; i < nc; i++) c[i].mini = c[i].maxi;
        return c;
    }
    for (tour = 1; tour <= 2; tour++)                    /* les cases d'une colonne, puis les autres */
        for (r = b->premiere; r; r = r->suivante) {
            if (r->genre != G_RANGEE) continue;
            for (k = cases(r); k; k = k->suivante) {
                int a, z, v, n = k->etendue, p, bb[4];
                if (tour == 1 ? n != 1 : n < 2) continue;
                if (b->s->fusion) for (p = 0; p < 4; p++) bb[p] = k->b[p];
                bords(k, 0);
                if (b->s->fusion) for (p = 0; p < 4; p++) k->b[p] = bb[p] / 2;
                intrinseques(d, k);
                if (b->s->fusion) for (p = 0; p < 4; p++) k->b[p] = bb[p];
                a = k->mini;
                z = k->maxi;
                v = LG_SPECIALE(k->s->l) || k->s->l.pc ? -1 : k->s->bord_compris ? k->s->l.px : k->s->l.px + cadre_l(k) - (b->s->fusion ? (k->b[1] + k->b[3]) / 2 : 0);
                if (v >= 0 && k->s->blancs == BL_NOWRAP && noeud_attr(k->n, AT_NOWRAP)) a = max2(a, v);   /* width et nowrap : comme Chrome */
                if (!LG_SPECIALE(k->s->l_min) && !k->s->l_min.pc) a = max2(a, k->s->l_min.px + (k->s->bord_compris ? 0 : cadre_l(k))), z = max2(z, a);
                if (!LG_SPECIALE(k->s->l_max) && !k->s->l_max.pc) z = max2(a, min2(z, k->s->l_max.px + (k->s->bord_compris ? 0 : cadre_l(k))));
                if (v >= 0) z = max2(a, v);
                if (tour == 1) {
                    struct Colonne *q = &c[k->colonne];
                    q->mini = max2(q->mini, a);
                    if (v > 0 && !(!LG_SPECIALE(q->l) && q->l.pc)) {
                        q->lf = max2(q->lf, z);
                        q->l.px = q->lf;
                        q->l.pc = 0;
                    }
                    q->maxi = max2(q->maxi, z);
                    if (!LG_SPECIALE(k->s->l) && k->s->l.pc > 0 && (LG_SPECIALE(q->l) || !q->l.pc || q->l.pc < k->s->l.pc)) q->l.px = 0, q->l.pc = k->s->l.pc;
                } else {                                 /* une case étendue : partagée entre ses colonnes comme le tableau entre les siennes */
                    int m, pc = 0, sans_pc = 0, c1 = min2(k->colonne + n, nc);
                    struct Colonne *q = c + k->colonne;
                    for (m = k->colonne; m < c1; m++) {
                        if (!LG_SPECIALE(c[m].l) && c[m].l.pc) pc += c[m].l.pc;
                        else sans_pc++;
                    }
                    if (!LG_SPECIALE(k->s->l) && k->s->l.pc > pc && sans_pc)
                        for (m = k->colonne; m < c1; m++)
                            if (LG_SPECIALE(c[m].l) || !c[m].l.pc) c[m].l.px = 0, c[m].l.pc = (k->s->l.pc - pc) / sans_pc;
                    n = c1 - k->colonne;
                    for (m = 0; m < n; m++) q[m].maxi = max2(q[m].maxi, q[m].mini);
                    partager(q, n, a - (n - 1) * ex);
                    for (m = 0; m < n; m++) q[m].mini = max2(q[m].mini, q[m].lf);
                    partager(q, n, max2(a, z) - (n - 1) * ex);
                    for (m = 0; m < n; m++) q[m].maxi = max2(max2(q[m].maxi, q[m].mini), q[m].lf);
                }
            }
        }
    for (i = 0; i < nc; i++) {
        c[i].maxi = max2(c[i].maxi, c[i].mini);
        if (!LG_SPECIALE(c[i].l) && c[i].l.pc) {
            if (*pc_total + c[i].l.pc > LG_UN) c[i].l.pc = max2(0, LG_UN - *pc_total);
            *pc_total += c[i].l.pc;
        }
    }
    return c;
}

static void bornes(const struct Colonne *c, int nc, int pc, int *mini, int *maxi)
{
    int i, autres = 0;
    *mini = *maxi = 0;
    for (i = 0; i < nc; i++) {
        *mini += c[i].mini;
        *maxi += c[i].maxi;
        if (!LG_SPECIALE(c[i].l) && c[i].l.pc) continue;
        autres += c[i].maxi;
    }
    if (!pc) return;
    for (i = 0; i < nc; i++)                             /* assez large pour que chaque pour-cent contienne le sien */
        if (!LG_SPECIALE(c[i].l) && c[i].l.pc) *maxi = max2(*maxi, (int)min2(0x7FFFFFF, (int)((long long)c[i].maxi * LG_UN / c[i].l.pc > 0x7FFFFFF ? 0x7FFFFFF : (long long)c[i].maxi * LG_UN / c[i].l.pc)));
    if (pc < LG_UN && autres) *maxi = max2(*maxi, (int)((long long)autres * LG_UN / (LG_UN - pc) > 0x7FFFFFF ? 0x7FFFFFF : (long long)autres * LG_UN / (LG_UN - pc)));
    else if (autres) *maxi = 0x7FFFFFF;
}

static int autour(const struct Boite *b, int nc, int ex) /* la largeur du tableau qui n'est pas aux colonnes */
{
    const struct Boite *k;
    int m = 0;
    if (!b->s->fusion) return cadre_l(b) + (nc ? (nc + 1) * ex : 0);
    for (k = b->premiere; k; k = k->suivante)
        if (k->genre == G_RANGEE && k->premiere) m = max2(m, k->premiere->b[3] / 2 + k->derniere->b[1] / 2);
    return m;
}

void table_intrinseques(struct Disposition *d, struct Boite *b, int *mini, int *maxi)
{
    int nc, ex, ey, pc, plus, a, z;
    struct Colonne *c;
    struct Boite *k;
    cadre_table(b, &ex, &ey);
    c = mesurer(d, b, &nc, ex, &pc);
    if (c) bornes(c, nc, pc, mini, maxi);
    else *mini = *maxi = 0;
    if (fixe(b) && b->s->l.pc) *maxi = 0x7FFFFFF;        /* en pour-cent : toute la place qu'il y a, comme Chrome */
    plus = autour(b, nc, ex);
    *mini += plus;
    *maxi = min2(0x7FFFFFF, *maxi + plus);
    for (k = b->premiere; k; k = k->suivante)
        if (k->genre != G_RANGEE) {                      /* une légende : son plus long mot */
            contributions(d, k, &a, &z);
            *mini = max2(*mini, a);
            *maxi = max2(*maxi, *mini);
        }
}

static int naturelle(const struct Boite *k)              /* la hauteur d'une case, avant d'être étirée à sa rangée */
{
    return k->contenu_h + cadre_h(k);
}

static int hauteur_case(const struct Disposition *d, const struct Boite *k)   /* height d'une case : bords compris dans le mode « quirks » */
{
    if (LG_SPECIALE(k->s->h) || k->s->h.pc) return 0;
    return k->s->bord_compris || !d->c->arbre->standard ? k->s->h.px : k->s->h.px + cadre_h(k);
}

static void legendes_bas(struct Boite *b)               /* caption-side: bottom */
{
    struct Boite *k;
    for (k = b->premiere; k; k = k->suivante)
        if (k->genre != G_RANGEE && k->s->legende_bas) k->y = b->h + k->m[0], b->h += k->h + k->m[0] + k->m[2];
}

void disposer_table(struct Disposition *d, struct Boite *b, const struct Espace *e)
{
    int nc, nr = 0, ex, ey, pc, l, w, i, j, y, haut, dh, bord_g = 0, bord_h = 0, plus, legende = 0, mini, maxi, bas;
    struct Colonne *c;
    struct Boite *r, *k, **rangs;
    int *hr, *br;
    struct Espace q;
    const struct Style *s = b->s;
    cadre_table(b, &ex, &ey);
    intrinseques(d, b);
    c = mesurer(d, b, &nc, ex, &pc);
    if (c) bornes(c, nc, pc, &mini, &maxi);
    plus = autour(b, nc, ex);
    if (s->fusion) {
        for (k = b->premiere, i = 0; k; k = k->suivante)
            if (k->genre == G_RANGEE && k->premiere) {
                bord_g = max2(bord_g, k->premiere->b[3] / 2);
                if (!i++) for (r = k->premiere; r; r = r->suivante) bord_h = max2(bord_h, r->b[0] / 2);
            }
        b->b[0] = b->b[1] = b->b[2] = b->b[3] = 0;
    }
    if (e->fl >= 0) {
        l = e->fl;
    } else {
        l = largeur_dite(b, s->l, e->l);
        if (l < 0) l = largeur_ajustee(d, b, max2(0, e->l - b->m[1] - b->m[3]));
        l = borner_l(d, b, l, e->l);
    }
    l = max2(l, b->mini);
    b->l = l;
    w = l - plus;
    q.flux = 0;
    q.fx = q.fy = q.incertaine = 0;
    y = 0;
    for (k = b->premiere; k; k = k->suivante) {          /* la légende, au-dessus ; ou au-dessous, placée à la fin */
        if (k->genre == G_RANGEE) continue;
        bords(k, l);
        q.l = l;
        q.h = -1;
        q.fl = largeur_dite(k, k->s->l, l) >= 0 ? -1 : l - k->m[1] - k->m[3];
        q.fh = -1;
        placer_boite(d, k, &q);
        k->x = k->m[3];
        if (k->s->legende_bas) continue;
        k->y = legende + k->m[0];
        legende += k->h + k->m[0] + k->m[2];
    }
    dh = e->fh >= 0 ? e->fh : hauteur_dite(b, s->h, e->h);
    b->base = b->base_fin = -1;
    b->bas_pos = max2(b->m[2], 0);
    b->bas_neg = min2(b->m[2], 0);
    for (r = b->premiere; r; r = r->suivante) nr += r->genre == G_RANGEE;
    if (!c || !nr) {
        b->h = max2(legende + cadre_h(b), dh);
        legendes_bas(b);
        b->contenu_h = b->h - cadre_h(b);
        return;
    }
    if (fixe(b)) {
        int pris = 0, libres = 0;
        for (i = 0; i < nc; i++) c[i].lf = b->u.t.nb > i && !LG_SPECIALE(b->u.t.col[i].l) ? lg(b->u.t.col[i].l, w) : -1;
        for (r = premiere_rangee(b), k = r ? cases(r) : 0; k; k = k->suivante) {
            int v = case_dite(k, w);
            for (i = k->colonne; v >= 0 && i < k->colonne + k->etendue && i < nc; i++) if (c[i].lf < 0) c[i].lf = v / k->etendue;
        }
        for (i = 0; i < nc; i++) if (c[i].lf < 0) libres++;
            else pris += c[i].lf;
        for (i = 0; i < nc; i++) {
            if (c[i].lf < 0) c[i].lf = max2(0, w - pris) / libres;
            else if (!libres && pris > 0 && pris < w) c[i].lf += (int)((long long)(w - pris) * c[i].lf / pris);
        }
    } else {
        partager(c, nc, w);
    }
    for (i = 0, j = s->fusion ? bord_g : b->b[3] + b->r[3] + ex; i < nc; i++) c[i].x = j, j += c[i].lf + ex;
    rangs = (struct Boite **)d_prendre(d, (unsigned long)nr * sizeof(*rangs));
    hr = (int *)d_prendre(d, (unsigned long)nr * 2 * sizeof(int));
    if (!rangs || !hr) return;
    br = hr + nr;
    for (r = b->premiere, i = 0; r; r = r->suivante) if (r->genre == G_RANGEE) rangs[i++] = r;
    /* La hauteur des rangées */
    for (i = 0; i < nr; i++) {
        int asc = 0, desc = 0, h = 0;
        r = rangs[i];
        if (!LG_SPECIALE(r->s->h) && !r->s->h.pc) h = r->s->h.px;
        for (k = cases(r); k; k = k->suivante) {
            int p, bb[4], n = min2(k->etendue, nc - k->colonne), va = k->s->valign, hk;
            for (p = 0; p < 4; p++) bb[p] = k->b[p];
            q.l = c[k->colonne + n - 1].x + c[k->colonne + n - 1].lf - c[k->colonne].x;
            q.h = -1;
            q.fl = q.l;
            q.fh = -1;
            k->fait = 0;
            if (s->fusion) {                             /* placer_boite reprend ses bords de son style : la moitié de chacun */
                struct Style *t = (struct Style *)d_prendre(d, sizeof(struct Style));
                if (!t) return;
                if (!k->s0) k->s0 = k->s;
                *t = *k->s0;
                for (p = 0; p < 4; p++) t->bord[p] = bb[p] / 2;
                k->s = t;
            }
            placer_boite(d, k, &q);
            hk = max2(naturelle(k), hauteur_case(d, k));
            if (k->rangs == 1) {
                if (BASE(va) && k->base >= 0) asc = max2(asc, k->base), desc = max2(desc, hk - k->base);
                else h = max2(h, hk);
            } else if (BASE(va) && k->base >= 0) {
                asc = max2(asc, k->base);
            }
        }
        hr[i] = max2(h, asc + desc);
        br[i] = asc;
    }
    for (i = 0; i < nr; i++)                             /* les rowspan : ce qui manque, à proportion des rangées */
        for (k = cases(rangs[i]); k; k = k->suivante) {
            int somme = 0, n = min2(k->rangs, nr - i), m, hk, donne = 0;
            if (n < 2) continue;
            hk = max2(naturelle(k), hauteur_case(d, k));
            for (m = 0; m < n; m++) somme += hr[i + m];
            hk -= somme + (n - 1) * ey;
            if (hk <= 0) continue;
            for (m = 0; m < n; m++) {
                int part = somme ? (int)((long long)hk * hr[i + m] / somme) : 0;
                if (m == n - 1) part = hk - donne;
                hr[i + m] += part;
                donne += part;
            }
        }
    haut = legende + (s->fusion ? bord_h : b->b[0] + b->r[0]);
    for (i = 0, j = ey; i < nr; i++) j += hr[i] + ey;
    if (dh >= 0) {                                       /* la hauteur dite du tableau : le reste aux rangées */
        int libre = dh - (s->fusion ? 0 : cadre_h(b)) - j, somme = 0, donne = 0;
        for (i = 0; i < nr; i++) somme += hr[i];
        if (libre > 0)
            for (i = 0; i < nr; i++) {
                int part = i == nr - 1 ? libre - donne : somme ? (int)((long long)libre * hr[i] / somme) : libre / nr;
                hr[i] += part;
                donne += part;
            }
    }
    for (i = 0, y = haut + ey; i < nr; i++) {
        r = rangs[i];
        r->x = c[0].x;
        r->y = y;
        r->l = c[nc - 1].x + c[nc - 1].lf - c[0].x;
        r->h = hr[i];
        r->base = -1;
        bas = 0;
        for (k = cases(r); k; k = k->suivante) {
            int n = min2(k->rangs, nr - i), m, h = (n - 1) * ey, hn = naturelle(k), va = k->s->valign, dy = 0;
            for (m = 0; m < n; m++) h += hr[i + m];
            k->x = s->de_droite ? r->l - (c[k->colonne].x - c[0].x) - k->l : c[k->colonne].x - c[0].x;
            k->y = 0;
            k->h = h;
            if (va == VA_MILIEU) dy = (h - hn) / 2;
            else if (va == VA_BAS) dy = h - hn;
            else if (BASE(va) && k->base >= 0) dy = br[i] - k->base;
            k->dy_contenu = max2(dy, 0);
            if (k->base >= 0 && r->base < 0 && BASE(va)) r->base = k->base + k->dy_contenu;
            bas = max2(bas, hr[i] - k->b[2] - k->r[2]);
        }
        if (b->base < 0) b->base = b->base_fin = y + (r->base >= 0 ? r->base : bas);   /* sans case à aligner : le bas du contenu, comme Chrome */
        y += hr[i] + ey;
    }
    b->h = y + (s->fusion ? 0 : b->b[2] + b->r[2]);
    if (s->fusion) {                                     /* le demi-bord du bas */
        int m = 0;
        for (k = cases(rangs[nr - 1]); k; k = k->suivante) m = max2(m, k->b[2]);
        b->h += m;
    }
    legendes_bas(b);
    b->contenu_h = b->h - cadre_h(b);
}
