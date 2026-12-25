/* svg.c : les images SVG simples (svg.h).
 *
 * Les nombres du fichier sont lus en millièmes ; une transformation (six nombres en 16.16, translation en 256es de pixel) les mène
 * à la surface, sur 64 bits le temps du produit. Chaque forme est peinte aussitôt lue, dans l'ordre du fichier. */
#include "css.h"
#include "contour.h"
#include "svg.h"

typedef long long Grand;
struct Plan { long a, b, c, d; long e, f; };             /* x' = a x + c y + e ; y' = b x + d y + f */

#define SVG_NIVEAUX 14
#define SVG_REGLES 24
#define SANS -1L
#define URL 0x1000000L                                 /* une couleur « url(#nom) » : URL, plus la place du nom dans le fichier */
#define SVG_ARRETS 16

struct Etat {
    struct Plan plan;
    long fond, trait;                                    /* couleurs 0xRRVVBB, SANS */
    long epaisseur;                                      /* millièmes */
    unsigned char bout;                                  /* stroke-linecap : 1, rond */
    unsigned char pair, cache, net, masque;              /* net : shape-rendering: crispEdges ; masque : celui de s->masque vaut */
    short op, op_fond, op_trait;                         /* opacités, sur 256 */
};

/* Un dégradé : le numéro de sa teinte au point (X, Y) de la surface, en pixels, est (t0 + tx X + ty Y) >> 16 ; rond : la distance des deux. */
struct Teintes { int rond, reflet; Grand t0, tx, ty, u0, ux, uy; unsigned char c[256][4]; };

struct Regle { const unsigned char *nom; int n_nom, classe; const unsigned char *corps; int n_corps; };

struct Svg {
    const unsigned char *o;
    unsigned long n;
    int l, h;
    struct Contour contour;
    unsigned char *parts, *rvb;
    unsigned char *masque;                               /* l × h : ce que laisse voir le masque en cours */
    int dans_masque;                                     /* on peint le masque */
    long bx0, by0, bx1, by1;                             /* la boîte de la forme en cours, sur la surface */
    struct Teintes teintes;
    long pas;
    struct Etat pile[SVG_NIVEAUX];
    long vue_l, vue_h;                                   /* sa fenêtre, en millièmes : ce que vaut 100 % */
    int niveau, trop;                                    /* trop : des <g> au-delà de la pile */
    struct Regle regles[SVG_REGLES];
    int nb_regles;
    /* le chemin en cours : le point (millièmes), son début, et ce même point sur la surface (256es) */
    long x, y, x0, y0, px, py, px0, py0;
    int tire;                                            /* un trait de ce morceau est déjà tracé */
    int trace, ouvert;                                   /* trace : 1, l'épaisseur du trait ; 0, l'intérieur */
    long demi;                                           /* la demi-épaisseur, en 256es de pixel */
};

/* ---- lecture ---- */
static int blanc(unsigned char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }

static int egal(const unsigned char *t, unsigned long n, const char *mot)
{
    unsigned long i;
    for (i = 0; mot[i]; i++) if (i >= n || t[i] != (unsigned char)mot[i]) return 0;
    return 1;
}

static int mot_est(const unsigned char *t, int n, const char *mot)
{
    int i = 0;
    while (mot[i]) i++;
    return n == i && egal(t, (unsigned long)n, mot);
}

/* Le nombre en t[*i], en millièmes (exposant compris) ; *i après lui et la virgule qui le suit. Rend 0 sans nombre. */
static int nombre(const unsigned char *t, int n, int *i, long *v)
{
    int k = *i, signe = 1, chiffres = 0, rang = -1, exp = 0;
    Grand x = 0;
    while (k < n && (blanc(t[k]) || t[k] == ',')) k++;
    if (k < n && (t[k] == '-' || t[k] == '+')) signe = t[k++] == '-' ? -1 : 1;
    for (; k < n; k++) {
        if (t[k] == '.' && rang < 0) {
            rang = 0;
        } else if (t[k] >= '0' && t[k] <= '9') {
            chiffres++;
            if (rang < 4 && x < 100000000000LL) x = x * 10 + (t[k] - '0'), rang += rang >= 0;
        } else {
            break;
        }
    }
    if (!chiffres) return 0;
    if (k + 1 < n && (t[k] == 'e' || t[k] == 'E') && (t[k + 1] == '-' || t[k + 1] == '+' || (t[k + 1] >= '0' && t[k + 1] <= '9'))) {
        int s = 1, q = k + 1;
        if (t[q] == '-' || t[q] == '+') s = t[q++] == '-' ? -1 : 1;
        while (q < n && t[q] >= '0' && t[q] <= '9' && exp < 30) exp = exp * 10 + (t[q++] - '0');
        exp *= s;
        k = q;
    }
    exp += 3 - (rang < 0 ? 0 : rang);
    while (exp > 0 && x < 100000000000LL) x *= 10, exp--;
    while (exp < 0) x = (x + (exp == -1 ? 5 : 0)) / 10, exp++;
    if (x > 1000000000LL) x = 1000000000LL;
    *v = (long)(signe * x);
    *i = k;
    return 1;
}

/* Un drapeau d'arc : un seul chiffre, parfois collé au suivant. */
static int drapeau(const unsigned char *t, int n, int *i, int *v)
{
    int k = *i;
    while (k < n && (blanc(t[k]) || t[k] == ',')) k++;
    if (k >= n || (t[k] != '0' && t[k] != '1')) return 0;
    *v = t[k] == '1';
    *i = k + 1;
    return 1;
}

/* L'attribut nom de la balise [a, b) ; rend sa longueur, -1 sans. */
static int attribut(const struct Svg *s, unsigned long a, unsigned long b, const char *nom, const unsigned char **v)
{
    const unsigned char *o = s->o;
    while (a < b) {
        unsigned long d, f;
        unsigned char q;
        while (a < b && (blanc(o[a]) || o[a] == '/')) a++;
        d = a;
        while (a < b && !blanc(o[a]) && o[a] != '=' && o[a] != '/') a++;
        f = a;
        while (a < b && blanc(o[a])) a++;
        if (a >= b || o[a] != '=') {
            if (a == d) a++;
            continue;
        }
        a++;
        while (a < b && blanc(o[a])) a++;
        if (a >= b) continue;
        q = o[a] == '"' || o[a] == '\'' ? o[a++] : 0;     /* sans guillemets, dans une page */
        *v = o + a;
        while (a < b && (q ? o[a] != q : !blanc(o[a]))) a++;
        if (f - d < 40 && mot_est(o + d, (int)(f - d), nom)) return (int)(o + a - *v > 2000000L ? 2000000L : o + a - *v);
        a++;
    }
    return -1;
}

static long longueur_sur(const struct Svg *s, unsigned long a, unsigned long b, const char *nom, long defaut, long tout)   /* tout : ce que vaut 100 % ; 0 : un pourcentage ne dit rien */
{
    const unsigned char *v;
    int n = attribut(s, a, b, nom, &v), i = 0;
    long x;
    if (n <= 0 || !nombre(v, n, &i, &x)) return defaut;
    while (i < n && blanc(v[i])) i++;
    return i < n && v[i] == '%' ? (tout ? (long)((Grand)x * tout / 100000) : defaut) : x;
}
static long longueur(const struct Svg *s, unsigned long a, unsigned long b, const char *nom, long defaut) { return longueur_sur(s, a, b, nom, defaut, 0); }

/* ---- transformations ---- */
static long fois(Grand a, Grand b) { Grand p = a * b; return (long)((p + 32768) >> 16); }

