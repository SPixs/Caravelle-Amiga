/* truetype.c : voir truetype.h (RF85, sonde S159). */
#include "truetype.h"
#include "inflate.h"

static unsigned u16(const struct Tt *t, unsigned long o)
{
    return o + 2 <= t->n ? (unsigned)t->d[o] << 8 | t->d[o + 1] : 0;
}

static int s16(const struct Tt *t, unsigned long o)
{
    int v = (int)u16(t, o);
    return v >= 32768 ? v - 65536 : v;
}

static unsigned long u32(const struct Tt *t, unsigned long o)
{
    return (unsigned long)u16(t, o) << 16 | u16(t, o + 2);
}

/* La table de ce nom : sa place, sa longueur dans *n (ramenée au fichier) ; 0 sans. */
static unsigned long table(const struct Tt *t, const char *nom, unsigned long *n)
{
    unsigned k, nb = u16(t, 4);
    for (k = 0; k < nb && 12 + 16UL * k + 16 <= t->n; k++) {
        unsigned long e = 12 + 16UL * k, o, l;
        if (t->d[e] != (unsigned char)nom[0] || t->d[e + 1] != (unsigned char)nom[1] || t->d[e + 2] != (unsigned char)nom[2] ||
            t->d[e + 3] != (unsigned char)nom[3])
            continue;
        o = u32(t, e + 8);
        l = u32(t, e + 12);
        if (o >= t->n) return 0;
        if (n) *n = l > t->n - o ? t->n - o : l;
        return o;
    }
    return 0;
}

/* --- GPOS, la fonction « kern » : des paires de glyphes (format 1), ou de classes de glyphes (format 2) ; parfois aussi l'espacement de chaque glyphe --- */

#define SOUS_TABLES 48               /* d'une liste, au plus : une police abîmée en annonce des milliers */
static unsigned sous_tables(const struct Tt *t, unsigned long liste) { unsigned n = u16(t, liste + 4); return n < SOUS_TABLES ? n : SOUS_TABLES; }

static unsigned long sous_table(const struct Tt *t, unsigned long o, unsigned genre)   /* d'une liste ; à travers une « extension » (genre 9) */
{
    return genre != 9 ? o : u16(t, o + 2) <= 2 ? o + u32(t, o + 4) : 0;
}

static void paires_chercher(struct Tt *t)
{
    unsigned long g = table(t, "GPOS", 0), scripts, fonctions, listes, l = 0;
    unsigned k, i, nb;
    t->nb_paires = 0;
    t->seule = 0;
    if (!g) return;
    scripts = g + u16(t, g + 4);
    fonctions = g + u16(t, g + 6);
    listes = g + u16(t, g + 8);
    for (nb = u16(t, scripts), k = 0; k < nb && k < 200; k++) {   /* l'écriture latine ; sinon celle par défaut */
        unsigned long nom = u32(t, scripts + 2 + 6UL * k), o = scripts + u16(t, scripts + 6 + 6UL * k);
        if (nom != 0x6C61746EUL && (nom != 0x44464C54UL || l)) continue;
        if (u16(t, o)) l = o + u16(t, o);
        if (nom == 0x6C61746EUL && l) break;
    }
    if (!l) return;
    for (nb = u16(t, l + 4), k = 0; k < nb && k < 200; k++) {
        unsigned n = u16(t, l + 6 + 2UL * k);
        unsigned long f = fonctions + 2 + 6UL * n;
        if (n >= u16(t, fonctions) || u32(t, f) != 0x6B65726EUL) continue;
        f = fonctions + u16(t, f + 4);
        for (i = 0; i < u16(t, f + 2) && i < 32 && t->nb_paires < TT_PAIRES; i++) {
            unsigned long o = listes + u16(t, listes + 2 + 2UL * u16(t, f + 4 + 2UL * i));
            unsigned genre = u16(t, o);
            if (genre == 9) genre = u16(t, o + u16(t, o + 6) + 2);
            if (genre == 2) t->paires[t->nb_paires++] = o;
            else if (genre == 1) t->seule = o;
        }
    }
}

static int couvert(const struct Tt *t, unsigned long o, unsigned g)      /* son rang dans cette couverture, -1 hors d'elle */
{
    unsigned a = 0, b = u16(t, o + 2), nb = b, plages = u16(t, o) == 2, pas = plages ? 6 : 2;
    while (a < b) {
        unsigned m = (a + b) / 2;
        if (u16(t, o + 4 + (unsigned long)pas * m + (plages ? 2 : 0)) < g) a = m + 1;
        else b = m;
    }
    o += 4 + (unsigned long)pas * a;
    if (a == nb || u16(t, o) > g || (!plages && u16(t, o) != g)) return -1;
    return plages ? (int)(u16(t, o + 4) + g - u16(t, o)) : (int)a;
}

static unsigned mots_de(unsigned format) { unsigned n = 0; for (format &= 255; format; format >>= 1) n += format & 1; return n; }

static long avance_seule(const struct Tt *t, int g)
{
    unsigned k;
    for (k = 0; t->seule && k < sous_tables(t, t->seule); k++) {
        const unsigned long o = sous_table(t, t->seule + u16(t, t->seule + 6 + 2UL * k), u16(t, t->seule));
        const unsigned f = u16(t, o + 4);
        const int c = o ? couvert(t, o + u16(t, o + 2), (unsigned)g) : -1;
        if (c < 0) continue;
        return f & 4 ? s16(t, o + 2UL * mots_de(f & 3) + (u16(t, o) == 1 ? 6 : 8 + 2UL * mots_de(f) * (unsigned)c)) : 0;
    }
    return 0;
}

