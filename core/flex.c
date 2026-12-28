/* flex.c : les boîtes flex (disposer.h, sonde S160), selon l'algorithme de CSS Flexbox. */
#include "disposer.h"

static int max2(int a, int b) { return a > b ? a : b; }
static int min2(int a, int b) { return a < b ? a : b; }

struct Enfant {
    struct Boite *b;
    int base, hypo, mini, maxi;                          /* sur l'axe principal, en bordure */
    int taille, mm, mc;                                  /* mm, mc : ses marges sur l'axe principal et sur l'autre */
    int croise;                                          /* sa taille sur l'autre axe */
    unsigned char fige, aligne;
};

static int alignement(const struct Boite *k, const struct Style *p)
{
    int a = k->s->aligne_soi;
    if (a == A_AUTO || a == A_NORMAL) a = p->aligne_items;
    if (a == A_NORMAL || a == A_AUTO) a = A_ETIRE;
    return a;
}

/* Le début et l'écart supplémentaire que donne justify-content (ou align-content) à nb boîtes pour une place libre. */
static void repartir(int mode, int libre, int nb, int *debut, int *entre)
{
    *debut = *entre = 0;
    if (libre < 0 && (mode == A_ENTRE || mode == A_AUTOUR || mode == A_EGAL)) mode = A_DEBUT;
    switch (mode) {
    case A_FIN: *debut = libre; break;
    case A_CENTRE: *debut = libre / 2; break;
    case A_ENTRE: if (nb > 1) *entre = libre / (nb - 1); break;
    case A_AUTOUR: if (nb) *entre = libre / nb, *debut = *entre / 2; break;
    case A_EGAL: *entre = *debut = libre / (nb + 1); break;
    }
}

static int auto_marge(const struct Boite *k, int c) { return LG_SPECIALE(k->s->marge[c]); }

/* Agrandit ou rétrécit les boîtes d'une ligne dans la place offerte (« resolving flexible lengths »). */
static void etirer(struct Enfant *e, int nb, int place)
{
    int i, somme = 0, grandit, tour;
    for (i = 0; i < nb; i++) somme += e[i].hypo + e[i].mm;
    grandit = somme < place;
    for (i = 0; i < nb; i++) {
        int f = grandit ? e[i].b->s->grandit : e[i].b->s->retrecit;
        e[i].taille = e[i].hypo;
        e[i].fige = (unsigned char)(!f || (grandit ? e[i].base > e[i].hypo : e[i].base < e[i].hypo));
    }
    for (tour = 0; tour < 40; tour++) {
        int libre = place, reste = 0, viole = 0;
        long long total = 0, facteurs = 0;
        for (i = 0; i < nb; i++) {
            libre -= (e[i].fige ? e[i].taille : e[i].base) + e[i].mm;
            if (e[i].fige) continue;
            reste++;
            facteurs += grandit ? e[i].b->s->grandit : e[i].b->s->retrecit;
            total += grandit ? e[i].b->s->grandit : (long long)e[i].b->s->retrecit * max2(e[i].base, 0);
        }
        if (!reste) return;
        if (grandit && facteurs < 1000) libre = (int)(libre * facteurs / 1000);   /* moins d'un facteur en tout : une part seulement */
        for (i = 0; i < nb; i++) {
            int t;
            if (e[i].fige) continue;
            t = e[i].base;
            if (total > 0 && libre) {
                if (grandit) t += (int)((long long)libre * e[i].b->s->grandit / total);
                else t += (int)((long long)e[i].b->s->retrecit * e[i].base / 64 * libre / (total / 64 ? total / 64 : 1));
            }
            e[i].taille = max2(min2(t, e[i].maxi), e[i].mini);
            viole += e[i].taille - t;
        }
        for (i = 0; i < nb; i++) {                       /* fige celles que leurs bornes ont arrêtées */
            int t;
            if (e[i].fige) continue;
            t = e[i].base;
            if (total > 0 && libre) {
                if (grandit) t += (int)((long long)libre * e[i].b->s->grandit / total);
                else t += (int)((long long)e[i].b->s->retrecit * e[i].base / 64 * libre / (total / 64 ? total / 64 : 1));
            }
            if (!viole || (viole > 0 ? e[i].taille > t : e[i].taille < t)) e[i].fige = 1;
        }
        if (!viole) return;
    }
}

static void espace(struct Espace *e, int l, int h, int fl, int fh)
{
    e->l = l;
    e->h = h;
    e->fl = fl;
    e->fh = fh;
    e->incertaine = fh >= 0 && h < 0;
    e->flux = 0;
    e->fx = e->fy = 0;
}

