/* vp8l.c : le décodeur WebP sans perte (VP8L) de Caravelle (vp8l.h), d'après la RFC 9649, section 3.
 *
 * Lecture des bits du poids faible au poids fort. Un code préfixe est gardé sous forme canonique : le nombre de codes
 * de chaque longueur et ses symboles dans l'ordre des codes (comme « puff » de zlib), plus une table directe des
 * codes de 7 bits au plus ; un code à un seul symbole ne lit aucun bit. Tout ce qui est pris dans la zone de travail
 * l'est en pile : les images de sous-résolution (transformations, image d'entropie) et les groupes de codes restent
 * jusqu'à la fin ; ce qui ne sert qu'à décoder une image de sous-résolution est rendu aussitôt. Tout le calcul est en
 * entiers non signés de 32 bits utiles : le PC rend les mêmes pixels que l'Amiga. */
#include "vp8l.h"

#define LONGUEUR_MAX 15          /* la plus longue des longueurs de codes */
#define RAPIDE 7                 /* bits de la table directe */
#define CACHE_BITS_MAX 11
#define ALPHABET_VERT_MAX (256 + 24 + (1 << CACHE_BITS_MAX))
#define TRANSFORMATIONS 4
#define TAILLE_MAX 16384         /* 14 bits de largeur et de hauteur */

enum { T_PREDICTEUR = 0, T_COULEUR = 1, T_VERT = 2, T_INDEX = 3 };

/* ---- la zone de travail, en pile ---- */

struct Pile {
    unsigned char *base;
    unsigned long taille, pris;
};

static void *prendre(struct Pile *p, unsigned long n)
{
    unsigned char *r;
    n = (n + 7) & ~7UL;
    if (n > p->taille - p->pris) return 0;
    r = p->base + p->pris;
    p->pris += n;
    return r;
}

/* ---- la lecture des bits ---- */

struct Lecteur {
    const unsigned char *p, *fin;
    unsigned long acc;           /* les bits à lire, le prochain au poids faible */
    int nbits;
    unsigned long zeros;         /* RC6 : octets de zéro ajoutés après la fin des données */
};

static void lecteur_ouvrir(struct Lecteur *l, const unsigned char *d, unsigned long n)
{
    l->p = d;
    l->fin = d + n;
    l->acc = 0;
    l->nbits = 0;
    l->zeros = 0;
}

/* Au moins 17 bits dans l'accumulateur, 25 près de la fin ; après elle, des zéros (zeros compte le dépassement). */
static void remplir(struct Lecteur *l)
{
    if (l->fin - l->p >= 2) {                            /* RC6 : deux octets d'un coup */
        if (l->nbits <= 16) {
            l->acc |= ((unsigned long)l->p[0] | ((unsigned long)l->p[1] << 8)) << l->nbits;
            l->p += 2;
            l->nbits += 16;
        }
        return;
    }
    while (l->nbits <= 24) {
        unsigned long c = 0;
        if (l->p < l->fin) c = *l->p++;
        else l->zeros++;
        l->acc |= c << l->nbits;
        l->nbits += 8;
    }
}

static unsigned long bits(struct Lecteur *l, int n)
{
    unsigned long v;
    if (!n) return 0;
    if (l->nbits < n) remplir(l);
    if (l->nbits < n) {                                  /* jamais avec n de 16 au plus ; par prudence, en deux fois */
        v = bits(l, n - 8);
        return v | (bits(l, 8) << (n - 8));
    }
    v = l->acc & ((1UL << n) - 1);
    l->acc >>= n;
    l->nbits -= n;
    return v;
}

static int depasse(const struct Lecteur *l)
{
    return l->zeros * 8 > (unsigned long)l->nbits;       /* des zéros ajoutés ont été lus */
}

/* ---- les codes préfixes ---- */

struct Code {
    unsigned short compte[LONGUEUR_MAX + 1];   /* codes de chaque longueur */
    unsigned short *symboles;                  /* dans l'ordre des codes canoniques */
    unsigned short rapide[1 << RAPIDE];        /* (longueur << 12) | symbole, 0 : code plus long */
    unsigned short limite[LONGUEUR_MAX + 1];   /* RC6 : au-delà de RAPIDE bits, la fin (exclue) des codes de cette longueur,
                                                  cadrés à 15 bits ; et l'indice de leur premier symbole moins leur
                                                  premier code */
    short ecart[LONGUEUR_MAX + 1];
    int unique;                                /* le seul symbole (aucun bit lu), ou -1 */
};

struct Groupe {
    struct Code c[5];            /* vert (et longueurs, cache), rouge, bleu, alpha, distance */
};

struct Transformation {
    int type, bits, largeur;     /* la largeur de l'image quand elle a été lue */
    unsigned long *donnees;      /* image de sous-résolution, ou palette de 256 couleurs */
};

struct Decodeur {
    struct Lecteur l;
    struct Pile pile;
    unsigned char longueurs[ALPHABET_VERT_MAX];
    struct Transformation t[TRANSFORMATIONS];
    int nb_t, vues;
    unsigned char *vert;         /* S171 : la sortie n'est que le vert de chaque pixel */
    int (*arret)(void *ctx);     /* faut-il s'arrêter ? NULL : jamais */
    void *arret_ctx;
};

static const unsigned char ordre_longueurs[19] = {17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};

