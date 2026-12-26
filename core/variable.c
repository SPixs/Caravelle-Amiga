/* variable.c : voir variable.h (sonde S182). */
#include "variable.h"

#define AXES 8
struct Fichier { const unsigned char *d; unsigned long n; };
struct Place { unsigned long o, n; };                    /* une table */
struct Var {
    struct Fichier f;
    struct Place gvar, glyf, loca, hmtx, head, hhea, maxp, hvar;
    int nb, nb_hm, loca_long, points, axes;              /* glyphes, avances, adresses longues, points d'un glyphe au plus */
    long coord[AXES];                                    /* où l'on fige chaque axe, en 65 536es de -1 à 1, comme FreeType */
};
struct Points {                                          /* le glyphe en cours, dans le travail de l'appelant */
    long *x, *y;                                         /* en unités ; les quatre derniers sont ceux des avances */
    long *vx, *vy;                                       /* le déplacement, en 65 536es d'unité */
    long *tx, *ty;                                       /* celui d'une variation */
    unsigned char *drapeau, *touche;
    unsigned short *fins, *numeros;
};

static unsigned u8(const struct Fichier *f, unsigned long o) { return o < f->n ? f->d[o] : 0; }
static unsigned u16(const struct Fichier *f, unsigned long o) { return u8(f, o) << 8 | u8(f, o + 1); }
static int s16(const struct Fichier *f, unsigned long o) { int v = (int)u16(f, o); return v >= 32768 ? v - 65536 : v; }
static unsigned long u32(const struct Fichier *f, unsigned long o) { return (unsigned long)u16(f, o) << 16 | u16(f, o + 2); }

static void e16(unsigned char *s, long v) { s[0] = (unsigned char)(v >> 8); s[1] = (unsigned char)v; }
static void e32(unsigned char *s, unsigned long v) { s[0] = (unsigned char)(v >> 24); s[1] = (unsigned char)(v >> 16); s[2] = (unsigned char)(v >> 8); s[3] = (unsigned char)v; }

static int nom_est(const unsigned char *d, const char *nom) { return d[0] == (unsigned char)nom[0] && d[1] == (unsigned char)nom[1] && d[2] == (unsigned char)nom[2] && d[3] == (unsigned char)nom[3]; }

static struct Place table(const struct Fichier *f, const char *nom)
{
    struct Place p = {0, 0};
    unsigned k, nb = u16(f, 4);
    for (k = 0; k < nb && 12 + 16UL * k + 16 <= f->n; k++) {
        unsigned long e = 12 + 16UL * k, o = u32(f, e + 8), l = u32(f, e + 12);
        if (!nom_est(f->d + e, nom) || o >= f->n) continue;
        p.o = o;
        p.n = l > f->n - o ? f->n - o : l;
        return p;
    }
    return p;
}

static long part(long a, long b, long c)                 /* a × b / c, arrondi ; c > 0 */
{
    long long p = (long long)a * b;
    return (long)((p + (p < 0 ? -(c / 2) : c / 2)) / c);
}

/* Les axes : tous à leur défaut, sauf la graisse, et la taille optique (« opsz ») si corps la dit. Rend 0 si rien ne change. */
static int regler(struct Var *v, int poids, int corps)
{
    struct Place p = table(&v->f, "fvar"), a = table(&v->f, "avar");
    unsigned long o;
    int k, pas, change = 0;
    if (p.n < 16) return 0;
    v->axes = (int)u16(&v->f, p.o + 8);
    pas = (int)u16(&v->f, p.o + 10);
    if (v->axes < 1 || v->axes > AXES || pas < 20) return 0;
    for (k = 0; k < v->axes; k++) {
        long mini, defaut, maxi, w;
        int optique;
        o = p.o + u16(&v->f, p.o + 4) + (unsigned long)pas * (unsigned)k;
        v->coord[k] = 0;
        if (o + 20 > v->f.n) continue;
        optique = corps > 0 && nom_est(v->f.d + o, "opsz");
        if (!optique && !nom_est(v->f.d + o, "wght")) continue;
        mini = (long)u16(&v->f, o + 4);
        defaut = (long)u16(&v->f, o + 8);
        maxi = (long)u16(&v->f, o + 12);
        w = optique ? corps : poids;
        if (mini > defaut || defaut > maxi) continue;    /* abîmée */
        w = w < mini ? mini : w > maxi ? maxi : w;
        if (w < defaut) v->coord[k] = -(((defaut - w) * 65536 + (defaut - mini) / 2) / (defaut - mini));
        else if (w > defaut) v->coord[k] = ((w - defaut) * 65536 + (maxi - defaut) / 2) / (maxi - defaut);
        change |= v->coord[k] != 0;
    }
    if (!change) return 0;
    if (a.n > 8 && (int)u16(&v->f, a.o + 6) == v->axes) {   /* avar : la courbe de chaque axe */
        o = a.o + 8;
        for (k = 0; k < v->axes; k++) {
            int nb = (int)u16(&v->f, o), i;
            o += 2;
            if (v->coord[k]) {
                long c = v->coord[k];
                for (i = 1; i < nb; i++) {
                    long x0 = 4L * s16(&v->f, o + 4UL * (unsigned)(i - 1)), y0 = 4L * s16(&v->f, o + 4UL * (unsigned)(i - 1) + 2), x1 = 4L * s16(&v->f, o + 4UL * (unsigned)i), y1 = 4L * s16(&v->f, o + 4UL * (unsigned)i + 2);
                    if (c < x0 || c > x1 || x1 <= x0) continue;
                    v->coord[k] = y0 + part(c - x0, y1 - y0, x1 - x0);
                    break;
                }
            }
            o += 4UL * (unsigned)nb;
        }
    }
    return 1;
}

