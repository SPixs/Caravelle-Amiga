/* peintre.c : la liste d'affichage (affiche.h) peinte dans une surface RVB24 (peinture.h), rangée par rangée (sonde S160). */
#include "peintre.h"
#include "image.h"
#include <string.h>

static int max2(int a, int b) { return a > b ? a : b; }
static int min2(int a, int b) { return a < b ? a : b; }

/* La fenêtre de peinture, en pixels de la surface, et le décalage de la page. */
struct Cadre { const struct Peintre *pt; int x0, y0, x1, y1, ox, oy; };

#define LARGE 8192
static unsigned char masque[LARGE];                      /* la part de chaque pixel d'une rangée, aux coins arrondis */

static unsigned long racine(unsigned long v)
{
    unsigned long r = 0, b = 1UL << 30;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) v -= r + b, r = (r >> 1) + b;
        else r >>= 1;
        b >>= 2;
    }
    return r;
}

/* Les coins d'un rectangle (x0, y0, x1, y1), sur la rangée y : réduit masque[a - x0c, b - x0c) ; x0c : son premier pixel. */
static void coin(int cote, int x0, int x1, int r, int j, int a, int b, int x0c)   /* j : la rangée, depuis le bord du coin */
{
    int k, i, bords[4];
    if (r <= 0 || j >= r) return;
    if (r > 180) r = 180;
    for (k = 0; k < 4; k++) {                            /* quatre quarts de rangée */
        long dy = (long)r * 256 - j * 256 - (64 * k + 32);
        bords[k] = (int)(r * 256 - (long)racine((unsigned long)((long)r * 256 * r * 256 - dy * dy)));
    }
    for (i = 0; i < r; i++) {
        int x = cote ? x1 - 1 - i : x0 + i, s = 0;
        if (x < a || x >= b) continue;
        for (k = 0; k < 4; k++) {
            int c = i * 256 + 256 - bords[k];
            s += c < 0 ? 0 : c > 256 ? 256 : c;
        }
        if (s < 1024) masque[x - x0c] = (unsigned char)(masque[x - x0c] * (s >> 2) >> 8);
    }
}

static int ronde(const short *r) { return r[0] || r[1] || r[2] || r[3]; }

static int coins_rangee(const short *r, int x0, int y0, int x1, int y1, int y, int a, int b, int x0c)   /* 1 : la rangée y passe dans un coin */
{
    int h = y - y0, bas = y1 - 1 - y, vu = 0;
    if (h < r[0]) coin(0, x0, x1, r[0], h, a, b, x0c), vu = 1;
    if (h < r[1]) coin(1, x0, x1, r[1], h, a, b, x0c), vu = 1;
    if (bas < r[2]) coin(1, x0, x1, r[2], bas, a, b, x0c), vu = 1;
    if (bas < r[3]) coin(0, x0, x1, r[3], bas, a, b, x0c), vu = 1;
    return vu;
}

static int dans_coin(const short *r, int y0, int y1, int y)
{
    int h = y - y0, bas = y1 - 1 - y;
    return h < r[0] || h < r[1] || bas < r[2] || bas < r[3];
}

static void remplir(unsigned char *d, int n, unsigned c)  /* n pixels de la couleur c */
{
    unsigned char r = (unsigned char)(c >> 16), v = (unsigned char)(c >> 8), b = (unsigned char)c;
    if (n >= 24) {                                       /* par douze octets */
        unsigned int m[3];
        unsigned char *q = (unsigned char *)m;
        int k;
        while ((unsigned long)d & 3) {
            d[0] = r;
            d[1] = v;
            d[2] = b;
            d += 3;
            n--;
        }
        for (k = 0; k < 4; k++) q[3 * k] = r, q[3 * k + 1] = v, q[3 * k + 2] = b;
        {
            unsigned int *w = (unsigned int *)d, a0 = m[0], a1 = m[1], a2 = m[2];
            for (; n >= 32; n -= 32) {                   /* déroulé : sur un 68020, le tour de boucle coûte autant que deux écritures */
                w[0] = a0, w[1] = a1, w[2] = a2, w[3] = a0, w[4] = a1, w[5] = a2, w[6] = a0, w[7] = a1, w[8] = a2, w[9] = a0, w[10] = a1, w[11] = a2;
                w[12] = a0, w[13] = a1, w[14] = a2, w[15] = a0, w[16] = a1, w[17] = a2, w[18] = a0, w[19] = a1, w[20] = a2, w[21] = a0, w[22] = a1, w[23] = a2;
                w += 24;
            }
            for (; n >= 4; n -= 4) {
                w[0] = a0;
                w[1] = a1;
                w[2] = a2;
                w += 3;
            }
            d = (unsigned char *)w;
        }
    }
    for (; n > 0; n--) {
        d[0] = r;
        d[1] = v;
        d[2] = b;
        d += 3;
    }
}

static void fondre(unsigned char *d, unsigned c, int a)   /* a : 0 à 255 */
{
    int r = (int)(c >> 16 & 255), v = (int)(c >> 8 & 255), b = (int)(c & 255);
    a += a >> 7;                                         /* 0 à 256 */
    d[0] = (unsigned char)(d[0] + ((r - d[0]) * a >> 8));
    d[1] = (unsigned char)(d[1] + ((v - d[1]) * a >> 8));
    d[2] = (unsigned char)(d[2] + ((b - d[2]) * a >> 8));
}

/* Une couleur sur un fond uni, le cas d'un texte : chaque mélange n'est calculé qu'une fois, puis relu ; trois multiplications de moins par pixel, soit cent
   cycles d'un 68020. Les mêmes valeurs que fondre. */
#ifdef __mc68020__                                       /* il lit et écrit deux octets à n'importe quelle adresse */
typedef unsigned short __attribute__((may_alias)) DeuxOctets;
#define LIRE3(d) ((unsigned)*(const DeuxOctets *)(d) << 8 | (d)[2])
#define ECRIRE3(d, v) (*(DeuxOctets *)(d) = (unsigned short)((v) >> 8), (d)[2] = (unsigned char)(v))
#else
#define LIRE3(d) ((unsigned)(d)[0] << 16 | (unsigned)(d)[1] << 8 | (d)[2])
#define ECRIRE3(d, v) ((d)[0] = (unsigned char)((v) >> 16), (d)[1] = (unsigned char)((v) >> 8), (d)[2] = (unsigned char)(v))
#endif
/* La même transparence sur n pixels : là où le fond est uni, il n'est mêlé qu'une fois. */
static void voiler(unsigned char *d, int n, unsigned c, int a)
{
    unsigned vu = ~0U, m = 0;
    for (; n > 0; n--, d += 3) {
        const unsigned f = LIRE3(d);
        if (f == vu) {
            ECRIRE3(d, m);
        } else {
            fondre(d, c, a);
            vu = f;
            m = LIRE3(d);
        }
    }
}
static struct { unsigned tour, c; } melanges[256];       /* bons pour ce tour seulement : en changer les oublie tous */
static unsigned melange_tour, melange_fond, melange_encre;
static void melanger(unsigned char *d, const unsigned char *p, int n, unsigned c)   /* n pixels, p : leur part de la couleur c */
{
    const unsigned char *fin = p + n;
    unsigned tour = c == melange_encre ? melange_tour : 0, fond = melange_fond;   /* 0 : à commencer. En registres : une écriture dans d ferait relire les variables */
    for (; p < fin; d += 3) {
        unsigned q = *p++, f;
        if (!q) continue;
        if (q == 255) {
            ECRIRE3(d, c);
            continue;
        }
        f = LIRE3(d);
        if (f != fond || !tour) {
            if (!(tour = ++melange_tour)) {
                memset(melanges, 0, sizeof(melanges));
                tour = melange_tour = 1;
            }
            fond = melange_fond = f;
            melange_encre = c;
        }
        if (melanges[q].tour == tour) {
            f = melanges[q].c;
            ECRIRE3(d, f);
        } else {
            fondre(d, c, (int)q);
            melanges[q].tour = tour;
            melanges[q].c = LIRE3(d);
        }
    }
}