static unsigned classe(const struct Tt *t, unsigned long o, unsigned g)
{
    unsigned a = 0, b, nb;
    if (u16(t, o) == 1) return g >= u16(t, o + 2) && g - u16(t, o + 2) < u16(t, o + 4) ? u16(t, o + 6 + 2UL * (g - u16(t, o + 2))) : 0;
    for (nb = b = u16(t, o + 2); a < b;) {
        unsigned m = (a + b) / 2;
        if (u16(t, o + 6 + 6UL * m) < g) a = m + 1;
        else b = m;
    }
    return a < nb && u16(t, o + 4 + 6UL * a) <= g ? u16(t, o + 8 + 6UL * a) : 0;
}

static long paire_gpos(const struct Tt *t, unsigned gauche, unsigned droite)
{
    long somme = 0;
    int p;
    for (p = 0; p < t->nb_paires; p++) {
        const unsigned long l = t->paires[p];
        const unsigned genre = u16(t, l), nb = sous_tables(t, l);
        unsigned k;
        for (k = 0; k < nb; k++) {                       /* la première qui dit quelque chose de cette paire */
            const unsigned long o = sous_table(t, l + u16(t, l + 6 + 2UL * k), genre);
            const unsigned f1 = u16(t, o + 4), pas = 2 * (mots_de(f1) + mots_de(u16(t, o + 6))), avance = 2 * mots_de(f1 & 3);
            const int c = o ? couvert(t, o + u16(t, o + 2), gauche) : -1;
            if (c < 0) continue;
            if (u16(t, o) == 1) {
                const unsigned long e = o + u16(t, o + 10 + 2UL * (unsigned)c);
                unsigned a = 0, b = u16(t, e), n = b;
                while (a < b) {
                    unsigned m = (a + b) / 2;
                    if (u16(t, e + 2 + (unsigned long)(pas + 2) * m) < droite) a = m + 1;
                    else b = m;
                }
                if (a == n || u16(t, e + 2 + (unsigned long)(pas + 2) * a) != droite) continue;
                if (f1 & 4) somme += s16(t, e + 4 + (unsigned long)(pas + 2) * a + avance);
            } else {
                const unsigned c1 = classe(t, o + u16(t, o + 8), gauche), c2 = classe(t, o + u16(t, o + 10), droite), n2 = u16(t, o + 14);
                if (c1 >= u16(t, o + 12) || c2 >= n2) continue;
                if (f1 & 4) somme += s16(t, o + 16 + (unsigned long)pas * (n2 * c1 + c2) + avance);
            }
            break;
        }
    }
    return somme;
}

static int bord_plat(const struct Tt *t, unsigned long point, int bas);
static void trait_type(struct Tt *t);

int tt_ouvrir(struct Tt *t, const unsigned char *d, unsigned long n)
{
    unsigned long head, hhea, maxp, cmap;
    unsigned k, nb;
    int vu = 0;
    t->d = d;
    t->n = n;
    t->haut_x = t->haut_cap = 0;
    t->pas = 10;
    if (n < 12 || !((d[0] == 0 && d[1] == 1 && d[2] == 0 && d[3] == 0) || (d[0] == 't' && d[1] == 'r'))) return 0;
    head = table(t, "head", 0);
    hhea = table(t, "hhea", 0);
    maxp = table(t, "maxp", 0);
    cmap = table(t, "cmap", 0);
    t->loca = table(t, "loca", 0);
    t->glyf = table(t, "glyf", &t->n_glyf);
    t->hmtx = table(t, "hmtx", 0);
    t->kern = table(t, "kern", &t->n_kern);
    paires_chercher(t);
    if (!head || !hhea || !maxp || !cmap || !t->loca || !t->glyf || !t->hmtx) return 0;
    t->unites = (int)u16(t, head + 18);
    t->loca_long = u16(t, head + 50) != 0;
    t->nb = (int)u16(t, maxp + 4);
    t->nb_hm = (int)u16(t, hhea + 34);
    t->montee = s16(t, hhea + 4);
    t->descente = -s16(t, hhea + 6);
    t->interligne = s16(t, hhea + 8);
    if (t->unites < 16 || t->unites > 16384 || !t->nb || !t->nb_hm) return 0;
    nb = u16(t, cmap + 2);
    for (k = 0; k < nb; k++) {                           /* Unicode au format 4 ou 12 ; sinon symboles (3, 0) ou Mac */
        unsigned p = u16(t, cmap + 4 + 8 * k), e = u16(t, cmap + 6 + 8 * k), f;
        unsigned long o = cmap + u32(t, cmap + 8 + 8 * k);
        int valeur = p == 3 && e == 10 ? 5 : p == 3 && e == 1 ? 4 : p == 0 ? 3 : p == 3 && e == 0 ? 2 : p == 1 ? 1 : 0;
        f = u16(t, o);
        if (valeur <= vu || (f != 4 && f != 12 && f != 0 && f != 6)) continue;
        vu = valeur;
        t->cmap = o;
        t->format_cmap = (int)f;
    }
    if (!vu) return 0;
    {
        static const unsigned char lettres[5][2] = {{'p', 'g'}, {'x', 'o'}, {'x', 'o'}, {'H', 'O'}, {'h', 'f'}};
        for (k = 0; k < 5; k++) for (nb = 0; nb < 2; nb++) t->zones[k][nb] = (short)bord_plat(t, lettres[k][nb], k < 2);
        t->haut_x = t->zones[2][0];
        t->haut_cap = t->zones[3][0];
        trait_type(t);
    }
    return 1;
}