static int lire(struct Var *v, const unsigned char *d, unsigned long n, int poids, int corps)
{
    v->f.d = d;
    v->f.n = n;
    if (n < 12 || (u32(&v->f, 0) != 0x00010000UL && !nom_est(d, "true"))) return 0;
    v->gvar = table(&v->f, "gvar");
    v->glyf = table(&v->f, "glyf");
    v->loca = table(&v->f, "loca");
    v->hmtx = table(&v->f, "hmtx");
    v->head = table(&v->f, "head");
    v->hhea = table(&v->f, "hhea");
    v->maxp = table(&v->f, "maxp");
    v->hvar = table(&v->f, "HVAR");
    if (v->gvar.n < 20 || !v->glyf.n || !v->loca.n || !v->hmtx.n || v->head.n < 54 || v->hhea.n < 36 || v->maxp.n < 32) return 0;
    v->nb = (int)u16(&v->f, v->maxp.o + 4);
    v->nb_hm = (int)u16(&v->f, v->hhea.o + 34);
    v->loca_long = s16(&v->f, v->head.o + 50) != 0;
    v->points = (int)u16(&v->f, v->maxp.o + 6);          /* points d'un glyphe simple */
    if ((int)u16(&v->f, v->maxp.o + 30) > v->points) v->points = (int)u16(&v->f, v->maxp.o + 30);   /* ou morceaux d'un composé */
    if ((int)u16(&v->f, v->maxp.o + 28) > v->points) v->points = (int)u16(&v->f, v->maxp.o + 28);
    v->points += 4;
    if (!v->nb || !v->nb_hm || v->nb_hm > v->nb || v->points > 4000 || (int)u16(&v->f, v->gvar.o + 12) != v->nb) return 0;
    return regler(v, poids, corps) && (int)u16(&v->f, v->gvar.o + 4) == v->axes;
}

static unsigned long glyphe(const struct Var *v, int g, unsigned long *fin)   /* ses octets ; 0 : vide */
{
    unsigned long a, b, o = v->loca.o + (v->loca_long ? 4UL : 2UL) * (unsigned)g;
    a = v->loca_long ? u32(&v->f, o) : 2UL * u16(&v->f, o);
    b = v->loca_long ? u32(&v->f, o + 4) : 2UL * u16(&v->f, o + 2);
    if (b <= a || b > v->glyf.n || b - a < 10) return 0;
    *fin = v->glyf.o + b;
    return v->glyf.o + a;
}

/* --- les variations d'un glyphe --- */

/* Des numéros de points, comprimés : leur nombre (0 : tous) ; *o avance. -1 : abîmé. */
static int numeros_lire(const struct Fichier *f, unsigned long *o, unsigned short *t, int max)
{
    int nb = (int)u8(f, (*o)++), k = 0;
    unsigned p = 0;
    if (nb & 128) nb = (nb & 127) << 8 | (int)u8(f, (*o)++);
    if (nb > max) return -1;
    while (k < nb) {
        int c = (int)u8(f, (*o)++), m = (c & 127) + 1;
        if (*o >= f->n) return -1;
        while (m-- && k < nb) {
            p += c & 128 ? u16(f, *o) : u8(f, *o);
            *o += c & 128 ? 2 : 1;
            t[k++] = (unsigned short)p;
        }
    }
    return nb;
}

/* n écarts comprimés, multipliés par poids (65 536es), dans v aux places t (NULL : dans l'ordre). */
static int ecarts_lire(const struct Fichier *f, unsigned long *o, int n, const unsigned short *t, int max, long poids, long *v)
{
    int k = 0;
    while (k < n) {
        int c = (int)u8(f, (*o)++), m = (c & 63) + 1;
        if (*o > f->n) return 0;
        for (; m && k < n; m--, k++) {
            long e = 0;
            int i = t ? t[k] : k;
            if (!(c & 128)) {
                if (c & 64) e = s16(f, *o), *o += 2;
                else e = (long)(signed char)u8(f, *o), *o += 1;
            }
            if (i < max) v[i] = e * poids;
        }
        if (m) return 0;
    }
    return 1;
}