/* Ce qu'une opération peut couvrir : son rectangle, sa découpe et la fenêtre ; rend 0 si rien. */
struct Fenetre { int x0, y0, x1, y1; const struct Coupe *c; int cx0, cy0, cx1, cy1; };
static int fenetre(const struct Cadre *k, const struct Affiche *a, const struct Op *o, int x, int y, int l, int h, struct Fenetre *z)
{
    z->x0 = max2(x + k->ox, k->x0);
    z->y0 = max2(y + k->oy, k->y0);
    z->x1 = min2(x + l + k->ox, k->x1);
    z->y1 = min2(y + h + k->oy, k->y1);
    z->c = 0;
    if (o->coupe) {
        const struct Coupe *c = &a->coupes[o->coupe];
        int cx0 = max2(c->x0, -0x1FFFFFFF) + k->ox, cy0 = max2(c->y0, -0x1FFFFFFF) + k->oy, cx1 = min2(c->x1, 0x1FFFFFFF) + k->ox, cy1 = min2(c->y1, 0x1FFFFFFF) + k->oy;
        z->x0 = max2(z->x0, cx0);
        z->y0 = max2(z->y0, cy0);
        z->x1 = min2(z->x1, cx1);
        z->y1 = min2(z->y1, cy1);
        if (ronde(c->r)) z->c = c, z->cx0 = cx0, z->cy0 = cy0, z->cx1 = cx1, z->cy1 = cy1;
    }
    return z->x0 < z->x1 && z->y0 < z->y1 && z->x1 - z->x0 <= LARGE;
}

/* Le masque de la rangée y : les coins de l'opération (r, dans son rectangle) et ceux de sa découpe ; rend 0 s'il est plein. */
static int masquer(const struct Fenetre *z, const short *r, int x, int y0, int l, int h, int y)
{
    int i, n = z->x1 - z->x0, a = r && dans_coin(r, y0, y0 + h, y), b = z->c && dans_coin(z->c->r, z->cy0, z->cy1, y);
    if (!a && !b) return 0;
    for (i = 0; i < n; i++) masque[i] = 255;
    if (a) coins_rangee(r, x, y0, x + l, y0 + h, y, z->x0, z->x1, z->x0);
    if (b) coins_rangee(z->c->r, z->cx0, z->cy0, z->cx1, z->cy1, y, z->x0, z->x1, z->x0);
    return 1;
}

#define RANGEE(k, x, y) ((k)->pt->s.pixels + (long)(y) * (k)->pt->s.pas + (long)(x) * 3)

static void rectangle(const struct Cadre *k, const struct Affiche *a, const struct Op *o, int x, int y, int l, int h, unsigned c, int alpha, const short *r)
{
    struct Fenetre z;
    int j, i, n;
    if (!alpha || !fenetre(k, a, o, x, y, l, h, &z)) return;
    n = z.x1 - z.x0;
    for (j = z.y0; j < z.y1; j++) {
        unsigned char *d = RANGEE(k, z.x0, j);
        if (masquer(&z, r, x + k->ox, y + k->oy, l, h, j)) {
            for (i = 0; i < n; i++, d += 3) if (masque[i]) fondre(d, c, masque[i] == 255 ? alpha : masque[i] * alpha / 255);
        } else if (alpha == 255) {
            remplir(d, n, c);
        } else {
            voiler(d, n, c, alpha);
        }
    }
}

/* La part couverte à la distance d (64es de pixel) à l'intérieur d'un bord flouté d'un écart type e : 0 à 256. */
static int cumul(int d, int e)
{
    static const short t[50] = {128, 134, 141, 147, 153, 159, 165, 171, 177, 183, 188, 193, 198, 203, 207, 211, 215, 219, 223, 226, 229, 232, 234, 237, 239, 241, 243, 244, 246, 247, 248, 249, 250, 251, 252, 252, 253, 253, 254, 254, 254, 255, 255, 255, 255, 255, 255, 256, 256, 256};                  /* la loi normale, par seizièmes */
    int v = d < 0 ? -d : d, k, r;
    if (e < 8) return d <= -32 ? 0 : d >= 32 ? 256 : 128 + d * 4;   /* net : la part du pixel */
    if (v >= 3 * e) return d < 0 ? 0 : 256;
    v = v * 256 / e;                                     /* 256es d'écart type */
    k = v >> 4;
    r = t[k] + ((t[k + 1] - t[k]) * (v & 15) >> 4);
    return d < 0 ? 256 - r : r;
}

/* L'ombre d'une boîte ne se voit qu'autour d'elle (dans elle, pour une ombre intérieure) : le reste d'une rangée, sa plus grande part, est sauté. */
static void ombre(const struct Cadre *k, const struct Affiche *a, const struct Op *o)
{
    static short colonnes[LARGE];
    static unsigned char hors[LARGE];                    /* la part de la boîte, sur cette rangée */
    const struct OmbreOp *m = (const struct OmbreOp *)o->p;
    struct Fenetre z;
    int i, j, n, e = m->flou / 2, gauche, droite, b0, b1, v0, v1, p0, p1;
    if (!o->alpha || !fenetre(k, a, o, o->x, o->y, o->l, o->h, &z)) return;
    n = z.x1 - z.x0;
    for (i = 0; i < n; i++) {
        int x = (z.x0 + i - k->ox) * 64 + 32, v = cumul(x - m->x0, e) + cumul(m->x1 - x, e) - 256;
        colonnes[i] = (short)max2(0, v);
    }
    gauche = m->bx + k->ox - z.x0, droite = gauche + m->bl;   /* la boîte ; b0, b1 : ce qui s'en voit */
    b0 = max2(gauche, 0), b1 = min2(droite, n);
    for (v0 = 0; v0 < n && !colonnes[v0]; v0++) {}       /* de v0 à v1 : une ombre ; de p0 à p1 : elle est pleine */
    for (v1 = n; v1 > v0 && !colonnes[v1 - 1]; v1--) {}
    for (p0 = v0; p0 < v1 && colonnes[p0] != 256; p0++) {}
    for (p1 = p0; p1 < v1 && colonnes[p1] == 256; p1++) {}
    for (j = z.y0; j < z.y1; j++) {
        int y = (j - k->oy) * 64 + 32, ly = cumul(y - m->y0, e) + cumul(m->y1 - y, e) - 256, dans = j - k->oy >= m->by && j - k->oy < m->by + m->bh, coupe, bas = 0;
        int rg = 0, rd = 0, dy = 0, tourne, de = m->dedans ? b0 : v0, a_ = m->dedans ? b1 : v1, s0 = 0, s1 = 0, vu_p = 0;
        unsigned vu = 0, mele = 0;
        unsigned char *d;
        if (ly < 0) ly = 0;
        if (m->dedans ? !dans : !ly) continue;
        if (dans && dans_coin(m->r, m->by, m->by + m->bh, j - k->oy)) {   /* les coins de la boîte */
            for (i = 0; i < n; i++) masque[i] = 255;
            coins_rangee(m->r, m->bx + k->ox, m->by + k->oy, m->bx + m->bl + k->ox, m->by + m->bh + k->oy, j, z.x0, z.x1, z.x0);
            for (i = b0; i < b1; i++) hors[i] = masque[i];
            bas = 1;
        }
        {                                                /* ceux de l'ombre : la distance au bord arrondi */
            int h = y - m->y0, v = m->y1 - y;
            if (h < v ? m->rayon[0] || m->rayon[1] : m->rayon[2] || m->rayon[3]) {
                rg = (h < v ? m->rayon[0] : m->rayon[3]) * 64;
                rd = (h < v ? m->rayon[1] : m->rayon[2]) * 64;
                dy = min2(h, v);
            }
            tourne = (rg > e && dy < rg) || (rd > e && dy < rd);
        }
        if (!m->dedans && dans) {                        /* sous la boîte, sauf ses coins */
            s0 = bas ? max2(b0, gauche + max2(m->r[0], m->r[3])) : b0;
            s1 = bas ? min2(b1, droite - max2(m->r[1], m->r[2])) : b1;
        } else if (m->dedans && ly == 256 && !tourne) {  /* loin des bords, une ombre intérieure est nulle */
            s0 = max2(p0, b0);
            s1 = min2(p1, b1);
        }
        coupe = masquer(&z, 0, 0, 0, 0, 0, j);
        d = RANGEE(k, z.x0 + de, j);
        for (i = de; i < a_; i++, d += 3) {
            int p;
            unsigned f;
            if (i >= s0 && i < s1) {
                d += 3 * (s1 - i);
                i = s1;
                if (i >= a_) break;
            }
            p = colonnes[i] * ly >> 8;
            if (tourne) {
                int x = (z.x0 + i - k->ox) * 64 + 32, r = x - m->x0 < m->x1 - x ? rg : rd, dx = min2(x - m->x0, m->x1 - x);
                if (r > e && dx < r && dy < r) {
                    long u = r - dx, w = r - dy;
                    p = min2(p, cumul(r - (int)racine((unsigned long)(u * u + w * w)), e));
                }
            }
            if (m->dedans) p = 256 - p;
            if (dans && i >= b0 && i < b1) {
                int c = bas ? hors[i] : 255;
                p = p * (m->dedans ? c : 255 - c) / 255;
            }
            if (coupe) p = p * masque[i] / 255;
            p = p * o->alpha >> 8;
            if (p <= 0) continue;
            f = LIRE3(d);
            if (p == vu_p && f == vu) {                  /* comme le pixel d'avant */
                ECRIRE3(d, mele);
                continue;
            }
            fondre(d, o->couleur, min2(p, 255));
            vu_p = p, vu = f, mele = LIRE3(d);
        }
    }
}

