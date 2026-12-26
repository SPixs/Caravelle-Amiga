/* lisse.c : voir lisse.h (RF85, sonde S159). */
#include "lisse.h"
#include "symboles.h"
#include "variable.h"

static const unsigned short points[SIGNE_FIN - SIGNE_TIRET] = {
    0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x0152, 0x0153, 0x2026, 0x2122, 0x201A, 0x201E, 0x2039, 0x203A, 0x2212
};

int lisse_code(unsigned long p)
{
    int k;
    if (p == 0x20AC) return SIGNE_EURO;
    if (p < 0x0152 || p > 0x2212) return 0;
    if (p == 0x2010 || p == 0x2011) return '-';
    for (k = 0; k < SIGNE_FIN - SIGNE_TIRET; k++)
        if (points[k] == p) return SIGNE_TIRET + k;
    return 0;
}

unsigned long lisse_point(unsigned char c)
{
    if (c >= SIGNE_TIRET && c < SIGNE_FIN) return points[c - SIGNE_TIRET];
    if (c == SIGNE_EURO) return 0x20AC;
    if (EST_SYMBOLE(c)) return '0';                      /* dessiné par symboles.c, à la chasse du « 0 » */
    return c == 0xA0 ? ' ' : c;
}

/* La face à employer pour celle-ci, chargée au besoin. */
#define GLYPHES_LUS 2048             /* au-delà, un glyphe passe pour n'avoir pas de crénage */
static void face_lire(struct Lisse *l, int f, const unsigned char *d, unsigned long n)
{
    static unsigned char a_droite[GLYPHES_LUS];
    int c, k;
    l->etat[f] = d && tt_ouvrir(&l->tt[f], d, n) ? 1 : 2;
    l->tt[f].pas = 64;                                   /* S160 : des tailles en 64es de pixel */
    for (k = 0; k < 32; k++) l->crene[f][k] = 0;
    if (l->etat[f] == 1) tt_crenes(&l->tt[f], a_droite, GLYPHES_LUS);
    for (c = 0; l->etat[f] == 1 && c < 256; c++) {       /* « A », « T », l'espace… : ceux qui ont une paire à leur droite */
        l->numeros[f][c] = (unsigned short)tt_glyphe(&l->tt[f], lisse_point((unsigned char)c));
        if (c && l->numeros[f][c] < GLYPHES_LUS && a_droite[l->numeros[f][c]]) l->crene[f][c >> 3] |= (unsigned char)(1 << (c & 7));
    }
}

static int face_prete(struct Lisse *l, int f)
{
    int essai;
    if (f >= LISSE_WEB * 4) {                            /* une police de la page : ce style, sinon un autre qu'elle a */
        if (l->etat[f] == 1) return f;
        for (essai = 0; essai < 4; essai++) if (l->etat[(f & ~3) + essai] == 1) return (f & ~3) + essai;
        f &= 3;
    }
    for (essai = 0; essai < 3; essai++) {
        if (!l->etat[f]) {
            unsigned long n = 0;
            const unsigned char *d = l->charger(l->ctx, f, &n);
            face_lire(l, f, d, n);
        }
        if (l->etat[f] == 1) return f;
        if (f & 3) f &= ~3;
        else f = 0;
    }
    return -1;
}

/* La police étendue de cette face : celle de son style, sinon la maigre ; pour une police de la page, sans empattements. -1 sans. */
static int etendue_prete(struct Lisse *l, int f)
{
    int essai;
    if (f >= LISSE_WEB * 4) f &= 3;
    for (essai = 0; essai < 2; essai++, f &= ~3) {
        if (!l->etat_x[f]) {
            unsigned long n = 0;
            const unsigned char *d = l->charger(l->ctx, LISSE_ETENDUE + f, &n);
            l->etat_x[f] = d && tt_ouvrir(&l->tt_x[f], d, n) ? 1 : 2;
            l->tt_x[f].pas = 64;
        }
        if (l->etat_x[f] == 1) return f;
    }
    return -1;
}