/* Les points sans écart d'un contour suivent ceux qui en ont un (IUP), sur un axe. */
static void entre(const long *c, long *v, int p1, int p2, int de, int a)   /* de..a, entre les points p1 et p2 */
{
    long c1 = c[p1], c2 = c[p2], v1 = v[p1], v2 = v[p2];
    int k;
    if (c1 > c2) { long z = c1; c1 = c2; c2 = z; z = v1; v1 = v2; v2 = z; }
    for (k = de; k <= a; k++)
        if (c1 == c2) v[k] = v1 == v2 ? v1 : 0;
        else if (c[k] <= c1) v[k] = v1;
        else if (c[k] >= c2) v[k] = v2;
        else v[k] = v1 + (long)((long long)(v2 - v1) * (c[k] - c1) / (c2 - c1));
}

static void suivre(const long *c, long *v, const unsigned char *touche, int d, int f)
{
    int k, premier = -1, avant = -1;
    for (k = d; k <= f; k++) {
        if (!touche[k]) continue;
        if (premier < 0) premier = k;
        else entre(c, v, avant, k, avant + 1, k - 1);
        avant = k;
    }
    if (premier < 0) return;
    if (premier == avant) {
        for (k = d; k <= f; k++) v[k] = v[premier];
        return;
    }
    entre(c, v, avant, premier, avant + 1, f);
    entre(c, v, avant, premier, d, premier - 1);
}

/* L'écart numéro dedans du groupe dehors, dans ce magasin (ItemVariationStore), là où l'on fige ; 0 s'il n'y est pas. */
static int ecart_de(const struct Var *v, unsigned long magasin, unsigned long limite, unsigned dehors, unsigned dedans, long *r)
{
    const struct Fichier *f = &v->f;
    unsigned long regions, d, o;
    unsigned nb, mots, longs, k;
    long somme = 0;
    if (dehors >= u16(f, magasin + 6)) return 0;
    regions = magasin + u32(f, magasin + 2);
    d = magasin + u32(f, magasin + 8 + 4UL * dehors);
    nb = u16(f, d + 4);
    mots = u16(f, d + 2);
    longs = mots >> 15;
    mots &= 0x7FFF;
    if (dedans >= u16(f, d) || mots > nb || (int)u16(f, regions) != v->axes) return 0;
    o = d + 6 + 2UL * nb + (unsigned long)dedans * (nb + mots) * (longs ? 2 : 1);
    if (o >= limite) return 0;
    for (k = 0; k < nb; k++) {
        unsigned long z = regions + 4 + 6UL * (unsigned)v->axes * u16(f, d + 6 + 2UL * k);
        long e, p = 65536;
        int a;
        if (longs) e = k < mots ? (long)(int)u32(f, o) : (long)s16(f, o), o += k < mots ? 4 : 2;
        else e = k < mots ? (long)s16(f, o) : (long)(signed char)u8(f, o), o += k < mots ? 2 : 1;
        for (a = 0; a < v->axes && p; a++) {
            long de = 4L * s16(f, z + 6UL * (unsigned)a), pic = 4L * s16(f, z + 6UL * (unsigned)a + 2), fin = 4L * s16(f, z + 6UL * (unsigned)a + 4), c = v->coord[a];
            if (!pic || c == pic || de > pic || pic > fin || (de < 0 && fin > 0)) continue;
            if (c <= de || c >= fin) p = 0;
            else p = c < pic ? part(p, c - de, pic - de) : part(p, fin - c, fin - pic);
        }
        somme += e * p;
    }
    *r = (somme + 32768) >> 16;
    return 1;
}

/* L'écart d'avance du glyphe g selon HVAR, en unités, arrondi comme FreeType ; 0 dans *r sans cette table (ceux de gvar en diffèrent parfois d'une unité). */
static int avance_hvar(const struct Var *v, int g, long *r)
{
    const struct Fichier *f = &v->f;
    unsigned long h = v->hvar.o, m, magasin, o;
    unsigned dehors = 0, dedans = (unsigned)g, k;
    if (v->hvar.n < 20) return 0;
    magasin = h + u32(f, h + 4);
    if (u32(f, h + 8)) {                                 /* où sont les écarts de chaque glyphe */
        unsigned fmt, taille, bits;
        unsigned long c, e = 0;
        m = h + u32(f, h + 8);
        fmt = u8(f, m + 1);
        c = u8(f, m) ? u32(f, m + 2) : u16(f, m + 2);
        if (!c) return 0;
        o = m + (u8(f, m) ? 6 : 4);
        taille = (fmt >> 4 & 3) + 1;
        bits = (fmt & 15) + 1;
        if (dedans >= c) dedans = (unsigned)(c - 1);
        for (k = 0; k < taille; k++) e = e << 8 | u8(f, o + (unsigned long)dedans * taille + k);
        dehors = (unsigned)(e >> bits);
        dedans = (unsigned)(e & ((1UL << bits) - 1));
    }
    return ecart_de(v, magasin, h + v->hvar.n, dehors, dedans, r);
}

