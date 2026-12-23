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
        unsigned c = suivant_code[len]++, r = 0, k;
        if (len > 9) continue;
        for (k = 0; k < (unsigned)len; k++) r |= ((c >> k) & 1) << (len - 1 - k);   /* lu à l'envers */
        for (k = r; k < 512; k += 1u << len) h->rapide[k] = (unsigned short)((i << 4) | len);
    }
    return 1;
}

/* Un code de plus de 9 bits, bit par bit. */
static int lent(struct Inflate *z, const struct InflateHuffman *h)
{
    unsigned code = 0;
    int len;
    for (len = 1; len < 16; len++) {
        code |= (unsigned)(z->bits & 1);
        z->bits >>= 1;
        z->nb_bits--;
        if (code >= h->premier[len] && code - h->premier[len] < h->nombre[len])
            return h->symboles[h->debut[len] + code - h->premier[len]];
        code <<= 1;
    }
    return -1;
}

static inline int decoder(struct Inflate *z, const struct InflateHuffman *h)
{
    if (z->nb_bits < 16) remplir(z);
    unsigned e = h->rapide[z->bits & 511];
    if (e) {
        z->bits >>= e & 15;
        z->nb_bits -= (int)(e & 15);
        return (int)(e >> 4);
    }
    return lent(z, h);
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

/* Les symboles d'un bloc compressé, jusqu'au code de fin. L'état courant (bits, fenêtre, position) est tenu dans
   des variables locales : chaque octet écrit dans la fenêtre, un unsigned char, obligerait sinon le compilateur
   à relire la structure (sonde S22). */
#define RANGER() (z->bits = bits, z->nb_bits = nb, z->pos = pos)
#define CHARGER() (bits = z->bits, nb = z->nb_bits, exces = z->exces)
static int symboles(struct Inflate *z)
{
    unsigned char *fen = z->fenetre;
    const unsigned long masque = z->masque, taille = masque + 1;
    const unsigned short *rapide_lit = z->lit.rapide, *rapide_dist = z->dist.rapide;
    unsigned long bits, pos = z->pos;
    int nb, exces, s;
    unsigned e;
    CHARGER();
    for (;;) {
        if (nb < 16) {
            RANGER();
            remplir(z);
            CHARGER();
        }
        e = rapide_lit[bits & 511];
        if (e) {
            bits >>= e & 15;
            nb -= (int)(e & 15);
            s = (int)(e >> 4);
        } else {
            RANGER();
            s = lent(z, &z->lit);
            CHARGER();
        }
        if (exces && exces > nb) goto abime;
        if (s < 256) {
            if (s < 0) goto abime;
            fen[pos] = (unsigned char)s;
            pos = (pos + 1) & masque;
            if (!pos && vider(z)) goto arret;
            continue;
        }
        if (s == 256) {
            RANGER();
            return INFLATE_OK;
        }
        s -= 257;
        if (s >= 29) goto abime;
        unsigned long n = base_longueur[s];
        int x = extra_longueur[s];
        if (nb < 16 + x) {                                /* la longueur, puis la distance (15 bits au plus) */
            RANGER();
            remplir(z);
            CHARGER();
        }
        if (x) {
            n += bits & ((1UL << x) - 1);
            bits >>= x;
            nb -= x;
        }
        e = rapide_dist[bits & 511];
        int d;
        if (e) {
            bits >>= e & 15;
            nb -= (int)(e & 15);
            d = (int)(e >> 4);
        } else {
            RANGER();
            d = lent(z, &z->dist);
            CHARGER();
        }
        if (d < 0 || d >= 30) goto abime;
        x = extra_distance[d];
        if (nb < x) {
            RANGER();
            remplir(z);
            CHARGER();
        }
        unsigned long distance = base_distance[d] + (bits & ((1UL << x) - 1));
        bits >>= x;
        nb -= x;
        if ((exces && exces > nb) || distance > z->deja + pos || distance > taille) goto abime;
        unsigned long de = (pos - distance) & masque;
        if (de + n <= taille && pos + n < taille) {       /* sans tour de fenêtre : une copie simple */
            unsigned char *a = fen + pos;
            const unsigned char *b = fen + de;
            pos += n;
            while (n--) *a++ = *b++;
        } else {
            while (n--) {
                fen[pos] = fen[de];
                pos = (pos + 1) & masque;
                de = (de + 1) & masque;
                if (!pos && vider(z)) goto arret;
            }
        }
    }
abime:
    RANGER();
    return INFLATE_ABIME;
arret:
    RANGER();
    return INFLATE_ARRETE;
}
#undef RANGER
#undef CHARGER

int inflate_zlib(struct Inflate *z, const unsigned char *debut, const unsigned char *fin, InflateSuite suite,
                 void *ctx_entree, unsigned char *fenetre, unsigned long taille, InflateSortie sortie,
                 void *ctx_sortie)
{
    unsigned char entete[2];
    int r, dernier;
    z->p = debut;
    z->fin = fin;
    z->suite = suite;
    z->ctx_entree = ctx_entree;
    z->bits = 0;
    z->nb_bits = 0;
    z->exces = 0;
    z->sortie = sortie;
    z->ctx_sortie = ctx_sortie;
    entete[0] = (unsigned char)lire(z, 8);
    entete[1] = (unsigned char)lire(z, 8);
    unsigned long f = inflate_fenetre(entete);
    if (depasse(z) || !f || f > taille) return INFLATE_ABIME;
    z->fenetre = fenetre;
    z->masque = f - 1;
    z->pos = z->deja = 0;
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
    if (z->pos && z->sortie(z->ctx_sortie, z->fenetre, z->pos)) return INFLATE_ARRETE;
    return INFLATE_OK;
}