int lisse_signe(struct Lisse *l, unsigned long p)
{
    int c, f;
    if (p < 0x100 || p > 0xFFFF) return 0;
    for (c = 1; l->nb_signes && c < 0xA0; c++) if (l->signes[c] == p) return c;
    if ((f = etendue_prete(l, 0)) < 0 || !tt_glyphe(&l->tt_x[f], p)) return 0;
    for (c = 2; c < 0xA0; c++) {                         /* 1 annonce une icône (cascade.c, content) */
        if (l->signes[c] || (c >= '\t' && c <= '\r') || (c >= SIGNE_TIRET && c < SIGNE_FIN) || (c >= ' ' && c <= SIGNE_EURO)) continue;
        l->signes[c] = (unsigned short)p;
        l->nb_signes++;
        return c;
    }
    return 0;
}

int lisse_avancer(struct Lisse *l, int face)
{
    if (l->etat[face]) return 0;
    face_prete(l, face);
    return 1;
}

static void figee_rendre(struct Lisse *l, int k)
{
    if (l->figees[k]) l->liberer(l->figees[k], l->figees_n[k], l->ctx);
    l->figees[k] = 0;
}

int lisse_web(struct Lisse *l, int rang, int style, const unsigned char *d, unsigned long n, int poids, int corps)
{
    int f = (LISSE_WEB + rang) * 4 + (style & 3), k = f - LISSE_WEB * 4;
    unsigned long t = variable_taille(d, n, poids, corps);
    figee_rendre(l, k);
    if (t && (l->figees[k] = (unsigned char *)l->allouer(t, l->ctx)) != 0) {
        unsigned long nt = variable_travail(d, n), m;
        void *travail = l->allouer(nt, l->ctx);
        l->figees_n[k] = t;
        m = travail ? variable_figer(d, n, poids, corps, l->figees[k], t, travail) : 0;
        if (travail) l->liberer(travail, nt, l->ctx);
        if (m) d = l->figees[k], n = m;
        else figee_rendre(l, k);
    }
    face_lire(l, f, d, n);
    if (l->etat[f] == 1 && (!l->numeros[f]['a'] || !l->numeros[f]['E'])) l->etat[f] = 2;   /* une police d'icônes */
    if (l->etat[f] == 1) l->webs = 1;
    return l->etat[f] == 1;
}

int lisse_zero(const struct Lisse *l, int rang, int style)
{
    int f = (LISSE_WEB + rang) * 4 + (style & 3), g;
    if (l->etat[f] != 1 || !(g = l->numeros[f]['0'])) return 0;
    return (int)(tt_avance_fine(&l->tt[f], g, 100 * l->tt[f].pas) * 25 / 1024);                 /* × 10 000 / (100 px × 4 096), sans débordement */
}

void lisse_web_oublier(struct Lisse *l, int signes)
{
    int f;
    if (!l->webs && (!signes || !l->nb_signes)) return;
    lisse_vider(l);
    for (f = 0; signes && f < 256; f++) l->signes[f] = 0;
    if (signes) l->nb_signes = 0;
    for (f = LISSE_WEB * 4; f < LISSE_FACES; f++) l->etat[f] = 2, figee_rendre(l, f - LISSE_WEB * 4);
    l->webs = 0;
}

int lisse_ouvrir(struct Lisse *l, const unsigned char *(*charger)(void *, int, unsigned long *), Allouer allouer,
                 Liberer liberer, void *ctx)
{
    int f;
    l->charger = charger;
    l->allouer = allouer;
    l->liberer = liberer;
    l->ctx = ctx;
    l->nb = 1;
    l->derniere = 0;
    l->octets = 0;
    for (f = 0; f < LISSE_WEBS * 4; f++) l->figees[f] = 0;
    for (f = 0; f < LISSE_FACES; f++) l->etat[f] = f < LISSE_WEB * 4 ? 0 : 2, l->rangs[f] = 0;
    for (f = 0; f < 256; f++) l->signes[f] = 0;
    for (f = 0; f < LISSE_WEB * 4; f++) l->etat_x[f] = 0;
    l->webs = l->nb_signes = 0;
    return face_prete(l, 0) == 0;
}

