/* trame.c : des pixels RVB aux stylos de l'écran (trame.h). */
#include <string.h>
#include "trame.h"

/* Deux, trois et quatre fois les carrés de -255 à 255 : la distance pondérée sans multiplication (le 68020 multiplie lentement). */
static long fois2[511], fois3[511], fois4[511];
/* Au premier besoin après un changement de couleurs : la table vide, et les couleurs par vert croissant (à vert égal, par rang). */
static void preparer(struct Palette *p)
{
    short place[257];
    int i, n;
    memset(p->table, 0, sizeof(p->table));
    memset(p->connue, 0, sizeof(p->connue));
    memset(place, 0, sizeof(place));
    for (i = 0; i < p->nb; i++) place[p->rvb[i][1] + 1]++;
    for (i = 0; i < 256; i++) place[i + 1] = (short)(place[i + 1] + place[i]);   /* où commence chaque vert */
    for (i = 0; i < 32; i++) p->depuis[i] = place[i << 3 | i >> 2];
    for (i = 0; i < p->nb; i++) {
        n = place[p->rvb[i][1]]++;
        p->tri[n].r = p->rvb[i][0];
        p->tri[n].v = p->rvb[i][1];
        p->tri[n].b = p->rvb[i][2];
        p->tri[n].k = (unsigned char)i;
        p->contre[i] = VOIES(256 - p->rvb[i][0], 256 - p->rvb[i][1], 256 - p->rvb[i][2]);
    }
    p->prete = 1;
}

void palette_ouvrir(struct Palette *p)
{
    int i;
    p->nb = p->prete = 0;
    if (fois2[0]) return;
    for (i = 0; i < 511; i++) {
        const long c = (long)(i - 255) * (i - 255);
        fois2[i] = 2 * c, fois3[i] = 3 * c, fois4[i] = 4 * c;
    }
}

void palette_vider(struct Palette *p) { p->prete = 0; }

int palette_ajouter(struct Palette *p, int stylo, int r, int v, int b)
{
    if (p->nb >= PALETTE_MAX) return 0;
    p->rvb[p->nb][0] = (unsigned char)r;
    p->rvb[p->nb][1] = (unsigned char)v;
    p->rvb[p->nb][2] = (unsigned char)b;
    p->stylo[p->nb] = (unsigned char)stylo;
    p->nb++;
    p->prete = 0;                                         /* la table est à refaire */
    return 1;
}

