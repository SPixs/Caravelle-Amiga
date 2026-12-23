/* contour.c : voir contour.h (RF85, sonde S159). */
#include "contour.h"

void contour_ouvrir(struct Contour *c, struct ContourCase *cases, int l, int h)
{
    unsigned long i, n = CONTOUR_CASES(l, h);
    c->cases = cases;
    c->l = l;
    c->h = h;
    for (i = 0; i < n; i++) cases[i].couvert = cases[i].aire = 0;
}

/* a × b / d arrondi vers le bas, d > 0 ; a et b tiennent sur 15 bits et un signe. */
static long part(long a, long b, long d)
{
    long p = a * b, q = p / d;
    return p % d < 0 ? q - 1 : q;
}

/* Un trait dans la rangée y, de (x0, h0) à (x1, h1), les hauteurs de 0 à 256 dans la rangée. */
static void dans_rangee(struct Contour *c, int y, long x0, long h0, long x1, long h1)
{
    struct ContourCase *r = c->cases + (unsigned long)y * ((unsigned long)c->l + 1);
    long max = (long)c->l << 8, i, pas = x1 > x0 ? 1 : -1, dx = x1 > x0 ? x1 - x0 : x0 - x1, x = x0, h = h0;
    if (h0 == h1 || (x0 >= max && x1 >= max)) return;
    if (x0 <= 0 && x1 <= 0) {                            /* à gauche de la surface : toute la rangée est à sa droite */
        r[0].couvert += h1 - h0;
        return;
    }
    if (x0 < 0 || x1 < 0 || x0 > max || x1 > max) {      /* à cheval sur un bord : en deux, là */
        long b = x0 < 0 || x1 < 0 ? 0 : max, hb = h0 + part(b > x0 ? b - x0 : x0 - b, h1 - h0, dx);
        dans_rangee(c, y, x0, h0, b, hb);
        dans_rangee(c, y, b, hb, x1, h1);
        return;
    }
    i = x0 >> 8;
    if (pas < 0 && !(x0 & 255) && dx) i--;               /* part du bord gauche de sa case, vers la gauche */
    for (;; i += pas) {                                  /* d'une case à l'autre */
        long bord = pas > 0 ? (i + 1) << 8 : i << 8, xs, hs, g = i << 8;
        int fin = !dx || (pas > 0 ? bord >= x1 : bord <= x1);
        xs = fin ? x1 : bord;
        hs = fin ? h1 : h0 + part(pas > 0 ? xs - x0 : x0 - xs, h1 - h0, dx);
        r[i].couvert += hs - h;
        r[i].aire += (hs - h) * (x - g + xs - g);
        if (fin) return;
        x = xs;
        h = hs;
    }
}

void contour_trait(struct Contour *c, long x0, long y0, long x1, long y1)
{
    long dx = x1 - x0, dy = y1 - y0, bas = (long)c->h << 8, y, x;
    if (!dy || (y0 <= 0 && y1 <= 0) || (y0 >= bas && y1 >= bas)) return;
    if (dx > 16000 || dx < -16000 || dy > 16000 || dy < -16000) {   /* les produits tiennent en 32 bits */
        long mx = x0 + dx / 2, my = y0 + dy / 2;
        contour_trait(c, x0, y0, mx, my);
        contour_trait(c, mx, my, x1, y1);
        return;
    }
    if (dy > 0) {
        for (y = y0, x = x0; y < y1;) {
            long yn = ((y >> 8) + 1) * 256, xn;
            if (yn > y1) yn = y1;
            xn = yn == y1 ? x1 : x0 + part(yn - y0, dx, dy);
            if (y >= 0 && y < bas) dans_rangee(c, (int)(y >> 8), x, y & 255, xn, yn - (y & ~255L));
            y = yn;
            x = xn;
        }
    } else {
        for (y = y0, x = x0; y > y1;) {
            long yn = ((y - 1) >> 8) * 256, xn, r;
            if (yn < y1) yn = y1;
            r = (y - 1) >> 8;
            xn = yn == y1 ? x1 : x0 + part(y0 - yn, dx, -dy);
            if (r >= 0 && r < c->h) dans_rangee(c, (int)r, x, y - (r << 8), xn, yn - (r << 8));
            y = yn;
            x = xn;
        }
    }
}

static long valeur(long v) { return v < 0 ? -v : v; }

void contour_quadratique(struct Contour *c, long x0, long y0, long cx, long cy, long x1, long y1)
{
    /* l'écart à la corde vaut le quart de (P0 - 2 C + P1) ; n traits le divisent par n² */
    long e = valeur(x0 - 2 * cx + x1) + valeur(y0 - 2 * cy + y1), n = 1, i, x = x0, y = y0;
    while (n < 32 && e > 64 * n * n) n *= 2;
    for (i = 1; i <= n; i++) {
        long a = n - i, xn, yn, d = n * n;
        if (i == n) {
            xn = x1;
            yn = y1;
        } else {
            xn = (a * a * x0 + 2 * a * i * cx + i * i * x1) / d;
            yn = (a * a * y0 + 2 * a * i * cy + i * i * y1) / d;
        }
        contour_trait(c, x, y, xn, yn);
        x = xn;
        y = yn;
    }
}

void contour_cubique(struct Contour *c, long x0, long y0, long ax, long ay, long bx, long by, long x1, long y1)
{
    long e = valeur(x0 - 2 * ax + bx) + valeur(y0 - 2 * ay + by), f = valeur(ax - 2 * bx + x1) + valeur(ay - 2 * by + y1);
    if (e + f > 96) {                                    /* coupée en deux, par ses milieux */
        long p = (x0 + ax) / 2, q = (y0 + ay) / 2, r = (ax + bx) / 2, s = (ay + by) / 2, t = (bx + x1) / 2, u = (by + y1) / 2;
        long v = (p + r) / 2, w = (q + s) / 2, g = (r + t) / 2, h = (s + u) / 2, mx = (v + g) / 2, my = (w + h) / 2;
        contour_cubique(c, x0, y0, p, q, v, w, mx, my);
        contour_cubique(c, mx, my, g, h, t, u, x1, y1);
        return;
    }
    contour_trait(c, x0, y0, x1, y1);
}

static void rendre(const struct Contour *c, unsigned char *parts, int pas, int pair)
{
    int x, y;
    for (y = 0; y < c->h; y++) {
        const struct ContourCase *r = c->cases + (unsigned long)y * ((unsigned long)c->l + 1);
        unsigned char *d = parts + (long)y * pas;
        long somme = 0;
        for (x = 0; x < c->l; x++) {
            long a;
            somme += r[x].couvert;
            a = somme * 512 - r[x].aire;                 /* 131 072 : tout le pixel */
            if (a < 0) a = -a;
            if (pair) {
                a &= 0x3FFFFL;
                if (a > 131072L) a = 262144L - a;
            } else if (a > 131072L)
                a = 131072L;
            d[x] = (unsigned char)((a * 255 + 65536L) >> 17);
        }
    }
}

void contour_rendre(const struct Contour *c, unsigned char *parts, int pas) { rendre(c, parts, pas, 0); }

void contour_rendre_pair(const struct Contour *c, unsigned char *parts, int pas) { rendre(c, parts, pas, 1); }
