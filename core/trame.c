/* trame.c : des pixels RVB aux stylos de l'écran (trame.h). */
#include "trame.h"

/* Les carrés de -255 à 255 : la distance pondérée sans multiplication (le 68020 multiplie lentement). */
static long carres[511];
/* Les bornes d'une composante c sur un axe, pour chaque position d'un cube sur cet axe : le carré de la distance
   au point du cube le plus loin et au plus près (sonde S21 : une lecture au lieu de deux et de comparaisons). */
static unsigned short loin32[8][256], pres32[8][256], loin64[4][256], pres64[4][256];

#define PARENT_TOUTES 0xFFFF

static long au_plus_pres(int c, int lo, int hi)
{
    return c < lo ? carres[lo - c + 255] : c > hi ? carres[c - hi + 255] : 0;
}

static long au_plus_loin(int c, int lo, int hi)
{
    long a = carres[c - lo + 255], b = carres[hi - c + 255];
    return a > b ? a : b;
}

static void oublier(struct Palette *p)
{
    int i;
    for (i = 0; i < 4096; i++) p->connue[i] = 0;
    for (i = 0; i < 64; i++) p->region_faite[i] = p->region_toutes[i] = 0;
    for (i = 0; i < 8; i++) p->parent_fait[i] = 0;
    p->nb_candidats = 0;
    p->nb_parents = 0;
}

void palette_ouvrir(struct Palette *p)
{
    int i;
    p->nb = 0;
    oublier(p);
    if (!carres[0]) {
        int c, k;
        for (i = 0; i < 511; i++) carres[i] = (long)(i - 255) * (i - 255);
        for (k = 0; k < 8; k++)
            for (c = 0; c < 256; c++) {
                loin32[k][c] = (unsigned short)au_plus_loin(c, k * 32, k * 32 + 31);
                pres32[k][c] = (unsigned short)au_plus_pres(c, k * 32, k * 32 + 31);
                if (k < 4) {
                    loin64[k][c] = (unsigned short)au_plus_loin(c, k * 64, k * 64 + 63);
                    pres64[k][c] = (unsigned short)au_plus_pres(c, k * 64, k * 64 + 63);
                }
            }
    }
}

void palette_vider(struct Palette *p) { oublier(p); }

int palette_ajouter(struct Palette *p, int stylo, int r, int v, int b)
{
    int i;
    if (p->nb >= PALETTE_MAX) return 0;
    p->rvb[p->nb][0] = (unsigned char)r;
    p->rvb[p->nb][1] = (unsigned char)v;
    p->rvb[p->nb][2] = (unsigned char)b;
    p->stylo[p->nb] = (unsigned char)stylo;
    p->nb++;
    oublier(p);                                           /* la table et les candidats sont à refaire */
    (void)i;
    return 1;
}

static long distance(const unsigned char *c, int r, int v, int b)
{
    return 2 * carres[r - c[0] + 255] + 4 * carres[v - c[1] + 255] + 3 * carres[b - c[2] + 255];
}

/* La couleur la plus proche (la première en cas d'égalité) ; on abandonne un candidat dès que sa distance
   partielle dépasse la meilleure. */
static int plus_proche(const unsigned char (*rvb)[3], int nb, int r, int v, int b, long *d)
{
    int i, k = 0;
    long meilleure = 0x7FFFFFFFL;
    const long *cr = carres + 255 + r, *cv = carres + 255 + v, *cb = carres + 255 + b;
    for (i = 0; i < nb; i++) {
        const unsigned char *c = rvb[i];
        long e = 4 * cv[-c[1]];
        if (e >= meilleure) continue;
        e += 3 * cb[-c[2]];
        if (e >= meilleure) continue;
        e += 2 * cr[-c[0]];
        if (e < meilleure) {
            meilleure = e;
            k = i;
        }
    }
    if (d) *d = nb ? meilleure : -1;
    return k;
}