static struct Plan composer(struct Plan m, struct Plan k)
{                                                        /* k, puis m ; les translations de k : en 256es de millième près */
    struct Plan r;
    r.a = fois(m.a, k.a) + fois(m.c, k.b);
    r.b = fois(m.b, k.a) + fois(m.d, k.b);
    r.c = fois(m.a, k.c) + fois(m.c, k.d);
    r.d = fois(m.b, k.c) + fois(m.d, k.d);
    r.e = k.e;
    r.f = k.f;
    return r;
}

/* Un point en millièmes vers la surface, en 256es : a..d portent déjà l'échelle (256es de pixel par millier, en 16.16). */
static void placer(const struct Plan *p, long x, long y, long *X, long *Y)
{
    Grand u = (Grand)p->a * x + (Grand)p->c * y, v = (Grand)p->b * x + (Grand)p->d * y;
    u = (u / 1000 + 32768) >> 16;
    v = (v / 1000 + 32768) >> 16;
    u += p->e;
    v += p->f;
    *X = (long)(u > 4000000 ? 4000000 : u < -4000000 ? -4000000 : u);
    *Y = (long)(v > 4000000 ? 4000000 : v < -4000000 ? -4000000 : v);
}

static const long sinus64[65] = {
    0, 1608, 3216, 4821, 6424, 8022, 9616, 11204, 12785, 14359, 15924, 17479, 19024, 20557, 22078, 23586, 25080, 26558, 28020,
    29466, 30893, 32303, 33692, 35062, 36410, 37736, 39040, 40320, 41576, 42806, 44011, 45190, 46341, 47464, 48559, 49624, 50660,
    51665, 52639, 53581, 54491, 55368, 56212, 57022, 57798, 58538, 59244, 59914, 60547, 61145, 61705, 62228, 62714, 63162, 63572,
    63944, 64277, 64571, 64827, 65043, 65220, 65358, 65457, 65516, 65536};

/* Le sinus en 16.16 d'un angle en 65 536es de tour. */
static long sinus(long angle)
{
    long q, r;
    angle &= 0xFFFF;
    q = angle >> 14;
    r = angle & 0x3FFF;
    if (q & 1) r = 0x4000 - r;
    q = q >= 2 ? -1 : 1;
    return q * (r == 0x4000 ? 65536 : sinus64[r >> 8] + (sinus64[(r >> 8) + 1] - sinus64[r >> 8]) * (r & 255) / 256);
}
static long cosinus(long angle) { return sinus(angle + 0x4000); }

/* L'angle du vecteur (x, y), par dichotomie dans son quart de tour. */
static long angle_de(Grand x, Grand y)
{
    long base = 0, a = 0, b = 0x4000;
    Grand t;
    if (y < 0) base += 0x8000, x = -x, y = -y;
    if (x < 0) base += 0x4000, t = x, x = y, y = -t;
    while (b - a > 1) {
        long m = (a + b) / 2;
        if (y * cosinus(m) >= x * sinus(m)) a = m;
        else b = m;
    }
    return base + a;
}

static struct Plan lire_plan(const unsigned char *t, int n, struct Plan p)
{
    int i = 0;
    while (i < n) {
        int d, f, k = 0;
        long v[6] = {0, 0, 0, 0, 0, 0};
        struct Plan q = {65536, 0, 0, 65536, 0, 0};
        long tx = 0, ty = 0;
        while (i < n && (blanc(t[i]) || t[i] == ',')) i++;
        d = i;
        while (i < n && t[i] != '(') i++;
        f = i++;
        while (f > d && blanc(t[f - 1])) f--;
        while (k < 6 && nombre(t, n, &i, &v[k])) k++;
        while (i < n && t[i] != ')') i++;
        i++;
#define E16(x) ((long)(((Grand)(x) * 65536) / 1000))
        if (mot_est(t + d, f - d, "translate")) {
            tx = v[0], ty = v[1];
        } else if (mot_est(t + d, f - d, "scale")) {
            q.a = E16(v[0]), q.d = k > 1 ? E16(v[1]) : q.a;
        } else if (mot_est(t + d, f - d, "matrix") && k == 6) {
            q.a = E16(v[0]), q.b = E16(v[1]), q.c = E16(v[2]), q.d = E16(v[3]);
            tx = v[4], ty = v[5];
        } else if (mot_est(t + d, f - d, "rotate")) {
            long g = (long)((Grand)v[0] * 65536 / 360000);
            q.a = q.d = cosinus(g), q.b = sinus(g), q.c = -q.b;
            tx = v[1] - (long)(((Grand)q.a * v[1] + (Grand)q.c * v[2]) >> 16);
            ty = v[2] - (long)(((Grand)q.b * v[1] + (Grand)q.d * v[2]) >> 16);
        } else {
            continue;
        }
#undef E16
        placer(&p, tx, ty, &q.e, &q.f);
        p = composer(p, q);
    }
    return p;
}

/* ---- le contour d'une forme ---- */
static long racine(Grand v)
{
    Grand r = 0, b = (Grand)1 << 30;
    if (v <= 0) return 0;
    for (; b; b >>= 1) if ((r + b) * (r + b) <= v) r += b;
    return (long)r;
}

static void rond(struct Svg *s, long x, long y)          /* un raccord, ou un bout arrondi ; du même sens que les rectangles */
{
    int k;
    for (k = 0; k < 16 && s->demi > 96; k++) {
        long a = -(k * 4096L), b = -((k + 1) * 4096L);
        contour_trait(&s->contour, x + fois(s->demi, cosinus(a)), y + fois(s->demi, sinus(a)), x + fois(s->demi, cosinus(b)), y + fois(s->demi, sinus(b)));
    }
}

/* Un trait du chemin : le bord de l'intérieur, ou un rectangle de l'épaisseur voulue et un rond où il rejoint le précédent. */
static void segment(struct Svg *s, long x1, long y1)
{
    long x0 = s->px, y0 = s->py;
    s->px = x1;
    s->py = y1;
    if (x0 < s->bx0) s->bx0 = x0;
    if (x1 < s->bx0) s->bx0 = x1;
    if (x0 > s->bx1) s->bx1 = x0;
    if (x1 > s->bx1) s->bx1 = x1;
    if (y0 < s->by0) s->by0 = y0;
    if (y1 < s->by0) s->by0 = y1;
    if (y0 > s->by1) s->by1 = y0;
    if (y1 > s->by1) s->by1 = y1;
    if (!s->trace) {
        contour_trait(&s->contour, x0, y0, x1, y1);
        return;
    }
    {
        long dx = x1 - x0, dy = y1 - y0, l = racine((Grand)dx * dx + (Grand)dy * dy), nx, ny;
        if (!l) return;
        if (s->tire || s->pile[s->niveau].bout == 1) rond(s, x0, y0);
        s->tire = 1;
        nx = (long)(-(Grand)dy * s->demi / l);
        ny = (long)((Grand)dx * s->demi / l);
        contour_trait(&s->contour, x0 + nx, y0 + ny, x1 + nx, y1 + ny);
        contour_trait(&s->contour, x1 + nx, y1 + ny, x1 - nx, y1 - ny);
        contour_trait(&s->contour, x1 - nx, y1 - ny, x0 - nx, y0 - ny);
        contour_trait(&s->contour, x0 - nx, y0 - ny, x0 + nx, y0 + ny);
    }
}

static void vers(struct Svg *s, long x, long y)          /* L */
{
    long X, Y;
    placer(&s->pile[s->niveau].plan, x, y, &X, &Y);
    segment(s, X, Y);
    s->x = x;
    s->y = y;
}