/* n pixels RVB24 de s en d ; cle : la couleur des pixels transparents, o : l'opacité de chacun ; NULL sans. */
static void copier(unsigned char *d, const unsigned char *s, int n, const unsigned char *cle, const unsigned char *o, const unsigned char *m, int alpha)
{
    int i;
    if (o) {
        for (i = 0; i < n; i++, d += 3, s += 3) {
            int q = o[i];
            if (m) q = q * m[i] / 255;
            if (alpha != 255) q = q * alpha / 255;
            if (q == 255) d[0] = s[0], d[1] = s[1], d[2] = s[2];
            else if (q) fondre(d, (unsigned)s[0] << 16 | (unsigned)s[1] << 8 | s[2], q);
        }
        return;
    }
    if (!cle && !m && alpha == 255) {
        if (n >= 16 && !(((unsigned long)d ^ (unsigned long)s) & 3)) {
            while ((unsigned long)d & 3) d[0] = s[0], d[1] = s[1], d[2] = s[2], d += 3, s += 3, n--;
            for (; n >= 4; n -= 4, d += 12, s += 12) {
                unsigned int *w = (unsigned int *)d;
                const unsigned int *v = (const unsigned int *)s;
                w[0] = v[0];
                w[1] = v[1];
                w[2] = v[2];
            }
        }
        for (i = n * 3; i > 0; i--) *d++ = *s++;
        return;
    }
    for (i = 0; i < n; i++, d += 3, s += 3) {
        int q = m ? m[i] : 255;
        if (!q || (cle && s[0] == cle[0] && s[1] == cle[1] && s[2] == cle[2])) continue;
        if (alpha != 255) q = q * alpha / 255;
        if (q == 255) d[0] = s[0], d[1] = s[1], d[2] = s[2];
        else fondre(d, (unsigned)s[0] << 16 | (unsigned)s[1] << 8 | s[2], q);
    }
}

static int pixels_de(const struct Cadre *k, unsigned n, const unsigned char **p, long *pas)
{
    const struct Rvb *table = 0;
    *p = 0;
    if (!k->pt->image) return PEINTURE_IMAGE_ABSENTE;
    return k->pt->image(k->pt->ctx, n, p, pas, &table) == PEINTURE_IMAGE_PRETE && *p && !table ? PEINTURE_IMAGE_PRETE : PEINTURE_IMAGE_ABSENTE;
}

static void image(const struct Cadre *k, const struct Affiche *a, const struct Op *o)
{
    const unsigned char *p, *cle;
    long pas = 0;
    struct Fenetre z;
    int j, op;
    if (!fenetre(k, a, o, o->x, o->y, o->l, o->h, &z) || pixels_de(k, (unsigned)o->n, &p, &pas) != PEINTURE_IMAGE_PRETE) return;
    cle = image_cle_lue(p, pas, o->h);                   /* image.h */
    op = cle[0] == IMAGE_AVEC_OPACITE;
    cle = cle[0] && !op ? cle + 1 : 0;
    for (j = z.y0; j < z.y1; j++) {
        const unsigned char *m = masquer(&z, 0, 0, 0, 0, 0, j) ? masque : 0;
        const int y = j - k->oy - o->y, x = z.x0 - k->ox - o->x;
        const unsigned char *s = image_ligne(p, pas, y);
        if (s) copier(RANGEE(k, z.x0, j), s + 3L * x, z.x1 - z.x0, cle, op ? image_opacites(p, pas, o->l, o->h, y) + x : 0, m, o->alpha);
    }
}

static int reste(int a, int b) { return (a %= b) < 0 ? a + b : a; }

static void carreaux(const struct Cadre *k, const struct Affiche *a, const struct Op *o)   /* un fond, ou un masque */
{
    const struct Carreau *c = (const struct Carreau *)o->p;
    const unsigned char *p, *cle;
    long pas = 0;
    struct Fenetre z;
    int j, x, n, op;
    if (!c || c->l <= 0 || c->h <= 0 || !fenetre(k, a, o, o->x, o->y, o->l, o->h, &z) || pixels_de(k, (unsigned)o->n, &p, &pas) != PEINTURE_IMAGE_PRETE) return;
    cle = image_cle_lue(p, pas, c->h);
    op = cle[0] == IMAGE_AVEC_OPACITE;
    cle = cle[0] && !op ? cle + 1 : 0;
    for (j = z.y0; j < z.y1; j++) {
        const int y = reste(j - k->oy - c->y, c->h);
        const unsigned char *s = image_ligne(p, pas, y), *w0 = s && op ? image_opacites(p, pas, c->l, c->h, y) : 0, *m = masquer(&z, 0, 0, 0, 0, 0, j) ? masque : 0;
        if (!s) continue;
        for (x = z.x0; x < z.x1; x += n) {
            int t = reste(x - k->ox - c->x, c->l);
            n = min2(c->l - t, z.x1 - x);
            if (o->genre == OP_MASQUE) {
                const unsigned char *v = w0 ? w0 + t : 0, *w = s + 3L * t;
                unsigned char *d = RANGEE(k, x, j);
                int i;
                for (i = 0; i < n; i++, d += 3, w += 3) {
                    int q = v ? v[i] : cle && w[0] == cle[0] && w[1] == cle[1] && w[2] == cle[2] ? 0 : 255;
                    if (m) q = q * m[x - z.x0 + i] / 255;
                    if (o->alpha != 255) q = q * o->alpha / 255;
                    if (q) fondre(d, o->couleur, q);
                }
                continue;
            }
            copier(RANGEE(k, x, j), s + 3L * t, n, cle, w0 ? w0 + t : 0, m ? m + (x - z.x0) : 0, o->alpha);
        }
    }
}

/* --- S171 : les parts couvertes d'un texte ou d'une image, dans une toile à part, pour son ombre ou son encre --- */

struct Toile { unsigned char *p; int x0, y0, l, h; unsigned long octets; };   /* en pixels de la surface */

static int toile_ouvrir(struct Lisse *l, struct Toile *t, int x0, int y0, int x1, int y1)
{
    unsigned long i;
    t->x0 = x0, t->y0 = y0, t->l = x1 - x0, t->h = y1 - y0;
    if (t->l <= 0 || t->h <= 0 || !l->allouer) return 0;
    t->octets = (unsigned long)t->l * (unsigned long)t->h;
    if (!(t->p = (unsigned char *)l->allouer(t->octets, l->ctx))) return 0;
    for (i = 0; i < t->octets; i++) t->p[i] = 0;
    return 1;
}

/* Une rangée ou une colonne de n parts, pas à pas, étalée sur d pixels : trois moyennes de suite valent presque une courbe de Gauss. */
static void moyenner(unsigned char *p, int n, int pas, int d, int avant)
{
    static unsigned char v[LARGE];
    unsigned long inverse = (65536UL + (unsigned long)d / 2) / (unsigned long)d;
    int i, somme = 0;
    for (i = 0; i < n; i++) v[i] = p[(long)i * pas];
    for (i = 0; i < min2(avant, n); i++) somme += v[i];
    for (i = 0; i < n; i++) {
        if (i + avant < n) somme += v[i + avant];
        if (i + avant - d >= 0) somme -= v[i + avant - d];
        p[(long)i * pas] = (unsigned char)min2(255, (int)(((unsigned long)somme * inverse + 32768) >> 16));
    }
}

