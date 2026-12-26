/* woff2.c : voir woff2.h (sonde S170) ; le format est celui du W3C, « WOFF File Format 2.0 ». */
#include "woff2.h"
#include "brotli.h"

#define TABLES 40
enum { T_CMAP, T_HEAD, T_HHEA, T_HMTX, T_MAXP, T_OS2 = 6, T_GLYF = 10, T_LOCA, T_KERN = 19, T_GDEF = 26, T_GPOS, T_GSUB, T_AVAR = 39, T_FVAR = 47, T_GVAR, T_NOMMEE = 63, T_HVAR };
static const struct { unsigned char table; char nom[5]; } gardees[] = {   /* dans l'ordre d'un répertoire TrueType */
    {T_GDEF, "GDEF"}, {T_GPOS, "GPOS"}, {T_GSUB, "GSUB"}, {T_HVAR, "HVAR"}, {T_OS2, "OS/2"}, {T_AVAR, "avar"}, {T_CMAP, "cmap"}, {T_FVAR, "fvar"}, {T_GLYF, "glyf"}, {T_GVAR, "gvar"}, {T_HEAD, "head"}, {T_HHEA, "hhea"},
    {T_HMTX, "hmtx"}, {T_KERN, "kern"}, {T_LOCA, "loca"}, {T_MAXP, "maxp"}
};
#define GARDEES ((int)(sizeof(gardees) / sizeof(gardees[0])))

struct Entree { unsigned char table, change; unsigned long origine, n, place; };   /* n octets à cette place du flux déplié */
struct Repertoire { struct Entree t[TABLES]; int nb; unsigned long debut, compresse, total; };

struct Lu { const unsigned char *p, *fin; int faute; };  /* un des flux */

static int octet(struct Lu *l)
{
    if (l->p < l->fin) return *l->p++;
    l->faute = 1;
    return 0;
}
static unsigned u16(struct Lu *l) { unsigned a = (unsigned)octet(l); return a << 8 | (unsigned)octet(l); }
static unsigned long u32(struct Lu *l) { unsigned long a = u16(l); return a << 16 | u16(l); }

static unsigned long base128(struct Lu *l)
{
    unsigned long v = 0;
    int k, c;
    for (k = 0; k < 5; k++) {
        c = octet(l);
        if ((!k && c == 0x80) || v > 0x1FFFFFFUL) break;
        v = v << 7 | (unsigned long)(c & 127);
        if (!(c & 128)) return v;
    }
    l->faute = 1;
    return 0;
}

static unsigned court(struct Lu *l)                      /* 255UInt16 */
{
    int c = octet(l);
    return c == 253 ? u16(l) : c == 255 ? (unsigned)octet(l) + 253 : c == 254 ? (unsigned)octet(l) + 506 : (unsigned)c;
}

static int repertoire(const unsigned char *d, unsigned long n, struct Repertoire *r)
{
    struct Lu l;
    unsigned long total = 0;
    int k;
    if (n < 48 || d[0] != 'w' || d[1] != 'O' || d[2] != 'F' || d[3] != '2') return 0;
    if (!((d[4] == 0 && d[5] == 1 && !d[6] && !d[7]) || (d[4] == 't' && d[5] == 'r'))) return 0;   /* ni CFF, ni collection */
    l.p = d + 12;
    l.fin = d + n;
    l.faute = 0;
    r->nb = (int)u16(&l);
    if (r->nb < 1 || r->nb > TABLES) return 0;
    l.p = d + 20;
    r->compresse = u32(&l);
    l.p = d + 48;
    for (k = 0; k < r->nb; k++) {
        struct Entree *e = &r->t[k];
        int f = octet(&l), version = f >> 6;
        e->table = (unsigned char)(f & 63);
        if (e->table == T_NOMMEE && u32(&l) == 0x48564152UL) e->table = T_HVAR;
        e->origine = e->n = base128(&l);
        e->change = (unsigned char)(e->table == T_GLYF || e->table == T_LOCA ? version != 3 : version != 0);
        if (e->change) e->n = base128(&l);
        e->place = total;
        total += e->n;
        if (l.faute || e->origine > 4000000UL || total > 6000000UL) return 0;
    }
    r->total = total;
    r->debut = (unsigned long)(l.p - d);
    return r->compresse <= n - r->debut;
}

