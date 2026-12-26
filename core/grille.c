/* grille.c : les grilles CSS (disposer.h, sonde S160) : placement, pistes, alignement. */
#include "disposer.h"

static int max2(int a, int b) { return a > b ? a : b; }
static int min2(int a, int b) { return a < b ? a : b; }

#define COLONNES 60
#define RANGEES 4000
struct Voie { struct Lg min, max; int fr, base, limite, x; };   /* une piste : sa taille, puis sa place */
struct Cellule { struct Boite *b; short c0, c1, r0, r1; int mini, maxi, h; };
struct Grille {
    struct Cellule *t;
    int nb, nc, nr;
    struct Voie *col, *rang;
    int ec, er;
};

static int alignement(int soi, int parent)
{
    if (soi == A_AUTO || soi == A_NORMAL) soi = parent;
    return soi == A_NORMAL || soi == A_AUTO ? A_ETIRE : soi;
}

/* Le nombre de pistes explicites, repeat(auto-fill) déplié dans la place. */
static int nombre_pistes(const struct Pistes *p, int place, int ecart, int *repete)
{
    int k, fixe = 0, motif = 0, n;
    *repete = 1;
    if (!p) return 0;
    if (p->auto_debut < 0) return p->nb;
    for (k = 0; k < p->nb; k++) {
        const struct Piste *q = &p->p[k];
        int v = !LG_SPECIALE(q->max) ? lg(q->max, place) : !LG_SPECIALE(q->min) ? lg(q->min, place) : 0;
        if (!LG_SPECIALE(q->min) && !LG_SPECIALE(q->max)) v = max2(v, lg(q->min, place));
        if (k >= p->auto_debut && k < p->auto_debut + p->auto_nb) motif += v + ecart;
        else fixe += v + ecart;
    }
    if (place < 0 || motif <= 0) return p->nb;
    n = (place + ecart - fixe) / motif;
    if (n < 1) n = 1;
    if (n * p->auto_nb > COLONNES - p->nb) n = (COLONNES - p->nb) / p->auto_nb;
    *repete = n;
    return p->nb + (n - 1) * p->auto_nb;
}

static void voie(struct Voie *v, const struct Pistes *p, const struct Pistes *a, int k, int nb, int repete, int place)
{
    const struct Piste *q = 0;
    v->min.px = LG_MIN;
    v->max.px = LG_MAX;
    v->min.pc = v->max.pc = v->fr = 0;
    if (p && k < nb) {
        int i = k;
        if (p->auto_debut >= 0 && k >= p->auto_debut) {
            int m = p->auto_nb * repete;
            i = k < p->auto_debut + m ? p->auto_debut + (k - p->auto_debut) % (p->auto_nb ? p->auto_nb : 1) : k - m + p->auto_nb;
        }
        if (i < p->nb) q = &p->p[i];
    } else if (a && a->nb) {
        q = &a->p[(k - nb) % a->nb];
    }
    if (q) {
        v->min = q->min;
        v->max = q->max;
        v->fr = q->fr;
        if (place < 0 && !LG_SPECIALE(v->min) && v->min.pc) v->min.px = LG_MIN, v->min.pc = 0;
        if (place < 0 && !LG_SPECIALE(v->max) && v->max.pc) v->max.px = LG_MAX, v->max.pc = 0;
    }
}

static int ligne_nommee(const struct Pistes *p, unsigned nom)
{
    int k;
    for (k = 0; p && k < p->nb_noms; k++) if (p->noms[k].nom == nom) return p->noms[k].ligne;
    return 0;
}

