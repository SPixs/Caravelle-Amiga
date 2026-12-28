/* bouts.c : voir bouts.h. */
#include <string.h>
#include "bouts.h"

static int bout_suivant(void *ctx, const unsigned char **debut, const unsigned char **fin)
{
    struct LectureBouts *l = (struct LectureBouts *)ctx;
    if (!l->m) return 0;
    *debut = l->m->o;
    *fin = l->m->o + l->m->n;
    l->m = l->m->suivant;
    return 1;
}

void bouts_commencer(struct LectureBouts *l, const struct Bout *m, int gzip)
{
    l->m = m;
    l->gzip = gzip;
    l->lus = 0;
    if (gzip) gzip_commencer(&l->z, bout_suivant, l);
}

long bouts_lire(struct LectureBouts *l, unsigned char *o, unsigned long n, unsigned long max)
{
    unsigned long k, fait = 0;
    if (l->gzip) {
        unsigned char *place = o + n;
        int r = gzip_suite(&l->z, &place, o, o + max);
        return r == INFLATE_OK || r == INFLATE_SUITE ? (long)(place - (o + n)) : -1;
    }
    while (l->m && n < max) {                            /* lus : ce qui est pris du morceau courant */
        k = l->m->n - l->lus;
        if (k > max - n) k = max - n;
        memcpy(o + n, l->m->o + l->lus, k);
        n += k;
        fait += k;
        if ((l->lus += k) == l->m->n) l->m = l->m->suivant, l->lus = 0;
    }
    return (long)fait;
}

unsigned long bouts_longueur(const struct Bout *m, int gzip)
{
    unsigned char fin[18];
    unsigned long n = 0, k, t;
    for (; m; m = m->suivant) {
        for (k = m->n > sizeof(fin) ? m->n - sizeof(fin) : 0; gzip && k < m->n; k++) {   /* les derniers octets, même à cheval sur deux morceaux */
            memmove(fin, fin + 1, sizeof(fin) - 1);
            fin[sizeof(fin) - 1] = m->o[k];
        }
        n += m->n;
    }
    if (!gzip) return n;
    if (n < sizeof(fin)) return 0;
    t = (unsigned long)fin[14] | (unsigned long)fin[15] << 8 | (unsigned long)fin[16] << 16 | (unsigned long)fin[17] << 24;
    return t < n / 2 || t / 1032 > n ? 0 : t;            /* elle ment */
}