static void clore(struct Svg *s, int fermer)
{
    if (s->ouvert && (fermer || !s->trace)) segment(s, s->px0, s->py0);
    if (s->ouvert && s->trace && s->tire && (fermer || s->pile[s->niveau].bout == 1)) rond(s, s->px, s->py);
    s->tire = 0;
    if (fermer) s->x = s->x0, s->y = s->y0;
}

static void commencer(struct Svg *s, long x, long y)     /* M */
{
    clore(s, 0);
    placer(&s->pile[s->niveau].plan, x, y, &s->px, &s->py);
    s->px0 = s->px;
    s->py0 = s->py;
    s->x = s->x0 = x;
    s->y = s->y0 = y;
    s->ouvert = 1;
}

static void cubique(struct Svg *s, long ax, long ay, long bx, long by, long x, long y)
{
    const struct Plan *p = &s->pile[s->niveau].plan;
    long X[3], Y[3], x0 = s->px, y0 = s->py, e;
    int n, i;
    placer(p, ax, ay, &X[0], &Y[0]);
    placer(p, bx, by, &X[1], &Y[1]);
    placer(p, x, y, &X[2], &Y[2]);
#define VAL(v) ((v) < 0 ? -(v) : (v))
    e = VAL(x0 - 2 * X[0] + X[1]) + VAL(y0 - 2 * Y[0] + Y[1]) + VAL(X[0] - 2 * X[1] + X[2]) + VAL(Y[0] - 2 * Y[1] + Y[2]);
#undef VAL
    for (n = 1; n < 32 && e > 64L * n * n; n *= 2) {}
    for (i = 1; i <= n; i++) {
        Grand t = i, u = n - i, d = (Grand)n * n * n;
        if (i == n) {
            segment(s, X[2], Y[2]);
            break;
        }
        segment(s, (long)((u * u * u * x0 + 3 * u * u * t * X[0] + 3 * u * t * t * X[1] + t * t * t * X[2]) / d),
                (long)((u * u * u * y0 + 3 * u * u * t * Y[0] + 3 * u * t * t * Y[1] + t * t * t * Y[2]) / d));
    }
    s->x = x;
    s->y = y;
}

static void quadratique(struct Svg *s, long cx, long cy, long x, long y)
{
    long x0 = s->x, y0 = s->y;
    cubique(s, x0 + (cx - x0) * 2 / 3, y0 + (cy - y0) * 2 / 3, x + (cx - x) * 2 / 3, y + (cy - y) * 2 / 3, x, y);
}

/* Un arc d'ellipse de (x0, y0) à (x, y) (SVG 1.1, F.6.5) : par ses points, 64 par tour. */
static void arc(struct Svg *s, long rx, long ry, long tourne, int grand, int sens, long x, long y)
{
    long g = (long)((Grand)tourne * 65536 / 360000), co = cosinus(g), si = sinus(g), dx = (s->x - x) / 2, dy = (s->y - y) / 2;
    Grand x1 = ((Grand)co * dx + (Grand)si * dy) >> 16, y1 = (-(Grand)si * dx + (Grand)co * dy) >> 16, lambda, cx = 0, cy = 0;
    long a0, a1, da, mx = (s->x + x) / 2, my = (s->y + y) / 2;
    int k, n;
    if (rx < 0) rx = -rx;
    if (ry < 0) ry = -ry;
    if (!rx || !ry || rx > 20000000L || ry > 20000000L || (!dx && !dy)) {
        vers(s, x, y);
        return;
    }
    lambda = ((x1 * 65536 / rx) * (x1 * 65536 / rx) + (y1 * 65536 / ry) * (y1 * 65536 / ry)) >> 16;   /* 16.16 */
    if (lambda >= 65536) {                               /* rayons trop courts : agrandis juste assez */
        long q = racine(lambda << 16);
        rx = (long)((Grand)rx * q >> 16);
        ry = (long)((Grand)ry * q >> 16);
    } else if (lambda > 0) {
        long q = racine(((Grand)65536 - lambda) * 65536 / lambda * 65536);   /* 16.16 */
        cx = (Grand)q * (y1 * 65536 / ry) / 65536 * rx / 65536;
        cy = -((Grand)q * (x1 * 65536 / rx) / 65536 * ry / 65536);
        if (grand == sens) cx = -cx, cy = -cy;
    }
    a0 = angle_de((x1 - cx) * 65536 / rx, (y1 - cy) * 65536 / ry);
    a1 = angle_de((-x1 - cx) * 65536 / rx, (-y1 - cy) * 65536 / ry);
    da = (a1 - a0) & 0xFFFF;
    if (!sens && da) da -= 65536;
    n = (int)((da < 0 ? -da : da) / 1024) + 1;
    mx += (long)(((Grand)co * cx - (Grand)si * cy) >> 16);
    my += (long)(((Grand)si * cx + (Grand)co * cy) >> 16);
    for (k = 1; k < n; k++) {
        long t = a0 + (long)((Grand)da * k / n), u = fois(rx, cosinus(t)), v = fois(ry, sinus(t));
        vers(s, mx + (long)(((Grand)co * u - (Grand)si * v) >> 16), my + (long)(((Grand)si * u + (Grand)co * v) >> 16));
    }
    vers(s, x, y);
}

static void ellipse(struct Svg *s, long cx, long cy, long rx, long ry)
{
    long u = rx * 552 / 1000, v = ry * 552 / 1000;
    if (rx <= 0 || ry <= 0) return;
    commencer(s, cx + rx, cy);
    cubique(s, cx + rx, cy + v, cx + u, cy + ry, cx, cy + ry);
    cubique(s, cx - u, cy + ry, cx - rx, cy + v, cx - rx, cy);
    cubique(s, cx - rx, cy - v, cx - u, cy - ry, cx, cy - ry);
    cubique(s, cx + u, cy - ry, cx + rx, cy - v, cx + rx, cy);
    clore(s, 1);
}