static void etaler(struct Toile *t, int e)               /* e : l'écart type, en 64es de pixel */
{
    int d = (e * 120 + 32 * 64) / (64 * 64), i;          /* 3 × racine(2 pi) / 4 = 1,88 fois lui */
    if (d < 2 || t->l > LARGE || t->h > LARGE) return;
    for (i = 0; i < t->h; i++) {
        unsigned char *p = t->p + (long)i * t->l;
        moyenner(p, t->l, 1, d, d / 2);
        moyenner(p, t->l, 1, d, d & 1 ? d / 2 : d / 2 - 1);
        moyenner(p, t->l, 1, d | 1, d / 2);
    }
    for (i = 0; i < t->l; i++) {
        unsigned char *p = t->p + i;
        moyenner(p, t->h, t->l, d, d / 2);
        moyenner(p, t->h, t->l, d, d & 1 ? d / 2 : d / 2 - 1);
        moyenner(p, t->h, t->l, d | 1, d / 2);
    }
}

static void toile_peindre(const struct Cadre *k, const struct Fenetre *z, const struct Toile *t, unsigned c, int alpha)
{
    int i, j, n = z->x1 - z->x0;
    for (j = z->y0; j < z->y1; j++) {
        unsigned char *d = RANGEE(k, z->x0, j);
        const unsigned char *p = t->p + (long)(j - t->y0) * t->l + (z->x0 - t->x0), *m = masquer(z, 0, 0, 0, 0, 0, j) ? masque : 0;
        for (i = 0; i < n; i++, d += 3) {
            int q = p[i];
            if (!q) continue;
            if (m) q = q * m[i] / 255;
            if (alpha != 255) q = q * alpha / 255;
            if (q) fondre(d, c, q);
        }
    }
}

static unsigned teinte(const struct Degrade *g, int t, int *alpha)   /* t en millièmes */
{
    int i, p, q, u, v;
    unsigned c = 0;
    if (t <= g->t[0].p || g->nb == 1) {
        *alpha = g->t[0].a;
        return g->t[0].c;
    }
    for (i = 1; i < g->nb && t > g->t[i].p; i++) {}
    if (i == g->nb) {
        *alpha = g->t[i - 1].a;
        return g->t[i - 1].c;
    }
    p = g->t[i - 1].p;
    q = g->t[i].p - p;
    u = q ? (t - p) * 256 / q : 256;
    for (p = 0; p < 24; p += 8) {
        int x = (int)(g->t[i - 1].c >> p & 255), y = (int)(g->t[i].c >> p & 255);
        if (g->t[i - 1].a != g->t[i].a) {                /* les couleurs prémultipliées par leur opacité */
            int ax = g->t[i - 1].a * (256 - u), ay = g->t[i].a * u;
            v = ax + ay ? (int)(((long long)x * ax + (long long)y * ay) / (ax + ay)) : x;
        } else {
            v = x + ((y - x) * u >> 8);
        }
        c |= (unsigned)v << p;
    }
    *alpha = g->t[i - 1].a + ((g->t[i].a - g->t[i - 1].a) * u >> 8);
    return c;
}

/* Les couleurs d'un dégradé aux millièmes de sa longueur, calculées à la demande : une seule fois par peinture. */
static unsigned teintes[1001];
static unsigned char opacites[1001];
static unsigned short teinte_de[1001], tour_teintes;
static int borne(int u) { return u > 20000 ? 20000 : u < -20000 ? -20000 : u; }

static void degrade(const struct Cadre *k, const struct Affiche *a, const struct Op *o, const struct Toile *encre)   /* encre : à travers elle seulement */
{
    const struct Degrade *g = (const struct Degrade *)o->p;
    const short *r = g->coins ? g->coins->r : 0;
    struct Fenetre z;
    int i, j, n, entiere = -1;                           /* une rangée opaque et sans masque : les autres sont les mêmes si tout va de gauche à droite */
    long long pas = 0;
    if (!fenetre(k, a, o, o->x, o->y, o->l, o->h, &z)) return;
    if (encre) {
        z.x0 = max2(z.x0, encre->x0), z.y0 = max2(z.y0, encre->y0), z.x1 = min2(z.x1, encre->x0 + encre->l), z.y1 = min2(z.y1, encre->y0 + encre->h);
        if (z.x0 >= z.x1 || z.y0 >= z.y1) return;
    }
    n = z.x1 - z.x0;
    if (!++tour_teintes) for (i = 0, tour_teintes = 1; i <= 1000; i++) teinte_de[i] = 0;
    if (!g->rond) pas = (long long)g->dx * 1000 * 65536 / g->longueur;   /* d'un pixel au suivant, en 65 536es de millième */
    for (j = z.y0; j < z.y1; j++) {
        unsigned char *d = RANGEE(k, z.x0, j);
        const unsigned char *m = encre ? encre->p + (long)(j - encre->y0) * encre->l + (z.x0 - encre->x0) : masquer(&z, r, o->x + k->ox, o->y + k->oy, o->l, o->h, j) ? masque : 0;
        long y = j - k->oy - o->y, x = z.x0 - k->ox - o->x;
        int t = 0, q = 0, v = 0, dt = 0, vieux = -1, u = 0, reste_u = 0, pas_u = 0, pas_r = 0, dist = 0, carre = 0, vieille = -1;
        long ligne_v = 0;
        int opaque = 1;
        unsigned c = 0;
        if (entiere >= 0 && !m) {
            memcpy(d, RANGEE(k, z.x0, entiere), (size_t)n * 3);
            continue;
        }
        if (g->rond) {
            long num = (2 * x + 1 - g->cx) * 1000;       /* en millièmes de rayon ; loin au-delà de lui, la dernière couleur */
            long vl = (2 * y + 1 - g->cy) * 1000 / g->dy;
            v = (int)(vl > 20000 ? 20000 : vl < -20000 ? -20000 : vl);
            v *= v;
            u = (int)(num / g->dx);                      /* la division d'un pixel au suivant : par son reste */
            reste_u = (int)(num - (long)u * g->dx);
            if (reste_u < 0) reste_u += g->dx, u--;
            pas_u = 2000 / g->dx;
            pas_r = 2000 % g->dx;
            dist = (int)racine((unsigned long)(borne(u) * borne(u) + v));   /* et la racine : au voisinage de la précédente */
            carre = dist * dist;
        } else {                                         /* bornes : hors de [0, 1000], la première et la dernière couleur */
            long long t0 = ((long long)(2 * x + 1) * g->dx + (long long)(2 * y + 1) * g->dy + 2 * g->base) * 500 * 65536 / g->longueur;   /* au milieu du pixel */
            if (!pas) {                                  /* du haut en bas : la rangée est d'une couleur */
                t = t0 <= 0 ? 0 : t0 >= 1000LL * 65536 ? 1000 : (int)(t0 >> 16);
                if (teinte_de[t] != tour_teintes) teintes[t] = teinte(g, t, &q), opacites[t] = (unsigned char)q, teinte_de[t] = tour_teintes;
                q = opacites[t];
                if (o->alpha != 255) q = q * o->alpha / 255;
                if (!q) continue;
                c = teintes[t];
                if (m) for (i = 0; i < n; i++, d += 3) fondre(d, c, m[i] * q / 255);
                else if (q == 255) remplir(d, n, c);
                else voiler(d, n, c, q);
                continue;
            }
            if (t0 > 0x3FFFFFFF) t0 = 0x3FFFFFFF;
            if (t0 < -0x3FFFFFFF) t0 = -0x3FFFFFFF;
            ligne_v = (long)t0;
            dt = (int)(pas > 0x3FFFFFFF ? 0x3FFFFFFF : pas < -0x3FFFFFFF ? -0x3FFFFFFF : pas);
        }
        for (i = 0; i < n; i++, d += 3) {
            if (g->rond) {
                int e = borne(u), s = e * e + v;
                while (carre > s) carre -= 2 * dist - 1, dist--;
                while (carre + 2 * dist + 1 <= s) carre += 2 * dist + 1, dist++;
                if (dist != vieille) vieille = dist, t = dist > 1000 ? 1000 : dist;
                u += pas_u;
                if ((reste_u += pas_r) >= g->dx) reste_u -= g->dx, u++;
            } else {
                t = ligne_v <= 0 ? 0 : ligne_v >= 1000L * 65536 ? 1000 : (int)(ligne_v >> 16);
                if ((dt > 0 && ligne_v < 0x3FFFFFFF) || (dt < 0 && ligne_v > -0x3FFFFFFF)) ligne_v += dt;
            }
            if (t != vieux) {
                if (teinte_de[t] != tour_teintes) teintes[t] = teinte(g, t, &q), opacites[t] = (unsigned char)q, teinte_de[t] = tour_teintes;
                c = teintes[t];
                q = opacites[t];
                if (o->alpha != 255) q = q * o->alpha / 255;
                vieux = t;
            }
            {
                int w = m ? m[i] * q / 255 : q;
                opaque &= w == 255;
                if (w == 255) d[0] = (unsigned char)(c >> 16), d[1] = (unsigned char)(c >> 8), d[2] = (unsigned char)c;
                else if (w) fondre(d, c, w);
            }
        }
        if (opaque && !m && !g->rond && !g->dy) entiere = j;
    }
}