static int glyphe_exact(const struct Tt *t, unsigned long p)
{
    unsigned long c = t->cmap;
    if (t->format_cmap == 0) return p < 256 && c + 6 + p < t->n ? t->d[c + 6 + p] : 0;
    if (t->format_cmap == 6) {
        unsigned long debut = u16(t, c + 6);
        return p >= debut && p - debut < u16(t, c + 8) ? (int)u16(t, c + 10 + 2 * (p - debut)) : 0;
    }
    if (t->format_cmap == 12) {
        unsigned long a = 0, b = u32(t, c + 12);
        while (a < b) {
            unsigned long m = (a + b) / 2, e = c + 16 + 12 * m;
            if (p > u32(t, e + 4)) a = m + 1;
            else if (p < u32(t, e)) b = m;
            else return (int)((u32(t, e + 8) + p - u32(t, e)) & 0xFFFF);
        }
        return 0;
    }
    if (p > 0xFFFF) return 0;
    {
        unsigned long s2 = u16(t, c + 6) & ~1UL, a = 0, b = s2 / 2, fin = c + 14, debut = fin + s2 + 2;
        while (a < b) {
            unsigned long m = (a + b) / 2;
            if (p > u16(t, fin + 2 * m)) a = m + 1;
            else b = m;
        }
        if (2 * a >= s2 || p < u16(t, debut + 2 * a)) return 0;
        {
            unsigned long delta = debut + s2, r = delta + s2 + 2 * a, saut = u16(t, r);
            unsigned g;
            if (!saut) return (int)((p + u16(t, delta + 2 * a)) & 0xFFFF);
            g = u16(t, r + saut + 2 * (p - u16(t, debut + 2 * a)));
            return g ? (int)((g + u16(t, delta + 2 * a)) & 0xFFFF) : 0;
        }
    }
}

int tt_glyphe(const struct Tt *t, unsigned long p)
{
    int g = glyphe_exact(t, p);
    if (!g && p < 256) g = glyphe_exact(t, 0xF000UL + p);   /* une police de symboles */
    return g < t->nb ? g : 0;
}

/* v unités à la taille px10, en « parts » de pixel (64 ou 256), arrondi. */
static long mesure(const struct Tt *t, long v, int px10, int parts)
{
    long d = 10L * t->unites, k = (long)px10 * parts;    /* k au plus 2 000 × 256 */
    long q = v < 0 ? -v : v, r;
    if (t->pas != 10) {                                  /* S160 */
        d = (long)t->pas * t->unites;
        r = k && q > 0x7FFFFFFFL / k - d ? (long)(((long long)q * k + d / 2) / d) : (q * k + d / 2) / d;
        return v < 0 ? -r : r;
    }
    r = (q / d) * k + ((q % d) >= 4096 || k >= 262144L ? (q % d) / 16 * k / (d / 16) : ((q % d) * k + d / 2) / d);
    return v < 0 ? -r : r;
}

long tt_avance(const struct Tt *t, int g, int px10)
{
    long plus = t->seule ? avance_seule(t, g) : 0;
    if (g >= t->nb_hm) g = t->nb_hm - 1;
    return mesure(t, (long)u16(t, t->hmtx + 4UL * (unsigned long)g) + plus, px10, 64);
}

long tt_echelle_fine(const struct Tt *t, long unites, int px10) { return mesure(t, unites, px10, 4096); }

long tt_avance_fine(const struct Tt *t, int g, int px10)
{
    long plus = t->seule ? avance_seule(t, g) : 0;
    if (g >= t->nb_hm) g = t->nb_hm - 1;
    return mesure(t, (long)u16(t, t->hmtx + 4UL * (unsigned long)g) + plus, px10, 4096);
}

void tt_crenes(const struct Tt *t, unsigned char *par_glyphe, int n)
{
    unsigned long o = t->kern, a, nb, g;
    for (a = 0; a < (unsigned long)n; a++) par_glyphe[a] = 0;
    if (t->nb_paires) {
        for (a = 0; a < (unsigned long)t->nb_paires; a++) {
            const unsigned long l = t->paires[a];
            unsigned k, i, q;
            for (k = 0; k < sous_tables(t, l); k++) {    /* tous ceux que ces listes couvrent */
                unsigned long c = sous_table(t, l + u16(t, l + 6 + 2UL * k), u16(t, l));
                if (!c) continue;
                c += u16(t, c + 2);
                for (i = 0; i < u16(t, c + 2) && c + 4 + 2UL * i < t->n; i++)
                    if (u16(t, c) == 1) {
                        if ((q = u16(t, c + 4 + 2UL * i)) < (unsigned)n) par_glyphe[q] = 1;
                    } else for (q = u16(t, c + 4 + 6UL * i); q <= u16(t, c + 6 + 6UL * i) && q < (unsigned)n; q++) par_glyphe[q] = 1;
            }
        }
        return;
    }
    if (!o || t->n_kern < 18 || u16(t, o) || !u16(t, o + 2) || (u16(t, o + 8) & 0xFF01) != 1) return;
    nb = u16(t, o + 10);
    for (a = 0; a < nb; a++)
        if ((g = u16(t, o + 18 + 6 * a)) && g < (unsigned long)n) par_glyphe[g] = 1;
}