static void chemin(struct Svg *s, const unsigned char *t, int n)
{
    int i = 0, k, nb, avant = 0;
    unsigned char cmd = 0;
    long v[7], bx = 0, by = 0;                           /* le dernier point de contrôle, pour S et T */
    while (i < n) {
        int f1 = 0, f2 = 0, rel;
        long X, Y;
        while (i < n && (blanc(t[i]) || t[i] == ',')) i++;
        if (i >= n) break;
        if ((t[i] >= 'a' && t[i] <= 'z') || (t[i] >= 'A' && t[i] <= 'Z')) cmd = t[i++];
        else if (!cmd || cmd == 'z' || cmd == 'Z') break;
        rel = cmd >= 'a';
        X = rel ? s->x : 0;
        Y = rel ? s->y : 0;
        switch (cmd | 32) {
        case 'm': case 'l': case 't': nb = 2; break;
        case 'h': case 'v': nb = 1; break;
        case 's': case 'q': nb = 4; break;
        case 'c': nb = 6; break;
        case 'a': nb = 7; break;
        case 'z': nb = 0; break;
        default: return;
        }
        if ((cmd | 32) == 'a') {
            if (!nombre(t, n, &i, &v[0]) || !nombre(t, n, &i, &v[1]) || !nombre(t, n, &i, &v[2]) || !drapeau(t, n, &i, &f1) ||
                !drapeau(t, n, &i, &f2) || !nombre(t, n, &i, &v[5]) || !nombre(t, n, &i, &v[6]))
                return;
        } else {
            for (k = 0; k < nb; k++) if (!nombre(t, n, &i, &v[k])) return;
        }
        if (nb && !s->ouvert && (cmd | 32) != 'm') return;   /* un chemin commence par M */
        k = cmd | 32;
        switch (k) {
        case 'm':
            commencer(s, X + v[0], Y + v[1]);
            cmd = rel ? 'l' : 'L';                       /* les paires suivantes sont des traits */
            break;
        case 'l': vers(s, X + v[0], Y + v[1]); break;
        case 'h': vers(s, X + v[0], s->y); break;
        case 'v': vers(s, s->x, Y + v[0]); break;
        case 'c':
            bx = X + v[2], by = Y + v[3];
            cubique(s, X + v[0], Y + v[1], bx, by, X + v[4], Y + v[5]);
            break;
        case 's': {
            long ax = avant == 'c' ? 2 * s->x - bx : s->x, ay = avant == 'c' ? 2 * s->y - by : s->y;
            bx = X + v[0], by = Y + v[1];
            cubique(s, ax, ay, bx, by, X + v[2], Y + v[3]);
            k = 'c';
            break;
        }
        case 'q':
            bx = X + v[0], by = Y + v[1];
            quadratique(s, bx, by, X + v[2], Y + v[3]);
            break;
        case 't':
            bx = avant == 'q' ? 2 * s->x - bx : s->x, by = avant == 'q' ? 2 * s->y - by : s->y;
            quadratique(s, bx, by, X + v[0], Y + v[1]);
            k = 'q';
            break;
        case 'a': arc(s, v[0], v[1], v[2], f1, f2, X + v[5], Y + v[6]); break;
        default:                                         /* z */
            clore(s, 1);
            s->px = s->px0, s->py = s->py0;
            break;
        }
        avant = k;
    }
}

/* ---- le style d'un élément ---- */
static void couleur_lue(const unsigned char *o, const unsigned char *v, int n, long *c)
{
    long x;
    while (n && blanc(*v)) v++, n--;
    if (n >= 4 && egal(v, (unsigned long)n, "none")) *c = SANS;
    else if (n >= 4 && egal(v, (unsigned long)n, "url(")) {
        for (x = 4; x < n && (v[x] == '#' || v[x] == '"' || v[x] == '\''); x++) {}
        *c = v + x - o < 0x7000000L ? URL + (long)(v + x - o) : 0x808080;
    }
    else if (n >= 12 && egal(v, (unsigned long)n, "currentColor")) *c = 0;
    else if ((x = css_couleur((const char *)v, n)) >= 0) *c = x & 0xFFFFFF;
    else if (n >= 11 && egal(v, (unsigned long)n, "transparent")) *c = SANS;
}

static short opacite_lue(const unsigned char *v, int nv, short defaut)
{
    int i = 0;
    long x;
    if (!nombre(v, nv, &i, &x)) return defaut;
    if (i < nv && v[i] == '%') x /= 100;
    return (short)(x < 0 ? 0 : x > 1000 ? 256 : x * 256 / 1000);
}

static void propriete(const unsigned char *o, struct Etat *e, const unsigned char *nom, int n, const unsigned char *v, int nv)
{
    int i = 0;
    long x;
    if (mot_est(nom, n, "fill")) couleur_lue(o, v, nv, &e->fond);
    else if (mot_est(nom, n, "stroke")) couleur_lue(o, v, nv, &e->trait);
    else if (mot_est(nom, n, "stroke-width") && nombre(v, nv, &i, &x)) e->epaisseur = x;
    else if (mot_est(nom, n, "stroke-linecap")) e->bout = nv && v[0] == 'r';
    else if (mot_est(nom, n, "fill-rule")) e->pair = nv && v[0] == 'e';
    else if (mot_est(nom, n, "opacity")) e->op = (short)(e->op * opacite_lue(v, nv, 256) / 256);   /* chaque forme pour elle : elles se chevauchent peu */
    else if (mot_est(nom, n, "fill-opacity")) e->op_fond = opacite_lue(v, nv, e->op_fond);
    else if (mot_est(nom, n, "stroke-opacity")) e->op_trait = opacite_lue(v, nv, e->op_trait);
    else if (mot_est(nom, n, "shape-rendering")) e->net = nv > 1 && v[0] == 'c';
    else if (mot_est(nom, n, "display") && nv >= 4 && v[0] == 'n') e->cache = 1;
}

static void declarations(const unsigned char *o, struct Etat *e, const unsigned char *t, int n)
{
    int i = 0;
    while (i < n) {
        int d, f, v;
        while (i < n && (blanc(t[i]) || t[i] == ';')) i++;
        d = i;
        while (i < n && t[i] != ':' && t[i] != ';') i++;
        f = i;
        while (f > d && blanc(t[f - 1])) f--;
        if (i >= n || t[i] == ';') continue;
        i++;
        while (i < n && blanc(t[i])) i++;
        v = i;
        while (i < n && t[i] != ';') i++;
        propriete(o, e, t + d, f - d, t + v, i - v);
    }
}

/* Les règles d'un <style> : « .classe{…} » ou « balise{…} », seules ou en liste. */
static void regles_lire(struct Svg *s, unsigned long a, unsigned long b)
{
    const unsigned char *o = s->o;
    while (a < b) {
        unsigned long d = a, c, k;
        while (a < b && o[a] != '{') a++;
        c = a + 1;
        while (a < b && o[a] != '}') a++;
        if (a >= b) return;
        for (k = d; k < c - 1;) {                        /* chaque sélecteur de la liste */
            unsigned long f;
            while (k < c - 1 && (blanc(o[k]) || o[k] == ',')) k++;
            f = k;
            while (f < c - 1 && o[f] != ',' && !blanc(o[f])) f++;
            if (f > k && s->nb_regles < SVG_REGLES) {
                struct Regle *r = &s->regles[s->nb_regles++];
                r->classe = o[k] == '.';
                r->nom = o + k + r->classe;
                r->n_nom = (int)(f - k) - r->classe;
                r->corps = o + c;
                r->n_corps = (int)(a - c);
            }
            k = f;
        }
        a++;
    }
}

static int porte_classe(const unsigned char *t, int n, const struct Regle *r)
{
    int i = 0, d;
    while (i < n) {
        while (i < n && blanc(t[i])) i++;
        d = i;
        while (i < n && !blanc(t[i])) i++;
        if (i - d == r->n_nom) {
            int k = 0;
            while (k < r->n_nom && t[d + k] == r->nom[k]) k++;
            if (k && k == r->n_nom) return 1;
        }
    }
    return 0;
}

static void styler(struct Svg *s, struct Etat *e, const unsigned char *balise, int n_balise, unsigned long a, unsigned long b)
{
    static const char *const noms[] = {"fill", "stroke", "stroke-width", "stroke-linecap", "fill-rule", "opacity", "fill-opacity", "stroke-opacity", "shape-rendering", "display"};
    const unsigned char *v;
    int k, n, nc = attribut(s, a, b, "class", &v), i;
    const unsigned char *classes = v;
    for (k = 0; k < (int)(sizeof(noms) / sizeof(noms[0])); k++)
        if ((n = attribut(s, a, b, noms[k], &v)) >= 0) {
            int m = 0;
            while (noms[k][m]) m++;
            propriete(s->o, e, (const unsigned char *)noms[k], m, v, n);
        }
    for (k = 0; k < s->nb_regles; k++) {
        const struct Regle *r = &s->regles[k];
        if (r->classe) {
            if (nc > 0 && porte_classe(classes, nc, r)) declarations(s->o, e, r->corps, r->n_corps);
        } else {
            for (i = 0; i < n_balise && i < r->n_nom && balise[i] == r->nom[i]; i++) {}
            if (i == n_balise && i == r->n_nom) declarations(s->o, e, r->corps, r->n_corps);
        }
    }
    if ((n = attribut(s, a, b, "style", &v)) > 0) declarations(s->o, e, v, n);
    if ((n = attribut(s, a, b, "transform", &v)) > 0) e->plan = lire_plan(v, n, e->plan);
}