/* Des bords de couleurs, de traits ou de coins quelconques : pixel par pixel, sur le tour seulement. */
/* Le côté d'un point, en 8es de pixel depuis la boîte : celui dont il est le plus près, à proportion des épaisseurs. */
static int cote_de(const short *b, int x, int y, int xs, int ys)
{
    int bh = b[0] ? y * 256 / b[0] : 0x7FFFFF, bb = b[2] ? ys * 256 / b[2] : 0x7FFFFF, bg = b[3] ? x * 256 / b[3] : 0x7FFFFF, bd = b[1] ? xs * 256 / b[1] : 0x7FFFFF;
    return min2(bh, bb) <= min2(bg, bd) ? (bh <= bb ? 0 : 2) : bg <= bd ? 3 : 1;
}

static void cadre(const struct Cadre *k, const struct Affiche *a, const struct Op *o)
{
    const struct Coins *c = (const struct Coins *)o->p;
    struct Fenetre z;
    int i, j, q, n;
    short dedans[4];
    static unsigned char dehors[LARGE];
    const short *b = c->b;
    if (!fenetre(k, a, o, o->x, o->y, o->l, o->h, &z)) return;
    n = z.x1 - z.x0;
    for (q = 0; q < 4; q++) dedans[q] = (short)max2(0, c->r[q] - max2(b[q == 1 || q == 2 ? 1 : 3], b[q >= 2 ? 2 : 0]));
    for (j = z.y0; j < z.y1; j++) {
        int y = j - k->oy - o->y, ys = o->h - 1 - y, plein = y < b[0] || ys < b[2], rond;
        int tour = plein || y < max2(c->r[0], c->r[1]) || ys < max2(c->r[2], c->r[3]);
        rond = masquer(&z, c->r, o->x + k->ox, o->y + k->oy, o->l, o->h, j);
        for (i = 0; i < n; i++) dehors[i] = rond ? masque[i] : 255;
        for (i = 0; i < n; i++) masque[i] = 255;
        if (!plein && ronde(dedans)) coins_rangee(dedans, o->x + k->ox + b[3], o->y + k->oy + b[0], o->x + k->ox + o->l - b[1], o->y + k->oy + o->h - b[2], j, z.x0, z.x1, z.x0);
        for (i = 0; i < n; i++) {
            int x = z.x0 + i - k->ox - o->x, xs = o->l - 1 - x, cote, al = dehors[i], le, ep;
            if (!tour && x >= b[3] && xs >= b[1]) {      /* rien au milieu */
                i += max2(0, xs - b[1]);
                continue;
            }
            if (!plein && x >= b[3] && xs >= b[1]) al = al * (255 - masque[i]) / 255;
            if (!al) continue;
            cote = cote_de(b, 8 * x + 4, 8 * y + 4, 8 * xs + 4, 8 * ys + 4);
            if (plein && (x < b[3] || xs < b[1])) {      /* un coin : l'arête entre deux côtés est lissée */
                int u = cote_de(b, 8 * x, 8 * y, 8 * xs + 8, 8 * ys + 8), v = cote_de(b, 8 * x + 8, 8 * y, 8 * xs, 8 * ys + 8);
                int w = cote_de(b, 8 * x, 8 * y + 8, 8 * xs + 8, 8 * ys), t = cote_de(b, 8 * x + 8, 8 * y + 8, 8 * xs, 8 * ys), parts[4] = {0, 0, 0, 0}, reste = 16, sx, sy;
                if ((u != v || u != w || u != t) && c->s[0] <= BS_PLEIN && c->s[1] <= BS_PLEIN && c->s[2] <= BS_PLEIN && c->s[3] <= BS_PLEIN) {
                    for (sy = 1; sy < 8; sy += 2) for (sx = 1; sx < 8; sx += 2) parts[cote_de(b, 8 * x + sx, 8 * y + sy, 8 * xs + 8 - sx, 8 * ys + 8 - sy)]++;
                    for (cote = 0; cote < 4; cote++) {   /* le dernier posé couvre sa part, le premier ce qu'il en restera */
                        if (!parts[cote]) continue;
                        if (c->s[cote] && c->a[cote]) {
                            int apres = 0;
                            for (t = cote + 1; t < 4; t++) if (c->s[t] && c->a[t]) apres += parts[t];
                            reste = 16 - apres;
                            fondre(RANGEE(k, z.x0 + i, j), c->c[cote], al * parts[cote] / (reste > 0 ? reste : 1) * c->a[cote] / 255 * o->alpha / 255);
                        }
                    }
                    continue;
                }
            }
            if (!c->s[cote] || !c->a[cote]) continue;
            le = cote & 1 ? y : x;
            ep = b[cote];
            if (c->s[cote] == BS_POINTILLE && ep) {
                if (le / ep & 1) continue;
            } else if (c->s[cote] == BS_TIRETS && ep) {
                int m = ep > 2 ? 2 * ep : 3 * ep;
                if (le / m & 1) continue;
            } else if (c->s[cote] == BS_DOUBLE && ep >= 3) {
                int t = cote == 0 ? y : cote == 2 ? ys : cote == 3 ? x : xs, f = (ep + 1) / 3;
                if (t >= f && t < ep - f) continue;
            }
            fondre(RANGEE(k, z.x0 + i, j), c->c[cote], al * c->a[cote] / 255 * o->alpha / 255);
        }
    }
}

static unsigned rvb_de(struct Rvb c) { return (unsigned)c.r << 16 | (unsigned)c.v << 8 | c.b; }

