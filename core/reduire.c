/* reduire.c : une image à la taille affichée, pour un écran à palette (reduire.h). */
#include "reduire.h"

#define HUIT_BITS VOIES(255, 255, 255)

static unsigned long arrondi(unsigned long n) { return (n + 7) & ~7UL; }

/* Combien de moitiés, de n pixels déjà réduits f fois à d. Un nombre impair compte pour le pair qui le suit. */
static int moities(long n, long f, long d)
{
    int k = 0;
    while (k < REDUIRE_ETAGES && n > f * d && (n + 2 * f - 1) / (2 * f) >= d) f *= 2, k++;
    return k;
}

/* Où est le milieu du pixel d'arrivée i sur d, en quarts, parmi m pixels qui en couvrent chacun f des n de l'image : le rang du pixel de gauche dans *part et au-dessus. */
static int place(int i, long n, long f, int d, int m, int *part)
{
    const long q = (4 * (2L * i + 1) * n + d * f) / (2 * d * f) - 2;   /* 4 ((i + 1/2) n / (d f) - 1/2), au plus près */
    *part = 0;
    if (m == d) return i;                                /* autant : chacun le sien */
    if (q <= 0) return 0;
    if (q >= 4L * (m - 1)) return m - 1;
    *part = (int)(q & 3);
    return (int)(q >> 2);
}

unsigned long reduire_travail(int nl, int nh, int fx, int fy, int sl, int dl, int dh, int rvb)
{
    const int nx = moities(nl, fx, dl), ny = moities(nh, fy, dh);
    unsigned long n = arrondi((unsigned long)dl) + 3 * arrondi((unsigned long)dl * sizeof(unsigned));
    int k, l = sl;
    for (k = 0; k < nx || k < ny || (rvb && !k); k++) {
        if (k < nx) l = (l + 1) >> 1;
        n += arrondi((unsigned long)l * sizeof(unsigned));
    }
    return n;
}

void reduire_ouvrir(struct Reduire *e, int nl, int nh, int fx, int fy, int sl, int sh, int dl, int dh, int rvb, void *tampons, ReduireSortie sortie, void *ctx)
{
    unsigned char *z = (unsigned char *)tampons;
    int k, l = sl, i, avant = 0;
    e->sl = sl;
    e->sh = sh;
    e->dl = dl;
    e->dh = dh;
    e->nx = moities(nl, fx, dl);
    e->ny = moities(nh, fy, dh);
    e->nh = nh;
    e->fh = (long)fy << e->ny;
    e->mh = (sh + (1 << e->ny) - 1) >> e->ny;
    for (k = 0; k < e->nx || k < e->ny || (rvb && !k); k++) {
        if (k < e->nx) l = (l + 1) >> 1;
        e->etages[k] = (unsigned *)(void *)z;
        z += arrondi((unsigned long)l * sizeof(unsigned));
    }
    for (k = 0; k < 2; k++, z += arrondi((unsigned long)dl * sizeof(unsigned))) e->rangs[k] = (unsigned *)(void *)z;
    e->ligne = (unsigned *)(void *)z;
    z += arrondi((unsigned long)dl * sizeof(unsigned));
    e->pas = z;
    e->droit = l == dl;
    for (i = 0; i < dl; i++) {
        int part, x = place(i, nl, (long)fx << e->nx, dl, l, &part);
        e->pas[i] = (unsigned char)((x - avant) << 2 | part);
        e->droit &= x == i && !part;
        avant = x;
    }
    e->gardee = -1;
    e->y = e->y_arr = 0;
    e->y0 = place(0, e->nh, e->fh, dh, e->mh, &e->part);
    e->sortie = sortie;
    e->ctx = ctx;
}

/* a, puis b à raison de k quarts. */
#define MELER(a, b, k)                                                                                  \
    ((k) == 2 ? ((a) + (b) + PARTOUT(1)) >> 1 & HUIT_BITS                                               \
              : (k) == 1 ? (3 * (a) + (b) + PARTOUT(2)) >> 2 & HUIT_BITS : ((a) + 3 * (b) + PARTOUT(2)) >> 2 & HUIT_BITS)

/* Une ligne à la bonne largeur. */
static void colonnes(const struct Reduire *e, const unsigned *s, unsigned *o)
{
    const unsigned char *pas = e->pas;
    int i;
    for (i = e->dl; i > 0; i--) {
        const int p = *pas++, k = p & 3;
        unsigned a;
        s += p >> 2;
        a = *s;
        if (k) a = MELER(a, s[1], k);
        *o++ = a;
    }
}

static void meler_lignes(unsigned *o, const unsigned *a, const unsigned *b, int n, int k)
{
    if (k == 2) for (; n > 0; n--, a++, b++) *o++ = MELER(*a, *b, 2);
    else if (k == 1) for (; n > 0; n--, a++, b++) *o++ = MELER(*a, *b, 1);
    else for (; n > 0; n--, a++, b++) *o++ = MELER(*a, *b, 3);
}