/* Les 120 distances proches (xi, yi) de la RFC 9649, section 3.6.2.2.1. */
static const signed char distances[120][2] = {
    {0, 1}, {1, 0}, {1, 1}, {-1, 1}, {0, 2}, {2, 0}, {1, 2}, {-1, 2}, {2, 1}, {-2, 1}, {2, 2}, {-2, 2}, {0, 3},
    {3, 0}, {1, 3}, {-1, 3}, {3, 1}, {-3, 1}, {2, 3}, {-2, 3}, {3, 2}, {-3, 2}, {0, 4}, {4, 0}, {1, 4}, {-1, 4},
    {4, 1}, {-4, 1}, {3, 3}, {-3, 3}, {2, 4}, {-2, 4}, {4, 2}, {-4, 2}, {0, 5}, {3, 4}, {-3, 4}, {4, 3}, {-4, 3},
    {5, 0}, {1, 5}, {-1, 5}, {5, 1}, {-5, 1}, {2, 5}, {-2, 5}, {5, 2}, {-5, 2}, {4, 4}, {-4, 4}, {3, 5}, {-3, 5},
    {5, 3}, {-5, 3}, {0, 6}, {6, 0}, {1, 6}, {-1, 6}, {6, 1}, {-6, 1}, {2, 6}, {-2, 6}, {6, 2}, {-6, 2}, {4, 5},
    {-4, 5}, {5, 4}, {-5, 4}, {3, 6}, {-3, 6}, {6, 3}, {-6, 3}, {0, 7}, {7, 0}, {1, 7}, {-1, 7}, {5, 5}, {-5, 5},
    {7, 1}, {-7, 1}, {4, 6}, {-4, 6}, {6, 4}, {-6, 4}, {2, 7}, {-2, 7}, {7, 2}, {-7, 2}, {3, 7}, {-3, 7}, {7, 3},
    {-7, 3}, {5, 6}, {-5, 6}, {6, 5}, {-6, 5}, {8, 0}, {4, 7}, {-4, 7}, {7, 4}, {-7, 4}, {8, 1}, {8, 2}, {6, 6},
    {-6, 6}, {8, 3}, {5, 7}, {-5, 7}, {7, 5}, {-7, 5}, {8, 4}, {6, 7}, {-6, 7}, {7, 6}, {-7, 6}, {8, 5}, {7, 7},
    {-7, 7}, {8, 6}, {8, 7}
};

/* Construit le code canonique des longueurs lg[0..n[ ; symboles : n places (ou plus) fournies. Un code complet, ou
   un seul symbole ; trop de codes d'une longueur, aucun symbole, ou un code incomplet : VP8L_ABIME. */
static int construire(struct Code *c, const unsigned char *lg, int n, unsigned short *symboles)
{
    unsigned short prochain[LONGUEUR_MAX + 2];
    long reste = 1;
    int i, nb = 0, l;
    for (l = 0; l <= LONGUEUR_MAX; l++) c->compte[l] = 0;
    for (i = 0; i < (1 << RAPIDE); i++) c->rapide[i] = 0;
    for (i = 0; i < n; i++) {
        if (lg[i] > LONGUEUR_MAX) return VP8L_ABIME;
        if (lg[i]) {
            c->compte[lg[i]]++;
            nb++;
        }
    }
    c->symboles = symboles;
    c->unique = -1;
    if (!nb) return VP8L_ABIME;
    if (nb == 1) {                                       /* un seul symbole : aucun bit à lire */
        for (i = 0; i < n && !lg[i]; i++) {}
        c->unique = i;
        symboles[0] = (unsigned short)i;
        return VP8L_OK;
    }
    for (l = 1; l <= LONGUEUR_MAX; l++) {
        reste = reste * 2 - c->compte[l];
        if (reste < 0) return VP8L_ABIME;                 /* trop de codes */
    }
    if (reste) return VP8L_ABIME;                         /* code incomplet */
    prochain[1] = 0;
    for (l = 1; l < LONGUEUR_MAX; l++) prochain[l + 1] = (unsigned short)(prochain[l] + c->compte[l]);
    for (i = 0; i < n; i++) if (lg[i]) symboles[prochain[lg[i]]++] = (unsigned short)i;
    {                                                    /* RC6 : les limites des codes longs */
        unsigned long code = 0, k = 0;
        for (l = 1; l <= LONGUEUR_MAX; l++) {
            c->ecart[l] = (short)((long)k - (long)code);
            code += c->compte[l];
            k += c->compte[l];
            c->limite[l] = (unsigned short)(code << (LONGUEUR_MAX - l));
            code <<= 1;
        }
    }
    /* La table directe : chaque code de RAPIDE bits au plus, ses bits renversés (le premier lu au poids faible). */
    {
        unsigned long code = 0;
        int k = 0;
        for (l = 1; l <= RAPIDE; l++) {
            int j;
            for (j = 0; j < c->compte[l]; j++, k++, code++) {
                unsigned long r = 0, x = code;
                int b, pas;
                for (b = 0; b < l; b++) {
                    r = (r << 1) | (x & 1);
                    x >>= 1;
                }
                for (pas = (int)r; pas < (1 << RAPIDE); pas += 1 << l)
                    c->rapide[pas] = (unsigned short)((l << 12) | symboles[k]);
            }
            code <<= 1;
        }
    }
    return VP8L_OK;
}

/* Les 8 bits de chaque octet, renversés (RC6). */
#define R2(n) (n), (n) + 2 * 64, (n) + 1 * 64, (n) + 3 * 64
#define R4(n) R2(n), R2((n) + 2 * 16), R2((n) + 1 * 16), R2((n) + 3 * 16)
#define R6(n) R4(n), R4((n) + 2 * 4), R4((n) + 1 * 4), R4((n) + 3 * 4)
static const unsigned char renverse[256] = {R6(0), R6(2), R6(1), R6(3)};

/* Un code plus long que RAPIDE : v, les 15 prochains bits, le premier lu au poids fort ; *n reçoit sa longueur. Rend le
   symbole, ou -1. */
static int symbole_long(const struct Code *c, unsigned long v, int *n)
{
    int l;
    for (l = RAPIDE + 1; l <= LONGUEUR_MAX; l++)
        if (v < c->limite[l]) {
            *n = l;
            return c->symboles[(long)(v >> (LONGUEUR_MAX - l)) + c->ecart[l]];
        }
    /* la dernière limite d'un code complet est 32768 : elle tient dans 16 bits, et v est toujours dessous */
    return -1;
}
#define QUINZE(acc) (((unsigned long)renverse[(acc) & 0xFF] << 7) | (renverse[((acc) >> 8) & 0x7F] >> 1))