/* n codes depuis x64 (64es de pixel de la surface), sur la ligne de base y. */
static void texte(const struct Cadre *k, const struct Fenetre *z, struct Lisse *l, int sorte, int style, int x64, int y, const char *t, int n, int blanc, unsigned c, int alpha, const struct Toile *toile)
{
    long plume = (long)x64 * (1 << LISSE_FIN);                 /* en 4 096es de pixel */
    int i, r, e = 0, u0 = 0, u1 = 0, d0 = x64 >> 6, fin, face = l->sortes[sorte].famille * 4 + (style & 3);
    const long *f = l->etat[face] == 1 ? l->sortes[sorte].fines[style & 3] : 0;
    long espace = (long)l->sortes[sorte].espacement * (1 << LISSE_FIN);
    if (style & (4 | 8 | 16)) {
        e = (l->sortes[sorte].px10 + 70) / 140;
        if (e < 1) e = 1;
        u0 = y + 1 + e / 2;
        u1 = u0 + e;
        for (i = max2(z->x0, d0 - 2); i < z->x1 + 2 && i - z->x0 < LARGE; i++) if (i >= z->x0) masque[i - z->x0] = 0;
    }
    for (i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)t[i], avant = (unsigned char)(i ? t[i - 1] : 0);
        const struct LisseGlyphe *g;
        long w = f && f[ch] >= 0 && (!avant || lisse_libre(l, face, avant, ch)) ? f[ch] + espace : -1, ici = plume;
        if (w == -1) {
            w = lisse_avance_fine(l, sorte, style, avant, ch);
            if (avant && avant != ' ') ici += w - lisse_avance_fine(l, sorte, style, 0, ch);   /* le crénage est avant la lettre */
            f = l->etat[face] == 1 ? l->sortes[sorte].fines[style & 3] : 0;
        }
        plume += w;
        if (ch == ' ' || ch == 0xA0) {
            plume += (long)blanc * (1 << LISSE_FIN);
            continue;
        }
        ici >>= LISSE_FIN;
        if ((ici >> 6) >= z->x1 + 64) {
            if (!(style & (4 | 8 | 16))) break;
            continue;
        }
        if ((plume >> (6 + LISSE_FIN)) + 64 < z->x0) continue;
        ici += 8;                                        /* au quart de pixel le plus proche */
        g = lisse_glyphe(l, sorte, style, ch, (int)(ici & 63) >> 4);
        if (g && g->l && g->parts[(ici & 63) >> 4]) {
            const unsigned char *p = g->parts[(ici & 63) >> 4];
            int gx = (int)(ici >> 6) + g->x, gy = y + g->y, a = max2(z->x0 - gx, 0), b = min2(z->x1 - gx, g->l), m;
            for (r = 0; r < g->h; r++, p += g->l) {
                unsigned char *d;
                if (gy + r < z->y0 || gy + r >= z->y1 || a >= b) continue;
                if (toile) {                             /* deux lettres peuvent se toucher */
                    d = toile->p + (long)(gy + r - toile->y0) * toile->l + (gx + a - toile->x0);
                    for (m = a; m < b; m++, d++) *d = (unsigned char)(*d + p[m] - *d * p[m] / 255);
                    if ((style & 4) && gy + r >= u0 && gy + r < u1) for (m = a; m < b; m++) if (p[m] > 60) masque[gx + m - z->x0] = 1;
                    continue;
                }
                d = RANGEE(k, gx + a, gy + r);
                if (alpha == 255) melanger(d, p + a, b - a, c);
                else for (m = a; m < b; m++, d += 3) {
                    int q = p[m];
                    if (!q) continue;
                    if (alpha != 255) q = q * alpha / 255;
                    if (q == 255) d[0] = (unsigned char)(c >> 16), d[1] = (unsigned char)(c >> 8), d[2] = (unsigned char)c;
                    else fondre(d, c, q);
                }
                if ((style & 4) && gy + r >= u0 && gy + r < u1)   /* text-decoration-skip-ink : le trait s'écarte des jambages */
                    for (m = a; m < b; m++) if (p[m] > 60) masque[gx + m - z->x0] = 1;
            }
        }
    }
    if (!(style & (4 | 8 | 16))) return;
    fin = (int)((plume + (32L << LISSE_FIN)) >> (6 + LISSE_FIN));
    for (r = 0; r < 3; r++) {
        int yt = r == 0 ? u0 : r == 1 ? y - l->sortes[sorte].montee * 30 / 100 : y - l->sortes[sorte].montee + 1, j;
        if (!(style & (4 << r))) continue;
        for (j = yt; j < yt + e; j++) {
            if (j < z->y0 || j >= z->y1) continue;
            for (i = max2(d0, z->x0); i < min2(fin, z->x1); i++) {
                int m, libre = 1;
                if (r == 0) for (m = max2(i - e, z->x0); m <= i + e && m < z->x1; m++) if (masque[m - z->x0]) libre = 0;
                if (libre && toile) toile->p[(long)(j - toile->y0) * toile->l + (i - toile->x0)] = 255;
                else if (libre) fondre(RANGEE(k, i, j), c, alpha);
            }
        }
    }
}

/* L'ombre d'un texte ou d'une image : ses parts, sur la fenêtre et ce qui peut y déborder, étalées puis peintes. */
static void ombre_lettres(const struct Cadre *k, const struct Affiche *a, struct Lisse *l, const struct Op *o)
{
    const struct OmbreLettres *m = (const struct OmbreLettres *)o->p;
    int loin = m->flou ? (3 * m->flou + 63) / 64 + 1 : 0;
    struct Fenetre z, w;
    struct Toile t;
    if (!o->alpha || !fenetre(k, a, o, o->x, o->y, o->l, o->h, &z)) return;
    if (!m->flou) {
        if (!z.c) texte(k, &z, l, o->sorte, o->style, m->x + k->ox * 64, m->y + k->oy, m->t, m->n, m->blanc, o->couleur, o->alpha, 0);
        return;
    }
    if (!toile_ouvrir(l, &t, z.x0 - loin, z.y0 - loin, z.x1 + loin, z.y1 + loin)) return;
    w = z;
    w.x0 = t.x0, w.y0 = t.y0, w.x1 = t.x0 + t.l, w.y1 = t.y0 + t.h, w.c = 0;
    texte(k, &w, l, o->sorte, o->style, m->x + k->ox * 64, m->y + k->oy, m->t, m->n, m->blanc, 0, 255, &t);
    etaler(&t, m->flou);
    toile_peindre(k, &z, &t, o->couleur, o->alpha);
    l->liberer(t.p, t.octets, l->ctx);
}

static void ombre_image(const struct Cadre *k, const struct Affiche *a, struct Lisse *l, const struct Op *o)
{
    const struct Carreau *c = (const struct Carreau *)o->p;
    const unsigned char *p, *cle;
    int loin = 3 * o->style + 1, i, j, x0, x1, op;
    long pas = 0;
    struct Fenetre z;
    struct Toile t;
    if (!o->alpha || !fenetre(k, a, o, o->x, o->y, o->l, o->h, &z) || pixels_de(k, (unsigned)o->n, &p, &pas) != PEINTURE_IMAGE_PRETE) return;
    cle = image_cle_lue(p, pas, c->h);
    op = cle[0] == IMAGE_AVEC_OPACITE;
    cle = cle[0] && !op ? cle + 1 : 0;
    if (!toile_ouvrir(l, &t, z.x0 - loin, z.y0 - loin, z.x1 + loin, z.y1 + loin)) return;
    x0 = max2(0, t.x0 - k->ox - c->x);
    x1 = min2(c->l, t.x0 + t.l - k->ox - c->x);
    for (j = max2(0, t.y0 - k->oy - c->y); j < min2(c->h, t.y0 + t.h - k->oy - c->y); j++) {
        unsigned char *d = t.p + (long)(j + c->y + k->oy - t.y0) * t.l + (x0 + c->x + k->ox - t.x0);
        const unsigned char *v = image_ligne(p, pas, j), *w = v && op ? image_opacites(p, pas, c->l, c->h, j) + x0 : 0;
        if (!v) continue;
        v += 3L * x0;
        for (i = x0; i < x1; i++, v += 3) *d++ = (unsigned char)(w ? *w++ : cle && v[0] == cle[0] && v[1] == cle[1] && v[2] == cle[2] ? 0 : 255);
    }
    etaler(&t, o->style * 64);
    toile_peindre(k, &z, &t, o->couleur, o->alpha);
    l->liberer(t.p, t.octets, l->ctx);
}

/* Des lettres à travers lesquelles se voit le fond de leur boîte (background-clip: text). */
static void lettres_de_fond(const struct Cadre *k, const struct Affiche *a, struct Lisse *l, const struct Op *o, const struct Fenetre *z)
{
    const struct Encre *e = &a->encres[o->couleur < AFFICHE_ENCRES ? o->couleur : 0];
    struct Toile t;
    struct Op g = *o;
    if (!toile_ouvrir(l, &t, z->x0, z->y0, z->x1, z->y1)) return;
    texte(k, z, l, o->sorte, o->style & ~ENCRE_FOND, o->x + k->ox * 64, o->y + k->oy, (const char *)o->p, o->n, o->h, 0, 255, &t);
    g.x = e->x, g.y = e->y, g.l = e->l, g.h = e->h;
    g.p = e->g;
    degrade(k, a, &g, &t);
    l->liberer(t.p, t.octets, l->ctx);
}