/* Une place dite (début, fin) en pistes [*a, *b), -1 si elle est automatique ; *n : son étendue. */
static void resoudre(const struct Place *d, const struct Place *f, int nb, const struct Zones *z, const struct Pistes *p, int rangee, int *a, int *n)
{
    int x = 0, y = 0, k;
    *a = -1;
    *n = 1;
    if (d->nom) {
        for (k = 0; z && k < z->nb; k++) if (z->z[k].nom == d->nom) x = (rangee ? z->z[k].r0 : z->z[k].c0) + 1;
        if (!x) x = ligne_nommee(p, d->nom);
    } else if (d->n) {
        x = d->n > 0 ? d->n : nb + 2 + d->n;
    }
    if (f->nom) {
        for (k = 0; z && k < z->nb; k++) if (z->z[k].nom == f->nom) y = (rangee ? z->z[k].r1 : z->z[k].c1) + 1;
        if (!y) y = ligne_nommee(p, f->nom);
    } else if (f->n) {
        y = f->n > 0 ? f->n : nb + 2 + f->n;
    }
    if (x && y && y < x) k = x, x = y, y = k;
    if (x && y == x) y = 0;
    if (x > 0) {
        *a = x - 1;
        *n = y ? y - x : f->etendue ? f->etendue : 1;
    } else if (y > 0) {
        *n = d->etendue ? d->etendue : 1;
        *a = max2(0, y - 1 - *n);
    } else {
        *n = d->etendue ? d->etendue : f->etendue ? f->etendue : 1;
    }
    if (*n < 1) *n = 1;
}