/* ---- les candidats d'un cube : une couleur dont la distance au plus près du cube dépasse la plus petite des
   distances au plus loin ne peut être la plus proche d'aucun point du cube (méthode des tables inverses) ---- */


/* Les candidats d'un cube (ses bornes par axe : loin et pres, rouge, vert, bleu), parmi les n couleurs de liste
   (toutes si liste est NULL), écrits dans l'ordre des indices ; -1 s'ils dépassent place. Le seuil (la plus petite
   des distances au plus loin) n'est pris que parmi la liste : il peut être plus grand que parmi toutes, la liste
   rendue reste juste. */
static int filtrer(const struct Palette *p, const unsigned short *lr, const unsigned short *lv,
                   const unsigned short *lb, const unsigned short *pr, const unsigned short *pv,
                   const unsigned short *pb, const unsigned char *liste, int n, unsigned char *sortie, unsigned place)
{
    int k;
    unsigned m = 0;
    long seuil = 0x7FFFFFFFL;
    for (k = 0; k < n; k++) {
        const unsigned char *c = p->rvb[liste ? liste[k] : k];
        long d = 2 * (long)lr[c[0]] + 4 * (long)lv[c[1]] + 3 * (long)lb[c[2]];
        if (d < seuil) seuil = d;
    }
    for (k = 0; k < n; k++) {
        int i = liste ? liste[k] : k;
        const unsigned char *c = p->rvb[i];
        long d = 2 * (long)pr[c[0]] + 4 * (long)pv[c[1]] + 3 * (long)pb[c[2]];
        if (d > seuil) continue;
        if (m >= place) return -1;
        sortie[m++] = (unsigned char)i;
    }
    return (int)m;
}

/* Les candidats du grand cube pi (64 × 64 × 64), parmi toutes les couleurs. */
static void parent(struct Palette *p, int pi)
{
    int r = pi >> 4, v = (pi >> 2) & 3, b = pi & 3;
    int m = filtrer(p, loin64[r], loin64[v], loin64[b], pres64[r], pres64[v], pres64[b], 0, p->nb,
                    p->parents + p->nb_parents, (unsigned)(sizeof(p->parents) - p->nb_parents));
    p->parent_debut[pi] = (unsigned short)p->nb_parents;
    p->parent_nb[pi] = m < 0 ? PARENT_TOUTES : (unsigned short)m;
    if (m > 0) p->nb_parents += (unsigned)m;
    p->parent_fait[pi >> 3] |= (unsigned char)(1 << (pi & 7));
}

/* Un cube de 32 : ses candidats parmi ceux de son grand cube (une couleur qui ne peut être la plus proche d'aucun
   point du grand cube ne peut l'être d'aucun point du petit). */
static void region(struct Palette *p, int ri)
{
    int pi = ((ri >> 7) << 4) | (((ri >> 4) & 3) << 2) | ((ri >> 1) & 3);
    if (!(p->parent_fait[pi >> 3] & (1 << (pi & 7)))) parent(p, pi);
    int toutes = p->parent_nb[pi] == PARENT_TOUTES;
    unsigned debut = p->nb_candidats;
    int r = ri >> 6, v = (ri >> 3) & 7, b = ri & 7;
    int m = filtrer(p, loin32[r], loin32[v], loin32[b], pres32[r], pres32[v], pres32[b],
                    toutes ? 0 : p->parents + p->parent_debut[pi], toutes ? p->nb : p->parent_nb[pi],
                    p->candidats + debut, (unsigned)(sizeof(p->candidats) - debut));
    p->region_debut[ri] = (unsigned short)debut;
    if (m < 0 || m > 255) {                               /* plus de place : on cherchera parmi toutes */
        p->region_toutes[ri >> 3] |= (unsigned char)(1 << (ri & 7));
        p->region_nb[ri] = 0;
    } else {
        p->region_nb[ri] = (unsigned char)m;
        p->nb_candidats = debut + (unsigned)m;
    }
    p->region_faite[ri >> 3] |= (unsigned char)(1 << (ri & 7));
}

