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