/* Place les boîtes et prépare les pistes. */
static int preparer(struct Disposition *d, struct Boite *b, int cl, int ch, struct Grille *g)
{
    const struct Style *s = b->s;
    static unsigned long long pris[RANGEES];             /* les colonnes prises de chaque rangée */
    struct Boite *k;
    int n = 0, i, rc, rr, ec, er, curseur_c = 0, curseur_r = 0, max_r = 0, passe;
    g->ec = lg(s->ecart_c, cl > 0 ? cl : 0);
    g->er = lg(s->ecart_r, ch > 0 ? ch : 0);
    ec = nombre_pistes(s->colonnes, cl, g->ec, &rc);
    er = nombre_pistes(s->rangees, ch, g->er, &rr);
    if (s->zones) ec = max2(ec, s->zones->colonnes), er = max2(er, s->zones->rangees);
    ec = min2(ec, COLONNES);
    for (k = b->premiere; k; k = k->suivante) n += !k->hors_flux;
    g->nb = n;
    g->nc = max2(ec, 1);
    if (!(g->t = (struct Cellule *)d_prendre(d, (unsigned long)max2(n, 1) * sizeof(struct Cellule)))) return 0;
    for (k = b->premiere, i = 0; k; k = k->suivante) if (!k->hors_flux) g->t[i++].b = k;
    for (i = 1; i < n; i++) {                            /* order */
        struct Boite *x = g->t[i].b;
        int j;
        for (j = i; j > 0 && g->t[j - 1].b->s->ordre > x->s->ordre; j--) g->t[j].b = g->t[j - 1].b;
        g->t[j].b = x;
    }
    for (i = 0; i < n; i++) {                            /* les colonnes que des places demandent au-delà */
        int a, m;
        resoudre(&g->t[i].b->s->place[0], &g->t[i].b->s->place[1], ec, s->zones, s->colonnes, 0, &a, &m);
        g->nc = min2(COLONNES, max2(g->nc, (a < 0 ? 0 : a) + m));
    }
    if (s->flux_colonne) {                               /* en colonnes : autant de colonnes qu'il en faut */
        int rangs = max2(er, 1);
        for (i = 0; i < n; i++) {
            int a, m, r, q;
            resoudre(&g->t[i].b->s->place[0], &g->t[i].b->s->place[1], ec, s->zones, s->colonnes, 0, &a, &m);
            resoudre(&g->t[i].b->s->place[2], &g->t[i].b->s->place[3], er, s->zones, s->rangees, 1, &r, &q);
            if (a < 0) a = curseur_c;
            if (r < 0) r = curseur_r, curseur_r += q;
            if (curseur_r >= rangs) curseur_r = 0, curseur_c++;
            g->t[i].c0 = (short)min2(a, COLONNES - 1);
            g->t[i].c1 = (short)min2(a + m, COLONNES);
            g->t[i].r0 = (short)r;
            g->t[i].r1 = (short)(r + q);
            g->nc = max2(g->nc, g->t[i].c1);
            max_r = max2(max_r, r + q);
        }
    } else {
        for (i = 0; i < min2(RANGEES, n + er + 200); i++) pris[i] = 0;
        for (passe = 0; passe < 3; passe++)              /* tout est dit ; la rangée est dite ; le reste */
            for (i = 0; i < n; i++) {
                struct Cellule *q = &g->t[i];
                int a, m, r, h, x;
                unsigned long long masque;
                resoudre(&q->b->s->place[0], &q->b->s->place[1], ec, s->zones, s->colonnes, 0, &a, &m);
                resoudre(&q->b->s->place[2], &q->b->s->place[3], er, s->zones, s->rangees, 1, &r, &h);
                if (passe != (a >= 0 && r >= 0 ? 0 : r >= 0 ? 1 : 2)) continue;
                m = min2(m, g->nc);
                if (a >= 0) a = min2(a, g->nc - m);
                masque = m >= 64 ? ~0ULL : (1ULL << m) - 1;
                if (passe == 1) {
                    for (a = 0; a + m < g->nc && r < RANGEES && (pris[r] & masque << a); a++) {}
                } else if (passe == 2) {
                    int c = a;
                    if (s->flux_dense) curseur_r = curseur_c = 0;
                    if (c >= 0) {
                        if (c < curseur_c) curseur_r++;
                        curseur_c = c;
                    }
                    for (;;) {
                        int libre = 1;
                        if (curseur_c + m > g->nc) {
                            curseur_c = c >= 0 ? c : 0;
                            curseur_r++;
                        }
                        if (curseur_r + h >= RANGEES) break;
                        for (x = 0; x < h && libre; x++) if (pris[curseur_r + x] & masque << curseur_c) libre = 0;
                        if (libre) break;
                        if (c >= 0) curseur_r++;
                        else curseur_c++;
                    }
                    a = curseur_c;
                    r = curseur_r;
                    if (c < 0) curseur_c += m;
                }
                for (x = 0; x < h && r + x < RANGEES; x++) pris[r + x] |= masque << a;
                q->c0 = (short)a;
                q->c1 = (short)(a + m);
                q->r0 = (short)min2(r, RANGEES - 1);
                q->r1 = (short)min2(r + h, RANGEES);
                max_r = max2(max_r, q->r1);
            }
    }
    g->nr = max2(max_r, er);
    if (s->colonnes && s->colonnes->auto_ajuste && s->colonnes->auto_debut >= 0) {   /* auto-fit : les pistes vides s'effacent */
        int plus = 0;
        for (i = 0; i < n; i++) plus = max2(plus, g->t[i].c1);
        g->nc = max2(1, min2(g->nc, max2(plus, s->colonnes->nb - s->colonnes->auto_nb)));
    }
    g->col = (struct Voie *)d_prendre(d, (unsigned long)g->nc * sizeof(struct Voie));
    g->rang = (struct Voie *)d_prendre(d, (unsigned long)max2(g->nr, 1) * sizeof(struct Voie));
    if (!g->col || !g->rang) return 0;
    for (i = 0; i < g->nc; i++) voie(&g->col[i], s->colonnes, s->colonnes_auto, i, ec, rc, cl);
    for (i = 0; i < g->nr; i++) voie(&g->rang[i], s->rangees, s->rangees_auto, i, er, rr, ch);
    return 1;
}