/* La couleur la plus proche, parmi les candidats du cube du point (même résultat que parmi toutes). */
static int plus_proche_region(struct Palette *p, int r, int v, int b, long *d)
{
    int ri = ((r >> 5) << 6) | ((v >> 5) << 3) | (b >> 5), i, k = 0;
    if (!(p->region_faite[ri >> 3] & (1 << (ri & 7)))) region(p, ri);
    const unsigned char *c = p->candidats + p->region_debut[ri];
    int n = p->region_nb[ri];
    if (p->region_toutes[ri >> 3] & (1 << (ri & 7))) {    /* la liste n'a pas tenu : celle du grand cube */
        int pi = ((ri >> 7) << 4) | (((ri >> 4) & 3) << 2) | ((ri >> 1) & 3);
        if (p->parent_nb[pi] == PARENT_TOUTES) return plus_proche(p->rvb, p->nb, r, v, b, d);
        c = p->parents + p->parent_debut[pi];
        n = p->parent_nb[pi];
    }
    long meilleure = 0x7FFFFFFFL;
    const long *cr = carres + 255 + r, *cv = carres + 255 + v, *cb = carres + 255 + b;
    for (i = 0; i < n; i++) {
        const unsigned char *x = p->rvb[c[i]];
        long e = 4 * cv[-x[1]];
        if (e >= meilleure) continue;
        e += 3 * cb[-x[2]];
        if (e >= meilleure) continue;
        e += 2 * cr[-x[0]];
        if (e < meilleure) {
            meilleure = e;
            k = c[i];
        }
    }
    if (d) *d = n ? meilleure : -1;
    return k;
}

/* La distance à la palette de chaque point de la grille 8×8×8 (S64). La distance se sépare par axe : pour chaque
   couleur, 8 valeurs par axe suffisent (une addition par point), et une rangée de 8 points n'est parcourue que si
   la couleur peut y faire mieux que le pire de ses points. Même résultat que plus_proche sur toutes les couleurs
   (seule la distance compte, pas l'indice). */
static void distances_grille(const struct Palette *p, long dmin[512])
{
    long pire[64];                                        /* le plus loin de chaque rangée (rouge, vert) */
    int c, k, gr, gv, gb;
    for (k = 0; k < 512; k++) dmin[k] = 0x7FFFFFFFL;
    for (k = 0; k < 64; k++) pire[k] = 0x7FFFFFFFL;
    for (c = 0; c < p->nb; c++) {
        const unsigned char *x = p->rvb[c];
        long R[8], V[8], B[8], bmin = 0x7FFFFFFFL;
        for (k = 0; k < 8; k++) {
            int g = k * 255 / 7;
            R[k] = 2 * carres[g - x[0] + 255];
            V[k] = 4 * carres[g - x[1] + 255];
            B[k] = 3 * carres[g - x[2] + 255];
            if (B[k] < bmin) bmin = B[k];
        }
        for (gr = 0; gr < 8; gr++)
            for (gv = 0; gv < 8; gv++) {
                long a = R[gr] + V[gv], max = 0;
                long *d = dmin + (gr << 6) + (gv << 3);
                int ri = (gr << 3) | gv;
                if (a + bmin >= pire[ri]) continue;      /* rien à gagner sur cette rangée */
                for (gb = 0; gb < 8; gb++) {
                    long e = a + B[gb];
                    if (e < d[gb]) d[gb] = e;
                    if (d[gb] > max) max = d[gb];
                }
                pire[ri] = max;
            }
    }
}