/* La fin d'une ligne d'une zone de texte qui commence en i : à la fin de ligne tapée, ou au dernier blanc qui tient dans w pixels. */
static int fin_de_ligne(struct Lisse *l, const struct Op *o, const char *t, int i, int n, int w)
{
    int f = i, prise = i, dernier;
    while (prise < n && t[prise] != '\n') {
        dernier = prise;
        for (f = prise; f < n && t[f] == ' '; f++) {}
        while (f < n && t[f] != ' ' && t[f] != '\n') f++;
        if (((lisse_largeur_fine(l, o->sorte, o->style, 0, t + i, f - i) + 2048) >> 12) <= w) {
            prise = f;
            continue;
        }
        if (dernier > i) return dernier;
        while (f > i + 1 && ((lisse_largeur_fine(l, o->sorte, o->style, 0, t + i, f - i) + 2048) >> 12) > w) f--;   /* un mot plus large que la zone */
        return f;
    }
    return prise;
}

static void zone(const struct Cadre *k, const struct Affiche *a, const struct Op *o, struct Lisse *l, const struct Fenetre *z, int x, int y, int w, int h, const char *t, int n, int saisi, unsigned encre)
{
    const struct LisseSorte *s = &l->sortes[o->sorte];
    int haut = s->montee + s->descente, places = h / haut > 0 ? h / haut : 1, i, f, rang = 0, premiere = 0, curseur = saisi ? min2(k->pt->saisie_curseur, n) : -1;
    int c0 = saisi ? min2(k->pt->saisie_debut, k->pt->saisie_curseur) : 0, c1 = saisi ? max2(k->pt->saisie_debut, k->pt->saisie_curseur) : 0;
    if (saisi) {                                         /* la ligne du curseur reste visible */
        for (i = 0; (f = fin_de_ligne(l, o, t, i, n, w - 2)) < n && curseur > f; i = f + (t[f] == '\n' || t[f] == ' ')) rang++;
        if (f < n && curseur == f + 1 && t[f] == '\n') rang++;
        if (rang >= places) premiere = rang - places + 1;
    }
    for (i = rang = 0; rang < premiere + places; rang++) {
        int yl = y + (rang - premiere) * haut, suite;
        f = fin_de_ligne(l, o, t, i, n, w - 2);
        suite = f + (f < n && (t[f] == '\n' || t[f] == ' '));
        if (rang >= premiere) {
            int xa, xz;
            if (saisi && c1 > c0 && c0 < suite && c1 > i) {
                xa = (int)((lisse_largeur_fine(l, o->sorte, o->style, 0, t + i, max2(c0, i) - i) + 2048) >> 12);
                xz = (int)((lisse_largeur_fine(l, o->sorte, o->style, 0, t + i, min2(c1, f) - i) + 2048) >> 12) + (c1 > f ? 4 : 0);
                if (xz > xa) rectangle(k, a, o, x + xa, yl, min2(xz - xa, w - xa), haut, 0xB4D5FE, 255, 0);
            }
            if (saisi && curseur >= i && (curseur < suite || (curseur == n && suite >= n && !(f < n)))) {
                xa = (int)((lisse_largeur_fine(l, o->sorte, o->style, 0, t + i, min2(curseur, f) - i) + 2048) >> 12);
                rectangle(k, a, o, x + min2(xa, w - 1), yl, 1, haut, encre, 255, 0);
            }
            if (f > i) texte(k, z, l, o->sorte, o->style & 3, (x + k->ox) * 64, yl + k->oy + s->montee, t + i, f - i, 0, encre, o->alpha, 0);
        }
        if (f >= n) break;
        i = suite;
    }
}

static void champ(const struct Cadre *k, const struct Affiche *a_, const struct Op *o, const struct Champ *c, struct Lisse *l, int choisi)
{
    static const struct Retrait aucun;
    const struct Retrait *b = o->p ? (const struct Retrait *)o->p : &aucun;
    const struct LisseSorte *s = &l->sortes[o->sorte];
    struct Fenetre z;
    int x = o->x + b->x, y = o->y + b->y, w = o->l - b->l, h = o->h - b->h;
    int n = 0, debut = 0, i, gris = 0, saisi = k->pt->saisie && o->lien && o->lien == k->pt->saisie_lien;
    const char *t;
    static char etoiles[CHAMP_MAX + 1];
    unsigned encre = k->pt->couleurs_page ? o->couleur : rvb_de(k->pt->encre);
    if (choisi) {                                        /* le champ choisi au clavier, ou en cours d'écriture */
        unsigned f = rvb_de(k->pt->choix_fond);
        rectangle(k, a_, o, o->x, o->y, o->l, 2, f, 255, 0);
        rectangle(k, a_, o, o->x, o->y + o->h - 2, o->l, 2, f, 255, 0);
        rectangle(k, a_, o, o->x, o->y, 2, o->h, f, 255, 0);
        rectangle(k, a_, o, o->x + o->l - 2, o->y, 2, o->h, f, 255, 0);
    }
    if (!c) return;
    t = saisi ? k->pt->saisie : c->valeur ? c->valeur : "";
    if (c->genre == CHAMP_CHOIX) t = c->indication ? c->indication : "";
    while (t[n]) n++;
    if (!n && c->indication && !saisi) t = c->indication, gris = 1;
    while (t[n]) n++;
    if (c->genre == CHAMP_MOTDEPASSE && !gris) {
        for (i = 0; i < n && i < CHAMP_MAX; i++) etoiles[i] = SIGNE_PUCE;
        t = etoiles;
    }
    if (!fenetre(k, a_, o, x, o->y, w, o->h, &z)) return;
    if (c->genre == CHAMP_ZONE) {
        zone(k, a_, o, l, &z, x, y, w, h, t, n, saisi, gris ? 0x757575 : encre);
        return;
    }
    if (c->genre == CHAMP_CHOIX) {                       /* sa flèche, à droite */
        int m = o->x + o->l - 14 + k->ox, v = o->y + o->h / 2 - 1 + k->oy;
        for (i = 0; i < 4; i++) {
            struct Op p = *o;
            rectangle(k, a_, &p, m - k->ox + i, v - k->oy + i, 2, 1, encre, 255, 0);
            rectangle(k, a_, &p, m - k->ox + 7 - i, v - k->oy + i, 2, 1, encre, 255, 0);
        }
        x += 4;
        w -= 20;
    } else if (!gris) {
        int jusqu = saisi ? min2(k->pt->saisie_curseur, n) : n;   /* la fin, ou le curseur, reste visible */
        while (debut < jusqu && ((lisse_largeur_fine(l, o->sorte, o->style, 0, t + debut, jusqu - debut) + 2048) >> 12) > w - 2 * saisi) debut++;
    }
    if (saisi) {                                         /* ce qui est choisi, puis le curseur */
        int a = max2(min2(min2(k->pt->saisie_debut, k->pt->saisie_curseur), n), debut), z = max2(min2(max2(k->pt->saisie_debut, k->pt->saisie_curseur), n), debut), q = max2(min2(k->pt->saisie_curseur, n), debut);
        int xa = x + (int)((lisse_largeur_fine(l, o->sorte, o->style, 0, t + debut, a - debut) + 2048) >> 12), xz = x + (int)((lisse_largeur_fine(l, o->sorte, o->style, 0, t + debut, z - debut) + 2048) >> 12);
        int xq = x + (int)((lisse_largeur_fine(l, o->sorte, o->style, 0, t + debut, q - debut) + 2048) >> 12), haut = y + (h - s->montee - s->descente) / 2;
        if (xz > xa) rectangle(k, a_, o, xa, haut, min2(xz - xa, w), s->montee + s->descente, 0xB4D5FE, 255, 0);
        rectangle(k, a_, o, min2(xq, x + w - 1), haut, 1, s->montee + s->descente, encre, 255, 0);
    }
    texte(k, &z, l, o->sorte, o->style & 3, (x + k->ox) * 64, y + k->oy + (h - s->montee - s->descente) / 2 + s->montee, t + debut, n - debut, 0,
          gris ? 0x757575 : encre, o->alpha, 0);
}