/* La taille des pistes : base et limite d'après les contributions, puis la place partagée. mini, maxi : celles de chaque boîte. */
static void mesurer_pistes(struct Voie *v, int nv, struct Cellule *t, int nb, int rangees, int ecart, int place, int etire)
{
    int i, k, somme, frs = 0, tour;
#define DEBUT(q) (rangees ? (q)->r0 : (q)->c0)
#define FIN(q) (rangees ? (q)->r1 : (q)->c1)
    for (i = 0; i < nv; i++) {
        v[i].base = LG_SPECIALE(v[i].min) ? 0 : lg(v[i].min, place);
        v[i].limite = LG_SPECIALE(v[i].max) || v[i].fr ? -1 : max2(v[i].base, lg(v[i].max, place));   /* -1 : son contenu */
        frs += v[i].fr;
    }
    for (tour = 1; tour <= nv; tour = tour == 1 ? 2 : nv + 1) {   /* celles d'une piste, puis les étendues */
        for (k = 0; k < nb; k++) {
            struct Cellule *q = &t[k];
            int n = FIN(q) - DEBUT(q), libre = 0, m = q->mini, x = q->maxi, dedans = 0;
            if (tour == 1 ? n != 1 : n < 2) continue;
            for (i = DEBUT(q); i < FIN(q); i++) {
                dedans += v[i].base;
                libre += LG_SPECIALE(v[i].min);
                if (tour > 1 && v[i].fr) libre = -1000;  /* une piste fr absorbe l'étendue */
            }
            m -= (n - 1) * ecart;
            x -= (n - 1) * ecart;
            if (tour == 1) {
                struct Voie *w = &v[DEBUT(q)];
                if (LG_SPECIALE(w->min)) w->base = max2(w->base, w->min.px == LG_MAX ? x : w->limite >= 0 && !w->fr ? min2(m, max2(w->limite, 0)) : m);
                if (w->limite < 0) w->limite = min2(w->limite, -1 - (w->max.px == LG_MIN ? m : max2(m, x)));
                continue;
            }
            if (libre > 0 && m > dedans) for (i = DEBUT(q); i < FIN(q); i++) if (LG_SPECIALE(v[i].min)) v[i].base += (m - dedans) / libre;
            for (dedans = libre = 0, i = DEBUT(q); i < FIN(q); i++) dedans += v[i].limite >= 0 ? v[i].limite : max2(-1 - v[i].limite, v[i].base), libre += v[i].limite < 0;
            if (libre > 0 && x > dedans) for (i = DEBUT(q); i < FIN(q); i++) if (v[i].limite < 0) v[i].limite = -1 - (max2(-1 - v[i].limite, v[i].base) + (x - dedans) / libre);
        }
    }
    somme = (nv - 1) * ecart;
    for (i = 0; i < nv; i++) {
        if (v[i].limite < 0) v[i].limite = -1 - v[i].limite;
        v[i].limite = max2(v[i].limite, v[i].base);
        somme += v[i].base;
    }
    if (place < 0) {                                     /* place inconnue : tout à sa plus grande taille */
        int part = 0;
        for (i = 0; i < nv; i++) if (v[i].fr) part = max2(part, (int)((long long)v[i].limite * 1000 / v[i].fr));
        for (i = 0; i < nv; i++) v[i].base = v[i].fr ? max2(v[i].base, (int)((long long)part * v[i].fr / 1000)) : v[i].limite;
        return;
    }
    for (tour = 0; tour < 20 && somme < place; tour++) { /* jusqu'à la limite de chacune, à parts égales */
        int n = 0, part, plus = 0;
        for (i = 0; i < nv; i++) n += !v[i].fr && v[i].base < v[i].limite;
        if (!n) break;
        part = max2(1, (place - somme) / n);
        for (i = 0; i < nv; i++)
            if (!v[i].fr && v[i].base < v[i].limite) {
                int a = min2(part, min2(v[i].limite - v[i].base, place - somme - plus));
                v[i].base += a;
                plus += a;
            }
        somme += plus;
        if (!plus) break;
    }
    if (frs) {                                           /* le reste aux pistes fr */
        int fixe = (nv - 1) * ecart, f = frs, change = 1;
        long long part = 0;
        for (i = 0; i < nv; i++) {
            v[i].x = v[i].fr != 0;
            if (!v[i].fr) fixe += v[i].base;
        }
        while (change) {
            change = 0;
            part = f > 0 ? (long long)max2(0, place - fixe) * 1000 / max2(f, 1000) : 0;
            for (i = 0; i < nv; i++)
                if (v[i].x && part * v[i].fr / 1000 < v[i].base) {   /* son contenu demande plus */
                    v[i].x = 0;
                    fixe += v[i].base;
                    f -= v[i].fr;
                    change = 1;
                }
        }
        for (i = 0; i < nv; i++) if (v[i].x) v[i].base = (int)(part * v[i].fr / 1000);
    } else if (etire && somme < place) {                 /* normal, stretch : les pistes auto s'étirent */
        int n = 0;
        for (i = 0; i < nv; i++) n += v[i].max.px == LG_MAX;
        for (i = 0; n && i < nv; i++) if (v[i].max.px == LG_MAX) v[i].base += (place - somme) / n;
    }
#undef DEBUT
#undef FIN
}