/* La part d'une variation ici, en 65 536es. */
static long part_de(const struct Var *v, unsigned long pic, unsigned long de, unsigned long a)
{
    long p = 65536;
    int k;
    for (k = 0; k < v->axes; k++) {
        long c = v->coord[k], m = 4L * s16(&v->f, pic + 2UL * (unsigned)k);
        if (!m || c == m) continue;
        if (!c) return 0;
        if (de) {
            long d = 4L * s16(&v->f, de + 2UL * (unsigned)k), f = 4L * s16(&v->f, a + 2UL * (unsigned)k);
            if (c < d || c > f) return 0;
            if (c < m) p = part(p, c - d, m - d);
            else p = part(p, f - c, f - m);
        } else {
            if ((c < 0) != (m < 0) || (m < 0 ? c < m : c > m)) return 0;
            p = part(p, c < 0 ? -c : c, m < 0 ? -m : m);
        }
    }
    return p;
}

/* Le déplacement des nb points du glyphe g (les quatre avances comprises) dans vx, vy ; nc contours : 0 pour un composé. */
static int varier(const struct Var *v, int g, int nb, int nc, const struct Points *z)
{
    const struct Fichier *f = &v->f;
    unsigned long gv = v->gvar.o, base = gv + u32(f, gv + 16), o, fin, tete, donnees, partages;
    int k, i, nt, longs = (int)u16(f, gv + 14) & 1, communs = -2, combien;
    unsigned long communs_o = 0;
    for (k = 0; k < nb; k++) z->vx[k] = z->vy[k] = 0;
    o = gv + 20 + (longs ? 4UL : 2UL) * (unsigned)g;
    fin = base + (longs ? u32(f, o + 4) : 2UL * u16(f, o + 2));
    o = base + (longs ? u32(f, o) : 2UL * u16(f, o));
    if (fin <= o) return 1;
    if (fin > gv + v->gvar.n) return 0;
    nt = (int)u16(f, o);
    donnees = o + u16(f, o + 2);
    tete = o + 4;
    partages = gv + u32(f, gv + 8);
    if (nt & 0x8000) communs = -1;                       /* des numéros communs, avant les écarts */
    nt &= 0xFFF;
    if (communs == -1) {
        communs_o = donnees;
        if (numeros_lire(f, &donnees, z->numeros, v->points) < 0) return 0;
    }
    for (i = 0; i < nt; i++) {
        unsigned long taille = u16(f, tete), suite = donnees + taille, pic, de = 0, a = 0, ici = donnees;
        unsigned index = u16(f, tete + 2);
        long poids;
        tete += 4;
        if (index & 0x8000) pic = tete, tete += 2UL * (unsigned)v->axes;
        else pic = partages + 2UL * (unsigned)v->axes * (index & 0xFFF);
        if (index & 0x4000) de = tete, a = tete + 2UL * (unsigned)v->axes, tete = a + 2UL * (unsigned)v->axes;
        donnees = suite;
        if (!(poids = part_de(v, pic, de, a))) continue;
        if (index & 0x2000) combien = numeros_lire(f, &ici, z->numeros, v->points);
        else if (communs == -1) {
            unsigned long q = communs_o;
            combien = numeros_lire(f, &q, z->numeros, v->points);
        } else combien = 0;
        if (combien < 0) return 0;
        for (k = 0; k < nb; k++) z->tx[k] = z->ty[k] = 0, z->touche[k] = (unsigned char)!combien;
        for (k = 0; k < combien; k++) if (z->numeros[k] < nb) z->touche[z->numeros[k]] = 1;
        k = combien ? combien : nb;
        if (!ecarts_lire(f, &ici, k, combien ? z->numeros : 0, nb, poids, z->tx) || !ecarts_lire(f, &ici, k, combien ? z->numeros : 0, nb, poids, z->ty)) return 0;
        if (combien) {
            int d = 0;
            for (k = 0; k < nc; k++) {
                suivre(z->x, z->tx, z->touche, d, z->fins[k]);
                suivre(z->y, z->ty, z->touche, d, z->fins[k]);
                d = z->fins[k] + 1;
            }
        }
        for (k = 0; k < nb; k++) z->vx[k] += z->tx[k], z->vy[k] += z->ty[k];
    }
    return 1;
}