/* Un symbole, ou -1 si les bits ne forment aucun code. */
static int symbole(struct Lecteur *lt, const struct Code *c)
{
    int l, s;
    if (c->unique >= 0) return c->unique;
    if (lt->nbits < LONGUEUR_MAX) remplir(lt);
    {
        unsigned e = c->rapide[lt->acc & ((1 << RAPIDE) - 1)];
        if (e) {
            int n = (int)(e >> 12);
            lt->acc >>= n;
            lt->nbits -= n;
            return (int)(e & 0xFFF);
        }
    }
    s = symbole_long(c, QUINZE(lt->acc), &l);
    if (s >= 0) {
        lt->acc >>= l;
        lt->nbits -= l;
    }
    return s;
}

/* Lit un code préfixe d'un alphabet de n symboles et le construit (ses symboles pris dans la pile). */
static int lire_code(struct Decodeur *d, int n, struct Code *c)
{
    struct Lecteur *l = &d->l;
    unsigned char *lg = d->longueurs;
    unsigned short *symboles;
    int i, r;
    for (i = 0; i < n; i++) lg[i] = 0;
    if (bits(l, 1)) {                                    /* code simple : 1 ou 2 symboles de longueur 1 */
        int deux = (int)bits(l, 1);
        int s0 = (int)bits(l, bits(l, 1) ? 8 : 1);
        if (s0 >= n) return VP8L_ABIME;
        lg[s0] = 1;
        if (deux) {
            int s1 = (int)bits(l, 8);
            if (s1 >= n) return VP8L_ABIME;
            lg[s1] = 1;
        }
    } else {                                             /* code normal, par un code des longueurs de codes */
        unsigned char lgl[19];
        unsigned short syml[19];
        struct Code cl;
        int nb = 4 + (int)bits(l, 4), max, precedente = 8;
        for (i = 0; i < 19; i++) lgl[i] = 0;
        for (i = 0; i < nb; i++) lgl[ordre_longueurs[i]] = (unsigned char)bits(l, 3);
        if ((r = construire(&cl, lgl, 19, syml)) != VP8L_OK) return r;
        if (bits(l, 1)) {
            int nbits = 2 + 2 * (int)bits(l, 3);
            max = 2 + (int)bits(l, nbits);
            if (max > n) return VP8L_ABIME;
        } else {
            max = n;
        }
        for (i = 0; i < n;) {
            int s;
            if (max-- == 0) break;
            s = symbole(l, &cl);
            if (s < 0) return VP8L_ABIME;
            if (s < 16) {
                lg[i++] = (unsigned char)s;
                if (s) precedente = s;
            } else {
                int fois = s == 16 ? 3 + (int)bits(l, 2) : s == 17 ? 3 + (int)bits(l, 3) : 11 + (int)bits(l, 7);
                int v = s == 16 ? precedente : 0;
                if (i + fois > n) return VP8L_ABIME;
                while (fois-- > 0) lg[i++] = (unsigned char)v;
            }
        }
        if (depasse(l)) return VP8L_ABIME;
    }
    {
        int nb = 0;
        for (i = 0; i < n; i++) nb += lg[i] != 0;
        symboles = (unsigned short *)prendre(&d->pile, (unsigned long)(nb ? nb : 1) * sizeof(unsigned short));
        if (!symboles) return VP8L_TRAVAIL;
    }
    return construire(c, lg, n, symboles);
}

/* ---- les pixels ---- */

static unsigned long argb_vers(int a, int r, int v, int b)
{
    return ((unsigned long)a << 24) | ((unsigned long)r << 16) | ((unsigned long)v << 8) | (unsigned long)b;
}

static unsigned long cle_cache(unsigned long argb, int bits_cache)
{
    return ((0x1E35A7BDUL * argb) & 0xFFFFFFFFUL) >> (32 - bits_cache);
}

/* Une longueur ou une distance depuis son code préfixe et ses bits supplémentaires (RFC 9649, 3.6.2.2). */
static unsigned long valeur_prefixe(struct Lecteur *l, int p)
{
    int extra;
    if (p < 4) return (unsigned long)p + 1;
    extra = (p - 2) >> 1;
    return ((unsigned long)(2 + (p & 1)) << extra) + bits(l, extra) + 1;
}

/* Décode largeur × hauteur pixels (une image codée : littéraux, références arrière, cache) dans px. groupes : nb
   groupes de codes ; meta : l'image d'entropie (ou 0), de largeur meta_l, blocs de 2^meta_bits ; cache : 2^bits_cache
   couleurs mises à zéro (ou 0). */