static void *prendre(struct Lisse *l, unsigned long n)
{
    unsigned char *p = (unsigned char *)l->allouer(n, l->ctx);
    unsigned long i;
    if (!p) return 0;
    for (i = 0; i < n; i++) p[i] = 0;
    l->octets += n;
    return p;
}

void lisse_vider(struct Lisse *l)
{
    int s, k, c, q;
    for (s = 1; s < l->nb; s++)
        for (k = 0; k < 4; k++) {
            struct LisseSorte *r = &l->sortes[s];
            if (r->avances[k]) l->liberer(r->avances[k], 256 * sizeof(short), l->ctx);
            if (r->fines[k]) l->liberer(r->fines[k], 256 * sizeof(long), l->ctx);
            if (!r->glyphes[k]) continue;
            for (c = 0; c < 256; c++)
                for (q = 0; q < 4; q++) {
                    struct LisseGlyphe *g = &r->glyphes[k][c];
                    if (g->parts[q]) l->liberer(g->parts[q], (unsigned long)g->l * g->h, l->ctx);
                }
            l->liberer(r->glyphes[k], 256 * sizeof(struct LisseGlyphe), l->ctx);
        }
    for (s = 0; s < LISSE_FACES; s++) {
        if (!l->rangs[s]) continue;
        for (c = 0; c < 256; c++)
            if (l->rangs[s][c]) l->liberer(l->rangs[s][c], (unsigned long)l->tt[s].nb * sizeof(short), l->ctx);
        l->liberer(l->rangs[s], 256 * sizeof(short *), l->ctx);
        l->rangs[s] = 0;
    }
    l->nb = 1;
    l->derniere = 0;
    l->octets = 0;
}

/* Le crénage entre deux codes, celui de gauche en ayant ; ses paires sont lues une fois. */
static long crenage(struct Lisse *l, int f, unsigned char avant, unsigned char c, int px64, int fin)
{
    const struct Tt *t = &l->tt[f];
    unsigned long n = (unsigned long)t->nb * sizeof(short);
    short *r;
    long v;
    if (!l->rangs[f] && !(l->rangs[f] = (short **)prendre(l, 256 * sizeof(short *)))) return 0;
    r = l->rangs[f][avant];
    if (!r) {
        if (!(r = l->rangs[f][avant] = (short *)prendre(l, n))) return 0;
        tt_crenages(t, l->numeros[f][avant], l->numeros[f], r);
    }
    v = r[l->numeros[f][c]];
    return !v ? 0 : fin ? tt_echelle_fine(t, v, px64) : tt_echelle(t, v, px64);
}

static int arrondi(long unites, int px64, int cadratin)
{
    long v = (unites * px64 + 32L * cadratin) / (64L * cadratin);
    return (int)(v < 0 ? 0 : v > 255 ? 255 : v);
}

int lisse_sorte(struct Lisse *l, int px10, int famille, int espacement) { return lisse_sorte_fine(l, px10 > 2000 ? 12800 : (px10 * 64 + 5) / 10, famille, espacement); }