static int placer_pistes(struct Voie *v, int nv, int ecart, int place, int mode)   /* justify-content, align-content ; rend l'étendue */
{
    int i, somme = (nv - 1) * ecart, libre, x = 0, entre = 0;
    for (i = 0; i < nv; i++) somme += v[i].base;
    libre = place - somme;
    if (libre > 0) {
        if (mode == A_CENTRE) x = libre / 2;
        else if (mode == A_FIN) x = libre;
        else if (mode == A_ENTRE && nv > 1) entre = libre / (nv - 1);
        else if (mode == A_AUTOUR) entre = libre / nv, x = entre / 2;
        else if (mode == A_EGAL) x = entre = libre / (nv + 1);
    }
    for (i = 0; i < nv; i++) {
        v[i].x = x;
        x += v[i].base + ecart + entre;
    }
    return somme;
}

static int etendue(const struct Voie *v, int a, int b) { return v[b - 1].x + v[b - 1].base - v[a].x; }

void disposer_grille(struct Disposition *d, struct Boite *b, int cl, int ch, int *hauteur)
{
    const struct Style *s = b->s;
    struct Grille g;
    struct Espace e;
    struct Boite *k;
    int i, x0 = b->b[3] + b->r[3], y0 = b->b[0] + b->r[0];
    *hauteur = 0;
    for (k = b->premiere; k; k = k->suivante) if (k->hors_flux) k->x = x0, k->y = y0;
    if (!preparer(d, b, cl, ch, &g)) return;
    for (i = 0; i < g.nb; i++) {
        bords(g.t[i].b, cl);
        contributions(d, g.t[i].b, &g.t[i].mini, &g.t[i].maxi);
        if (g.t[i].b->s->deborde_x) g.t[i].mini = min2(g.t[i].mini, g.t[i].b->m[1] + g.t[i].b->m[3] + cadre_l(g.t[i].b));
    }
    mesurer_pistes(g.col, g.nc, g.t, g.nb, 0, g.ec, cl, s->justifie == A_NORMAL || s->justifie == A_ETIRE);
    placer_pistes(g.col, g.nc, g.ec, cl, s->justifie);
    e.flux = 0;
    e.fx = e.fy = 0;
    for (i = 0; i < g.nb; i++) {                         /* chaque boîte dans sa largeur : sa hauteur */
        struct Cellule *q = &g.t[i];
        int large = etendue(g.col, q->c0, q->c1), v, j;
        k = q->b;
        bords(k, large);
        j = alignement(k->s->justifie_soi, s->justifie_items);
        e.l = large;
        e.h = -1;
        e.fl = e.fh = -1;
        e.incertaine = 0;
        v = largeur_dite(k, k->s->l, large);
        if (v < 0 && k->genre != G_REMPLACE && k->genre != G_TABLE) {
            v = j == A_ETIRE && !LG_SPECIALE(k->s->marge[1]) && !LG_SPECIALE(k->s->marge[3]) ? large - k->m[1] - k->m[3] : largeur_ajustee(d, k, large - k->m[1] - k->m[3]);
            e.fl = borner_l(d, k, v, large);
        }
        placer_boite(d, k, &e);
        q->mini = q->maxi = q->h = k->h + k->m[0] + k->m[2];
        if (k->s->deborde_y && !LG_SPECIALE(k->s->h_min)) q->mini = k->m[0] + k->m[2];
    }
    mesurer_pistes(g.rang, g.nr, g.t, g.nb, 1, g.er, ch, s->aligne_contenu == A_NORMAL || s->aligne_contenu == A_ETIRE);
    *hauteur = placer_pistes(g.rang, g.nr, g.er, ch, s->aligne_contenu);
    if (!g.nr) *hauteur = 0;
    for (i = 0; i < g.nb; i++) {
        struct Cellule *q = &g.t[i];
        int large = etendue(g.col, q->c0, q->c1), haut = etendue(g.rang, q->r0, q->r1), dx, dy, a, j, ag, ad, ah, ab;
        k = q->b;
        a = alignement(k->s->aligne_soi, s->aligne_items);
        j = alignement(k->s->justifie_soi, s->justifie_items);
        ag = LG_SPECIALE(k->s->marge[3]), ad = LG_SPECIALE(k->s->marge[1]), ah = LG_SPECIALE(k->s->marge[0]), ab = LG_SPECIALE(k->s->marge[2]);
        if (a == A_ETIRE && LG_SPECIALE(k->s->h) && !ah && !ab && k->genre != G_REMPLACE && k->h != haut - k->m[0] - k->m[2]) {
            e.l = large;
            e.h = haut;
            e.fl = k->l;
            e.fh = borner_h(k, max2(haut - k->m[0] - k->m[2], cadre_h(k)), haut);
            placer_boite(d, k, &e);
        } else if (k->s->h.pc && !LG_SPECIALE(k->s->h)) {
            e.l = large;
            e.h = haut;
            e.fl = k->l;
            e.fh = -1;
            placer_boite(d, k, &e);
        }
        dx = large - k->l - k->m[1] - k->m[3];
        dy = haut - k->h - k->m[0] - k->m[2];
        dx = ag || ad ? dx <= 0 ? 0 : ag && ad ? dx / 2 : ag ? dx : 0 : j == A_CENTRE ? dx / 2 : j == A_FIN ? dx : 0;
        dy = ah || ab ? dy <= 0 ? 0 : ah && ab ? dy / 2 : ah ? dy : 0 : a == A_CENTRE ? dy / 2 : a == A_FIN ? dy : 0;
        if (s->de_droite) {                              /* les colonnes, et le côté du début, de droite à gauche */
            if (!ag && !ad) dx = large - k->l - k->m[1] - k->m[3] - dx;
            k->x = x0 + cl - g.col[q->c0].x - large + dx + k->m[3];
        } else
            k->x = x0 + g.col[q->c0].x + dx + k->m[3];
        k->y = y0 + g.rang[q->r0].x + dy + k->m[0];
        if (b->base < 0 && k->base >= 0) b->base = k->y + k->base;
    }
    b->base_fin = b->base;
}

void grille_intrinseques(struct Disposition *d, struct Boite *b, int *mini, int *maxi)
{
    struct Grille g;
    int i;
    *mini = *maxi = 0;
    if (!preparer(d, b, -1, -1, &g)) return;
    for (i = 0; i < g.nb; i++) contributions(d, g.t[i].b, &g.t[i].mini, &g.t[i].maxi);
    mesurer_pistes(g.col, g.nc, g.t, g.nb, 0, g.ec, -1, 0);
    for (i = 0; i < g.nc; i++) *maxi += g.col[i].base + (i ? g.ec : 0);
    for (i = 0; i < g.nc; i++) {                         /* au plus étroit : chaque piste à son plus petit contenu */
        int k, m = LG_SPECIALE(g.col[i].min) ? 0 : g.col[i].min.px;
        for (k = 0; k < g.nb; k++) if (g.t[k].c0 == i && g.t[k].c1 == i + 1 && LG_SPECIALE(g.col[i].min)) m = max2(m, g.t[k].mini);
        *mini += m + (i ? g.ec : 0);
    }
    *mini = min2(*mini, *maxi);
}