long tt_echelle(const struct Tt *t, long unites, int px10)
{
    return mesure(t, unites, px10, 64);
}

long tt_paire(const struct Tt *t, int gauche, int droite)
{
    unsigned long o = t->kern, cle = (unsigned long)gauche << 16 | (unsigned)droite, a = 0, b;
    if (t->nb_paires) return paire_gpos(t, (unsigned)gauche, (unsigned)droite);
    if (!o || t->n_kern < 18 || u16(t, o) || !u16(t, o + 2) || (u16(t, o + 8) & 0xFF01) != 1) return 0;
    b = u16(t, o + 10);
    while (a < b) {
        unsigned long m = (a + b) / 2;
        if (u32(t, o + 18 + 6 * m) < cle) a = m + 1;
        else b = m;
    }
    return a < u16(t, o + 10) && u32(t, o + 18 + 6 * a) == cle ? s16(t, o + 22 + 6 * a) : 0;
}

void tt_crenages(const struct Tt *t, int gauche, const unsigned short *droites, short *rang)
{
    unsigned long o = t->kern, cle = (unsigned long)gauche << 16, a = 0, b, n;
    if (t->nb_paires) {
        for (a = 0; a < 256; a++) if (droites[a] && droites[a] < t->nb && !rang[droites[a]]) rang[droites[a]] = (short)paire_gpos(t, (unsigned)gauche, droites[a]);
        return;
    }
    if (!o || t->n_kern < 18 || u16(t, o) || !u16(t, o + 2) || (u16(t, o + 8) & 0xFF01) != 1) return;
    n = b = u16(t, o + 10);
    while (a < b) {                                      /* la première paire de ce glyphe */
        unsigned long m = (a + b) / 2;
        if (u32(t, o + 18 + 6 * m) < cle) a = m + 1;
        else b = m;
    }
    for (; a < n; a++) {
        unsigned long v = u32(t, o + 18 + 6 * a);
        if (v >> 16 != (unsigned long)gauche) return;
        if ((v & 0xFFFF) < (unsigned long)t->nb) rang[v & 0xFFFF] = (short)s16(t, o + 18 + 6 * a + 4);
    }
}

/* Les données d'un glyphe dans glyf ; 0 s'il est vide. */
static unsigned long donnees(const struct Tt *t, int g, unsigned long *fin)
{
    unsigned long a, b;
    if (g < 0 || g >= t->nb) return 0;
    a = t->loca_long ? u32(t, t->loca + 4UL * (unsigned long)g) : 2UL * u16(t, t->loca + 2UL * (unsigned long)g);
    b = t->loca_long ? u32(t, t->loca + 4UL * (unsigned long)g + 4) : 2UL * u16(t, t->loca + 2UL * (unsigned long)g + 2);
    if (b <= a || b > t->n_glyf || b - a < 10) return 0;
    *fin = t->glyf + b;
    return t->glyf + a;
}

static int bord_plat(const struct Tt *t, unsigned long point, int bas)
{
    unsigned long fin, o = donnees(t, tt_glyphe(t, point), &fin);
    return o ? s16(t, o + (bas ? 4 : 8)) : 0;
}

/* Le calage vertical des lettres, celui de FreeType que Chrome applique (« light ») : l'échelle est retouchée pour que le haut des
   lettres rondes tombe sur une rangée entière, puis chaque hauteur partagée sur la sienne ; entre elles, à proportion. */
#define ANCRES 40
struct Calage { int nb; long u[ANCRES], v[ANCRES]; long num, den; };   /* v : 256es de pixel vers le haut ; num / den : l'échelle retouchée */

static long retoucher(const struct Tt *t, const struct Calage *c, long v, int px)
{
    long m = mesure(t, v, px, 256);
    return c->num == c->den ? m : (long)((long long)m * c->num / c->den);
}

static void calage_faire(const struct Tt *t, int px, struct Calage *c)
{
    long rond = mesure(t, t->zones[2][1], px, 256), voulu;
    int k, taille = (px + t->pas / 2) / t->pas;
    c->nb = 0;
    c->num = c->den = 1;
    if (!t->haut_x || !t->haut_cap || t->haut_cap <= t->haut_x || rond <= 0) return;
    voulu = (rond + (taille <= 14 && taille >= 6 ? 208 : 128)) & ~255L;
    if (voulu >= 256) c->num = voulu, c->den = rond;
    for (k = 0; k < 5; k++) {
        long plat = t->zones[k][0], bombe = t->zones[k][1], a, d;
        if (k != 1 && !plat) continue;
        a = retoucher(t, c, plat, px);
        d = retoucher(t, c, bombe, px) - a;
        if (d > 192 || d < -192) continue;               /* une grande taille : les ronds dépassent pour de bon */
        a = (a + 128) & ~255L;
        d = d > 127 ? 256 : d < -127 ? -256 : 0;
        if (c->nb && a < c->v[c->nb - 1]) a = c->v[c->nb - 1];
        if (bombe < plat) {                              /* en bas : le rond est dessous */
            c->u[c->nb] = bombe;
            c->v[c->nb++] = a + d;
            c->u[c->nb] = plat;
            c->v[c->nb++] = a;
        } else {
            c->u[c->nb] = plat;
            c->v[c->nb++] = a;
            if (bombe > plat) c->u[c->nb] = bombe, c->v[c->nb++] = a + d;
        }
    }
}