static const struct Entree *entree(const struct Repertoire *r, int table)
{
    int k;
    for (k = 0; k < r->nb; k++) if (r->t[k].table == table) return &r->t[k];
    return 0;
}

unsigned long woff2_taille(const unsigned char *d, unsigned long n)
{
    struct Repertoire r;
    unsigned long t = 12 + 16UL * (unsigned long)GARDEES;
    int k;
    if (!repertoire(d, n, &r) || !entree(&r, T_GLYF) || !entree(&r, T_LOCA)) return 0;
    for (k = 0; k < GARDEES; k++) {
        const struct Entree *e = entree(&r, gardees[k].table);
        if (e) t += (e->table == T_GLYF ? e->origine + e->origine / 4 + 1024 : e->table == T_LOCA ? 2 * e->origine : e->origine) + 4;
    }
    return t;
}

unsigned long woff2_travail(const unsigned char *d, unsigned long n)
{
    struct Repertoire r;
    return repertoire(d, n, &r) ? ((r.total + 15) & ~7UL) + BROTLI_TRAVAIL : 0;
}

struct Ecrit { unsigned char *d; unsigned long n, max; int faute; };

static void mettre(struct Ecrit *s, unsigned v)
{
    if (s->n < s->max) s->d[s->n++] = (unsigned char)v;
    else s->faute = 1;
}
static void mettre16(struct Ecrit *s, unsigned v) { mettre(s, v >> 8 & 255), mettre(s, v & 255); }
static void mettre32(struct Ecrit *s, unsigned long v) { mettre16(s, (unsigned)(v >> 16) & 0xFFFF), mettre16(s, (unsigned)v & 0xFFFF); }
static void recopier(struct Ecrit *s, struct Lu *l, unsigned long n) { while (n-- && !l->faute && !s->faute) mettre(s, (unsigned)octet(l)); }

/* Le déplacement d'un point : son drapeau, puis un à quatre octets. */
static void triplet(int f, struct Lu *g, int *dx, int *dy)
{
    int a = octet(g), b = f < 84 ? 0 : octet(g), c, x, y;
    if (f < 10) x = 0, y = ((f & 14) << 7) + a;
    else if (f < 20) x = (((f - 10) & 14) << 7) + a, y = 0;
    else if (f < 84) x = 1 + ((f - 20) & 0x30) + (a >> 4), y = 1 + (((f - 20) & 12) << 2) + (a & 15);
    else if (f < 120) x = 1 + (((f - 84) / 12) << 8) + a, y = 1 + ((((f - 84) % 12) >> 2) << 8) + b;
    else if (f < 124) c = octet(g), x = (a << 4) + (b >> 4), y = ((b & 15) << 8) + c;
    else c = octet(g), x = (a << 8) + b, y = (c << 8) + octet(g);
    *dx = f & 1 ? x : -x;
    *dy = (f < 10 ? f : f >> 1) & 1 ? y : -y;
}

static int court_ou_nul(int v) { return !v ? 0 : v > -256 && v < 256 ? 1 : 2; }