static struct Enfant *ranger(struct Disposition *d, struct Boite *b, int *nb)
{
    struct Boite *k;
    struct Enfant *t;
    int n = 0, i, j, ordre = 0;
    for (k = b->premiere; k; k = k->suivante) if (!k->hors_flux) n++, ordre |= k->s->ordre;
    *nb = n;
    if (!n || !(t = (struct Enfant *)d_prendre(d, (unsigned long)n * sizeof(struct Enfant)))) {
        *nb = 0;
        return 0;
    }
    for (k = b->premiere, i = 0; k; k = k->suivante) if (!k->hors_flux) t[i++].b = k;
    if (ordre)
        for (i = 1; i < n; i++) {                        /* order : tri stable */
            struct Boite *x = t[i].b;
            for (j = i; j > 0 && t[j - 1].b->s->ordre > x->s->ordre; j--) t[j].b = t[j - 1].b;
            t[j].b = x;
        }
    return t;
}

#define LIGNES 256                   /* d'un flex */
struct Ligne { int debut, fin, haut, base; };

void disposer_flex(struct Disposition *d, struct Boite *b, int cl, int ch, int *hauteur)
{
    const struct Style *s = b->s;
    int colonne = s->sens >= 2, inverse = (s->sens & 1) ^ (s->sens < 2 && s->de_droite), nb, i, j, x0 = b->b[3] + b->r[3], y0 = b->b[0] + b->r[0];
    int place = colonne ? ch : cl, ecart = colonne ? lg(s->ecart_r, ch > 0 ? ch : 0) : lg(s->ecart_c, cl), ecart_l = colonne ? lg(s->ecart_c, cl) : lg(s->ecart_r, ch > 0 ? ch : 0);
    int nl = 0, total = 0, plus_long = 0;
    struct Ligne une, *lig = &une;                       /* une seule sans repli ; sinon à la réserve : des flex les uns dans les autres videraient la pile */
    int ph = b->hauteur_auto ? -1 : ch;                  /* la base des pour-cent */
    struct Enfant *t = ranger(d, b, &nb);
    struct Espace e;
    struct Boite *k;
    *hauteur = 0;
    for (k = b->premiere; k; k = k->suivante) if (k->hors_flux) k->x = x0, k->y = y0;
    if (!nb) return;
    if (s->repli && nb > 1 && !(lig = (struct Ligne *)d_prendre(d, (unsigned long)min2(nb, LIGNES) * sizeof(*lig)))) return;
    /* La taille de base de chacune */
    for (i = 0; i < nb; i++) {
        struct Enfant *f = &t[i];
        const struct Style *q;
        int v, spec;
        k = f->b;
        q = k->s;
        bords(k, cl);
        f->aligne = (unsigned char)alignement(k, s);
        if (!colonne) {
            f->mm = k->m[1] + k->m[3];
            f->mc = k->m[0] + k->m[2];
            v = q->base.px == LG_AUTO ? largeur_dite(k, q->l, cl) : largeur_dite(k, q->base, cl);
            spec = largeur_dite(k, q->l, cl);
            if (v < 0) {
                if (k->genre == G_REMPLACE) {
                    int h;
                    remplacee_taille(d, k, cl, ph, &v, &h);
                } else {
                    intrinseques(d, k);
                    v = q->base.px == LG_MIN || (q->base.px == LG_AUTO && q->l.px == LG_MIN) ? k->mini : k->maxi;
                    if (LG_SPECIALE(q->l) && q->ratio_l > 0 && q->ratio_h > 0 && hauteur_dite(k, q->h, ph) >= 0)
                        v = (int)((long long)(hauteur_dite(k, q->h, ph) - cadre_h(k)) * q->ratio_l / q->ratio_h) + cadre_l(k);
                }
            }
            f->base = v;
            f->maxi = largeur_dite(k, q->l_max, cl);
            f->mini = largeur_dite(k, q->l_min, cl);
            if (f->mini < 0) {
                f->mini = cadre_l(k);
                if (!q->deborde_x) {                     /* min-width: auto : pas plus étroite que son contenu */
                    int m;
                    intrinseques(d, k);
                    m = k->genre == G_REMPLACE ? min2(k->maxi, v) : k->mini;
                    if (spec >= 0) m = min2(m, spec);
                    if (f->maxi >= 0) m = min2(m, f->maxi);
                    f->mini = max2(f->mini, m);
                }
            }
        } else {
            int large, etire = f->aligne == A_ETIRE && !auto_marge(k, 1) && !auto_marge(k, 3);
            f->mm = k->m[0] + k->m[2];
            f->mc = k->m[1] + k->m[3];
            large = largeur_dite(k, q->l, cl);
            if (large < 0 && k->genre == G_REMPLACE) {
                int h;
                remplacee_taille(d, k, cl, ph, &large, &h);
            } else if (large < 0 && (large = largeur_mot(d, k, q->l, cl)) < 0) {
                large = etire ? cl - f->mc : largeur_ajustee(d, k, cl - f->mc);
            }
            if (k->genre != G_REMPLACE) large = borner_l(d, k, large, cl);
            f->croise = large;
            v = q->base.px == LG_AUTO ? hauteur_dite(k, q->h, ph) : hauteur_dite(k, q->base, ph);
            spec = hauteur_dite(k, q->h, ph);
            f->mini = hauteur_dite(k, q->h_min, ph);
            f->maxi = hauteur_dite(k, q->h_max, ph);
            if (v < 0 || (f->mini < 0 && !q->deborde_y)) {
                int naturel;
                espace(&e, cl, ph, large, -1);
                placer_boite(d, k, &e);
                naturel = k->genre == G_REMPLACE || k->genre == G_TABLE ? k->h : k->contenu_h + cadre_h(k);
                if (v < 0) v = k->genre == G_REMPLACE || k->genre == G_TABLE ? k->h : q->ratio_l > 0 && q->ratio_h > 0 ? (int)((long long)(large - cadre_l(k)) * q->ratio_h / q->ratio_l) + cadre_h(k) : naturel;
                if (f->mini < 0 && !q->deborde_y) {
                    f->mini = spec >= 0 ? min2(naturel, spec) : naturel;
                    if (f->maxi >= 0) f->mini = min2(f->mini, f->maxi);
                }
            }
            if (f->mini < 0) f->mini = cadre_h(k);
            f->base = v;
        }
        if (f->maxi < 0) f->maxi = 0x3FFFFFFF;
        if (f->maxi < f->mini) f->maxi = f->mini;
        f->hypo = max2(min2(f->base, f->maxi), f->mini);
    }
    /* Les lignes */
    for (i = 0; i < nb && nl < LIGNES;) {
        int somme = 0;
        lig[nl].debut = i;
        for (j = i; j < nb; j++) {
            int plus = t[j].hypo + t[j].mm + (j > i ? ecart : 0);
            if (s->repli && place >= 0 && j > i && somme + plus > place) break;
            somme += plus;
        }
        plus_long = max2(plus_long, somme);
        i = lig[nl++].fin = j;
    }
    if (place < 0) place = plus_long;
    /* Les tailles, puis l'autre axe */
    for (j = 0; j < nl; j++) {
        int n = lig[j].fin - lig[j].debut, asc = 0, desc = 0;
        struct Enfant *f = t + lig[j].debut;
        etirer(f, n, place - (n - 1) * ecart);
        lig[j].haut = 0;
        for (i = 0; i < n; i++) {
            k = f[i].b;
            if (!colonne) {
                espace(&e, cl, ph, f[i].taille, -1);
                placer_boite(d, k, &e);
                f[i].croise = k->h;
                if (f[i].aligne == A_BASE && k->base >= 0) {
                    asc = max2(asc, k->base + k->m[0]);
                    desc = max2(desc, k->h - k->base + k->m[2]);
                    continue;
                }
            }
            lig[j].haut = max2(lig[j].haut, f[i].croise + f[i].mc);
        }
        lig[j].haut = max2(lig[j].haut, asc + desc);
        lig[j].base = asc;
        total += lig[j].haut + (j ? ecart_l : 0);
    }
    {                                                    /* align-content */
        int libre = (colonne ? cl : ch) - total, d0 = 0, entre = 0, mode = s->aligne_contenu, pos, croise = colonne ? cl : ch;
        if (croise >= 0) {
            if (!s->repli) {
                lig[0].haut = croise;
            } else if (libre > 0 && (mode == A_NORMAL || mode == A_ETIRE)) {
                for (j = 0; j < nl; j++) lig[j].haut += libre / nl;
            } else {
                repartir(mode, libre, nl, &d0, &entre);
            }
        }
        pos = d0;
        for (j = 0; j < nl; j++) {
            int n = lig[j].fin - lig[j].debut, somme = 0, libre2, d1, e1, p, autos = 0, jl = s->repli == 2 ? nl - 1 - j : j;
            struct Enfant *f = t + lig[j].debut;
            if (s->repli == 2) {                         /* wrap-reverse : les lignes de bas en haut */
                int q;
                for (pos = d0, q = 0; q < jl; q++) pos += lig[nl - 1 - q].haut + ecart_l + entre;
            }
            for (i = 0; i < n; i++) {
                somme += f[i].taille + f[i].mm + (i ? ecart : 0);
                autos += auto_marge(f[i].b, colonne ? 0 : 3) + auto_marge(f[i].b, colonne ? 2 : 1);
            }
            libre2 = place - somme;
            repartir(autos && libre2 > 0 ? A_DEBUT : s->justifie, libre2, n, &d1, &e1);
            p = d1;
            for (i = 0; i < n; i++) {
                struct Enfant *g = &f[i];
                int large = lig[j].haut, dec, avant = 0, apres = 0, c0 = colonne ? 3 : 0, c1 = colonne ? 1 : 2, etire;
                k = g->b;
                if (autos && libre2 > 0) {
                    if (auto_marge(k, colonne ? inverse ? 2 : 0 : inverse ? 1 : 3)) avant = libre2 / autos;
                    if (auto_marge(k, colonne ? inverse ? 0 : 2 : inverse ? 3 : 1)) apres = libre2 / autos;
                }
                p += avant;
                etire = g->aligne == A_ETIRE && !auto_marge(k, c0) && !auto_marge(k, c1);
                if (!colonne) {
                    if (etire && LG_SPECIALE(k->s->h) && k->h != large - g->mc) {
                        int h = borner_h(k, max2(large - g->mc, cadre_h(k)), ph);
                        espace(&e, cl, ph, g->taille, h);
                        placer_boite(d, k, &e);
                        g->croise = k->h;
                    }
                } else {
                    espace(&e, cl, ph, g->croise, g->taille);
                    if (hauteur_dite(k, k->s->h, ph) >= 0) e.incertaine = 0;   /* sa propre hauteur est dite : ses pour-cent en partent */
                    placer_boite(d, k, &e);
                }
                dec = large - g->croise - g->mc;
                if (auto_marge(k, c0) || auto_marge(k, c1)) dec = dec <= 0 ? 0 : auto_marge(k, c0) && auto_marge(k, c1) ? dec / 2 : auto_marge(k, c0) ? dec : 0;
                else if (g->aligne == A_CENTRE) dec /= 2;
                else if (g->aligne == A_BASE && !colonne && k->base >= 0) dec = lig[j].base - k->base - k->m[0];
                else if (g->aligne != A_FIN) dec = s->repli == 2 && g->aligne != A_ETIRE ? dec : 0;
                {
                    int m = inverse ? place - p - g->taille - g->mm : p;
                    if (colonne) {
                        k->y = y0 + m + k->m[0];
                        k->x = x0 + (s->de_droite ? cl - pos - (auto_marge(k, 1) || auto_marge(k, 3) ? large - dec : dec + g->croise + g->mc) : pos + dec) + k->m[3];
                    } else {
                        k->x = x0 + m + k->m[3];
                        k->y = y0 + pos + dec + k->m[0];
                    }
                }
                p += g->taille + g->mm + apres + ecart + e1;
                if (b->base < 0 && k->base >= 0 && (j || i == 0 || g->aligne == A_BASE)) b->base = k->y + k->base;
            }
            pos += lig[j].haut + ecart_l + entre;
        }
        *hauteur = colonne ? plus_long : total;
        if (colonne && ch >= 0) *hauteur = max2(plus_long, 0);
    }
    if (b->base < 0 && t[0].b->base < 0) b->base = t[0].b->y + t[0].b->h;
    b->base_fin = b->base;
}

void flex_intrinseques(struct Disposition *d, struct Boite *b, int *mini, int *maxi)
{
    struct Boite *k;
    int colonne = b->s->sens >= 2, a, z, n = 0, ecart = b->s->ecart_c.px;
    *mini = *maxi = 0;
    for (k = b->premiere; k; k = k->suivante) {
        if (k->hors_flux) continue;
        contributions(d, k, &a, &z);
        if (!colonne && !LG_SPECIALE(k->s->base) && !k->s->base.pc && k->s->base.px > 0) {   /* flex-basis en pixels */
            int v = largeur_dite(k, k->s->base, -1) + k->m[1] + k->m[3];
            if (!k->s->grandit) z = max2(a, v);
            else z = max2(z, v);
            if (!k->s->retrecit) a = max2(a, v);
        }
        if (!colonne && !k->s->retrecit && LG_SPECIALE(k->s->base) && !b->s->repli) a = z;
        if (colonne) {
            *mini = max2(*mini, a);
            *maxi = max2(*maxi, z);
        } else {
            *mini = b->s->repli ? max2(*mini, a) : *mini + a + (n ? ecart : 0);
            *maxi += z + (n ? ecart : 0);
        }
        n++;
    }
}
