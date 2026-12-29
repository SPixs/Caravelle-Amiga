/* inflate.c : le décompresseur zlib (inflate.h). */
#include "inflate.h"

static const unsigned short base_longueur[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                                 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const unsigned char extra_longueur[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const unsigned short base_distance[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,  25,
                                                 33,   49,   65,   97,   129,  193,   257,   385,   513, 769,
                                                 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const unsigned char extra_distance[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
static const unsigned char ordre_longueurs[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

unsigned long inflate_fenetre(const unsigned char *entete)
{
    unsigned cmf = entete[0], flg = entete[1];
    if ((cmf & 15) != 8 || (cmf >> 4) > 7 || (cmf * 256 + flg) % 31 || (flg & 0x20)) return 0;
    return 1UL << ((cmf >> 4) + 8);
}

/* Le morceau d'entrée suivant qui n'est pas vide ; 0 s'il n'y en a plus. */
static int suivant(struct Inflate *z)
{
    while (z->suite && z->suite(z->ctx_entree, &z->p, &z->fin))
        if (z->p < z->fin) return 1;
    z->p = z->fin;
    return 0;
}

/* Au moins 25 bits d'avance ; après la fin de l'entrée, des zéros (comptés dans exces). */
static void remplir(struct Inflate *z)
{
    while (z->nb_bits <= 24) {
        if (z->p == z->fin && !suivant(z)) {
            z->exces += 8;
            z->nb_bits += 8;
            continue;
        }
        z->bits |= (unsigned long)*z->p++ << z->nb_bits;
        z->nb_bits += 8;
    }
}

static unsigned lire(struct Inflate *z, int n)
{
    if (z->nb_bits < n) remplir(z);
    unsigned v = (unsigned)(z->bits & ((1UL << n) - 1));
    z->bits >>= n;
    z->nb_bits -= n;
    return v;
}

/* Les bits nuls ajoutés après la fin ont-ils été pris ? (une entrée tronquée) */
static int depasse(const struct Inflate *z) { return z->exces > z->nb_bits; }

/* Seize bits dans l'ordre inverse : un code de Huffman commence par son bit de poids fort, et l'entrée se lit par les poids faibles. */
#define E2(n) n, n + 2 * 64, n + 1 * 64, n + 3 * 64
#define E4(n) E2(n), E2(n + 2 * 16), E2(n + 1 * 16), E2(n + 3 * 16)
#define E6(n) E4(n), E4(n + 2 * 4), E4(n + 1 * 4), E4(n + 3 * 4)
static const unsigned char envers[256] = {E6(0), E6(2), E6(1), E6(3)};
#undef E2
#undef E4
#undef E6
#define A_L_ENVERS(v) ((unsigned)envers[(v) & 255] << 8 | envers[(v) >> 8 & 255])

/* Construit le code canonique de n symboles de longueurs données ; rend 0 si les longueurs sont incohérentes. */
static int construire(struct InflateHuffman *h, const unsigned char *longueurs, int n)
{
    int i, len;
    long reste = 1;
    unsigned code = 0, place[16];
    for (len = 0; len < 16; len++) h->nombre[len] = 0;
    for (i = 0; i < n; i++) h->nombre[longueurs[i]]++;
    h->nombre[0] = 0;
    for (len = 1; len < 16; len++) {                      /* trop de codes d'une longueur : incohérent */
        reste = (reste << 1) - h->nombre[len];
        if (reste < 0) return 0;
    }
    h->debut[1] = 0;
    for (len = 1; len < 16; len++) {
        code = (code + (len > 1 ? h->nombre[len - 1] : 0)) << (len > 1 ? 1 : 0);
        h->premier[len] = (unsigned short)code;
        if (len > 1) h->debut[len] = (unsigned short)(h->debut[len - 1] + h->nombre[len - 1]);
        place[len] = h->debut[len];
    }
    for (i = 0; i < 512; i++) h->rapide[i] = 0;
    unsigned suivant_code[16];
    for (len = 1; len < 16; len++) suivant_code[len] = h->premier[len];
    for (i = 0; i < n; i++) {
        len = longueurs[i];
        if (!len) continue;
        h->symboles[place[len]++] = (unsigned short)i;
        unsigned c = suivant_code[len]++, k;
        if (len > 9) continue;
        for (k = A_L_ENVERS(c) >> (16 - len); k < 512; k += 1u << len) h->rapide[k] = (unsigned short)((i << 4) | len);
    }
    return 1;
}

/* Un code de plus de 9 bits, dont v tient les 15 prochains au moins, contre les codes de chaque longueur : comme dans rapide ; 0 si ce n'en est pas un. */
static unsigned code_long(const struct InflateHuffman *h, unsigned v)
{
    int len;
    v = A_L_ENVERS(v);
    for (len = 10; len < 16; len++) {
        const unsigned rang = (v >> (16 - len)) - h->premier[len];
        if (rang < h->nombre[len]) return (unsigned)h->symboles[h->debut[len] + rang] << 4 | (unsigned)len;
    }
    return 0;
}

static int decoder(struct Inflate *z, const struct InflateHuffman *h)
{
    unsigned e;
    if (z->nb_bits < 16) remplir(z);
    e = h->rapide[z->bits & 511];
    if (!e && !(e = code_long(h, (unsigned)z->bits))) return -1;
    z->bits >>= e & 15;
    z->nb_bits -= (int)(e & 15);
    return (int)(e >> 4);
}

/* La fenêtre pleine part au receveur. */
static int vider(struct Inflate *z)
{
    z->deja += z->masque + 1;
    return z->sortie(z->ctx_sortie, z->fenetre, z->masque + 1);
}

/* Un octet dans la fenêtre (blocs stockés). */
static int mettre(struct Inflate *z, unsigned char c)
{
    z->fenetre[z->pos] = c;
    z->pos = (z->pos + 1) & z->masque;
    return !z->pos && vider(z);
}

static int stocke(struct Inflate *z)
{
    lire(z, z->nb_bits & 7);                              /* jusqu'à la limite d'octet */
    unsigned n = lire(z, 16), complement = lire(z, 16);
    if (depasse(z) || (n ^ 0xFFFF) != complement) return INFLATE_ABIME;
    while (n && z->nb_bits >= 8) {                        /* les octets déjà lus d'avance */
        if (mettre(z, (unsigned char)lire(z, 8))) return INFLATE_ARRETE;
        n--;
    }
    if (depasse(z)) return INFLATE_ABIME;
    while (n) {
        if (z->p == z->fin && !suivant(z)) return INFLATE_ABIME;
        if (mettre(z, *z->p++)) return INFLATE_ARRETE;
        n--;
    }
    return INFLATE_OK;
}

static int dynamique(struct Inflate *z)
{
    unsigned char longueurs[286 + 32];
    int nlit = (int)lire(z, 5) + 257, ndist = (int)lire(z, 5) + 1, ncl = (int)lire(z, 4) + 4, i;
    if (nlit > 286 || ndist > 30) return INFLATE_ABIME;
    for (i = 0; i < 19; i++) longueurs[i] = 0;
    for (i = 0; i < ncl; i++) longueurs[ordre_longueurs[i]] = (unsigned char)lire(z, 3);
    if (depasse(z) || !construire(&z->dist, longueurs, 19)) return INFLATE_ABIME;   /* dist sert de table ici */
    for (i = 0; i < nlit + ndist;) {
        int s = decoder(z, &z->dist), n = 0;
        unsigned char v = 0;
        if (s < 0 || depasse(z)) return INFLATE_ABIME;
        if (s < 16) {
            longueurs[i++] = (unsigned char)s;
            continue;
        }
        if (s == 16) {
            if (!i) return INFLATE_ABIME;
            v = longueurs[i - 1];
            n = 3 + (int)lire(z, 2);
        } else if (s == 17) {
            n = 3 + (int)lire(z, 3);
        } else {
            n = 11 + (int)lire(z, 7);
        }
        if (i + n > nlit + ndist) return INFLATE_ABIME;
        while (n--) longueurs[i++] = v;
    }
    if (!longueurs[256]) return INFLATE_ABIME;            /* pas de code de fin de bloc */
    if (!construire(&z->lit, longueurs, nlit) || !construire(&z->dist, longueurs + nlit, ndist)) return INFLATE_ABIME;
    return INFLATE_OK;
}

static void fixe(struct Inflate *z)
{
    unsigned char longueurs[288];
    int i;
    for (i = 0; i < 144; i++) longueurs[i] = 8;
    for (; i < 256; i++) longueurs[i] = 9;
    for (; i < 280; i++) longueurs[i] = 7;
    for (; i < 288; i++) longueurs[i] = 8;
    construire(&z->lit, longueurs, 288);
    for (i = 0; i < 30; i++) longueurs[i] = 5;
    construire(&z->dist, longueurs, 30);
}

/* --- les symboles d'un bloc compressé --- */

/* Quatre octets, le premier en bas ; à n'importe quelle adresse. */
static inline unsigned quatre(const unsigned char *p)
{
#ifdef __mc68020__
    unsigned v = *(const unsigned __attribute__((may_alias)) *)p;
    __asm__("ror%.w #8,%0\n swap %0\n ror%.w #8,%0" : "+d"(v) : : "cc");
    return v;
#else
    return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
#endif
}
#ifdef __mc68020__
typedef unsigned __attribute__((may_alias)) Long;
#define COPIER4(a, b) (*(Long *)(a) = *(const Long *)(b))
#else
#define COPIER4(a, b) do { unsigned char q_[4]; q_[0] = (b)[0], q_[1] = (b)[1], q_[2] = (b)[2], q_[3] = (b)[3]; (a)[0] = q_[0], (a)[1] = q_[1], (a)[2] = q_[2], (a)[3] = q_[3]; } while (0)
#endif

/* Où vont les octets, de debut à limite : tous (la sortie est sa propre fenêtre) ; tant qu'il y a la place pour un symbole de plus ; ou en rond, dans la fenêtre, qui part au receveur à chaque tour. */
enum { EN_MEMOIRE, EN_SUITE, EN_ROND };
#define PLUS_LONG 258                /* ce qu'un symbole donne au plus */
#define ENTREE_AU_CALME 12           /* un symbole et ses avances n'en lisent pas plus */

/* n octets, distance plus haut, à la suite de o ; 0 si elle remonte trop loin. En rond, ils peuvent être de l'autre côté du bord. */
static inline __attribute__((always_inline)) unsigned char *copier(const struct Inflate *z, unsigned char *o, unsigned char *debut, const unsigned char *limite, unsigned long n, unsigned long distance, const int mode)
{
    const unsigned char *b = o - distance;
    if (distance > (unsigned long)(o - debut)) {
        unsigned long m;
        if (mode != EN_ROND || !z->deja || distance > (unsigned long)(limite - debut)) return 0;
        b = o + ((unsigned long)(limite - debut) - distance);
        m = (unsigned long)(limite - b);
        if (m < n) {
            n -= m;
            while (m--) *o++ = *b++;
            b = debut;
        }
    }
    if (distance < 4) {                                  /* un motif très court : le doubler d'abord, pour copier par quatre */
        const unsigned char *q = b;
        int k = distance == 1 ? 3 : (int)distance;
        do *o++ = *q++; while (--n && --k);
    }
    for (; n >= 4; n -= 4, o += 4, b += 4) COPIER4(o, b);
    while (n--) *o++ = *b++;
    return o;
}

/* Un symbole, lentement : la fin de l'entrée ou de la place est proche. INFLATE_OK : la fin du bloc ; INFLATE_SUITE : il y en a d'autres. */
static int un_symbole(struct Inflate *z, unsigned char **place, unsigned char *debut, const unsigned char *limite, int mode)
{
    unsigned char *o = *place;
    unsigned long n, distance;
    int s = decoder(z, &z->lit);
    if (s < 0 || depasse(z)) return INFLATE_ABIME;
    if (s == 256) return INFLATE_OK;
    if (s < 256) {
        if (o >= limite) return INFLATE_ABIME;
        *o = (unsigned char)s;
        *place = o + 1;
        return INFLATE_SUITE;
    }
    if ((s -= 257) >= 29) return INFLATE_ABIME;
    n = base_longueur[s] + lire(z, extra_longueur[s]);
    s = decoder(z, &z->dist);
    if (s < 0 || s >= 30) return INFLATE_ABIME;
    distance = base_distance[s] + lire(z, extra_distance[s]);
    if (depasse(z) || (mode != EN_ROND && n > (unsigned long)(limite - o))) return INFLATE_ABIME;
    o = copier(z, o, debut, limite, n, distance, mode);
    if (!o) return INFLATE_ABIME;
    *place = o;
    return INFLATE_SUITE;
}

/* L'état courant (bits, entrée) est tenu dans des variables locales : chaque octet écrit, un unsigned char, obligerait sinon le compilateur à relire la structure (sonde S22). */
#define AVANCER()                                                   \
    do {                                                            \
        const int k_ = (32 - nb) >> 3;                              \
        bits |= quatre(p) << nb;                                    \
        p += k_;                                                    \
        nb += 8 * k_;                                               \
    } while (0)                      /* 25 bits d'avance au moins. Ceux du dernier octet entamé y sont aussi, au-dessus de nb : les remettre plus tard ne les change pas. */
#define OTER(n) (bits >>= (n), nb -= (int)(n))
static inline __attribute__((always_inline)) int symboles_vers(struct Inflate *z, unsigned char **place, unsigned char *debut, unsigned char *limite, const int mode)
{
    const unsigned short *const rapide_lit = z->lit.rapide, *const rapide_dist = z->dist.rapide;
    unsigned char *o = *place;
    for (;;) {
        int r = INFLATE_SUITE;
        if (mode == EN_ROND) {
            if (o >= limite) {                           /* un tour : ce qui dépasse le bord revient au début */
                unsigned char *a = debut, *b = limite;
                z->pos = (unsigned long)(limite - debut);
                if (vider(z)) return INFLATE_ARRETE;
                while (b < o) *a++ = *b++;
                o = a;
            }
            z->pos = (unsigned long)(o - debut);
        } else if (mode == EN_SUITE && limite - o < PLUS_LONG) {
            *place = o;
            return INFLATE_SUITE;
        }
        if (z->fin - z->p < ENTREE_AU_CALME || (mode == EN_MEMOIRE && limite - o < PLUS_LONG)) {
            r = un_symbole(z, &o, debut, limite, mode);
        } else {
            unsigned bits = (unsigned)z->bits;
            int nb = z->nb_bits;
            const unsigned char *p = z->p, *const calme = z->fin - ENTREE_AU_CALME;
            unsigned char *const arret = mode == EN_ROND ? limite - 1 : limite - PLUS_LONG;   /* au plus tard où commencer un symbole */
            do {
                unsigned long n, distance;
                unsigned e;
                int s, x;
                if (nb < 20) AVANCER();
                e = rapide_lit[bits & 511];
                if (!e && !(e = code_long(&z->lit, bits))) {
                    r = INFLATE_ABIME;
                    break;
                }
                OTER(e & 15);
                s = (int)(e >> 4);
                if (s < 256) {
                    *o++ = (unsigned char)s;
                    continue;
                }
                if (s == 256) {
                    r = INFLATE_OK;
                    break;
                }
                r = INFLATE_ABIME;                       /* sauf si tout va bien */
                if ((s -= 257) >= 29) break;
                n = base_longueur[s];
                if ((x = extra_longueur[s]) != 0) {
                    n += bits & ((1U << x) - 1);
                    OTER(x);
                }
                if (nb < 15) AVANCER();
                e = rapide_dist[bits & 511];
                if (!e && !(e = code_long(&z->dist, bits))) break;
                OTER(e & 15);
                if ((s = (int)(e >> 4)) >= 30) break;
                distance = base_distance[s];
                if ((x = extra_distance[s]) != 0) {
                    if (nb < x) AVANCER();
                    distance += bits & ((1U << x) - 1);
                    OTER(x);
                }
                {
                    unsigned char *const suite = copier(z, o, debut, limite, n, distance, mode);
                    if (!suite) break;
                    o = suite;
                }
                r = INFLATE_SUITE;
            } while (o <= arret && p <= calme);
            z->bits = bits & (nb < 32 ? (1U << nb) - 1 : ~0U), z->nb_bits = nb, z->p = p;
        }
        if (r != INFLATE_SUITE) {
            if (mode == EN_ROND) z->pos = (unsigned long)(o - debut);
            *place = o;
            return r;
        }
    }
}
#undef AVANCER
#undef OTER
static int symboles(struct Inflate *z)
{
    unsigned char *o = z->fenetre + z->pos;
    return symboles_vers(z, &o, z->fenetre, z->fenetre + z->masque + 1, EN_ROND);
}
static int symboles_memoire(struct Inflate *z, unsigned char **place, unsigned char *debut, unsigned char *limite)
{
    return symboles_vers(z, place, debut, limite, EN_MEMOIRE);
}
static int symboles_suite(struct Inflate *z, unsigned char **place, unsigned char *debut, unsigned char *limite)
{
    return symboles_vers(z, place, debut, limite, EN_SUITE);
}

static int stocke_memoire(struct Inflate *z, unsigned char **place, unsigned char *limite)
{
    unsigned char *o = *place;
    unsigned n, complement;
    lire(z, z->nb_bits & 7);
    n = lire(z, 16), complement = lire(z, 16);
    if (depasse(z) || (n ^ 0xFFFF) != complement || n > (unsigned long)(limite - o)) return INFLATE_ABIME;
    for (; n && z->nb_bits >= 8; n--) *o++ = (unsigned char)lire(z, 8);
    if (depasse(z) || n > (unsigned long)(z->fin - z->p)) return INFLATE_ABIME;
    for (; n; n--) *o++ = *z->p++;
    *place = o;
    return INFLATE_OK;
}

static void entamer(struct Inflate *z, const unsigned char *debut, const unsigned char *fin, InflateSuite suite, void *ctx_entree)
{
    z->p = debut;
    z->fin = fin;
    z->suite = suite;
    z->ctx_entree = ctx_entree;
    z->bits = 0;
    z->nb_bits = 0;
    z->exces = 0;
    z->pos = z->deja = 0;
    z->etape = z->dernier = 0;
}

/* L'en-tête d'un gzip ; 0 si ce n'en est pas un. */
static int gzip_entete(struct Inflate *z)
{
    unsigned drapeaux, k, n;
    if (lire(z, 8) != 0x1F || lire(z, 8) != 0x8B || lire(z, 8) != 8) return 0;
    drapeaux = lire(z, 8);
    if (drapeaux & 0xE0) return 0;
    for (k = 0; k < 6; k++) lire(z, 8);                  /* la date, le système */
    if (drapeaux & 4) for (n = lire(z, 16); n && !depasse(z); n--) lire(z, 8);
    for (k = 0; k < 2; k++) if (drapeaux & (k ? 16U : 8U)) while (lire(z, 8) && !depasse(z)) {}   /* un nom, un commentaire */
    if (drapeaux & 2) lire(z, 16);
    return !depasse(z);
}

unsigned long gzip_longueur(const unsigned char *o, unsigned long n)
{
    if (n < 18 || o[0] != 0x1F || o[1] != 0x8B || o[2] != 8) return 0;
    return (unsigned long)o[n - 4] | (unsigned long)o[n - 3] << 8 | (unsigned long)o[n - 2] << 16 | (unsigned long)o[n - 1] << 24;
}

int gzip_ouvrir(struct Inflate *z, const unsigned char *o, unsigned long n, unsigned char *sortie, unsigned long taille, unsigned long *ecrits)
{
    unsigned char *place = sortie;
    int r, dernier;
    entamer(z, o, o + n, 0, 0);
    if (!gzip_entete(z)) return INFLATE_ABIME;
    do {
        int type;
        dernier = (int)lire(z, 1), type = (int)lire(z, 2);
        if (depasse(z)) return INFLATE_ABIME;
        r = INFLATE_OK;
        if (type == 0) r = stocke_memoire(z, &place, sortie + taille);
        else if (type == 1) fixe(z);
        else if (type == 2) r = dynamique(z);
        else r = INFLATE_ABIME;
        if (type && r == INFLATE_OK) r = symboles_memoire(z, &place, sortie, sortie + taille);
        if (r != INFLATE_OK) return r;
    } while (!dernier);
    *ecrits = (unsigned long)(place - sortie);
    return INFLATE_OK;
}

/* --- à la demande --- */

enum { ENTRE_BLOCS, BLOC_STOCKE, BLOC_COMPRIME, FINI, ILLISIBLE };
void gzip_commencer(struct Inflate *z, InflateSuite suite, void *ctx_entree)
{
    entamer(z, 0, 0, suite, ctx_entree);
    if (!gzip_entete(z)) z->etape = ILLISIBLE;
}

int gzip_suite(struct Inflate *z, unsigned char **place, const unsigned char *debut, unsigned char *limite)
{
    int r = INFLATE_OK;
    while (z->etape < FINI && r == INFLATE_OK) {
        if (z->etape == ENTRE_BLOCS) {
            int type;
            if (z->dernier) {
                z->etape = FINI;
                break;
            }
            z->dernier = (int)lire(z, 1), type = (int)lire(z, 2);
            if (type == 0) {
                unsigned complement;
                lire(z, z->nb_bits & 7);
                z->reste = lire(z, 16), complement = lire(z, 16);
                r = (z->reste ^ 0xFFFF) == complement ? INFLATE_OK : INFLATE_ABIME;
                z->etape = BLOC_STOCKE;
            } else {
                if (type == 1) fixe(z);
                else r = type == 2 ? dynamique(z) : INFLATE_ABIME;
                z->etape = BLOC_COMPRIME;
            }
            if (depasse(z)) r = INFLATE_ABIME;
        } else if (z->etape == BLOC_COMPRIME) {
            r = symboles_suite(z, place, (unsigned char *)debut, limite);
            if (depasse(z)) r = INFLATE_ABIME;           /* la fin manque : des zéros à sa place, sans fin */
            else if (r == INFLATE_OK) z->etape = ENTRE_BLOCS;
        } else {
            unsigned char *o = *place;
            for (; z->reste && o < limite && z->nb_bits >= 8; z->reste--) *o++ = (unsigned char)lire(z, 8);   /* les octets lus d'avance */
            if (depasse(z)) r = INFLATE_ABIME;
            while (z->reste && o < limite && r == INFLATE_OK) {
                if (z->p == z->fin && !suivant(z)) r = INFLATE_ABIME;
                else *o++ = *z->p++, z->reste--;
            }
            *place = o;
            if (!z->reste) z->etape = ENTRE_BLOCS;
            else if (r == INFLATE_OK) r = INFLATE_SUITE;
        }
    }
    if (r < 0 && r != INFLATE_SUITE) z->etape = ILLISIBLE;
    return z->etape == ILLISIBLE ? INFLATE_ABIME : r;
}

/* Les blocs d'un flux, par la fenêtre circulaire. */
static int blocs(struct Inflate *z)
{
    int r, dernier;
    do {
        dernier = (int)lire(z, 1);
        int type = (int)lire(z, 2);
        if (depasse(z)) return INFLATE_ABIME;
        if (type == 0) {
            r = stocke(z);
        } else if (type == 1) {
            fixe(z);
            r = symboles(z);
        } else if (type == 2) {
            r = dynamique(z);
            if (r == INFLATE_OK) r = symboles(z);
        } else {
            r = INFLATE_ABIME;
        }
        if (r != INFLATE_OK) return r;
    } while (!dernier);
    return INFLATE_OK;
}

int inflate_gzip(struct Inflate *z, InflateSuite suite, void *ctx_entree, unsigned char *fenetre, InflateSortie sortie, void *ctx_sortie)
{
    unsigned long n;
    int r;
    entamer(z, 0, 0, suite, ctx_entree);
    z->sortie = sortie;
    z->ctx_sortie = ctx_sortie;
    z->fenetre = fenetre;
    z->masque = GZIP_FENETRE - 1;
    if (!gzip_entete(z)) return INFLATE_ABIME;
    if ((r = blocs(z)) != INFLATE_OK) return r;
    n = z->deja + z->pos;
    if (z->pos && z->sortie(z->ctx_sortie, z->fenetre, z->pos)) return INFLATE_ARRETE;
    z->pos = 0;
    lire(z, z->nb_bits & 7);
    lire(z, 16), lire(z, 16);                            /* le CRC-32 */
    if (lire(z, 16) != (n & 0xFFFF) || lire(z, 16) != (n >> 16 & 0xFFFF) || depasse(z)) return INFLATE_ABIME;
    return INFLATE_OK;
}

int inflate_zlib(struct Inflate *z, const unsigned char *debut, const unsigned char *fin, InflateSuite suite,
                 void *ctx_entree, unsigned char *fenetre, unsigned long taille, InflateSortie sortie,
                 void *ctx_sortie)
{
    unsigned char entete[2];
    int r;
    entamer(z, debut, fin, suite, ctx_entree);
    z->sortie = sortie;
    z->ctx_sortie = ctx_sortie;
    entete[0] = (unsigned char)lire(z, 8);
    entete[1] = (unsigned char)lire(z, 8);
    unsigned long f = inflate_fenetre(entete);
    if (depasse(z) || !f || f > taille) return INFLATE_ABIME;
    z->fenetre = fenetre;
    z->masque = f - 1;
    if ((r = blocs(z)) != INFLATE_OK) return r;
    if (z->pos && z->sortie(z->ctx_sortie, z->fenetre, z->pos)) return INFLATE_ARRETE;
    return INFLATE_OK;
}