/* Un glyphe simple : trois lectures des mêmes points, pour les drapeaux, les abscisses et les ordonnées. */
static void simple(struct Ecrit *s, int contours, struct Lu *points, struct Lu *drapeaux, struct Lu *glyphes, struct Lu *boites, int boite)
{
    unsigned long entete = s->n, total = 0, i;
    int k, tour, x = 0, y = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0, dx, dy;
    struct Lu f0 = *drapeaux, g0 = *glyphes, f, g;
    mettre16(s, (unsigned)contours);
    for (k = 0; k < 4; k++) mettre16(s, 0);
    for (k = 0; k < contours; k++) {
        total += court(points);
        if (!total || total > 65535 || points->faute) {
            s->faute = 1;
            return;
        }
        mettre16(s, (unsigned)total - 1);
    }
    mettre16(s, 0);                                      /* pas d'instructions */
    for (tour = 0; tour < 3; tour++) {
        int avant = -1, fois = 0;
        f = f0;
        g = g0;
        for (i = 0; i < total && !f.faute && !g.faute && !s->faute; i++) {
            int o = octet(&f), cx, cy;
            triplet(o & 127, &g, &dx, &dy);
            cx = court_ou_nul(dx);
            cy = court_ou_nul(dy);
            if (!tour) {
                int v = (o & 128 ? 0 : 1) | (cx == 1 ? 2 | (dx > 0 ? 16 : 0) : cx ? 0 : 16) | (cy == 1 ? 4 | (dy > 0 ? 32 : 0) : cy ? 0 : 32);
                x += dx;
                y += dy;
                if (!i || x < x0) x0 = x;
                if (!i || x > x1) x1 = x;
                if (!i || y < y0) y0 = y;
                if (!i || y > y1) y1 = y;
                if (v == avant && fois && fois < 255) s->d[s->n - 1] = (unsigned char)++fois;
                else if (v == avant && !fois) s->d[s->n - 1] |= 8, mettre(s, 1), fois = 1;
                else mettre(s, (unsigned)v), avant = v, fois = 0;
            } else {
                int v = tour == 1 ? dx : dy, c = tour == 1 ? cx : cy;
                if (c == 1) mettre(s, (unsigned)(v < 0 ? -v : v));
                else if (c) mettre16(s, (unsigned)v & 0xFFFF);
            }
        }
    }
    if (f.faute || g.faute) s->faute = 1;
    *drapeaux = f;
    *glyphes = g;
    court(glyphes);                                      /* la longueur de ses instructions, qui restent dans leur flux */
    if (s->faute) return;
    i = s->n;
    s->n = entete + 2;
    if (boite) recopier(s, boites, 8);
    else mettre16(s, (unsigned)x0 & 0xFFFF), mettre16(s, (unsigned)y0 & 0xFFFF), mettre16(s, (unsigned)x1 & 0xFFFF), mettre16(s, (unsigned)y1 & 0xFFFF);
    s->n = i;
}

static void compose(struct Ecrit *s, struct Lu *c, struct Lu *glyphes, struct Lu *boites)
{
    unsigned f;
    int instructions = 0;
    mettre16(s, 0xFFFF);
    recopier(s, boites, 8);
    do {
        f = u16(c);
        instructions |= f & 0x100;
        mettre16(s, f & ~0x100u);
        recopier(s, c, 2 + (f & 1 ? 4 : 2) + (f & 8 ? 2 : f & 0x40 ? 4 : f & 0x80 ? 8 : 0));
        if (c->faute) s->faute = 1;
    } while (!s->faute && (f & 0x20));
    if (instructions) court(glyphes);
}

/* glyf dans s ; loca, en adresses longues, dans loca. Rend le nombre de glyphes, 0 si la table est abîmée. */
static unsigned contours(struct Lu l, struct Ecrit *s, struct Ecrit *loca)
{
    struct Lu q[7];                                      /* contours, points, drapeaux, glyphes, composés, boîtes, instructions */
    const unsigned char *bits, *p;
    unsigned nb, g;
    int k;
    u32(&l);
    nb = u16(&l);
    u16(&l);
    p = l.p + 28;
    if (l.fin - l.p < 28) return 0;
    for (k = 0; k < 7; k++) {
        unsigned long n = u32(&l);
        if (n > (unsigned long)(l.fin - p)) return 0;
        q[k].p = p;
        q[k].fin = p += n;
        q[k].faute = 0;
    }
    bits = q[5].p;                                       /* un bit par glyphe : sa boîte est dite */
    if ((unsigned long)(q[5].fin - bits) < (nb + 31UL) / 32 * 4) return 0;
    q[5].p += (nb + 31UL) / 32 * 4;
    for (g = 0; g < nb; g++) {
        unsigned c = u16(&q[0]);
        int boite = bits[g >> 3] >> (7 - (g & 7)) & 1;
        mettre32(loca, s->n);
        if (c == 0xFFFF) compose(s, &q[4], &q[3], &q[5]);
        else if (c) simple(s, (int)c, &q[1], &q[2], &q[3], &q[5], boite);
        if (s->faute || q[0].faute || q[3].faute || q[5].faute) return 0;
    }
    mettre32(loca, s->n);
    return loca->faute ? 0 : nb;
}