/* L'ordonnée v (unités, vers le haut) en 256es de pixel vers le haut. */
static long caler(const struct Tt *t, const struct Calage *c, long v, int px)
{
    int k;
    if (!c->nb) return retoucher(t, c, v, px);
    if (v <= c->u[0]) return c->v[0] + retoucher(t, c, v - c->u[0], px);
    for (k = 1; k < c->nb && v > c->u[k]; k++) {}
    if (k == c->nb) return c->v[k - 1] + retoucher(t, c, v - c->u[k - 1], px);
    if (c->u[k] == c->u[k - 1]) return c->v[k];
    return c->v[k - 1] + (v - c->u[k - 1]) * (c->v[k] - c->v[k - 1]) / (c->u[k] - c->u[k - 1]);
}

/* Une arête horizontale d'un glyphe : le dessus (sens 1) ou le dessous (-1) d'un trait, de x0 à x1. */
#define ARETES 32
struct Arete { long y, x0, x1; int sens; };
struct Recolte { struct Arete a[ARETES]; int nb; long x, y, px, py; int vu; };   /* x, y : le dernier point ; px, py : le premier du contour */

struct Trace {
    const struct Tt *t;
    struct Contour *c;
    struct Recolte *recolte;     /* non nul : on ne dessine pas, on relève les arêtes */
    struct Calage calage;
    int px10;
    long dx, dy;                 /* de l'origine du glyphe au coin de la surface, en 256es */
};

/* Un point du glyphe (unités, après la matrice de son composé) dans la surface. */
static void placer(const struct Trace *q, long x, long y, long *px, long *py)
{
    *px = mesure(q->t, x, q->px10, 256) + q->dx;
    *py = q->dy - caler(q->t, &q->calage, y, q->px10);
}

static void cote(const struct Tt *t, struct Recolte *z, long x, long y)   /* du dernier point à celui-ci */
{
    long dx = x - z->x, dy = y - z->y, tol = t->unites / 200;
    int k, sens = dx > 0 ? 1 : -1;
    long x0 = sens > 0 ? z->x : x, x1 = sens > 0 ? x : z->x;
    if (dy < 0) dy = -dy;
    z->x = x;
    if (x1 - x0 < t->unites / 50 || dy > tol / 2) {
        z->y = y;
        return;
    }
    dy = z->y;                                           /* l'ordonnée du départ */
    z->y = y;
    for (k = 0; k < z->nb; k++)
        if (z->a[k].sens == sens && z->a[k].y - dy <= tol && dy - z->a[k].y <= tol) {
            if (x0 < z->a[k].x0) z->a[k].x0 = x0;
            if (x1 > z->a[k].x1) z->a[k].x1 = x1;
            return;
        }
    if (z->nb == ARETES) return;
    z->a[k].y = dy;
    z->a[k].x0 = x0;
    z->a[k].x1 = x1;
    z->a[k].sens = sens;
    z->nb++;
}

static void point_releve(const struct Trace *q, long x, long y, int premier)
{
    struct Recolte *z = q->recolte;
    if (premier) z->x = z->px = x, z->y = z->py = y;
    else cote(q->t, z, x, y);
}

