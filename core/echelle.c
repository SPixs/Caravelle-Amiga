/* echelle.c : une image RVB à la taille affichée, au fil des lignes (echelle.h). */
#include "echelle.h"

/* La première ligne de départ de la ligne d'arrivée j, et la ligne qui suit sa dernière (au moins une). */
static int debut_ligne(const struct Echelle *e, int j) { return (int)((long)j * e->sh / e->dh); }

static int fin_ligne(const struct Echelle *e, int j)
{
    int d = debut_ligne(e, j), f = (int)((long)(j + 1) * e->sh / e->dh);
    if (f <= d) f = d + 1;
    return f > e->sh ? e->sh : f;
}

void echelle_ouvrir(struct Echelle *e, int sl, int sh, int dl, int dh, long *sommes, unsigned char *ligne,
                    short *bornes, EchelleSortie sortie, void *ctx)
{
    int i;
    e->sl = sl;
    e->sh = sh;
    e->dl = dl;
    e->dh = dh;
    e->sommes = sommes;
    e->ligne = ligne;
    e->bornes = bornes;
    e->sortie = sortie;
    e->ctx = ctx;
    e->y_dep = e->y_arr = e->compte = 0;
    for (i = 0; i < dl; i++) {
        int d = (int)((long)i * sl / dl), f = (int)((long)(i + 1) * sl / dl);
        if (f <= d) f = d + 1;                            /* au moins un pixel de départ par colonne */
        if (f > sl) f = sl;
        bornes[2 * i] = (short)d;
        bornes[2 * i + 1] = (short)f;
    }
    for (i = 0; i < dl * 3; i++) sommes[i] = 0;
}

static void sortir(struct Echelle *e)
{
    int i;
    for (i = 0; i < e->dl * 3; i++) {
        long n = e->compte ? e->compte * (long)(e->bornes[2 * (i / 3) + 1] - e->bornes[2 * (i / 3)]) : 1;
        if (n < 1) n = 1;
        e->ligne[i] = (unsigned char)((e->sommes[i] + n / 2) / n);
        e->sommes[i] = 0;
    }
    e->compte = 0;
    e->sortie(e->ctx, e->y_arr++, e->ligne);
}

void echelle_ligne(struct Echelle *e, const unsigned char *rvb)
{
    int i, x;
    if (e->y_arr >= e->dh) return;
    if (e->y_dep >= debut_ligne(e, e->y_arr)) {
        for (i = 0; i < e->dl; i++) {
            long r = 0, v = 0, b = 0;
            const unsigned char *p = rvb + 3 * e->bornes[2 * i];
            for (x = e->bornes[2 * i]; x < e->bornes[2 * i + 1]; x++, p += 3) {
                r += p[0];
                v += p[1];
                b += p[2];
            }
            e->sommes[3 * i] += r;
            e->sommes[3 * i + 1] += v;
            e->sommes[3 * i + 2] += b;
        }
        e->compte++;
    }
    e->y_dep++;
    if (e->y_dep >= fin_ligne(e, e->y_arr)) {
        sortir(e);
        while (e->y_arr < e->dh && fin_ligne(e, e->y_arr) <= e->y_dep) {   /* agrandissement : la même ligne */
            for (i = 0; i < e->dl * 3; i++) e->sommes[i] = e->ligne[i];
            e->compte = 1;
            for (i = 0; i < e->dl * 3; i++) {
                long n = e->bornes[2 * (i / 3) + 1] - e->bornes[2 * (i / 3)];
                e->sommes[i] *= n > 0 ? n : 1;
            }
            sortir(e);
        }
    }
}

/* --- comme Chrome (S170) --- */

static unsigned long huit(unsigned long n) { return (n + 7) & ~7UL; }

static int moities(int *l, int *h, const struct Partie *k)
{
    int n = 0;
    while (n < 14 && (*l >> (n + 1)) * 64L >= k->l && (*h >> (n + 1)) * 64L >= k->h && *l >> (n + 1) && *h >> (n + 1)) n++;
    *l >>= n;
    *h >>= n;
    return n;
}

unsigned long fine_travail(int sl, int sh, int dl, const struct Partie *k)
{
    moities(&sl, &sh, k);
    return huit((unsigned long)sl * 3 * sizeof(long)) + huit((unsigned long)sl * 3) + 3 * huit((unsigned long)dl * 3) +
           huit((unsigned long)dl * sizeof(short)) + huit((unsigned long)dl);
}