int woff2_lire(const unsigned char *d, unsigned long n, unsigned char *sortie, unsigned long taille, const unsigned char *mots, void *travail)
{
    struct Repertoire r;
    unsigned char *t = (unsigned char *)travail;
    const struct Entree *eg, *el;
    unsigned long m, pos, i;
    int k, nb = 0, e, place = 0;
    if (!repertoire(d, n, &r) || woff2_taille(d, n) > taille) return 0;
    m = r.total;
    e = brotli_lire(d + r.debut, r.compresse, t, &m, mots, t + ((r.total + 15) & ~7UL), BROTLI_TRAVAIL);
    if (e == BROTLI_DICTIONNAIRE) return -1;
    if (e || m != r.total) return 0;
    eg = entree(&r, T_GLYF);
    el = entree(&r, T_LOCA);
    if (!eg || !el || eg->change != el->change) return 0;
    for (k = 0; k < GARDEES; k++) nb += entree(&r, gardees[k].table) != 0;
    pos = 12 + 16UL * (unsigned long)nb;
    if (pos > taille) return 0;
    for (i = 0; i < pos; i++) sortie[i] = 0;
    sortie[1] = 1;
    sortie[5] = (unsigned char)nb;
    for (k = 0; k < GARDEES; k++) {
        const struct Entree *x = entree(&r, gardees[k].table);
        unsigned char *q = sortie + 12 + 16 * place;
        struct Ecrit s, o;
        struct Lu l;
        if (!x) continue;
        l.p = t + x->place;
        l.fin = l.p + x->n;
        l.faute = 0;
        s.d = sortie + pos;
        s.n = 0;
        s.max = taille - pos;
        s.faute = 0;
        if (x->table == T_LOCA && x->change) {           /* faite avec glyf */
            place++;
            continue;
        }
        if (x->table == T_GLYF && x->change) {
            unsigned long nl = 2 * el->origine;          /* loca d'abord : sa taille est connue */
            int z, avant = 0;
            if (nl > s.max) return 0;
            o = s;
            o.max = nl;
            s.d += nl;
            s.max -= nl;
            if (!contours(l, &s, &o)) return 0;
            for (z = 0; z < GARDEES && gardees[z].table != T_LOCA; z++) avant += entree(&r, gardees[z].table) != 0;
            q = sortie + 12 + 16 * avant;                /* son entrée, à sa place dans le répertoire */
            for (z = 0; z < 4; z++) q[z] = "loca"[z];
            for (z = 0; z < 4; z++) q[8 + z] = (unsigned char)(pos >> (24 - 8 * z)), q[12 + z] = (unsigned char)(o.n >> (24 - 8 * z));
            pos += nl;
            q = sortie + 12 + 16 * place;
        } else if (x->table == T_HMTX && x->change) {    /* les avances seules : le décalage à gauche est celui du contour */
            const struct Entree *h = entree(&r, T_HHEA);
            unsigned nh = h && h->n >= 36 ? (unsigned)t[h->place + 34] << 8 | t[h->place + 35] : 0;
            octet(&l);
            while (nh--) mettre16(&s, u16(&l)), mettre16(&s, 0);
            if (l.faute) return 0;
        } else {
            if (x->change) return 0;
            recopier(&s, &l, x->n);
        }
        if (s.faute) return 0;
        if (x->table == T_HEAD && eg->change) {          /* des adresses longues */
            if (s.n < 54) return 0;
            s.d[50] = 0;
            s.d[51] = 1;
        }
        for (e = 0; e < 4; e++) q[e] = (unsigned char)gardees[k].nom[e];
        for (e = 0; e < 4; e++) q[8 + e] = (unsigned char)(pos >> (24 - 8 * e)), q[12 + e] = (unsigned char)(s.n >> (24 - 8 * e));
        pos += (s.n + 3) & ~3UL;
        place++;
        if (pos > taille) pos = taille;
    }
    return 1;
}