/* La ligne m, après les moitiés : toutes celles d'arrivée qu'elle permet. */
static void finir(struct Reduire *e, int m, const unsigned *s)
{
    int tenue = -1;                                      /* celui des deux rangs où elle est */
    if (e->y_arr >= e->dh || e->y0 > m) return;          /* aucune n'en a besoin */
    if (!e->droit) {
        tenue = e->gardee == 0;
        colonnes(e, s, e->rangs[tenue]);
        s = e->rangs[tenue];
    }
    while (e->y0 + (e->part != 0) <= m) {
        const unsigned *l = s;
        if (e->part) meler_lignes(e->ligne, e->rangs[e->gardee], s, e->dl, e->part), l = e->ligne;
        e->sortie(e->ctx, e->y_arr++, l);
        if (e->y_arr >= e->dh) return;
        e->y0 = place(e->y_arr, e->nh, e->fh, e->dh, e->mh, &e->part);
    }
    if (e->y0 > m) return;
    if (tenue < 0) {                                     /* la suivante la mêlera : la garder */
        int i;
        unsigned *o;
        tenue = e->gardee == 0;
        o = e->rangs[tenue];
        for (i = e->dl; i > 0; i--) *o++ = *s++;
    }
    e->gardee = tenue;
}

/* Une ligne de n pixels à l'étage k, dont c'est la moitié à faire, dans un sens ou dans les deux. De : d'où viennent ses pixels. */
enum { DE_VOIES, DE_RVB, DE_INDICES };
static inline __attribute__((always_inline)) unsigned pixel(const unsigned **v, const unsigned char **p, const int de)
{
    unsigned x;
    if (de == DE_VOIES) return *(*v)++;
    if (de == DE_INDICES) return (*v)[*(*p)++];
    x = *(*p)++;
    x = x << 10 | *(*p)++;
    return x << 10 | *(*p)++;
}
static inline __attribute__((always_inline)) void moitie(unsigned *o, const unsigned *v, const unsigned char *p, int n, const int de, const int en_x, const int seconde, const int finit)
{
    /* la somme de 1, 2 ou 4 pixels au plus : dix bits y suffisent */
    for (n = en_x ? n : n * 2; n > 0; n -= 2, o++) {
        unsigned x = pixel(&v, &p, de);
        if (en_x) x += n > 1 ? pixel(&v, &p, de) : x;
        if (seconde) x += *o;
        if (finit == 1) x = (x + PARTOUT(1)) >> 1 & HUIT_BITS;
        else if (finit == 2) x = (x + PARTOUT(2)) >> 2 & HUIT_BITS;
        *o = x;
    }
}
static void etage(struct Reduire *e, int k, int n, int m, int restent, const unsigned *v);
static inline __attribute__((always_inline)) void etage_de(struct Reduire *e, int k, int n, int m, int restent, const unsigned *v, const unsigned char *p, const int de)
{
    const int en_x = k < e->nx, en_y = k < e->ny;
    unsigned *o = e->etages[k];
    if (!en_x && !en_y) {
        if (de != DE_VOIES) moitie(o, v, p, n, de, 0, 0, 0), v = o;   /* aucune moitié : les pixels en voies */
        finir(e, m, v);
        return;
    }
    if (!en_y) {
        moitie(o, v, p, n, de, 1, 0, 1);
    } else if (!(m & 1) && restent) {                    /* la première des deux */
        if (en_x) moitie(o, v, p, n, de, 1, 0, 0);
        else moitie(o, v, p, n, de, 0, 0, 0);
        return;
    } else if (m & 1) {
        if (en_x) moitie(o, v, p, n, de, 1, 1, 2);
        else moitie(o, v, p, n, de, 0, 1, 1);
    } else {                                             /* la dernière, seule */
        if (en_x) moitie(o, v, p, n, de, 1, 0, 1);
        else moitie(o, v, p, n, de, 0, 0, 0);
    }
    etage(e, k + 1, en_x ? (n + 1) >> 1 : n, en_y ? m >> 1 : m, en_y ? (restent + 1) >> 1 : restent, o);
}
static void etage(struct Reduire *e, int k, int n, int m, int restent, const unsigned *v)
{
    if (k < e->nx || k < e->ny) etage_de(e, k, n, m, restent, v, 0, DE_VOIES);
    else finir(e, m, v);
}

void reduire_voies(struct Reduire *e, const unsigned *voies)
{
    const int m = e->y++;
    if (m < e->sh) etage(e, 0, e->sl, m, e->sh - 1 - m, voies);
}
void reduire_rvb(struct Reduire *e, const unsigned char *rvb)
{
    const int m = e->y++;
    if (m < e->sh) etage_de(e, 0, e->sl, m, e->sh - 1 - m, 0, rvb, DE_RVB);
}
void reduire_indices(struct Reduire *e, const unsigned char *indices, const unsigned *voies)
{
    const int m = e->y++;
    if (m < e->sh) etage_de(e, 0, e->sl, m, e->sh - 1 - m, voies, indices, DE_INDICES);
}