/* m : la matrice du composé, en 16 384es, et son décalage en unités. */
static void tracer(const struct Trace *q, int g, const long *m, int niveau)
{
    const struct Tt *t = q->t;
    unsigned long fin, o = donnees(t, g, &fin), drapeaux, xs, ys, p;
    int nc, k, np, i, debut = 0;
    if (!o) return;
    nc = s16(t, o);
    p = o + 10;
    if (nc < 0) {                                        /* un composé : ses parties */
        unsigned f;
        int parties = 0;
        if (niveau >= 4) return;
        do {
            long n[6] = {16384, 0, 0, 16384, 0, 0}, a, b;
            int partie;
            f = u16(t, p);
            partie = (int)u16(t, p + 2);
            p += 4;
            if (f & 1) {
                a = s16(t, p);
                b = s16(t, p + 2);
                p += 4;
            } else {
                a = p < t->n ? (t->d[p] ^ 128) - 128 : 0;
                b = p + 1 < t->n ? (t->d[p + 1] ^ 128) - 128 : 0;
                p += 2;
            }
            if (!(f & 2)) a = b = 0;                     /* des points à faire coïncider : rare, ignoré */
            if (f & 8) n[0] = n[3] = s16(t, p), p += 2;
            else if (f & 0x40) n[0] = s16(t, p), n[3] = s16(t, p + 2), p += 4;
            else if (f & 0x80) n[0] = s16(t, p), n[1] = s16(t, p + 2), n[2] = s16(t, p + 4), n[3] = s16(t, p + 6), p += 8;
            {
                long r[6];
                r[0] = (n[0] * m[0] + n[1] * m[2]) / 16384;
                r[1] = (n[0] * m[1] + n[1] * m[3]) / 16384;
                r[2] = (n[2] * m[0] + n[3] * m[2]) / 16384;
                r[3] = (n[2] * m[1] + n[3] * m[3]) / 16384;
                r[4] = (a * m[0] + b * m[2]) / 16384 + m[4];
                r[5] = (a * m[1] + b * m[3]) / 16384 + m[5];
                tracer(q, partie, r, niveau + 1);
            }
        } while ((f & 0x20) && p + 4 <= fin && ++parties < 16);
        return;
    }
    if (!nc || p + 2UL * (unsigned long)nc + 2 > fin) return;
    np = (int)u16(t, p + 2UL * (unsigned long)(nc - 1)) + 1;
    drapeaux = p + 2UL * (unsigned long)nc;
    drapeaux += 2 + u16(t, drapeaux);
    {                                                    /* où commencent les abscisses et les ordonnées */
        unsigned long lx = 0, ly = 0, d = drapeaux;
        for (i = 0; i < np;) {
            unsigned f, r = 1;
            if (d >= fin) return;
            f = t->d[d++];
            if (f & 8) {
                if (d >= fin) return;
                r += t->d[d++];
            }
            i += (int)r;
            lx += r * (f & 2 ? 1 : f & 16 ? 0 : 2);
            ly += r * (f & 4 ? 1 : f & 32 ? 0 : 2);
        }
        xs = d;
        ys = d + lx;
        if (ys + ly > t->n) return;
    }
    {
        long x = 0, y = 0;                               /* le dernier point, en unités */
        unsigned f = 0, reste = 0;
        for (k = 0; k < nc; k++) {
            int dernier = (int)u16(t, p + 2UL * (unsigned long)k), sur_avant = 0, commence = 0;
            long px = 0, py = 0, cx = 0, cy = 0, sx = 0, sy = 0, fx = 0, fy = 0;
            int depart_hors = 0;
            if (dernier >= np || dernier < debut) return;
            for (i = debut; i <= dernier; i++) {
                long ex, ey, mx, my;
                int sur;
                if (reste) reste--;
                else {
                    if (drapeaux >= fin) return;
                    f = t->d[drapeaux++];
                    if (f & 8) reste = drapeaux < fin ? t->d[drapeaux++] : 0;
                }
                if (f & 2) x += f & 16 ? (long)t->d[xs] : -(long)t->d[xs], xs++;
                else if (!(f & 16)) x += s16(t, xs), xs += 2;
                if (f & 4) y += f & 32 ? (long)t->d[ys] : -(long)t->d[ys], ys++;
                else if (!(f & 32)) y += s16(t, ys), ys += 2;
                if (q->recolte) {
                    point_releve(q, (x * m[0] + y * m[2]) / 16384 + m[4], (x * m[1] + y * m[3]) / 16384 + m[5], i == debut);
                    if (i == dernier) cote(t, q->recolte, q->recolte->px, q->recolte->py);
                    continue;
                }
                if (m[0] == 16384 && !m[1] && !m[2] && m[3] == 16384) placer(q, x + m[4], y + m[5], &ex, &ey);
                else placer(q, (x * m[0] + y * m[2]) / 16384 + m[4], (x * m[1] + y * m[3]) / 16384 + m[5], &ex, &ey);
                sur = f & 1;
                if (!commence) {                         /* le premier point : le départ, ou le milieu avec le suivant */
                    commence = 1;
                    if (sur) {
                        px = sx = ex;
                        py = sy = ey;
                        sur_avant = 1;
                    } else {
                        depart_hors = 1;
                        fx = cx = ex;
                        fy = cy = ey;
                        sur_avant = 0;
                    }
                    continue;
                }
                if (depart_hors == 1) {                  /* le second point d'un contour qui commence hors du tracé */
                    if (sur) {
                        px = sx = ex;
                        py = sy = ey;
                        sur_avant = 1;
                        depart_hors = 2;
                        continue;
                    }
                    px = sx = (cx + ex) / 2;
                    py = sy = (cy + ey) / 2;
                    depart_hors = 2;
                    cx = ex;
                    cy = ey;
                    sur_avant = 0;
                    continue;
                }
                if (sur) {
                    if (sur_avant) contour_trait(q->c, px, py, ex, ey);
                    else contour_quadratique(q->c, px, py, cx, cy, ex, ey);
                    px = ex;
                    py = ey;
                } else {
                    if (!sur_avant) {                    /* deux points hors du tracé : leur milieu est dessus */
                        mx = (cx + ex) / 2;
                        my = (cy + ey) / 2;
                        contour_quadratique(q->c, px, py, cx, cy, mx, my);
                        px = mx;
                        py = my;
                    }
                    cx = ex;
                    cy = ey;
                }
                sur_avant = sur;
            }
            if (q->recolte) {
                debut = dernier + 1;
                continue;
            }
            if (depart_hors == 2) {                      /* la fin rejoint le premier point, hors du tracé */
                if (!sur_avant) {
                    long mx = (cx + fx) / 2, my = (cy + fy) / 2;
                    contour_quadratique(q->c, px, py, cx, cy, mx, my);
                    px = mx;
                    py = my;
                }
                contour_quadratique(q->c, px, py, fx, fy, sx, sy);
            } else if (sur_avant) {
                contour_trait(q->c, px, py, sx, sy);
            } else {
                contour_quadratique(q->c, px, py, cx, cy, sx, sy);
            }
            debut = dernier + 1;
        }
    }
}