static void coche(const struct Cadre *k, const struct Affiche *a, const struct Op *o, const struct Champ *c, int choisi)
{
    short r[4];
    int i, rond = (o->n & 1) ? o->l / 2 : 2, prise = c ? c->coche : (o->n & 2) != 0;
    if (choisi) {                                        /* choisie au clavier */
        unsigned f = rvb_de(k->pt->choix_fond);
        for (i = 0; i < 4; i++) r[i] = (short)(rond + 2);
        rectangle(k, a, o, o->x - 2, o->y - 2, o->l + 4, o->h + 4, f, 255, r);
    }
    for (i = 0; i < 4; i++) r[i] = (short)rond;
    rectangle(k, a, o, o->x, o->y, o->l, o->h, prise && !(o->n & 1) ? 0x0075FF : 0x767676, o->alpha, r);
    if (prise && !(o->n & 1)) {                       /* cochée : un trait blanc */
        for (i = 0; i < 3; i++) rectangle(k, a, o, o->x + 3 + i, o->y + 6 + i, 2, 2, 0xFFFFFF, 255, 0);
        for (i = 0; i < 5; i++) rectangle(k, a, o, o->x + 5 + i, o->y + 8 - i, 2, 2, 0xFFFFFF, 255, 0);
        return;
    }
    for (i = 0; i < 4; i++) r[i] = (short)max2(0, rond - 1);
    rectangle(k, a, o, o->x + 1, o->y + 1, o->l - 2, o->h - 2, 0xFFFFFF, o->alpha, r);
    if (prise) {
        for (i = 0; i < 4; i++) r[i] = (short)((o->l - 6) / 2);
        rectangle(k, a, o, o->x + 3, o->y + 3, o->l - 6, o->h - 6, 0x0075FF, o->alpha, r);
    }
}

/* Le dernier fond opaque qui couvre tout ce qu'il y a à peindre : ce qui est dessous ne se verra pas. Rend 0 s'il n'y en a pas. */
static int dernier_fond(const struct Cadre *k, const struct Affiche *a, int *paquet, int *rang)
{
    int p, i;
    for (p = a->nb_paquets - 1; p >= 0; p--) {
        const struct PaquetOps *q = a->paquets[p];
        if (q->y0 > k->y0 - k->oy || q->y1 < k->y1 - k->oy) continue;
        for (i = q->nb - 1; i >= 0; i--) {
            const struct Op *o = &q->op[i];
            struct Fenetre z;
            if (o->genre != OP_FOND || o->alpha != 255 || o->p || o->l < k->x1 - k->x0 || o->h < k->y1 - k->y0 || !fenetre(k, a, o, o->x, o->y, o->l, o->h, &z)) continue;
            if (z.c || z.x0 != k->x0 || z.y0 != k->y0 || z.x1 != k->x1 || z.y1 != k->y1) continue;
            *paquet = p;
            *rang = i;
            return 1;
        }
    }
    return 0;
}

void peindre_affiche(const struct Peintre *pt, const struct Affiche *a, const struct Champ *champs, int nb_champs, int haut, int bas)
{
    struct Cadre k;
    int p, i, de, jusqu, p0 = 0, i0 = 0;
    struct Lisse *l = pt->g->lisse;
    k.pt = pt;
    k.x0 = max2(max2(pt->gauche, pt->decoupe_x), 0);
    k.y0 = max2(max2(max2(pt->haut, pt->decoupe_y), haut), 0);
    k.x1 = min2(min2(pt->gauche + pt->largeur, pt->decoupe_x + pt->decoupe_l), pt->s.largeur);
    k.y1 = min2(min2(min2(pt->haut + pt->page_hauteur, pt->decoupe_y + pt->decoupe_h), bas), pt->s.hauteur);
    k.ox = pt->gauche - pt->decalage;
    k.oy = pt->haut - (int)pt->defilement;
    if (k.x0 >= k.x1 || k.y0 >= k.y1) return;
    if (!pt->couleurs_page || !dernier_fond(&k, a, &p0, &i0))
        for (i = k.y0; i < k.y1; i++) remplir(RANGEE(&k, k.x0, i), k.x1 - k.x0, pt->couleurs_page && a->fond_dit ? a->fond : pt->couleurs_page ? 0xFFFFFF : rvb_de(pt->fond));
    de = k.y0 - k.oy;
    jusqu = k.y1 - k.oy;
    for (p = p0; p < a->nb_paquets; p++) {
        const struct PaquetOps *q = a->paquets[p];
        if (q->y1 <= de || q->y0 >= jusqu) continue;
        for (i = p == p0 ? i0 : 0; i < q->nb; i++) {
            const struct Op *o = &q->op[i];
            if (o->genre != OP_TEXTE && (o->y >= jusqu || o->y + o->h <= de)) continue;
            switch (o->genre) {
            case OP_FOND:
                if (pt->couleurs_page || o->h <= 3 || o->l <= 3) rectangle(&k, a, o, o->x, o->y, o->l, o->h, o->couleur, o->alpha, o->p ? ((const struct Coins *)o->p)->r : 0);
                break;
            case OP_CADRE: cadre(&k, a, o); break;
            case OP_IMAGE: image(&k, a, o); break;
            case OP_FOND_IMAGE: if (pt->couleurs_page) carreaux(&k, a, o); break;
            case OP_MASQUE: carreaux(&k, a, o); break;
            case OP_DEGRADE: if (pt->couleurs_page) degrade(&k, a, o, 0); break;
            case OP_OMBRE: if (pt->couleurs_page) ombre(&k, a, o); break;
            case OP_OMBRE_TEXTE: if (pt->couleurs_page) ombre_lettres(&k, a, l, o); break;
            case OP_OMBRE_IMAGE: if (pt->couleurs_page) ombre_image(&k, a, l, o); break;
            case OP_COCHE: coche(&k, a, o, o->n >> 2 && (o->n >> 2) <= nb_champs ? champs + (o->n >> 2) - 1 : 0, o->lien && o->lien == pt->lien_choisi); break;
            case OP_PUCE: {
                short r[4];
                int j;
                for (j = 0; j < 4; j++) r[j] = (short)(o->style == M_CARRE ? 0 : o->l / 2);
                rectangle(&k, a, o, o->x, o->y, o->l, o->h, o->couleur, o->alpha, r);
                if (o->style == M_CERCLE) {
                    for (j = 0; j < 4; j++) r[j] = (short)max2(0, o->l / 2 - 1);
                    rectangle(&k, a, o, o->x + 1, o->y + 1, o->l - 2, o->h - 2, a->fond, 255, r);
                }
                break;
            }
            case OP_TEXTE: {
                const struct LisseSorte *s = &l->sortes[o->sorte];
                struct Fenetre z;
                int choisi = o->lien && o->lien == pt->lien_choisi, y = o->y - s->montee, x = o->x >> 6, j;
                const struct Part *q;
                unsigned c = o->couleur;
                if (!fenetre(&k, a, o, x - 8, y - 4, (o->l >> 6) + 24, s->montee + s->descente + 8, &z)) break;
                if (!pt->couleurs_page) c = rvb_de(o->lien ? pt->lien : pt->encre);
                else if ((o->style & ENCRE_FOND) && !choisi) {
                    lettres_de_fond(&k, a, l, o, &z);
                    goto trouve;
                }
                if (choisi) {
                    rectangle(&k, a, o, x, y, ((o->x + o->l + 63) >> 6) - x, s->montee + s->descente, rvb_de(pt->choix_fond), 255, 0);
                    c = rvb_de(pt->choix_texte);
                }
                texte(&k, &z, l, o->sorte, o->style & ~ENCRE_FOND, o->x + k.ox * 64, o->y + k.oy, (const char *)o->p, o->n, o->h, c, o->alpha, 0);
            trouve:
                for (j = 0; (q = trouve_part(pt->marques, pt->nb_marques, (const char *)o->p, o->n, j)); j++) {   /* le mot trouvé, par-dessus */
                    if (!fenetre(&k, a, o, (int)q->x, y, q->l, s->montee + s->descente, &z)) continue;
                    rectangle(&k, a, o, (int)q->x, y, q->l, s->montee + s->descente, rvb_de(pt->choix_fond), 255, 0);
                    texte(&k, &z, l, o->sorte, o->style & ~ENCRE_FOND, o->x + k.ox * 64, o->y + k.oy, (const char *)o->p, o->n, o->h, rvb_de(pt->choix_texte), 255, 0);
                }
                break;
            }
            case OP_CHAMP: champ(&k, a, o, o->n < nb_champs ? champs + o->n : 0, l, o->lien && o->lien == pt->lien_choisi); break;
            }
        }
    }
}