static int pixels(struct Decodeur *d, unsigned long *px, int largeur, int hauteur, const struct Groupe *groupes,
                  int nb, const unsigned long *meta, int meta_bits, int meta_l, unsigned long *cache, int bits_cache)
{
    struct Lecteur *l = &d->l;
    unsigned long total = (unsigned long)largeur * (unsigned long)hauteur, i = 0;
    unsigned long taille_cache = cache ? 1UL << bits_cache : 0;
    int x = 0, y = 0, ancien_y = -1, change = 0;         /* change : la colonne où le groupe peut changer, sur cette rangée */
    const struct Groupe *g = groupes;
    while (i < total) {
        int s;
        if (y != ancien_y) {                              /* une rangée de plus : les données suivent-elles ? */
            if (depasse(l)) return VP8L_ABIME;
            if (d->arret && d->arret(d->arret_ctx)) return VP8L_ARRETE;
            ancien_y = y;
            change = 0;
        }
        if (meta && x >= change) {
            unsigned long k = (meta[(unsigned long)(y >> meta_bits) * (unsigned long)meta_l + (unsigned long)(x >> meta_bits)]
                               >> 8) & 0xFFFF;
            if (k >= (unsigned long)nb) return VP8L_ABIME;
            g = &groupes[k];
            change = ((x >> meta_bits) + 1) << meta_bits;
        }
        {                                                 /* RC6 : les bits dans des variables, les quatre codes à la suite */
            unsigned long acc = l->acc;
            int nbits = l->nbits;
            int r, b, a;
#define LIRE(v, k) do { \
            const struct Code *c = &g->c[k]; \
            if (c->unique >= 0) v = c->unique; \
            else { \
                unsigned e; \
                if (nbits < LONGUEUR_MAX) { \
                    if (l->fin - l->p >= 2) { \
                        acc |= ((unsigned long)l->p[0] | ((unsigned long)l->p[1] << 8)) << nbits; \
                        l->p += 2; \
                        nbits += 16; \
                    } else { \
                        l->acc = acc; \
                        l->nbits = nbits; \
                        remplir(l); \
                        acc = l->acc; \
                        nbits = l->nbits; \
                    } \
                } \
                e = c->rapide[acc & ((1 << RAPIDE) - 1)]; \
                if (e) { \
                    int n = (int)(e >> 12); \
                    acc >>= n; \
                    nbits -= n; \
                    v = (int)(e & 0xFFF); \
                } else { \
                    int n = 0; \
                    v = symbole_long(c, QUINZE(acc), &n); \
                    acc >>= n; \
                    nbits -= n; \
                } \
            } \
        } while (0)
            LIRE(s, 0);
            if (s < 0) return VP8L_ABIME;
            if (s < 256) {                                /* un littéral : vert, puis rouge, bleu, alpha */
                LIRE(r, 1);
                LIRE(b, 2);
                LIRE(a, 3);
                l->acc = acc;
                l->nbits = nbits;
                if (r < 0 || b < 0 || a < 0 || r > 255 || b > 255 || a > 255) return VP8L_ABIME;
                px[i] = argb_vers(a, r, s, b);
                if (cache) cache[cle_cache(px[i], bits_cache)] = px[i];
                i++;
                if (++x == largeur) {
                    x = 0;
                    y++;
                }
                continue;
            }
            l->acc = acc;
            l->nbits = nbits;
#undef LIRE
        }
        if (s < 256 + 24) {                               /* une référence arrière */
            unsigned long n = valeur_prefixe(l, s - 256), dist, k;
            int sd = symbole(l, &g->c[4]);
            if (sd < 0 || sd >= 40) return VP8L_ABIME;
            dist = valeur_prefixe(l, sd);
            if (dist > 120) {
                dist -= 120;
            } else {
                long dl = (long)distances[dist - 1][0] + (long)distances[dist - 1][1] * (long)largeur;
                dist = dl < 1 ? 1 : (unsigned long)dl;
            }
            if (dist > i || n > total - i) return VP8L_ABIME;
            for (k = 0; k < n; k++, i++) {
                px[i] = px[i - dist];
                if (cache) cache[cle_cache(px[i], bits_cache)] = px[i];
            }
            x += (int)(n % (unsigned long)largeur);
            y += (int)(n / (unsigned long)largeur);
            if (x >= largeur) {
                x -= largeur;
                y++;
            }
        } else {                                          /* une couleur du cache */
            unsigned long k = (unsigned long)(s - 256 - 24);
            if (k >= taille_cache) return VP8L_ABIME;
            px[i] = cache[k];
            cache[cle_cache(px[i], bits_cache)] = px[i];
            i++;
            if (++x == largeur) {
                x = 0;
                y++;
            }
        }
    }
    return depasse(l) ? VP8L_ABIME : VP8L_OK;
}

/* S171 : la même, un octet par pixel : son vert. Le rouge et le bleu doivent être nuls. L'opacité, lue, ne sert qu'à la clé du cache et au
   prédicteur : elle doit être constante, donc la même partout, ou, derrière un prédicteur, d'un écart nul sauf au premier pixel. */
static int pixels_verts(struct Decodeur *d, unsigned char *px, int largeur, int hauteur, const struct Groupe *groupes,
                        int nb, const unsigned long *meta, int meta_bits, int meta_l, unsigned long *cache, int bits_cache)
{
    struct Lecteur *l = &d->l;
    unsigned long total = (unsigned long)largeur * (unsigned long)hauteur, i = 0, taille_cache = cache ? 1UL << bits_cache : 0;
    int x = 0, y = 0, ancien_y = -1, k, a0 = 0, a = 0, predit = 0;
    const struct Groupe *g = groupes;
    for (k = 0; k < nb; k++) if (groupes[k].c[1].unique || groupes[k].c[2].unique) return VP8L_NON_PRIS;
    for (k = 0; k < d->nb_t; k++) predit |= d->t[k].type == T_PREDICTEUR;
    while (i < total) {
        int s;
        unsigned long n = 1, dist = 0;
        if (meta) {
            unsigned long m = (meta[(unsigned long)(y >> meta_bits) * (unsigned long)meta_l + (unsigned long)(x >> meta_bits)] >> 8) & 0xFFFF;
            if (m >= (unsigned long)nb) return VP8L_ABIME;
            g = &groupes[m];
        }
        if (y != ancien_y) {
            if (depasse(l)) return VP8L_ABIME;
            ancien_y = y;
        }
        if ((s = symbole(l, &g->c[0])) < 0) return VP8L_ABIME;
        if (s < 256) {
            int o = symbole(l, &g->c[3]);
            if (o < 0 || o > 255) return VP8L_ABIME;
            if (!i) a0 = o, a = predit ? 0 : o;          /* a : celle de tous les suivants */
            else if (o != a) return VP8L_NON_PRIS;
            px[i] = (unsigned char)s;
        } else if (s < 256 + 24) {
            int sd;
            n = valeur_prefixe(l, s - 256);
            sd = symbole(l, &g->c[4]);
            if (sd < 0 || sd >= 40) return VP8L_ABIME;
            dist = valeur_prefixe(l, sd);
            if (dist > 120) {
                dist -= 120;
            } else {
                long dl = (long)distances[dist - 1][0] + (long)distances[dist - 1][1] * (long)largeur;
                dist = dl < 1 ? 1 : (unsigned long)dl;
            }
            if (dist > i || n > total - i) return VP8L_ABIME;
            if (dist == i && a0 != a) return VP8L_NON_PRIS;
        } else {
            unsigned long c = (unsigned long)(s - 256 - 24);
            if (c >= taille_cache) return VP8L_ABIME;
            if ((int)(cache[c] >> 24) != a) return VP8L_NON_PRIS;
            px[i] = (unsigned char)(cache[c] >> 8);
        }
        {
            unsigned long fin = i + n;
            if (dist) for (; i < fin; i++) px[i] = px[i - dist];
            if (cache) for (i = fin - n; i < fin; i++) {
                unsigned long v = argb_vers(i ? a : a0, 0, px[i], 0);
                cache[cle_cache(v, bits_cache)] = v;
            }
            i = fin;
        }
        x += (int)(n % (unsigned long)largeur);
        y += (int)(n / (unsigned long)largeur);
        if (x >= largeur) {
            x -= largeur;
            y++;
        }
    }
    return depasse(l) ? VP8L_ABIME : VP8L_OK;
}