static const long matrice_un[6] = {16384, 0, 0, 16384, 0, 0};

static void aretes_lire(const struct Tt *t, int g, struct Recolte *z)
{
    struct Trace q;
    q.t = t;
    q.c = 0;
    q.recolte = z;
    q.px10 = 0;
    q.dx = q.dy = 0;
    z->nb = 0;
    tracer(&q, g, matrice_un, 0);
}

/* Les traits horizontaux d'un glyphe : le dessous a, le dessus b d'un même trait ; rend leur nombre. */
static int traits(const struct Tt *t, const struct Recolte *z, long (*tr)[2], int max)
{
    int k, i, n = 0;
    for (k = 0; k < z->nb && n < max; k++) {
        long proche = -1, y = 0;
        if (z->a[k].sens < 0) continue;
        for (i = 0; i < z->nb; i++) {
            long e = z->a[k].y - z->a[i].y, commun = (z->a[i].x1 < z->a[k].x1 ? z->a[i].x1 : z->a[k].x1) - (z->a[i].x0 > z->a[k].x0 ? z->a[i].x0 : z->a[k].x0);
            if (z->a[i].sens > 0 || e <= 0 || commun <= 0) continue;
            if (proche < 0 || e < proche) proche = e, y = z->a[i].y;
        }
        if (proche <= 0 || proche > t->unites / 6) continue;
        for (i = n; i > 0 && tr[i - 1][0] > y; i--) tr[i][0] = tr[i - 1][0], tr[i][1] = tr[i - 1][1];   /* de bas en haut */
        tr[i][0] = y;
        tr[i][1] = z->a[k].y;
        n++;
    }
    return n;
}

/* L'épaisseur d'un trait de e (256es de pixel) : celle des traits de la police s'il en est proche, sinon arrondie doucement. */
static long epaisseur(const struct Tt *t, const struct Calage *c, long e, int px)
{
    long type = t->trait ? retoucher(t, c, t->trait, px) : 0, d = e - type;
    if (e < 224) e = 224;
    if (type && d < 160 && d > -160) return type < 192 ? 192 : type;
    if (e < 768) {
        d = e & 255;
        e -= d;
        return e + (d < 40 ? d : d < 128 ? 40 : d < 216 ? 216 : d);
    }
    return (e + 128) & ~255L;
}

static int dans_zone(const struct Tt *t, const struct Calage *c, long u, long *v)   /* u est-il à une hauteur partagée ? */
{
    int k;
    long tol = t->unites / 40;
    for (k = 0; k < c->nb; k++)
        if (u - c->u[k] <= tol && c->u[k] - u <= tol) {
            if (k + 1 < c->nb && (u - c->u[k] > c->u[k + 1] - u) && c->u[k + 1] - u >= -tol) continue;
            *v = c->v[k];
            return 1;
        }
    return 0;
}

/* Le calage d'un glyphe : ses traits horizontaux sur des rangées entières. */
static void calage_glyphe(const struct Tt *t, int g, int px, struct Calage *c)
{
    struct Calage z;
    struct Recolte r;
    long tr[12][2];
    int n, k, i;
    calage_faire(t, px, &z);
    *c = z;
    if (!z.nb) return;
    aretes_lire(t, g, &r);
    n = traits(t, &r, tr, 12);
    c->nb = 0;
    for (k = 0; k < n; k++) {
        long bas, haut, u0 = tr[k][0], u1 = tr[k][1], e = epaisseur(t, &z, retoucher(t, &z, u1, px) - retoucher(t, &z, u0, px), px), v;
        if (dans_zone(t, &z, u0, &v) && !(dans_zone(t, &z, u1, &haut) && u0 > 0)) bas = v, haut = v + e;
        else if (dans_zone(t, &z, u1, &v)) haut = v, bas = v - e;
        else {                                           /* au milieu : son centre est placé pour qu'une rangée soit pleine */
            long m = (retoucher(t, &z, u0, px) + retoucher(t, &z, u1, px)) / 2, p = (m + 128) & ~255L, mu = e <= 256 ? 128 : 152, md = e <= 256 ? 128 : 104, d1 = m - (p - mu), d2 = m - (p + md);
            if (e < 384) {
                if (d1 < 0) d1 = -d1;
                if (d2 < 0) d2 = -d2;
                p = d1 < d2 ? p - mu : p + md;
                bas = p - e / 2;
            } else {
                bas = (m - e / 2 + 128) & ~255L;
            }
            haut = bas + e;
        }
        if (c->nb && bas < c->v[c->nb - 1]) bas = c->v[c->nb - 1];
        if (haut < bas) haut = bas;
        if (c->nb && u0 <= c->u[c->nb - 1]) continue;
        c->u[c->nb] = u0;
        c->v[c->nb++] = bas;
        c->u[c->nb] = u1;
        c->v[c->nb++] = haut;
    }
    for (k = 0; k < r.nb; k++) {                         /* les arêtes seules (le haut d'un « h », le pied d'un « n ») : à leur hauteur partagée */
        long u = r.a[k].y, v;
        if (c->nb >= ANCRES || !dans_zone(t, &z, u, &v)) continue;
        for (i = 0; i < c->nb && c->u[i] < u; i++) {}
        if ((i < c->nb && c->u[i] - u < t->unites / 100) || (i && u - c->u[i - 1] < t->unites / 100)) continue;
        if ((i && v < c->v[i - 1]) || (i < c->nb && v > c->v[i])) continue;
        for (n = c->nb; n > i; n--) c->u[n] = c->u[n - 1], c->v[n] = c->v[n - 1];
        c->u[i] = u;
        c->v[i] = v;
        c->nb++;
    }
    if (!c->nb) *c = z;
}