static long arrondi(long v) { return (v + 32768) >> 16; }

/* --- la police figée --- */

static const char *const reprises[] = {"GPOS", "OS/2", "cmap", "glyf", "head", "hhea", "hmtx", "kern", "loca", "maxp", 0};

unsigned long variable_travail(const unsigned char *d, unsigned long n)
{
    struct Var v;
    if (!lire(&v, d, n, 1000, 1000) && !lire(&v, d, n, 1, 1)) return 0;
    return (unsigned long)v.points * (6 * sizeof(long) + 2 + 2 * sizeof(short)) + 64;
}

int variable_optique(const unsigned char *d, unsigned long n)
{
    struct Fichier f;
    struct Place p;
    int k;
    f.d = d, f.n = n;
    if (n < 12) return 0;
    p = table(&f, "fvar");
    for (k = 0; p.n >= 16 && k < (int)u16(&f, p.o + 8); k++) {
        unsigned long o = p.o + u16(&f, p.o + 4) + (unsigned long)u16(&f, p.o + 10) * (unsigned)k;
        if (o + 20 <= n && nom_est(d + o, "opsz")) return 1;
    }
    return 0;
}

unsigned long variable_taille(const unsigned char *d, unsigned long n, int poids, int corps)
{
    struct Var v;
    unsigned long t = 12 + 16 * 10;
    int k, g;
    if (!lire(&v, d, n, poids, corps)) return 0;
    for (k = 0; reprises[k]; k++) t += table(&v.f, reprises[k]).n + 4;
    t += 4UL * (unsigned)v.nb + 4 + 4UL * (unsigned)v.nb;   /* loca et hmtx, longues */
    for (g = 0; g < v.nb; g++) {
        unsigned long fin, o = glyphe(&v, g, &fin);
        int nc;
        if (!o) continue;
        nc = s16(&v.f, o);
        if (nc > 0) t += 20 + 2UL * (unsigned)nc + 5UL * (u16(&v.f, o + 10 + 2UL * (unsigned)(nc - 1)) + 1);
        else t += 2 * (fin - o) + 16;
    }
    return t;
}

/* Le glyphe simple en o : ses points dans z ; leur nombre, -1 s'il est abîmé. */
static int simple_lire(const struct Var *v, unsigned long o, int nc, const struct Points *z)
{
    const struct Fichier *f = &v->f;
    int k, nb;
    long x = 0;
    for (k = 0; k < nc; k++) {
        z->fins[k] = (unsigned short)u16(f, o + 10 + 2UL * (unsigned)k);
        if (k && z->fins[k] < z->fins[k - 1]) return -1;
    }
    nb = z->fins[nc - 1] + 1;
    if (nb + 4 > v->points) return -1;
    o += 10 + 2UL * (unsigned)nc;
    o += 2 + u16(f, o);
    for (k = 0; k < nb;) {
        unsigned c = u8(f, o++), m = c & 8 ? u8(f, o++) + 1 : 1;
        while (m-- && k < nb) z->drapeau[k++] = (unsigned char)c;
    }
    for (k = 0; k < nb; k++) {
        int c = z->drapeau[k];
        if (c & 2) x += c & 16 ? (long)u8(f, o) : -(long)u8(f, o), o++;
        else if (!(c & 16)) x += s16(f, o), o += 2;
        z->x[k] = x;
    }
    for (x = 0, k = 0; k < nb; k++) {
        int c = z->drapeau[k];
        if (c & 4) x += c & 32 ? (long)u8(f, o) : -(long)u8(f, o), o++;
        else if (!(c & 32)) x += s16(f, o), o += 2;
        z->y[k] = x;
    }
    return o <= f->n ? nb : -1;
}

/* La boîte d'un composé : celles de ses morceaux, déjà écrits. */
static void boite(unsigned char *glyf, const unsigned char *loca, int nb, int g, int prof, long *b)
{
    const unsigned char *a = loca + 4UL * (unsigned)g;
    unsigned long o = (unsigned long)a[0] << 24 | (unsigned long)a[1] << 16 | (unsigned long)a[2] << 8 | a[3], fin = (unsigned long)a[4] << 24 | (unsigned long)a[5] << 16 | (unsigned long)a[6] << 8 | a[7];
    struct Fichier f;
    int k, encore = 1, vu = 0;
    f.d = glyf;
    f.n = fin;
    if (fin < o + 10) { b[0] = b[1] = b[2] = b[3] = 0; return; }
    for (k = 0; k < 4; k++) b[k] = s16(&f, o + 2 + 2UL * (unsigned)k);
    if (s16(&f, o) >= 0 || prof > 6) return;
    for (o += 10; encore && o + 8 <= fin; ) {
        unsigned c = u16(&f, o);
        int m = (int)u16(&f, o + 2);
        long dx = s16(&f, o + 4), dy = s16(&f, o + 6), w[4];
        o += 8;                                          /* des décalages en mots : variable_figer les a mis ainsi */
        if (c & (8 | 64 | 128) || !(c & 2) || m >= nb) return;   /* une échelle : la boîte d'origine */
        boite(glyf, loca, nb, m, prof + 1, w);
        if (w[0] != w[2] || w[1] != w[3]) {
            w[0] += dx, w[2] += dx, w[1] += dy, w[3] += dy;
            for (k = 0; k < 4; k++) if (!vu || (k < 2 ? w[k] < b[k] : w[k] > b[k])) b[k] = w[k];
            vu = 1;
        }
        encore = (c & 32) != 0;
    }
}