/* ---- les balises ---- */
/* La balise suivante à partir de a : son nom [*d, *f[, ses attributs [*f, *fin[ ; rend après son « > », 0 à la fin. */
static unsigned long balise(const struct Svg *s, unsigned long a, unsigned long *d, unsigned long *f, unsigned long *fin)
{
    const unsigned char *o = s->o;
    unsigned char q = 0;
    for (;;) {
        while (a < s->n && o[a] != '<') a++;
        if (a + 1 >= s->n) return 0;
        if (egal(o + a, s->n - a, "<!--")) {
            for (a += 4; a + 2 < s->n && !(o[a] == '-' && o[a + 1] == '-' && o[a + 2] == '>'); a++) {}
            continue;
        }
        if (egal(o + a, s->n - a, "<![CDATA[")) {
            a += 9;
            continue;
        }
        if (o[a + 1] == '!' || o[a + 1] == '?') {
            int p = 0;                                   /* un DOCTYPE à déclarations entre crochets */
            while (a < s->n && (o[a] != '>' || p > 0)) {
                p += (o[a] == '[') - (o[a] == ']');
                a++;
            }
            continue;
        }
        break;
    }
    *d = ++a;
    while (a < s->n && !blanc(o[a]) && o[a] != '>' && (o[a] != '/' || a == *d)) a++;
    *f = a;
    for (; a < s->n && (q || o[a] != '>'); a++) {
        if (q) q = o[a] == q ? 0 : q;
        else if (o[a] == '"' || o[a] == '\'') q = o[a];
    }
    *fin = a;
    return a < s->n ? a + 1 : 0;
}

/* L'élément dont l'id est à cette place du fichier (jusqu'à un guillemet ou une parenthèse) ; rend après sa balise, 0 sans. */
static unsigned long nomme(const struct Svg *s, unsigned long place, unsigned long *d, unsigned long *f, unsigned long *fin)
{
    const unsigned char *o = s->o, *v;
    unsigned long p = 0, q = place;
    int n;
    while (q < s->n && o[q] != '"' && o[q] != '\'' && o[q] != ')' && o[q] != '>' && !blanc(o[q])) q++;
    if (q == place) return 0;
    while ((p = balise(s, p, d, f, fin)) != 0) {
        unsigned long k;
        if (o[*d] == '/' || (n = attribut(s, *f, *fin, "id", &v)) != (int)(q - place)) continue;
        for (k = 0; k < q - place && v[k] == o[place + k]; k++) {}
        if (k == q - place) return p;
    }
    return 0;
}

/* L'élément que cite href="#nom" (ou xlink:href). */
static unsigned long cite(const struct Svg *s, unsigned long a, unsigned long b, unsigned long *d, unsigned long *f, unsigned long *fin)
{
    const unsigned char *v;
    int n = attribut(s, a, b, "href", &v);
    if (n < 0) n = attribut(s, a, b, "xlink:href", &v);
    return n > 1 && v[0] == '#' ? nomme(s, (unsigned long)(v + 1 - s->o), d, f, fin) : 0;
}

/* ---- les dégradés ---- */
static long part_de(const struct Svg *s, unsigned long a, unsigned long b, const char *nom, long defaut, long tout)   /* en millièmes ; « 50% » : de tout */
{
    const unsigned char *v;
    int n = attribut(s, a, b, nom, &v), i = 0;
    long x;
    if (n <= 0 || !nombre(v, n, &i, &x)) return defaut;
    return i < n && v[i] == '%' ? (long)((Grand)x * tout / 100000) : x;
}