static void trait_type(struct Tt *t)                     /* l'épaisseur des traits horizontaux de la police : ceux du « o » */
{
    struct Recolte r;
    long tr[12][2];
    int n;
    aretes_lire(t, tt_glyphe(t, 'o'), &r);
    n = traits(t, &r, tr, 12);
    t->trait = n ? (int)(tr[0][1] - tr[0][0]) : 0;
}

int tt_boite(const struct Tt *t, int g, int px10, int *x, int *y, int *l, int *h)
{
    unsigned long fin, o = donnees(t, g, &fin);
    long g0, g1, h0, h1;
    struct Calage c;
    if (!o) return 0;
    calage_glyphe(t, g, px10, &c);
    g0 = mesure(t, s16(t, o + 2), px10, 256);
    g1 = mesure(t, s16(t, o + 6), px10, 256);
    h0 = caler(t, &c, s16(t, o + 8), px10);
    h1 = caler(t, &c, s16(t, o + 4), px10);
    *x = (int)(g0 >> 8);
    *y = (int)-((h0 + 255) >> 8);
    *l = (int)((g1 + 255 + 256) >> 8) - *x;              /* une colonne de plus : le décalage en fractions de pixel */
    *h = (int)-(h1 >> 8) - *y;
    return *l > 0 && *h > 0 && *l < 4000 && *h < 4000;
}

void tt_dessiner(const struct Tt *t, int g, int px10, int x, int y, int decalage, struct Contour *c)
{
    struct Trace q;
    q.t = t;
    q.c = c;
    q.recolte = 0;
    q.px10 = px10;
    calage_glyphe(t, g, px10, &q.calage);
    q.dx = decalage - (long)x * 256;
    q.dy = -(long)y * 256;
    tracer(&q, g, matrice_un, 0);
}

/* ---- WOFF 1 : les mêmes tables, chacune comprimée par zlib ---- */
unsigned long tt_woff_taille(const unsigned char *d, unsigned long n)
{
    struct Tt t;
    t.d = d;
    t.n = n;
    if (n < 44 || d[0] != 'w' || d[1] != 'O' || d[2] != 'F' || d[3] != 'F') return 0;
    return u32(&t, 16) <= 4000000UL ? u32(&t, 16) : 0;
}

struct Depliage { unsigned char *d; unsigned long n, max; };

static int deplier(void *ctx, const unsigned char *o, unsigned long n)
{
    struct Depliage *s = (struct Depliage *)ctx;
    unsigned long i;
    if (n > s->max - s->n) return 1;
    for (i = 0; i < n; i++) s->d[s->n + i] = o[i];
    s->n += n;
    return 0;
}

static void ecrire32(unsigned char *d, unsigned long v)
{
    d[0] = (unsigned char)(v >> 24);
    d[1] = (unsigned char)(v >> 16);
    d[2] = (unsigned char)(v >> 8);
    d[3] = (unsigned char)v;
}

int tt_woff(const unsigned char *d, unsigned long n, unsigned char *sortie, unsigned long taille, void *travail)
{
    struct Tt t;
    unsigned k, nb;
    unsigned long pos, i;
    t.d = d;
    t.n = n;
    if (!tt_woff_taille(d, n) || taille < tt_woff_taille(d, n)) return 0;
    nb = u16(&t, 12);
    pos = 12 + 16UL * nb;
    if (pos > taille || 44 + 20UL * nb > n) return 0;
    for (i = 0; i < pos; i++) sortie[i] = 0;
    for (i = 0; i < 4; i++) sortie[i] = d[4 + i];
    sortie[4] = (unsigned char)(nb >> 8);
    sortie[5] = (unsigned char)nb;
    for (k = 0; k < nb; k++) {
        unsigned long e = 44 + 20UL * k, o = u32(&t, e + 4), lc = u32(&t, e + 8), l = u32(&t, e + 12);
        unsigned char *r = sortie + 12 + 16UL * k;
        if (o > n || lc > n - o || l > taille - pos || lc > l) return 0;
        for (i = 0; i < 4; i++) r[i] = d[e + i];
        ecrire32(r + 8, pos);
        ecrire32(r + 12, l);
        if (lc == l) {
            for (i = 0; i < l; i++) sortie[pos + i] = d[o + i];
        } else {
            struct Inflate *z = (struct Inflate *)travail;
            struct Depliage s;
            unsigned long f = lc > 2 ? inflate_fenetre(d + o) : 0;
            if (!f || f + INFLATE_MARGE + sizeof(struct Inflate) > TT_WOFF_TRAVAIL) return 0;
            s.d = sortie + pos;
            s.n = 0;
            s.max = l;
            if (inflate_zlib(z, d + o, d + o + lc, 0, 0, (unsigned char *)travail + sizeof(struct Inflate), f, deplier, &s) !=
                INFLATE_OK || s.n != l)
                return 0;
        }
        pos += (l + 3) & ~3UL;
        if (pos > taille && k + 1 < nb) return 0;
    }
    return 1;
}