static unsigned long arrondi_haut(unsigned long n, int bits_bloc)
{
    return (n + (1UL << bits_bloc) - 1) >> bits_bloc;
}

/* Une image codée de largeur × hauteur : cache de couleurs, image d'entropie (niveau 0 seulement), groupes de codes,
   pixels, dans px. Ce qui ne sert qu'à elle est rendu à la pile à la fin, sauf au niveau 0 (rien après lui). */
static int image_codee(struct Decodeur *d, unsigned long *px, int largeur, int hauteur, int niveau0)
{
    struct Lecteur *l = &d->l;
    unsigned long marque = d->pile.pris, *cache = 0, *meta = 0;
    int bits_cache = 0, meta_bits = 0, meta_l = 0, nb = 1, i, r;
    struct Groupe *groupes;
    if (bits(l, 1)) {
        bits_cache = (int)bits(l, 4);
        if (bits_cache < 1 || bits_cache > CACHE_BITS_MAX) return VP8L_ABIME;
    }
    if (niveau0 && bits(l, 1)) {                          /* plusieurs groupes de codes : l'image d'entropie */
        unsigned long mh, k, t, plus = 0;
        meta_bits = (int)bits(l, 3) + 2;
        meta_l = (int)arrondi_haut((unsigned long)largeur, meta_bits);
        mh = arrondi_haut((unsigned long)hauteur, meta_bits);
        t = (unsigned long)meta_l * mh;
        meta = (unsigned long *)prendre(&d->pile, t * sizeof(unsigned long));
        if (!meta) return VP8L_TRAVAIL;
        if ((r = image_codee(d, meta, meta_l, (int)mh, 0)) != VP8L_OK) return r;
        for (k = 0; k < t; k++) {
            unsigned long m = (meta[k] >> 8) & 0xFFFF;
            if (m > plus) plus = m;
        }
        nb = (int)plus + 1;
    }
    if (bits_cache) {
        unsigned long k, n = 1UL << bits_cache;
        cache = (unsigned long *)prendre(&d->pile, n * sizeof(unsigned long));
        if (!cache) return VP8L_TRAVAIL;
        for (k = 0; k < n; k++) cache[k] = 0;
    }
    groupes = (struct Groupe *)prendre(&d->pile, (unsigned long)nb * sizeof(struct Groupe));
    if (!groupes) return VP8L_TRAVAIL;
    for (i = 0; i < nb; i++) {
        static const int tailles[5] = {256 + 24, 256, 256, 256, 40};
        int c;
        for (c = 0; c < 5; c++) {
            int n = tailles[c] + (c == 0 && bits_cache ? 1 << bits_cache : 0);
            if ((r = lire_code(d, n, &groupes[i].c[c])) != VP8L_OK) return r;
        }
        if (depasse(l)) return VP8L_ABIME;
    }
    r = niveau0 && d->vert ? pixels_verts(d, d->vert, largeur, hauteur, groupes, nb, meta, meta_bits, meta_l, cache, bits_cache)
                           : pixels(d, px, largeur, hauteur, groupes, nb, meta, meta_bits, meta_l, cache, bits_cache);
    if (!niveau0) d->pile.pris = marque;                  /* groupes et cache rendus ; px reste à l'appelant */
    return r;
}

/* Une image de sous-résolution : prise dans la pile, puis décodée (elle reste jusqu'à la fin). */
static int sous_image(struct Decodeur *d, int largeur, int hauteur, unsigned long **px)
{
    *px = (unsigned long *)prendre(&d->pile, (unsigned long)largeur * (unsigned long)hauteur * sizeof(unsigned long));
    if (!*px) return VP8L_TRAVAIL;
    return image_codee(d, *px, largeur, hauteur, 0);
}

/* ---- les transformations ---- */

static unsigned long additionner(unsigned long a, unsigned long b)
{
    return ((((a & 0xFF00FF00UL) + (b & 0xFF00FF00UL)) & 0xFF00FF00UL) |
            (((a & 0x00FF00FFUL) + (b & 0x00FF00FFUL)) & 0x00FF00FFUL));
}

static unsigned long moyenne(unsigned long a, unsigned long b)
{
    return (((a ^ b) & 0xFEFEFEFEUL) >> 1) + (a & b);
}

static int borne255(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

/* RC6 : l'estimation g + h - hg est à |h - hg| de g et à |g - hg| de h, composante par composante. */
static unsigned long choisir(unsigned long g, unsigned long h, unsigned long hg)
{
    int d = 0;                                           /* somme des |h - hg| moins somme des |g - hg| */
#define UN(k) do { \
        int x = (int)((hg >> (k)) & 0xFF); \
        int a = (int)((h >> (k)) & 0xFF) - x, b = (int)((g >> (k)) & 0xFF) - x; \
        d += a < 0 ? -a : a; \
        d -= b < 0 ? -b : b; \
    } while (0)
    UN(0);
    UN(8);
    UN(16);
    UN(24);
#undef UN
    return d < 0 ? g : h;
}