/* Les teintes du dégradé nommé à cette place, pour une forme de plan e->plan et de boîte bx0… ; rend 0 si elles ne se lisent pas. */
static int teintes_faire(struct Svg *s, const struct Etat *e, unsigned long place)
{
    struct Teintes *g = &s->teintes;
    const unsigned char *v;
    unsigned long d, f, fin, p = nomme(s, place, &d, &f, &fin), a, b;
    int n, k, nb = 0, boite = 1, i;
    long ps[SVG_ARRETS], x1, y1, x2, y2;
    unsigned char cs[SVG_ARRETS][4];
    struct Plan t = {65536L * 256, 0, 0, 65536L * 256, 0, 0};
    Grand ma, mb, mc, md, me, mf, det;
    if (!p) return 0;
    g->rond = mot_est(s->o + d, (int)(f - d), "radialGradient");
    if (!g->rond && !mot_est(s->o + d, (int)(f - d), "linearGradient")) return 0;
    a = f;
    b = fin;
    g->reflet = (n = attribut(s, a, b, "spreadMethod", &v)) > 2 ? v[2] == 'f' ? 1 : v[2] == 'p' ? 2 : 0 : 0;   /* reflect, repeat */
    if (b > a && s->o[b - 1] == '/') p = cite(s, a, b, &d, &f, &fin);   /* ses couleurs sont dans un autre */
    while (p && (p = balise(s, p, &d, &f, &fin)) != 0 && nb < SVG_ARRETS) {
        struct Etat z;
        if (s->o[d] == '/') {
            if (mot_est(s->o + d, (int)(f - d), "/stop")) continue;
            break;
        }
        if (!mot_est(s->o + d, (int)(f - d), "stop")) continue;
        z.fond = 0;
        z.op_fond = 256;
        if ((n = attribut(s, f, fin, "stop-color", &v)) > 0) couleur_lue(s->o, v, n, &z.fond);
        if ((n = attribut(s, f, fin, "stop-opacity", &v)) > 0) z.op_fond = opacite_lue(v, n, 256);
        if ((n = attribut(s, f, fin, "style", &v)) > 0)
            for (k = 0; k < n;) {
                int c = k, m;
                while (c < n && v[c] != ';') c++;
                while (k < c && blanc(v[k])) k++;
                for (m = k; m < c && v[m] != ':'; m++) {}
                if (m < c && mot_est(v + k, m - k, "stop-color")) couleur_lue(s->o, v + m + 1, c - m - 1, &z.fond);
                else if (m < c && mot_est(v + k, m - k, "stop-opacity")) z.op_fond = opacite_lue(v + m + 1, c - m - 1, 256);
                k = c + 1;
            }
        ps[nb] = part_de(s, f, fin, "offset", 0, 1000);
        if (ps[nb] < 0) ps[nb] = 0;
        if (ps[nb] > 1000) ps[nb] = 1000;
        if (nb && ps[nb] < ps[nb - 1]) ps[nb] = ps[nb - 1];
        if (z.fond == SANS) z.fond = z.op_fond = 0;
        cs[nb][0] = (unsigned char)(z.fond >> 16);
        cs[nb][1] = (unsigned char)(z.fond >> 8);
        cs[nb][2] = (unsigned char)z.fond;
        cs[nb++][3] = (unsigned char)(z.op_fond > 255 ? 255 : z.op_fond);
    }
    if (!nb) return 0;
    for (k = i = 0; k < 256; k++) {
        long t1 = k * 1000L / 255;
        while (i < nb && ps[i] <= t1) i++;
        for (n = 0; n < 4; n++) {
            if (!i) g->c[k][n] = cs[0][n];
            else if (i == nb) g->c[k][n] = cs[nb - 1][n];
            else g->c[k][n] = (unsigned char)(cs[i - 1][n] + (cs[i][n] - cs[i - 1][n]) * (t1 - ps[i - 1]) / (ps[i] - ps[i - 1]));
        }
    }
    if ((n = attribut(s, a, b, "gradientUnits", &v)) > 0) boite = v[0] != 'u';
    if ((n = attribut(s, a, b, "gradientTransform", &v)) > 0) t = lire_plan(v, n, t);
    /* m : de ses unités (en millièmes) vers la surface (256es) ; les mêmes échelles que struct Plan, sur 64 bits */
    {
        Grand pa, pb, pc, pd, pe, pf;
        if (boite) {
            if (s->bx1 <= s->bx0 || s->by1 <= s->by0) return 0;
            pa = (Grand)(s->bx1 - s->bx0) << 16, pb = pc = 0, pd = (Grand)(s->by1 - s->by0) << 16, pe = s->bx0, pf = s->by0;
        } else {
            pa = e->plan.a, pb = e->plan.b, pc = e->plan.c, pd = e->plan.d, pe = e->plan.e, pf = e->plan.f;
        }
        ma = (pa * (t.a >> 8) + pc * (t.b >> 8)) >> 16, mb = (pb * (t.a >> 8) + pd * (t.b >> 8)) >> 16;
        mc = (pa * (t.c >> 8) + pc * (t.d >> 8)) >> 16, md = (pb * (t.c >> 8) + pd * (t.d >> 8)) >> 16;
        me = pe + ((pa * t.e + pc * t.f) >> 24);         /* t.e : des 256es d'unité */
        mf = pf + ((pb * t.e + pd * t.f) >> 24);
    }
#define TROP(x) ((x) > 100000000000LL || (x) < -100000000000LL)
    if (TROP(ma) || TROP(mb) || TROP(mc) || TROP(md)) return 0;
#undef TROP
    det = (ma >> 8) * (md >> 8) - (mb >> 8) * (mc >> 8);
    if (!det) return 0;
    n = boite ? 1000 : 0;
    if (g->rond) {
        long r = part_de(s, a, b, "r", 500, n ? n : 100000);
        x1 = part_de(s, a, b, "cx", 500, n ? n : 100000);
        y1 = part_de(s, a, b, "cy", 500, n ? n : 100000);
        if (r <= 0) return 0;
        /* (u, v) = le point, dans ses unités, depuis le centre, sur le rayon : 256 teintes par rayon, en 65 536es */
        g->tx = md * 65536000 / det * 255 * 256 / r;
        g->ty = -mc * 65536000 / det * 255 * 256 / r;
        g->ux = -mb * 65536000 / det * 255 * 256 / r;
        g->uy = ma * 65536000 / det * 255 * 256 / r;
        g->t0 = -(Grand)x1 * 255 * 65536 / r;
        g->u0 = -(Grand)y1 * 255 * 65536 / r;
    } else {
        Grand dx, dy, dd, gx, gy;
        x1 = part_de(s, a, b, "x1", 0, n ? n : 100000);
        y1 = part_de(s, a, b, "y1", 0, n ? n : 100000);
        x2 = part_de(s, a, b, "x2", n ? n : 100000, n ? n : 100000);
        y2 = part_de(s, a, b, "y2", 0, n ? n : 100000);
        dx = x2 - x1;
        dy = y2 - y1;
        dd = dx * dx + dy * dy;
        if (!dd) return 0;
        gx = (md * dx - mb * dy) * 1000 / det;           /* par 256e de pixel, en millièmes² */
        gy = (-mc * dx + ma * dy) * 1000 / det;
        g->tx = gx * 256 * 255 * 256 / (dd / 256 ? dd / 256 : 1);
        g->ty = gy * 256 * 255 * 256 / (dd / 256 ? dd / 256 : 1);
        g->t0 = -(x1 * dx + y1 * dy) * 255 * 256 / (dd / 256 ? dd / 256 : 1);
        g->u0 = g->ux = g->uy = 0;
    }
    /* au milieu du premier pixel */
    g->t0 += g->tx / 2 + g->ty / 2 - (g->tx * me + g->ty * mf) / 256;
    g->u0 += g->ux / 2 + g->uy / 2 - (g->ux * me + g->uy * mf) / 256;
    return 1;
}

static const unsigned char *teinte(const struct Teintes *g, Grand t, Grand u)
{
    long k;
    if (g->rond) t = racine((t >> 8) * (t >> 8) + (u >> 8) * (u >> 8)) * (Grand)256;
    t >>= 16;
    k = (long)(t > 1000000 ? 1000000 : t < -1000000 ? -1000000 : t);
    if (g->reflet && (k < 0 || k > 255)) {
        int tour = (int)(k >> 8) & 1;
        k &= 255;
        if (tour && g->reflet == 1) k = 255 - k;
    }
    return g->c[k < 0 ? 0 : k > 255 ? 255 : k];
}

/* ---- les formes ---- */
static void peindre(struct Svg *s, const struct Etat *e, long couleur, int op, int pair)
{
    int x, y, degrade = couleur >= URL && teintes_faire(s, e, (unsigned long)(couleur - URL));
    if (couleur >= URL && !degrade) couleur = 0x808080;
    if (pair) contour_rendre_pair(&s->contour, s->parts, s->l);
    else contour_rendre(&s->contour, s->parts, s->l);
    for (y = 0; y < s->h; y++) {
        const unsigned char *p = s->parts + (long)y * s->l;
        unsigned char *d = s->rvb + y * s->pas, *m = s->masque + (long)y * s->l;
        Grand t = degrade ? s->teintes.t0 + s->teintes.ty * y : 0, u = degrade ? s->teintes.u0 + s->teintes.uy * y : 0;
        for (x = 0; x < s->l; x++, d += 3) {
            int a = p[x], k;
            if (!a) {
                if (degrade) t += s->teintes.tx, u += s->teintes.ux;
                continue;
            }
            if (e->net) a = a >= 128 ? 255 : 0;
            if (degrade) {
                const unsigned char *q = teinte(&s->teintes, t, u);
                couleur = (long)q[0] << 16 | (long)q[1] << 8 | q[2];
                a = (a * q[3] + 127) / 255;
                t += s->teintes.tx, u += s->teintes.ux;
            }
            if (op < 256) a = a * op / 256;
            if (s->dans_masque) {                        /* sa clarté, là où il est peint */
                int v = (int)(((couleur >> 16 & 255) * 54 + (couleur >> 8 & 255) * 183 + (couleur & 255) * 19) >> 8);
                m[x] = (unsigned char)(m[x] + (v - m[x]) * a / 255);
                continue;
            }
            if (e->masque) a = (a * m[x] + 127) / 255;
            for (k = 0; a && k < 3; k++) {
                int v = (int)(couleur >> (16 - 8 * k)) & 255;
                d[k] = (unsigned char)(d[k] + ((v - d[k]) * a + (v >= d[k] ? 127 : -127)) / 255);
            }
        }
    }
}