/* Où tombe le milieu du pixel d'arrivée i dans les n pixels des moitiés, en 256es ; ramené à eux. L'image, longue de entiere pixels, est étendue
   sur taille 64es. */
static long tombe(int i, int debut, int taille, int entiere, int pas, int n)
{
    long v = (long)((64LL * i + 32 + debut) * entiere * 256 / ((long long)taille * pas)) - 128;
    return v < 0 ? 0 : v > (n - 1) * 256L ? (n - 1) * 256L : v;
}

void fine_ouvrir(struct Fine *e, int nl, int nh, int s, int sl, int sh, int dl, int dh, const struct Partie *k, void *tampons, EchelleSortie sortie, void *ctx)
{
    unsigned char *z = (unsigned char *)tampons;
    int i;
    e->sl = e->ml = sl;
    e->sh = e->mh = sh;
    e->dl = dl;
    e->dh = dh;
    e->partie = *k;
    e->n = moities(&e->ml, &e->mh, k);
    e->nl = nl;
    e->nh = nh;
    e->pas = s << e->n;
    e->sommes = (long *)z, z += huit((unsigned long)e->ml * 3 * sizeof(long));
    e->moitie = z, z += huit((unsigned long)e->ml * 3);
    for (i = 0; i < 2; i++) e->rangs[i] = z, z += huit((unsigned long)dl * 3);
    e->ligne = z, z += huit((unsigned long)dl * 3);
    e->colonnes = (short *)z, z += huit((unsigned long)dl * sizeof(short));
    e->poids = z;
    e->sortie = sortie;
    e->ctx = ctx;
    e->y_dep = e->y_arr = 0;
    e->y_moitie = -1;
    for (i = 0; i < e->ml * 3; i++) e->sommes[i] = 0;
    for (i = 0; i < dl; i++) {
        long v = tombe(i, k->x, k->l, nl, e->pas, e->ml);
        e->colonnes[i] = (short)(v >> 8);
        e->poids[i] = (unsigned char)(v & 255);
    }
}

static int entre(int a, int b, int w) { return (a * 256 + (b - a) * w + 128) >> 8; }

static void moitie_faite(struct Fine *e, const unsigned char *m)   /* une ligne des moitiés : celles d'arrivée qu'elle permet */
{
    unsigned char *r = e->rangs[0], *d;
    int i;
    e->rangs[0] = e->rangs[1];
    e->rangs[1] = r;
    e->y_moitie++;
    for (i = 0, d = r; i < e->dl; i++, d += 3) {
        const unsigned char *p = m + 3 * e->colonnes[i];
        int w = e->poids[i];
        if (!w) d[0] = p[0], d[1] = p[1], d[2] = p[2];
        else d[0] = (unsigned char)entre(p[0], p[3], w), d[1] = (unsigned char)entre(p[1], p[4], w), d[2] = (unsigned char)entre(p[2], p[5], w);
    }
    while (e->y_arr < e->dh) {
        long v = tombe(e->y_arr, e->partie.y, e->partie.h, e->nh, e->pas, e->mh);
        int j = (int)(v >> 8), w = (int)(v & 255);
        const unsigned char *a, *b;
        if (j + (w > 0) > e->y_moitie) return;
        a = e->rangs[j == e->y_moitie];
        b = e->rangs[1];
        if (w) {
            for (i = 0; i < e->dl * 3; i++) e->ligne[i] = (unsigned char)entre(a[i], b[i], w);
            a = e->ligne;
        }
        e->sortie(e->ctx, e->y_arr++, a);
    }
}

void fine_ligne(struct Fine *e, const unsigned char *rvb)
{
    int i, x, n = e->n, c = 1 << n;
    const unsigned char *p = rvb;
    long moitie = n ? 1L << (2 * n - 1) : 0;
    if (e->y_arr >= e->dh || e->y_dep >= e->sh) return;
    e->y_dep++;
    if (!n) {
        moitie_faite(e, rvb);
        return;
    }
    for (i = 0; i < e->ml * 3; i += 3) {
        long r = 0, v = 0, b = 0;
        for (x = 0; x < c; x++, p += 3) r += p[0], v += p[1], b += p[2];
        e->sommes[i] += r;
        e->sommes[i + 1] += v;
        e->sommes[i + 2] += b;
    }
    if (e->y_dep & (c - 1)) return;
    for (i = 0; i < e->ml * 3; i++) e->moitie[i] = (unsigned char)((e->sommes[i] + moitie) >> 2 * n), e->sommes[i] = 0;
    if (e->y_moitie + 1 < e->mh) moitie_faite(e, e->moitie);
}