int lisse_sorte_fine(struct Lisse *l, int px64, int famille, int espacement)
{
    int s, proche = 0, ecart = 0, f;
    struct LisseSorte *r;
    if (px64 < 64) px64 = 64;
    if (px64 > 12800) px64 = 12800;
    r = &l->sortes[l->derniere];
    if (l->derniere && r->px64 == px64 && r->famille == famille && r->espacement == espacement) return l->derniere;
    for (s = l->nb - 1; s > 0; s--) {
        int e;
        r = &l->sortes[s];
        if (r->famille != famille) continue;
        if (r->px64 == px64 && r->espacement == espacement) return l->derniere = s;
        e = (r->px64 > px64 ? r->px64 - px64 : px64 - r->px64) * 6 / 10 + (r->espacement > espacement ? r->espacement - espacement
                                                                                               : espacement - r->espacement);
        if (!proche || e < ecart) proche = s, ecart = e;
    }
    if (l->nb == LISSE_SORTES) return proche ? proche : 1;
    r = &l->sortes[l->nb];
    r->px64 = (short)px64;
    r->px10 = (short)((px64 * 10 + 32) / 64);
    r->espacement = (short)espacement;
    r->famille = (unsigned char)famille;
    for (s = 0; s < 4; s++) {
        r->avances[s] = 0;
        r->fines[s] = 0;
        r->glyphes[s] = 0;
    }
    f = face_prete(l, famille * 4);
    if (f < 0) return 0;
    r->montee = (unsigned char)arrondi(l->tt[f].montee, px64, l->tt[f].unites);   /* chacune arrondie, comme Chrome */
    r->descente = (unsigned char)arrondi(l->tt[f].descente, px64, l->tt[f].unites);
    s = r->montee + r->descente + arrondi(l->tt[f].interligne, px64, l->tt[f].unites);
    r->normale = (unsigned char)(s > 255 ? 255 : s);
    return l->derniere = l->nb++;
}

long lisse_avance(struct Lisse *l, int sorte, int style, unsigned char avant, unsigned char c)
{
    struct LisseSorte *r = &l->sortes[sorte];
    int k = style & 3, f = r->famille * 4 + k;
    long w;
    if (!r->avances[k]) {
        int i;
        f = face_prete(l, f);
        if (f < 0 || !(r->avances[k] = (short *)prendre(l, 256 * sizeof(short)))) return (long)r->px10 * 64 / 20;
        for (i = 0; i < 256; i++) r->avances[k][i] = -1;
        f = r->famille * 4 + k;
    }
    if (l->etat[f] != 1) f = face_prete(l, f);
    w = r->avances[k][c];
    if (w < 0 && l->signes[c]) {
        int x = etendue_prete(l, r->famille * 4 + k);
        w = x < 0 ? (long)r->px10 * 64 / 20 : tt_avance(&l->tt_x[x], tt_glyphe(&l->tt_x[x], l->signes[c]), r->px64);
        r->avances[k][c] = (short)(w = w > 32000 ? 32000 : w < 0 ? 0 : w);
    } else if (w < 0) {
        w = f < 0 ? (long)r->px10 * 64 / 20 : tt_avance(&l->tt[f], l->numeros[f][c], r->px64);
        r->avances[k][c] = (short)(w = w > 32000 ? 32000 : w < 0 ? 0 : w);
    }
    w += r->espacement;
    if (avant && f >= 0 && (l->crene[f][avant >> 3] & (1 << (avant & 7))))
        w += crenage(l, f, avant, c, r->px64, 0);
    return w;
}

long lisse_avance_fine(struct Lisse *l, int sorte, int style, unsigned char avant, unsigned char c)
{
    struct LisseSorte *r = &l->sortes[sorte];
    int k = style & 3, f = r->famille * 4 + k, i;
    long w;
    if (l->etat[f] != 1) f = face_prete(l, f);
    if (!r->fines[k]) {
        if (!(r->fines[k] = (long *)prendre(l, 256 * sizeof(long)))) return (long)r->px10 * 4096 / 20;
        for (i = 0; i < 256; i++) r->fines[k][i] = -1;
    }
    w = r->fines[k][c];
    if (w < 0) {
        int x = l->signes[c] ? etendue_prete(l, r->famille * 4 + k) : f;
        const struct Tt *t = l->signes[c] ? &l->tt_x[x < 0 ? 0 : x] : &l->tt[f < 0 ? 0 : f];
        w = x < 0 ? (long)r->px10 * 4096 / 20 : tt_avance_fine(t, l->signes[c] ? tt_glyphe(t, l->signes[c]) : l->numeros[f][c], r->px64);
        r->fines[k][c] = w = w < 0 ? 0 : w;
    }
    w += (long)r->espacement * (1 << LISSE_FIN);
    if (avant && l->nb_signes && (l->signes[avant] || l->signes[c])) {
        int x = etendue_prete(l, r->famille * 4 + k);
        long v = x < 0 ? 0 : tt_paire(&l->tt_x[x], tt_glyphe(&l->tt_x[x], l->signes[avant] ? l->signes[avant] : lisse_point(avant)),
                                      tt_glyphe(&l->tt_x[x], l->signes[c] ? l->signes[c] : lisse_point(c)));
        if (v) w += tt_echelle_fine(&l->tt_x[x], v, r->px64);
    } else if (avant && f >= 0 && !lisse_libre(l, f, avant, c)) {
        w += crenage(l, f, avant, c, r->px64, 1);
    }
    return w;
}