static int forme(struct Svg *s, const unsigned char *nom, int n_nom, unsigned long a, unsigned long b)
{
    const unsigned char *v;
    int n, passe, i;
    struct Etat *e = &s->pile[s->niveau];
    for (passe = 0; passe < 2; passe++) {                /* l'intérieur, puis le trait */
        long c = passe ? e->trait : e->fond;
        if (c == SANS || e->cache) continue;
        contour_ouvrir(&s->contour, s->contour.cases, s->l, s->h);
        s->trace = passe;
        s->x = s->y = 0;
        s->ouvert = s->tire = 0;
        s->bx0 = s->by0 = 0x7FFFFFFFL;
        s->bx1 = s->by1 = -0x7FFFFFFFL;
        if (passe) {
            long x0, y0, x1, y1, w;
            placer(&e->plan, 0, 0, &x0, &y0);
            placer(&e->plan, 100000, 0, &x1, &y1);       /* l'épaisseur suit l'échelle en largeur */
            w = racine((Grand)(x1 - x0) * (x1 - x0) + (Grand)(y1 - y0) * (y1 - y0));
            s->demi = (long)((Grand)w * e->epaisseur / 200000);
            if (s->demi <= 0) continue;
        }
        if (mot_est(nom, n_nom, "path")) {
            if ((n = attribut(s, a, b, "d", &v)) <= 0) return 0;
            chemin(s, v, n);
        } else if (mot_est(nom, n_nom, "rect")) {
            long x = longueur_sur(s, a, b, "x", 0, s->vue_l), y = longueur_sur(s, a, b, "y", 0, s->vue_h), l = longueur_sur(s, a, b, "width", -1, s->vue_l);
            long h = longueur_sur(s, a, b, "height", -1, s->vue_h), rx = longueur(s, a, b, "rx", -1), ry = longueur(s, a, b, "ry", -1);
            if (l <= 0 || h <= 0) return 0;
            if (rx < 0) rx = ry < 0 ? 0 : ry;
            if (ry < 0) ry = rx;
            if (rx > l / 2) rx = l / 2;
            if (ry > h / 2) ry = h / 2;
            commencer(s, x + rx, y);
            vers(s, x + l - rx, y);
            if (rx) arc(s, rx, ry, 0, 0, 1, x + l, y + ry);
            vers(s, x + l, y + h - ry);
            if (rx) arc(s, rx, ry, 0, 0, 1, x + l - rx, y + h);
            vers(s, x + rx, y + h);
            if (rx) arc(s, rx, ry, 0, 0, 1, x, y + h - ry);
            vers(s, x, y + ry);
            if (rx) arc(s, rx, ry, 0, 0, 1, x + rx, y);
            clore(s, 1);
            s->ouvert = 0;
        } else if (mot_est(nom, n_nom, "circle") || mot_est(nom, n_nom, "ellipse")) {
            long r = longueur(s, a, b, "r", 0);
            ellipse(s, longueur_sur(s, a, b, "cx", 0, s->vue_l), longueur_sur(s, a, b, "cy", 0, s->vue_h), longueur(s, a, b, "rx", r), longueur(s, a, b, "ry", r));
            s->ouvert = 0;
        } else if (mot_est(nom, n_nom, "line")) {
            commencer(s, longueur_sur(s, a, b, "x1", 0, s->vue_l), longueur_sur(s, a, b, "y1", 0, s->vue_h));
            vers(s, longueur_sur(s, a, b, "x2", 0, s->vue_l), longueur_sur(s, a, b, "y2", 0, s->vue_h));
        } else {                                         /* polygon, polyline */
            long x, y;
            if ((n = attribut(s, a, b, "points", &v)) <= 0) return 0;
            for (i = 0; nombre(v, n, &i, &x) && nombre(v, n, &i, &y);) {
                if (s->ouvert) vers(s, x, y);
                else commencer(s, x, y);
            }
            if (mot_est(nom, n_nom, "polygon")) {
                clore(s, 1);
                s->ouvert = 0;
            }
        }
        clore(s, 0);
        peindre(s, e, c, (int)((long)e->op * (passe ? e->op_trait : e->op_fond) / 256), !passe && e->pair);
    }
    return 1;
}

static int est_forme(const unsigned char *nom, int n)
{
    return mot_est(nom, n, "path") || mot_est(nom, n, "rect") || mot_est(nom, n, "circle") || mot_est(nom, n, "ellipse") || mot_est(nom, n, "polygon") ||
           mot_est(nom, n, "polyline") || mot_est(nom, n, "line");
}

static void masque_faire(struct Svg *s, struct Etat *e, unsigned long a, unsigned long b);

/* Une forme, ou celle qu'un <use> cite, dans un état de plus sur la pile. */
static void element(struct Svg *s, const unsigned char *nom, int nn, unsigned long f, unsigned long fin)
{
    struct Etat *e;
    s->pile[s->niveau + 1] = s->pile[s->niveau];
    e = &s->pile[++s->niveau];
    styler(s, e, nom, nn, f, fin);
    if (!s->dans_masque) masque_faire(s, e, f, fin);
    if (mot_est(nom, nn, "use")) {
        unsigned long d, g, h;
        long x = longueur(s, f, fin, "x", 0), y = longueur(s, f, fin, "y", 0), X, Y;
        placer(&e->plan, x, y, &X, &Y);
        e->plan.e = X;
        e->plan.f = Y;
        if (cite(s, f, fin, &d, &g, &h) && est_forme(s->o + d, (int)(g - d > 40 ? 40 : g - d))) {
            styler(s, e, s->o + d, (int)(g - d), g, h);
            forme(s, s->o + d, (int)(g - d), g, h);
        }
    } else {
        forme(s, nom, nn, f, fin);
    }
    s->niveau--;
}

/* mask="url(#nom)" : ses formes, peintes en clarté dans s->masque ; e->masque dit qu'il vaut. */
static void masque_faire(struct Svg *s, struct Etat *e, unsigned long a, unsigned long b)
{
    const unsigned char *v;
    unsigned long d, f, fin, p, i;
    int n = attribut(s, a, b, "mask", &v), k = 4;
    struct Etat garde;
    if (n < 6 || !egal(v, (unsigned long)n, "url(")) return;
    while (k < n && (v[k] == '#' || v[k] == '"' || v[k] == '\'')) k++;
    if (!(p = nomme(s, (unsigned long)(v + k - s->o), &d, &f, &fin)) || !mot_est(s->o + d, (int)(f - d), "mask") || s->niveau + 2 >= SVG_NIVEAUX) return;
    for (i = 0; i < (unsigned long)s->l * (unsigned long)s->h; i++) s->masque[i] = 0;
    garde = *e;
    *e = s->pile[0];                                     /* ses formes n'héritent que de lui */
    e->plan = garde.plan;
    styler(s, e, s->o + d, (int)(f - d), f, fin);
    s->dans_masque = 1;
    while ((p = balise(s, p, &d, &f, &fin)) != 0) {
        const unsigned char *nom = s->o + d;
        int nn = (int)(f - d > 40 ? 40 : f - d);
        if (mot_est(nom, nn, "/mask")) break;
        if (est_forme(nom, nn) || mot_est(nom, nn, "use")) element(s, nom, nn, f, fin);
    }
    s->dans_masque = 0;
    *e = garde;
    e->masque = 1;
}

/* ---- le fichier ---- */
int svg_signature(const unsigned char *o, unsigned long n)
{
    struct Svg s;
    unsigned long d, f, fin, i = 0;
    if (n >= 3 && o[0] == 0xEF && o[1] == 0xBB && o[2] == 0xBF) i = 3;
    while (i < n && blanc(o[i])) i++;
    if (i >= n || o[i] != '<') return 0;
    s.o = o;
    s.n = n;
    d = f = 0;
    if (!balise(&s, i, &d, &f, &fin) && f <= d) return 0;
    return f - d == 3 && egal(o + d, n - d, "svg");
}