/* Les avances des paires de GPOS (crénage), à la place où l'on fige : dans s, sa copie. Une valeur que deux listes partagent n'est reprise qu'une fois : son
   renvoi vers ses écarts, effacé dans la copie, le dit. */
static unsigned mots_de(unsigned format) { unsigned n = 0; for (format &= 255; format; format >>= 1) n += format & 1; return n; }
static void varier_valeur(const struct Var *v, unsigned char *s, unsigned long gpos, unsigned long magasin, unsigned long limite, unsigned long parent, unsigned long valeur, unsigned format)
{
    const unsigned long avance = valeur + 2UL * mots_de(format & 3), renvoi = valeur + 2UL * mots_de(format & 0x3F);
    const unsigned d = u16(&v->f, renvoi);
    long e;
    if ((format & 0x44) != 0x44 || !d || renvoi + 2 > v->f.n || !(s[renvoi - gpos] | s[renvoi - gpos + 1]) || u16(&v->f, parent + d + 4) != 0x8000) return;
    s[renvoi - gpos] = s[renvoi - gpos + 1] = 0;
    if (ecart_de(v, magasin, limite, u16(&v->f, parent + d), u16(&v->f, parent + d + 2), &e)) e16(s + (avance - gpos), s16(&v->f, avance) + e);
}
static void varier_paires(const struct Var *v, unsigned char *s, struct Place g)
{
    const struct Fichier *f = &v->f;
    const struct Place gdef = table(f, "GDEF");
    unsigned long listes = g.o + u16(f, g.o + 8), magasin, fin = g.o + g.n;
    unsigned i, k, a, b;
    unsigned long pas_faits = 0;                         /* pas plus que n'en demande la table : une police abîmée en annonce bien plus */
    if (g.n < 10 || gdef.n < 18 || u16(f, gdef.o + 2) < 3 || !(magasin = u32(f, gdef.o + 14)) || magasin >= gdef.n) return;
    magasin += gdef.o;
    for (i = 0; i < u16(f, listes) && pas_faits < g.n; i++) {
        const unsigned long l = listes + u16(f, listes + 2 + 2UL * i);
        const unsigned genre = u16(f, l);
        for (k = 0; k < u16(f, l + 4) && l < fin && ++pas_faits < g.n; k++) {
            unsigned long o = l + u16(f, l + 6 + 2UL * k), q;
            unsigned f1, f2, pas;
            if (genre > 2 && !(genre == 9 && u16(f, o + 2) <= 2)) break;
            if (genre == 1 || (genre == 9 && u16(f, o + 2) == 1)) {   /* des glyphes seuls */
                if (genre == 9) o += u32(f, o + 4);
                f1 = u16(f, o + 4), pas = 2 * mots_de(f1);
                if (u16(f, o) == 1) varier_valeur(v, s, g.o, magasin, gdef.o + gdef.n, o, o + 6, f1);
                else for (a = 0; a < u16(f, o + 6) && o + 8 + (unsigned long)pas * (a + 1) <= fin && ++pas_faits < g.n; a++) varier_valeur(v, s, g.o, magasin, gdef.o + gdef.n, o, o + 8 + (unsigned long)pas * a, f1);
                continue;
            }
            if (genre == 9) o += u32(f, o + 4);
            f1 = u16(f, o + 4), f2 = u16(f, o + 6), pas = 2 * (mots_de(f1) + mots_de(f2));
            if (u16(f, o) == 1) {
                for (a = 0; a < u16(f, o + 8) && ++pas_faits < g.n; a++)
                    for (q = o + u16(f, o + 10 + 2UL * a), b = 0; b < u16(f, q) && ++pas_faits < g.n; b++) {
                        const unsigned long z = q + 4 + (unsigned long)(pas + 2) * b;
                        if (z + pas > fin) break;
                        varier_valeur(v, s, g.o, magasin, gdef.o + gdef.n, q, z, f1);
                    }
            } else if (u16(f, o) == 2) {
                const unsigned long nb = (unsigned long)u16(f, o + 12) * u16(f, o + 14);
                unsigned long n;
                for (n = 0; n < nb && o + 16 + (n + 1) * pas <= fin && ++pas_faits < g.n; n++) varier_valeur(v, s, g.o, magasin, gdef.o + gdef.n, o, o + 16 + n * pas, f1);
            }
        }
    }
}