long lisse_largeur_fine(struct Lisse *l, int sorte, int style, unsigned char avant, const char *t, int n)
{
    long w = 0;
    int i;
    for (i = 0; i < n; i++) w += lisse_avance_fine(l, sorte, style, avant, (unsigned char)t[i]), avant = (unsigned char)t[i];
    return w;
}

long lisse_largeur(struct Lisse *l, int sorte, int style, unsigned char avant, const char *t, int n)
{
    const struct LisseSorte *r = &l->sortes[sorte];
    int k = style & 3, f = r->famille * 4 + k, i;
    const short *a = l->etat[f] == 1 ? r->avances[k] : 0;
    const unsigned char *crene = l->crene[f];
    long w = 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)t[i];
        const short *rang = 0;
        int pair = crene[avant >> 3] & (1 << (avant & 7));   /* le code 0 n'a pas de paire */
        if (pair && l->rangs[f]) rang = l->rangs[f][avant];
        if (a && a[c] >= 0 && (!pair || (rang && !rang[l->numeros[f][c]]))) {
            w += a[c] + r->espacement;
        } else {
            w += lisse_avance(l, sorte, style, avant, c);
            a = l->etat[f] == 1 ? r->avances[k] : 0;
        }
        avant = c;
    }
    return w;
}

const struct LisseGlyphe *lisse_glyphe(struct Lisse *l, int sorte, int style, unsigned char c, int quart)
{
    struct LisseSorte *r = &l->sortes[sorte];
    int k = style & 3, f = face_prete(l, r->famille * 4 + k), x, y, w, h;
    struct LisseGlyphe *g;
    const struct Tt *tt;
    int numero;
    if (f < 0 || (EST_SYMBOLE(c) && !l->signes[c])) return 0;
    tt = &l->tt[f];
    numero = l->numeros[f][c];
    if (l->signes[c]) {
        if ((x = etendue_prete(l, r->famille * 4 + k)) < 0) return 0;
        tt = &l->tt_x[x];
        numero = tt_glyphe(tt, l->signes[c]);
    }
    if (!r->glyphes[k] && !(r->glyphes[k] = (struct LisseGlyphe *)prendre(l, 256 * sizeof(struct LisseGlyphe)))) return 0;
    g = &r->glyphes[k][c];
    if (!g->fait) {
        g->fait = 1;
        if (!tt_boite(tt, numero, r->px64, &x, &y, &w, &h) || w > 255 || h > 255) return 0;
        g->x = (short)x;
        g->y = (short)y;
        g->l = (unsigned char)w;
        g->h = (unsigned char)h;
    }
    if (!g->l) return 0;
    if (!g->parts[quart]) {
        unsigned long n = CONTOUR_CASES(g->l, g->h) * sizeof(struct ContourCase);
        struct ContourCase *cases = (struct ContourCase *)l->allouer(n, l->ctx);
        struct Contour t;
        if (!cases) return 0;
        g->parts[quart] = (unsigned char *)prendre(l, (unsigned long)g->l * g->h);
        if (g->parts[quart]) {
            contour_ouvrir(&t, cases, g->l, g->h);
            tt_dessiner(tt, numero, r->px64, g->x, g->y, quart * 64, &t);
            contour_rendre(&t, g->parts[quart], g->l);
        }
        l->liberer(cases, n, l->ctx);
        if (!g->parts[quart]) return 0;
    }
    return g;
}