/* S200 : deux composantes à la fois, chacune sur 16 bits (DEUX, puis DEUX du pixel décalé de 8), 256 de plus que leur valeur, qui ne descend alors pas sous zéro. */
#define DEUX(p) ((p) & 0x00FF00FFUL)
#define PAR_DEUX(n) ((n) * 0x00010001UL)
/* Ramenées entre 0 et 255 : 255 si le bit 9 est mis, 0 si ni lui ni le bit 8 ne le sont. */
static inline unsigned long borner_deux(unsigned long v)
{
    if ((v ^ PAR_DEUX(256UL)) & PAR_DEUX(768UL)) {
        const unsigned long trop = v >> 1 & PAR_DEUX(256UL), bon = (v & PAR_DEUX(256UL)) | trop;
        v = (v & (bon - (bon >> 8))) | (trop - (trop >> 8));
    }
    return DEUX(v);
}

static unsigned long ajout_sous_complet(unsigned long a, unsigned long b, unsigned long c)
{
    return borner_deux(DEUX(a) + DEUX(b) + PAR_DEUX(256UL) - DEUX(c)) | borner_deux(DEUX(a >> 8) + DEUX(b >> 8) + PAR_DEUX(256UL) - DEUX(c >> 8)) << 8;
}

/* x + (x - y) / 2, l'écart divisé vers zéro. */
static inline unsigned long moitie_deux(unsigned long x, unsigned long y)
{
    const unsigned long e = x + PAR_DEUX(256UL) - y;     /* l'écart ; négatif, son bit 8 est nul, et il lui faut une unité de plus */
    return borner_deux(x + ((e + (~e >> 8 & PAR_DEUX(1UL))) >> 1 & PAR_DEUX(511UL)) + PAR_DEUX(128UL));
}
static unsigned long ajout_sous_moitie(unsigned long a, unsigned long b)
{
    return moitie_deux(DEUX(a), DEUX(b)) | moitie_deux(DEUX(a >> 8), DEUX(b >> 8)) << 8;
}

static unsigned long predire(int mode, unsigned long g, unsigned long h, unsigned long hg, unsigned long hd)
{
    switch (mode) {
    case 1: return g;
    case 2: return h;
    case 3: return hd;
    case 4: return hg;
    case 5: return moyenne(moyenne(g, hd), h);
    case 6: return moyenne(g, hg);
    case 7: return moyenne(g, h);
    case 8: return moyenne(hg, h);
    case 9: return moyenne(h, hd);
    case 10: return moyenne(moyenne(g, hg), moyenne(h, hd));
    case 11: return choisir(g, h, hg);
    case 12: return ajout_sous_complet(g, h, hg);
    case 13: return ajout_sous_moitie(moyenne(g, h), hg);
    default: return 0xFF000000UL;                        /* 0, et 14, 15 comme 0 (comme libwebp) */
    }
}

/* Les deux plus longues demandent, toutes les seize rangées, s'il faut s'arrêter : l'image reste alors à moitié faite, et flux le dit. */
#define ARRETER(d) ((d)->arret && (d)->arret((d)->arret_ctx))
static int defaire_predicteur(const struct Decodeur *d, const struct Transformation *t, unsigned long *px, int hauteur)
{
    int w = t->largeur, tw = (int)arrondi_haut((unsigned long)w, t->bits), x, y;
    px[0] = additionner(px[0], 0xFF000000UL);
    for (x = 1; x < w; x++) px[x] = additionner(px[x], px[x - 1]);
    for (y = 1; y < hauteur; y++) {
        unsigned long *ligne = px + (unsigned long)y * (unsigned long)w, *haut = ligne - w;
        const unsigned long *modes = t->donnees + (unsigned long)(y >> t->bits) * (unsigned long)tw;
        if (!(y & 15) && ARRETER(d)) return VP8L_ARRETE;
        ligne[0] = additionner(ligne[0], haut[0]);
        /* haut[w] est ligne[0], déjà défait : le pixel haut-droit de la dernière colonne (RFC 9649, 3.5.1) */
        for (x = 1; x < w;) {                             /* RC6 : une tuile a un seul mode */
            int mode = (int)((modes[x >> t->bits] >> 8) & 15), fin = ((x >> t->bits) + 1) << t->bits;
            unsigned long g = ligne[x - 1];
            if (fin > w) fin = w;
            switch (mode) {
            case 1: for (; x < fin; x++) ligne[x] = g = additionner(ligne[x], g); break;
            case 2: for (; x < fin; x++) ligne[x] = additionner(ligne[x], haut[x]); break;
            case 11: for (; x < fin; x++) ligne[x] = g = additionner(ligne[x], choisir(g, haut[x], haut[x - 1])); break;
            default: for (; x < fin; x++) ligne[x] = g = additionner(ligne[x], predire(mode, g, haut[x], haut[x - 1],
                                                                                      haut[x + 1]));
            }
        }
    }
    return VP8L_OK;
}

/* Le delta d'une transformation de couleur : (t × c) >> 5 en entiers de 8 bits signés ; seuls ses 8 bits faibles
   servent, que le décalage étende le signe ou non (RFC 9649, 3.5.2). */
static inline unsigned delta_couleur(int t, unsigned long c)   /* c : ses huit bits de poids faible */
{
    int p = (signed char)c;
#ifdef __mc68020__
    __asm__("muls%.w %1,%0" : "+d"(p) : "d"(t) : "cc");  /* gcc le ferait en 32 bits */
#else
    p *= t;
#endif
    return (unsigned)p >> 5;
}

static int defaire_couleur(const struct Decodeur *d, const struct Transformation *t, unsigned long *px, int hauteur)
{
    int w = t->largeur, tw = (int)arrondi_haut((unsigned long)w, t->bits), x, y;
    for (y = 0; y < hauteur; y++) {
        if (!(y & 15) && ARRETER(d)) return VP8L_ARRETE;
        const unsigned long *m = t->donnees + (unsigned long)(y >> t->bits) * (unsigned long)tw;
        unsigned long *p = px + (unsigned long)y * (unsigned long)w;
        for (x = 0; x < w;) {                             /* par tuile : ses trois facteurs, souvent nuls */
            const unsigned long e = m[x >> t->bits];
            const int vr = (signed char)e, vb = (signed char)(e >> 8), rb = (signed char)(e >> 16);
            int fin = ((x >> t->bits) + 1) << t->bits;
            if (fin > w) fin = w;
            if (!(vr | vb | rb)) {
                x = fin;
                continue;
            }
            for (; x < fin; x++) {
                const unsigned long a = p[x], v = a >> 8;
                unsigned long rouge = a >> 16, bleu = a;
                if (vr) rouge += delta_couleur(vr, v);
                if (vb) bleu += delta_couleur(vb, v);
                if (rb) bleu += delta_couleur(rb, rouge);
                p[x] = (a & 0xFF00FF00UL) | (rouge & 0xFF) << 16 | (bleu & 0xFF);
            }
        }
    }
    return VP8L_OK;
}