int palette_combler(struct Palette *p, int n, unsigned char rvb[][3])
{
    long dmin[512];              /* distance de chaque couleur de la grille 8×8×8 à la palette */
    int k, i;
    if (n > 8) n = 8;
#define GRILLE(i, rang) ((((i) >> (rang)) & 7) * 255 / 7)
    distances_grille(p, dmin);                            /* l'ordre de numpy : rouge, puis vert, puis bleu */
    for (k = 0; k < n; k++) {
        long pire = -1;
        int choisi = 0;
        for (i = 0; i < 512; i++)
            if (dmin[i] > pire) {
                pire = dmin[i];
                choisi = i;
            }
        rvb[k][0] = (unsigned char)GRILLE(choisi, 6);
        rvb[k][1] = (unsigned char)GRILLE(choisi, 3);
        rvb[k][2] = (unsigned char)GRILLE(choisi, 0);
        for (i = 0; i < 512; i++) {                       /* la nouvelle couleur sert peut-être mieux certaines */
            long d = distance(rvb[k], GRILLE(i, 6), GRILLE(i, 3), GRILLE(i, 0));
            if (d < dmin[i]) dmin[i] = d;
        }
    }
#undef GRILLE
    return n;
}

/* La table, au fil des besoins : le calcul, rare, est à part, pour que le cas courant reste court. */
static int __attribute__((noinline)) calculer(struct Palette *p, unsigned i)
{
    int r5 = (int)(i >> 10), v5 = (int)(i >> 5) & 31, b5 = (int)i & 31;
    p->table[i] = (unsigned char)plus_proche_region(p, (r5 << 3) | (r5 >> 2), (v5 << 3) | (v5 >> 2),
                                                    (b5 << 3) | (b5 >> 2), 0);
    p->connue[i >> 3] |= (unsigned char)(1 << (i & 7));
    return p->table[i];
}

static inline int proche(struct Palette *p, int r, int v, int b)
{
    unsigned i = ((unsigned)(r >> 3) << 10) | ((unsigned)(v >> 3) << 5) | (unsigned)(b >> 3);
    return (p->connue[i >> 3] & (1 << (i & 7))) ? p->table[i] : calculer(p, i);
}

int palette_proche(struct Palette *p, int r, int v, int b)
{
    return proche(p, r, v, b);
}

void trame_ouvrir(struct Trame *t, struct Palette *p, int largeur, short *travail)
{
    int i;
    t->p = p;
    t->largeur = largeur;
    t->ligne = travail;
    t->suivante = travail + (largeur + 2) * 3;
    for (i = 0; i < 2 * (largeur + 2) * 3; i++) travail[i] = 0;
}

static inline int borne(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

/* « Sierra Lite » : la moitié de l'erreur au pixel suivant, un quart à chacun des deux pixels en dessous (à gauche et
   juste dessous). La sonde S20 l'a trouvée un peu meilleure que Floyd-Steinberg, pour moins de calcul.
   e pointe sur les erreurs du pixel x dans la ligne en cours (e + 3 : le suivant) ; s sur celles du pixel x - 1
   dans la ligne suivante (s + 3 : x). */
void trame_ligne(struct Trame *t, const unsigned char *rvb, unsigned char *stylos)
{
    struct Palette *p = t->p;
    short *e = t->ligne + 3, *s = t->suivante;
    int x, n = t->largeur;
    for (x = 0; x < (n + 2) * 3; x++) s[x] = 0;
    for (x = 0; x < n; x++, rvb += 3, e += 3, s += 3) {
        int r = borne(rvb[0] + e[0]), v = borne(rvb[1] + e[1]), b = borne(rvb[2] + e[2]);
        int k = proche(p, r, v, b);
        const unsigned char *c = p->rvb[k];
        int er = r - c[0], ev = v - c[1], eb = b - c[2];
        stylos[x] = p->stylo[k];
        e[3] = (short)(e[3] + (er >> 1));
        e[4] = (short)(e[4] + (ev >> 1));
        e[5] = (short)(e[5] + (eb >> 1));
        er >>= 2;
        ev >>= 2;
        eb >>= 2;
        s[0] = (short)(s[0] + er);
        s[1] = (short)(s[1] + ev);
        s[2] = (short)(s[2] + eb);
        s[3] = (short)(s[3] + er);
        s[4] = (short)(s[4] + ev);
        s[5] = (short)(s[5] + eb);
    }
    short *ancienne = t->ligne;
    t->ligne = t->suivante;
    t->suivante = ancienne;
}