unsigned long variable_figer(const unsigned char *d, unsigned long n, int poids, int corps, unsigned char *s, unsigned long taille, void *travail)
{
    struct Var v;
    struct Points z;
    unsigned char *q = (unsigned char *)travail, *loca, *hmtx, *glyf;
    unsigned long place = 0, w;
    int k, g, nt = 0, passe;
    struct Place t[10];
    unsigned long ou[10];
    if (!lire(&v, d, n, poids, corps) || taille < variable_taille(d, n, poids, corps)) return 0;
    w = (unsigned long)v.points;
    z.x = (long *)q; z.y = z.x + w; z.vx = z.y + w; z.vy = z.vx + w; z.tx = z.vy + w; z.ty = z.tx + w;
    z.fins = (unsigned short *)(z.ty + w); z.numeros = z.fins + w;
    z.drapeau = (unsigned char *)(z.numeros + w); z.touche = z.drapeau + w;
    for (k = 0; reprises[k]; k++) {
        t[k] = table(&v.f, reprises[k]);
        if (k == 6) t[k].n = 4UL * (unsigned)v.nb;
        if (k == 8) t[k].n = 4UL * (unsigned)v.nb + 4;
        nt += t[k].n != 0;
    }
    e32(s, 0x00010000UL);
    e16(s + 4, nt);
    e16(s + 6, 0), e16(s + 8, 0), e16(s + 10, 0);
    place = 12 + 16UL * (unsigned)nt;
    for (k = 0; reprises[k]; k++) {                      /* glyf, dont la longueur n'est pas connue, en dernier */
        unsigned long i;
        if (!t[k].n || k == 3) continue;
        ou[k] = place;
        if (k != 6 && k != 8) for (i = 0; i < t[k].n; i++) s[place + i] = v.f.d[t[k].o + i];
        if (k == 0) varier_paires(&v, s + place, t[k]);
        place += (t[k].n + 3) & ~3UL;
    }
    ou[3] = place;
    glyf = s + place;
    loca = s + ou[8];
    hmtx = s + ou[6];
    e16(s + ou[4] + 50, 1);
    e16(s + ou[5] + 34, v.nb);
    place = 0;
    for (g = 0; g < v.nb; g++) {
        unsigned long fin, o = glyphe(&v, g, &fin), m = v.hmtx.o + 4UL * (unsigned)(g < v.nb_hm ? g : v.nb_hm - 1);
        int nc = o ? s16(&v.f, o) : 0, nb = 0;
        long avance = (long)u16(&v.f, m), gauche = 0, ecart;
        unsigned char *e = glyf + place;
        e32(loca + 4UL * (unsigned)g, place);
        if (nc > 0) {
            if ((unsigned)nc > w || (nb = simple_lire(&v, o, nc, &z)) < 0) return 0;
        } else if (o) {
            unsigned long i = o + 10;
            unsigned c;
            do {
                c = u16(&v.f, i);
                if (nb + 4 >= v.points || i >= fin) return 0;
                z.x[nb] = c & 1 ? s16(&v.f, i + 4) : (long)(signed char)u8(&v.f, i + 4);
                z.y[nb] = c & 1 ? s16(&v.f, i + 6) : (long)(signed char)u8(&v.f, i + 5);
                nb++;
                i += (c & 1 ? 8 : 6) + (c & 8 ? 2 : c & 64 ? 4 : c & 128 ? 8 : 0);
            } while (c & 32);
        }
        for (k = 0; k < 4; k++) z.x[nb + k] = z.y[nb + k] = 0;
        z.x[nb + 1] = avance;
        if (!varier(&v, g, nb + 4, nc > 0 ? nc : 0, &z)) return 0;
        if (avance_hvar(&v, g, &ecart)) avance += ecart;
        else avance += arrondi(z.vx[nb + 1] - z.vx[nb]), gauche = arrondi(z.vx[nb]);   /* l'origine du glyphe a bougé : il la suit ; un composé, une fois ses morceaux écrits. Avec HVAR, FreeType la laisse */
        for (k = 0; k < nb; k++) z.x[k] += arrondi(z.vx[k]) - (nc > 0 ? gauche : 0), z.y[k] += arrondi(z.vy[k]);
        if (nc > 0) {
            long b[4], ax = 0, ay = 0;
            unsigned char *px;
            b[0] = b[2] = z.x[0], b[1] = b[3] = z.y[0];
            for (k = 1; k < nb; k++) {
                if (z.x[k] < b[0]) b[0] = z.x[k];
                if (z.x[k] > b[2]) b[2] = z.x[k];
                if (z.y[k] < b[1]) b[1] = z.y[k];
                if (z.y[k] > b[3]) b[3] = z.y[k];
            }
            e16(e, nc);
            for (k = 0; k < 4; k++) e16(e + 2 + 2 * k, b[k]);
            for (e += 10, k = 0; k < nc; k++, e += 2) e16(e, z.fins[k]);
            e16(e, 0);
            e += 2;
            for (k = 0; k < nb; k++) *e++ = z.drapeau[k] & 1;   /* des écarts en mots, sans répétition */
            for (px = e, e += 2 * nb, k = 0; k < nb; k++) {
                e16(px + 2 * k, z.x[k] - ax);
                e16(e + 2 * k, z.y[k] - ay);
                ax = z.x[k], ay = z.y[k];
            }
            place = (unsigned long)(e + 2 * nb - glyf);
        } else if (o) {
            unsigned long i = o + 10;
            unsigned c;
            for (k = 0; k < 10; k++) *e++ = v.f.d[o + (unsigned)k];
            k = 0;
            do {
                int r;
                c = u16(&v.f, i);
                e16(e, (long)((c | 1) & ~256UL));        /* des mots ; plus d'instructions */
                e16(e + 2, (long)u16(&v.f, i + 2));
                e16(e + 4, z.x[k]);
                e16(e + 6, z.y[k]);
                e += 8;
                i += c & 1 ? 8 : 6;
                for (r = c & 8 ? 2 : c & 64 ? 4 : c & 128 ? 8 : 0; r; r--) *e++ = (unsigned char)u8(&v.f, i++);
                k++;
            } while (c & 32);
            place = (unsigned long)(e - glyf);
        }
        while (place & 3) glyf[place++] = 0;
        e16(hmtx + 4UL * (unsigned)g, avance < 0 ? 0 : avance);
        e16(hmtx + 4UL * (unsigned)g + 2, gauche);
    }
    e32(loca + 4UL * (unsigned)v.nb, place);
    for (passe = 0; passe < 2; passe++)                  /* les composés, quand tout est écrit : leurs décalages, puis leurs boîtes */
        for (g = 0; g < v.nb; g++) {
            const unsigned char *l = loca + 4UL * (unsigned)g;
            unsigned char *e = glyf + ((unsigned long)l[0] << 24 | (unsigned long)l[1] << 16 | (unsigned long)l[2] << 8 | l[3]);
            long b[4];
            if (l[3] == l[7] && l[2] == l[6] && l[1] == l[5]) continue;
            if (!(e[0] & 128)) continue;
            if (passe) {
                boite(glyf, loca, v.nb, g, 0, b);
                for (k = 0; k < 4; k++) e16(e + 2 + 2 * k, b[k]);
            } else {
                unsigned c;
                e += 10;
                do {
                    unsigned m;
                    c = (unsigned)e[0] << 8 | e[1];
                    m = (unsigned)e[2] << 8 | e[3];
                    if ((c & 2) && m < (unsigned)v.nb) e16(e + 4, (short)(e[4] << 8 | e[5]) + (short)(hmtx[4 * m + 2] << 8 | hmtx[4 * m + 3]) - (short)(hmtx[4UL * (unsigned)g + 2] << 8 | hmtx[4UL * (unsigned)g + 3]));
                    e += 8 + (c & 8 ? 2 : c & 64 ? 4 : c & 128 ? 8 : 0);
                } while (c & 32);
            }
        }
    for (g = 0; g < v.nb; g++) {                         /* la marge gauche : celle du contour */
        const unsigned char *l = loca + 4UL * (unsigned)g, *e = glyf + ((unsigned long)l[0] << 24 | (unsigned long)l[1] << 16 | (unsigned long)l[2] << 8 | l[3]);
        int vide = l[3] == l[7] && l[2] == l[6] && l[1] == l[5];
        hmtx[4UL * (unsigned)g + 2] = vide ? 0 : e[2];
        hmtx[4UL * (unsigned)g + 3] = vide ? 0 : e[3];
    }
    t[3].n = place;
    for (passe = 0, k = 0; reprises[k]; k++) {           /* le répertoire */
        unsigned char *e = s + 12 + 16UL * (unsigned)passe;
        int i;
        if (!t[k].n) continue;
        for (i = 0; i < 4; i++) e[i] = (unsigned char)reprises[k][i];
        e32(e + 4, 0);
        e32(e + 8, ou[k]);
        e32(e + 12, t[k].n);
        passe++;
    }
    return ou[3] + place;
}