static long distance(const unsigned char *c, int r, int v, int b)
{
    return fois2[r - c[0] + 255] + fois4[v - c[1] + 255] + fois3[b - c[2] + 255];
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
            R[k] = fois2[g - x[0] + 255];
            V[k] = fois4[g - x[1] + 255];
            B[k] = fois3[g - x[2] + 255];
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

#define HUIT 8
#define CONNUE(p, i) ((p)->connue[(i) >> 6] & (1 << ((i) >> 3 & 7)))
/* La case d'une couleur en voies : quatre bits de rouge, cinq de vert, quatre de bleu. Son milieu : 17 r, v << 3 | v >> 2, 17 b. Plus fine, la table ne donne pas de plus belles images : la trame rend
   à leurs voisins ce qu'elle arrondit (S200 : le même écart, au centième de dB, de 4 096 à 262 144 cases). */
#define CASE_DE(x) (((x) >> 15 & 0x1E00) | ((x) >> 9 & 0x1F0) | ((x) >> 4 & 15))

/* La table, au fil des besoins, huit cases voisines en bleu à la fois : la couleur la plus proche du milieu de chacune, la première en cas d'égalité. Elles ont le même rouge et le même vert : une couleur que son
   vert, son rouge et son écart de bleu à la plus proche des huit mettent déjà plus loin que ce qu'a la moins bien servie n'en sert aucune. On part de ce qu'ont huit cases voisines, si elles sont connues, puis on
   s'écarte de leur vert, vers le haut et vers le bas, jusqu'à ce qu'il suffise à dire non. */
static int __attribute__((noinline)) calculer(struct Palette *p, unsigned i)
{
    const int v5 = (int)(i >> 4) & 31, b0 = 17 * (int)(i & 8), b7 = b0 + 7 * 17;
    const long *const cr = fois2 + 255 + 17 * (int)(i >> 9), *const cv = fois4 + 255 + (v5 << 3 | v5 >> 2), *const cb = fois3 + 255 + b0, *b;
    const unsigned u = i & ~(HUIT - 1U), v = CONNUE(p, u ^ 8) ? u ^ 8 : CONNUE(p, u ^ 16) ? u ^ 16 : CONNUE(p, u ^ 512) ? u ^ 512 : u;
    const struct ParVert *const milieu = p->tri + p->depuis[v5], *c;
    unsigned char *const t = p->table + u;
    long m[HUIT], pire = 0x7FFFFFFFL, e, f;
    int j, k, mieux;
    for (j = 0; j < HUIT; j++) m[j] = pire;
    /* Une case de la rangée. */
#define CASE(n) if ((f = e + b[17 * (n)]) <= m[n] && (f < m[n] || k < t[n])) m[n] = f, t[n] = (unsigned char)k, mieux = 1
#define ESSAYER                                                                                                                     \
    mieux = 0;                                                                                                                      \
    CASE(0); CASE(1); CASE(2); CASE(3); CASE(4); CASE(5); CASE(6); CASE(7);                                                         \
    if (mieux) for (pire = m[0], j = 1; j < HUIT; j++) if (m[j] > pire) pire = m[j]
    if (v != u) {
        const unsigned char *w = p->table + v;
        int n;
        for (n = 0; n < HUIT; n++) {
            const unsigned char *x;
            if (n && w[n] == w[n - 1]) continue;
            k = w[n];
            x = p->rvb[k];
            e = cv[-x[1]] + cr[-x[0]];
            b = cb - x[2];
            ESSAYER;
        }
    }
#define UNE                                                                                                                         \
    if ((e = cv[-c->v]) > pire) break;                                                                                              \
    if ((e += cr[-c->r]) > pire) continue;                                                                                          \
    k = c->b;                                                                                                                       \
    b = cb - k;                                                                                                                     \
    if (k < b0 ? e + b[0] > pire : k > b7 && e + b[7 * 17] > pire) continue;                                                            \
    k = c->k;                                                                                                                       \
    ESSAYER
    {
        const struct ParVert *const fin = p->tri + p->nb;
        for (c = milieu; c < fin; c++) {
            UNE;
        }
    }
    for (c = milieu; c-- > p->tri;) {
        UNE;
    }
#undef UNE
#undef ESSAYER
#undef CASE
    p->connue[i >> 6] |= (unsigned char)(1 << (i >> 3 & 7));
    return p->table[i];
}

/* Une case inconnue porte 0 : le bit n'est lu que pour la première couleur. */
static inline int proche(struct Palette *p, unsigned i)
{
    const int k = p->table[i];
    return k || CONNUE(p, i) ? k : calculer(p, i);
}

int palette_proche(const struct Palette *p, int r, int v, int b)
{
    long m = 0x7FFFFFFFL;
    int i, k = 0;
    for (i = 0; i < p->nb; i++) {
        const long d = distance(p->rvb[i], r, v, b);
        if (d < m) m = d, k = i;
    }
    return k;
}

void trame_ouvrir(struct Trame *t, struct Palette *p, int largeur, unsigned *travail)
{
    int i;
    if (!p->prete) preparer(p);
    t->p = p;
    t->largeur = largeur;
    t->erreurs = travail;
    for (i = 0; i < largeur; i++) travail[i] = PARTOUT(128);
}

/* « Sierra Lite » : la moitié de l'erreur au pixel suivant, un quart à chacun des deux pixels en dessous (à gauche et
   juste dessous). La sonde S20 l'a trouvée un peu meilleure que Floyd-Steinberg, pour moins de calcul.
   S200 : les trois composantes à la fois. Une moitié et un quart d'erreur sont gardés plus 128 et plus 64, jamais négatifs ; ce que deux quarts laissent au pixel du dessous aussi plus 128 : le pixel, l'erreur
   d'en haut et celle d'à côté font la valeur plus 256, de 0 à 764. Une seule rangée d'erreurs : la place d'un pixel, lue, reçoit celle de la ligne suivante. */
void trame_ligne(struct Trame *t, const unsigned *voies, unsigned char *stylos)
{
    struct Palette *p = t->p;
    unsigned *e = t->erreurs, moitie = PARTOUT(128), quart = 0;
    const unsigned char *fin = stylos + t->largeur;
    if (!p->nb) {
        memset(stylos, 0, (unsigned long)t->largeur);
        return;
    }
    while (stylos < fin) {
        unsigned x = *voies++ + *e + moitie;
        int k;
        BORNER_VOIES(x);
        k = proche(p, CASE_DE(x));
        *stylos++ = p->stylo[k];
        x += p->contre[k];                               /* l'erreur, plus 256 */
        moitie = x >> 1 & PARTOUT(255);
        x = x >> 2 & PARTOUT(127);
        if (quart) e[-1] = quart + x;
        quart = x;
        e++;
    }
    e[-1] = quart + PARTOUT(64);
}