/* La balise <svg> ouvrante : ses attributs [*a, *b[ ; rend après elle, 0 sans. */
static unsigned long racine_svg(struct Svg *s, unsigned long *a, unsigned long *b)
{
    unsigned long d, f, fin, p = 0;
    while ((p = balise(s, p, &d, &f, &fin)) != 0)
        if (f - d == 3 && egal(s->o + d, s->n - d, "svg")) {
            *a = f;
            *b = fin;
            return p;
        }
    return 0;
}

static int cadre(const struct Svg *s, unsigned long a, unsigned long b, long *v)
{
    const unsigned char *t;
    int n = attribut(s, a, b, "viewBox", &t), i = 0, k = 0;
    while (n > 0 && k < 4 && nombre(t, n, &i, &v[k])) k++;
    return k == 4 && v[2] > 0 && v[3] > 0;
}

int svg_dimensions(const unsigned char *o, unsigned long n, int *largeur, int *hauteur)
{
    struct Svg s;
    unsigned long a, b;
    long v[4], l, h;
    int vb, rien;
    s.o = o;
    s.n = n;
    if (!racine_svg(&s, &a, &b)) return 0;
    vb = cadre(&s, a, b, v);
    l = longueur(&s, a, b, "width", 0);
    h = longueur(&s, a, b, "height", 0);
    rien = vb && l <= 0 && h <= 0;
    if (l <= 0 && h > 0 && vb) l = (long)((Grand)h * v[2] / v[3]);
    else if (h <= 0 && l > 0 && vb) h = (long)((Grand)l * v[3] / v[2]);
    if (l <= 0) l = vb ? v[2] : 300000;
    if (h <= 0) h = vb ? v[3] : 150000;
    *largeur = (int)((l + 500) / 1000);
    *hauteur = (int)((h + 500) / 1000);
    if (*largeur < 1) *largeur = 1;
    if (*hauteur < 1) *hauteur = 1;
    return *largeur <= 16000 && *hauteur <= 16000 ? 1 + rien : 0;
}

int svg_proportions(const unsigned char *o, unsigned long n, int *largeur, int *hauteur)
{
    struct Svg s;
    unsigned long a, b;
    long v[4];
    s.o = o;
    s.n = n;
    if (!racine_svg(&s, &a, &b) || !cadre(&s, a, b, v) || v[2] <= 0 || v[3] <= 0) return 0;
    *largeur = v[2] >= v[3] ? 16000 : (int)(((Grand)v[2] * 16000 + v[3] / 2) / v[3]);
    *hauteur = v[3] >= v[2] ? 16000 : (int)(((Grand)v[3] * 16000 + v[2] / 2) / v[2]);
    return *largeur > 0 && *hauteur > 0;
}

unsigned long svg_travail(int l, int h)
{
    return ((sizeof(struct Svg) + 7) & ~7UL) + CONTOUR_CASES(l, h) * sizeof(struct ContourCase) + 2UL * (unsigned long)l * (unsigned long)h;
}

int svg_dessiner(const unsigned char *o, unsigned long n, int l, int h, const unsigned char *fond, void *travail, unsigned char *rvb,
                 long pas)
{
    struct Svg *s = (struct Svg *)travail;
    unsigned long a, b, p, d, f, fin;
    long v[4], ech;
    int x, y, saute = 0, vb;
    struct Etat *e;
    s->o = o;
    s->n = n;
    s->l = l;
    s->h = h;
    s->rvb = rvb;
    s->pas = pas;
    s->niveau = s->nb_regles = s->trop = 0;
    s->contour.cases = (struct ContourCase *)((unsigned char *)travail + ((sizeof(struct Svg) + 7) & ~7UL));
    s->parts = (unsigned char *)(s->contour.cases + CONTOUR_CASES(l, h));
    s->masque = s->parts + (long)l * h;
    s->dans_masque = 0;
    for (y = 0; y < h; y++)
        for (x = 0; x < l; x++) {
            unsigned char *q = rvb + y * pas + x * 3;
            q[0] = fond[0], q[1] = fond[1], q[2] = fond[2];
        }
    if (!(p = racine_svg(s, &a, &b))) return 0;
    vb = cadre(s, a, b, v);
    if (!vb) {
        v[0] = v[1] = 0;
        v[2] = longueur(s, a, b, "width", 300000);
        v[3] = longueur(s, a, b, "height", 150000);
        if (v[2] <= 0 || v[3] <= 0) return 0;
    }
    s->vue_l = v[2];
    s->vue_h = v[3];
    /* L'échelle, en 256es de pixel par unité, en 16.16 : la plus petite des deux, l'image au milieu. */
    {
        Grand u = (Grand)l * 256 * 1000 * 65536 / v[2], w = (Grand)h * 256 * 1000 * 65536 / v[3];
        ech = (long)(u < w ? u : w);
        if (ech > 0x3FFFFFFFL) ech = 0x3FFFFFFFL;
    }
    e = &s->pile[0];
    e->plan.a = e->plan.d = ech;
    e->plan.b = e->plan.c = 0;
    e->plan.e = (long)(((Grand)l * 256 * 65536 - (Grand)ech * v[2] / 1000) / 2 / 65536 - (((Grand)ech * v[0] / 1000) >> 16));
    e->plan.f = (long)(((Grand)h * 256 * 65536 - (Grand)ech * v[3] / 1000) / 2 / 65536 - (((Grand)ech * v[1] / 1000) >> 16));
    e->fond = 0;
    e->trait = SANS;
    e->epaisseur = 1000;
    e->bout = e->pair = e->cache = e->net = e->masque = 0;
    e->op = e->op_fond = e->op_trait = 256;
    styler(s, e, (const unsigned char *)"svg", 3, a, b);
    while ((p = balise(s, p, &d, &f, &fin)) != 0) {
        const unsigned char *nom = o + d;
        int nn = (int)(f - d > 40 ? 40 : f - d), seule = fin > f && o[fin - 1] == '/';
        if (nom[0] == '/') {                             /* une fermante */
            if (mot_est(nom, nn, "/svg") && !saute) break;
            if (saute) {
                if (mot_est(nom, nn, "/defs") || mot_est(nom, nn, "/clipPath") || mot_est(nom, nn, "/mask") ||
                    mot_est(nom, nn, "/symbol") || mot_est(nom, nn, "/pattern") || mot_est(nom, nn, "/marker"))
                    saute--;
            } else if (mot_est(nom, nn, "/g")) {
                if (s->trop) s->trop--;
                else if (s->niveau) s->niveau--;
            }
            continue;
        }
        if (mot_est(nom, nn, "style") && !seule) {
            for (d = p; p < n && !egal(o + p, n - p, "</style"); p++) {}
            regles_lire(s, d, p);
            continue;
        }
        if (mot_est(nom, nn, "defs") || mot_est(nom, nn, "clipPath") || mot_est(nom, nn, "mask") || mot_est(nom, nn, "symbol") ||
            mot_est(nom, nn, "pattern") || mot_est(nom, nn, "marker")) {
            if (!seule) saute++;
            continue;
        }
        if (saute) continue;
        if (mot_est(nom, nn, "g") || mot_est(nom, nn, "use") || est_forme(nom, nn)) {
            int groupe = nn == 1;
            if (groupe && seule) continue;
            if (s->niveau + 2 >= SVG_NIVEAUX) {
                s->trop += groupe;
                continue;
            }
            if (!groupe) {
                element(s, nom, nn, f, fin);
                continue;
            }
            s->pile[s->niveau + 1] = s->pile[s->niveau];
            s->niveau++;
            styler(s, &s->pile[s->niveau], nom, nn, f, fin);
            masque_faire(s, &s->pile[s->niveau], f, fin);
        }
    }
    return 1;
}