static void defaire_vert(unsigned long *px, unsigned long n)
{
    unsigned long i;
    for (i = 0; i < n; i++) {
        unsigned long a = px[i], v = (a >> 8) & 0xFF;
        unsigned long rb = ((a & 0x00FF00FFUL) + ((v << 16) | v)) & 0x00FF00FFUL;
        px[i] = (a & 0xFF00FF00UL) | rb;
    }
}

/* L'indexation de couleurs : de la largeur regroupée à la largeur t->largeur, sur place, de la fin vers le début
   (chaque pixel lu est à un indice inférieur ou égal à celui qu'on écrit, jamais déjà écrasé). */
static void defaire_index(const struct Transformation *t, unsigned long *px, int hauteur)
{
    int w = t->largeur, pw = (int)arrondi_haut((unsigned long)w, t->bits), x, y;
    int bpp = 8 >> t->bits, masque = (1 << bpp) - 1, par = (1 << t->bits) - 1;
    for (y = hauteur - 1; y >= 0; y--)
        for (x = w - 1; x >= 0; x--) {
            unsigned long code = (px[(unsigned long)y * (unsigned long)pw + (unsigned long)(x >> t->bits)] >> 8) & 0xFF;
            int k = (int)(code >> ((x & par) * bpp)) & masque;
            px[(unsigned long)y * (unsigned long)w + (unsigned long)x] = t->donnees[k];
        }
}

/* S171 : les deux qui changent le vert, sur un octet par pixel. */
static void defaire_predicteur_vert(const struct Transformation *t, unsigned char *px, int hauteur)
{
    int w = t->largeur, tw = (int)arrondi_haut((unsigned long)w, t->bits), x, y;
    for (x = 1; x < w; x++) px[x] = (unsigned char)(px[x] + px[x - 1]);
    for (y = 1; y < hauteur; y++) {
        unsigned char *ligne = px + (unsigned long)y * (unsigned long)w, *haut = ligne - w;
        const unsigned long *modes = t->donnees + (unsigned long)(y >> t->bits) * (unsigned long)tw;
        ligne[0] = (unsigned char)(ligne[0] + haut[0]);
        for (x = 1; x < w;) {
            int mode = (int)((modes[x >> t->bits] >> 8) & 15), fin = ((x >> t->bits) + 1) << t->bits;
            if (fin > w) fin = w;
            for (; x < fin; x++) {
                int g = ligne[x - 1], h = haut[x], hg = haut[x - 1], hd = haut[x + 1], p, a, b;   /* haut[w] est ligne[0] */
                switch (mode) {
                case 1: p = g; break;
                case 2: p = h; break;
                case 3: p = hd; break;
                case 4: p = hg; break;
                case 5: p = ((g + hd) / 2 + h) / 2; break;
                case 6: p = (g + hg) / 2; break;
                case 7: p = (g + h) / 2; break;
                case 8: p = (hg + h) / 2; break;
                case 9: p = (h + hd) / 2; break;
                case 10: p = ((g + hg) / 2 + (h + hd) / 2) / 2; break;
                case 11:
                    a = h - hg, b = g - hg;
                    p = (a < 0 ? -a : a) < (b < 0 ? -b : b) ? g : h;
                    break;
                case 12: p = borne255(g + h - hg); break;
                case 13: a = (g + h) / 2, p = borne255(a + (a - hg) / 2); break;
                default: p = 0;
                }
                ligne[x] = (unsigned char)(ligne[x] + p);
            }
        }
    }
}

static void defaire_index_vert(const struct Transformation *t, unsigned char *px, int hauteur)
{
    int w = t->largeur, pw = (int)arrondi_haut((unsigned long)w, t->bits), x, y;
    int bpp = 8 >> t->bits, masque = (1 << bpp) - 1, par = (1 << t->bits) - 1;
    for (y = hauteur - 1; y >= 0; y--)
        for (x = w - 1; x >= 0; x--)
            px[(unsigned long)y * (unsigned long)w + (unsigned long)x] =
                (unsigned char)(t->donnees[(px[(unsigned long)y * (unsigned long)pw + (unsigned long)(x >> t->bits)] >> ((x & par) * bpp)) & masque] >> 8);
}

/* Lit une transformation ; largeur : celle de l'image à décoder, réduite par une indexation regroupée. */
static int lire_transformation(struct Decodeur *d, int *largeur, int hauteur)
{
    struct Lecteur *l = &d->l;
    struct Transformation *t;
    int type = (int)bits(l, 2), r;
    if (d->vues & (1 << type)) return VP8L_ABIME;         /* chacune une fois au plus */
    d->vues |= 1 << type;
    t = &d->t[d->nb_t++];
    t->type = type;
    t->largeur = *largeur;
    t->bits = 0;
    t->donnees = 0;
    if (type == T_PREDICTEUR || type == T_COULEUR) {
        t->bits = (int)bits(l, 3) + 2;
        return sous_image(d, (int)arrondi_haut((unsigned long)*largeur, t->bits),
                          (int)arrondi_haut((unsigned long)hauteur, t->bits), &t->donnees);
    }
    if (type == T_INDEX) {
        int n = (int)bits(l, 8) + 1, k;
        unsigned long *brute, *palette;
        t->bits = n > 16 ? 0 : n > 4 ? 1 : n > 2 ? 2 : 3;
        palette = (unsigned long *)prendre(&d->pile, 256 * sizeof(unsigned long));
        if (!palette) return VP8L_TRAVAIL;
        if ((r = sous_image(d, n, 1, &brute)) != VP8L_OK) return r;
        palette[0] = brute[0];                            /* chaque couleur : la précédente plus l'écart lu */
        for (k = 1; k < n; k++) palette[k] = additionner(brute[k], palette[k - 1]);
        for (; k < 256; k++) palette[k] = 0;              /* au-delà de la table : noir transparent */
        t->donnees = palette;
        *largeur = (int)arrondi_haut((unsigned long)*largeur, t->bits);
    }
    return VP8L_OK;
}

/* Le flux d'image du niveau 0 (transformations, puis l'image codée), dans argb de largeur × hauteur. */
static int flux(struct Decodeur *d, int largeur, int hauteur, unsigned long *argb)
{
    struct Lecteur *l = &d->l;
    int w = largeur, r, k;
    d->nb_t = 0;
    d->vues = 0;
    while (bits(l, 1)) {
        if (d->nb_t >= TRANSFORMATIONS) return VP8L_ABIME;
        if ((r = lire_transformation(d, &w, hauteur)) != VP8L_OK) return r;
        if (depasse(l)) return VP8L_ABIME;
    }
    if ((r = image_codee(d, argb, w, hauteur, 1)) != VP8L_OK) return r;
    for (k = d->nb_t - 1; k >= 0; k--) {                  /* défaites dans l'ordre inverse de leur lecture */
        const struct Transformation *t = &d->t[k];
        if (d->vert) {
            if (t->type == T_PREDICTEUR) defaire_predicteur_vert(t, d->vert, hauteur);
            else if (t->type == T_INDEX) defaire_index_vert(t, d->vert, hauteur);
        } else if (t->type == T_PREDICTEUR) r = defaire_predicteur(d, t, argb, hauteur);
        else if (t->type == T_COULEUR) r = defaire_couleur(d, t, argb, hauteur);
        else if (t->type == T_VERT) defaire_vert(argb, (unsigned long)t->largeur * (unsigned long)hauteur);
        else defaire_index(t, argb, hauteur);
        if (r != VP8L_OK || ARRETER(d)) return VP8L_ARRETE;
    }
    return VP8L_OK;
}

static int decoder(const unsigned char *d, unsigned long n, int largeur, int hauteur, unsigned long *argb, unsigned char *vert,
                   void *travail, unsigned long taille, int entete, int (*arret)(void *ctx), void *ctx)
{
    struct Pile p;
    struct Decodeur *dec;
    if (!travail || (!argb && !vert)) return VP8L_TRAVAIL;
    if (largeur < 1 || hauteur < 1 || largeur > TAILLE_MAX || hauteur > TAILLE_MAX) return VP8L_ABIME;
    p.base = (unsigned char *)travail;
    p.taille = taille;
    p.pris = 0;
    dec = (struct Decodeur *)prendre(&p, sizeof(struct Decodeur));
    if (!dec) return VP8L_TRAVAIL;
    dec->pile = p;
    dec->vert = vert;
    dec->arret = arret;
    dec->arret_ctx = ctx;
    lecteur_ouvrir(&dec->l, d, n);
    if (entete) {
        if (n < 5 || d[0] != 0x2F) return VP8L_ABIME;
        bits(&dec->l, 8);
        bits(&dec->l, 14);
        bits(&dec->l, 14);
        bits(&dec->l, 1);
        if (bits(&dec->l, 3)) return VP8L_NON_PRIS;
    }
    return flux(dec, largeur, hauteur, argb);
}

int vp8l_info(const unsigned char *d, unsigned long n, int *largeur, int *hauteur, int *alpha)
{
    unsigned long v;
    if (n < 5 || d[0] != 0x2F) return VP8L_ABIME;
    v = (unsigned long)d[1] | ((unsigned long)d[2] << 8) | ((unsigned long)d[3] << 16) | ((unsigned long)d[4] << 24);
    if ((v >> 29) & 7) return VP8L_NON_PRIS;              /* version */
    *largeur = (int)(v & 0x3FFF) + 1;
    *hauteur = (int)((v >> 14) & 0x3FFF) + 1;
    *alpha = (int)((v >> 28) & 1);
    return VP8L_OK;
}

unsigned long vp8l_travail(int largeur, int hauteur)
{
    unsigned long t, groupes;
    if (largeur < 1 || hauteur < 1) return 0;
    t = arrondi_haut((unsigned long)largeur, 2) * arrondi_haut((unsigned long)hauteur, 2);
    groupes = 16 + (t > 4096 ? 4096 : t) / 16;
    return ((sizeof(struct Decodeur) + 7) & ~7UL) + (3 * t + 256 + (1UL << CACHE_BITS_MAX)) * sizeof(unsigned long) +
           groupes * 4096 + 16384;
}

int vp8l_decoder(const unsigned char *d, unsigned long n, unsigned long *argb, void *travail, unsigned long taille)
{
    return vp8l_decoder_arret(d, n, argb, travail, taille, 0, 0);
}

int vp8l_decoder_arret(const unsigned char *d, unsigned long n, unsigned long *argb, void *travail, unsigned long taille, int (*arret)(void *ctx), void *ctx)
{
    int largeur, hauteur, alpha, r;
    if ((r = vp8l_info(d, n, &largeur, &hauteur, &alpha)) != VP8L_OK) return r;
    return decoder(d, n, largeur, hauteur, argb, 0, travail, taille, 1, arret, ctx);
}

int vp8l_decoder_brut(const unsigned char *d, unsigned long n, int largeur, int hauteur, unsigned long *argb,
                      void *travail, unsigned long taille)
{
    return decoder(d, n, largeur, hauteur, argb, 0, travail, taille, 0, 0, 0);
}

int vp8l_decoder_vert(const unsigned char *d, unsigned long n, int largeur, int hauteur, unsigned char *vert,
                      void *travail, unsigned long taille)
{
    return decoder(d, n, largeur, hauteur, 0, vert, travail, taille, 0, 0, 0);
}
