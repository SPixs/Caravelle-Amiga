/* brotli.c : voir brotli.h (sonde S170). */
#include "brotli.h"
#include "brotli_tables.inc"

#define RAPIDE 8                     /* les codes de 8 bits au plus se lisent d'un coup */
struct Code {
    unsigned short rapide[1 << RAPIDE];   /* les 8 prochains bits -> (symbole << 4) | longueur ; 0 : code plus long */
    unsigned short premier[16], debut[16], nombre[16];
    unsigned short *symboles;
    int seul;                        /* un seul symbole, de code vide ; -1 sinon */
};

struct Blocs {                       /* les blocs d'une des trois sortes : littéraux, commandes, distances */
    int nb, type, avant;
    unsigned long reste;
    struct Code types, longueurs;
};

struct Brotli {
    const unsigned char *p, *fin;
    unsigned long bits;              /* lus d'avance, le prochain en poids faible */
    int nb_bits;
    int exces;                       /* bits nuls ajoutés après la fin de l'entrée */
    unsigned char *sortie;
    unsigned long pos, taille, fenetre;
    const unsigned char *mots;
    unsigned char *travail;          /* ce qui en reste */
    unsigned long n_travail;
    int faute;
    struct Blocs blocs[3];
    long distances[4];               /* la dernière d'abord */
};

static void *prendre(struct Brotli *z, unsigned long n)
{
    void *p = z->travail;
    n = (n + 7) & ~7UL;
    if (n > z->n_travail) {
        z->faute = BROTLI_MEMOIRE;
        return 0;
    }
    z->travail += n;
    z->n_travail -= n;
    return p;
}

static void remplir(struct Brotli *z)                    /* au moins 25 bits d'avance ; après la fin, des zéros */
{
    while (z->nb_bits <= 24) {
        if (z->p == z->fin) z->exces += 8;
        else z->bits |= (unsigned long)*z->p++ << z->nb_bits;
        z->nb_bits += 8;
    }
}

static unsigned long lire(struct Brotli *z, int n)       /* 24 bits au plus */
{
    unsigned long v;
    if (z->nb_bits < n) remplir(z);
    v = z->bits & ((1UL << n) - 1);
    z->bits >>= n;
    z->nb_bits -= n;
    return v;
}

static int abime(struct Brotli *z)                       /* la fin de l'entrée est dépassée, ou une faute a été vue */
{
    if (!z->faute && z->exces > z->nb_bits) z->faute = BROTLI_ABIME;
    return z->faute;
}

/* --- les codes à préfixe --- */

static int construire(struct Brotli *z, struct Code *h, const unsigned char *longueurs, int n)
{
    unsigned suivant[16], place[16], code = 0;
    int i, len, nb = 0;
    long reste = 1;
    h->seul = -1;
    for (len = 0; len < 16; len++) h->nombre[len] = 0;
    for (i = 0; i < n; i++) h->nombre[longueurs[i]]++, nb += longueurs[i] != 0;
    h->nombre[0] = 0;
    for (len = 1; len < 16; len++) {
        reste = (reste << 1) - h->nombre[len];
        if (reste < 0) return z->faute = BROTLI_ABIME;
    }
    if (!(h->symboles = (unsigned short *)prendre(z, (unsigned long)nb * sizeof(short)))) return z->faute;
    h->debut[1] = 0;
    for (len = 1; len < 16; len++) {
        code = (code + (len > 1 ? h->nombre[len - 1] : 0)) << (len > 1 ? 1 : 0);
        h->premier[len] = (unsigned short)code;
        if (len > 1) h->debut[len] = (unsigned short)(h->debut[len - 1] + h->nombre[len - 1]);
        place[len] = h->debut[len];
        suivant[len] = code;
    }
    for (i = 0; i < 1 << RAPIDE; i++) h->rapide[i] = 0;
    for (i = 0; i < n; i++) {
        unsigned c, r = 0, k;
        if (!(len = longueurs[i])) continue;
        h->symboles[place[len]++] = (unsigned short)i;
        c = suivant[len]++;
        if (len > RAPIDE) continue;
        for (k = 0; k < (unsigned)len; k++) r |= ((c >> k) & 1) << (len - 1 - k);   /* lu à l'envers */
        for (k = r; k < 1 << RAPIDE; k += 1u << len) h->rapide[k] = (unsigned short)(i << 4 | len);
    }
    return 0;
}

static int decoder(struct Brotli *z, const struct Code *h)
{
    unsigned e, code = 0;
    int len;
    if (h->seul >= 0) return h->seul;
    if (z->nb_bits < 16) remplir(z);
    if ((e = h->rapide[z->bits & ((1 << RAPIDE) - 1)]) != 0) {
        z->bits >>= e & 15;
        z->nb_bits -= (int)(e & 15);
        return (int)(e >> 4);
    }
    for (len = 1; len < 16; len++) {
        code = code << 1 | (unsigned)(z->bits & 1);
        z->bits >>= 1;
        z->nb_bits--;
        if (code >= h->premier[len] && code - h->premier[len] < h->nombre[len]) return h->symboles[h->debut[len] + code - h->premier[len]];
    }
    z->faute = BROTLI_ABIME;
    return 0;
}

#define ALPHABET 1128                /* le plus grand : les distances, 16 + 120 + (48 << 3) ; 704 commandes */

/* Le code suivant du flux, pour n symboles (RFC 7932, 3.4 et 3.5). */
static int code_lire(struct Brotli *z, struct Code *h, int n)
{
    static const unsigned char ordre[18] = {1, 2, 3, 4, 0, 5, 17, 6, 16, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    static const unsigned char bits_l[16] = {2, 2, 2, 3, 2, 2, 2, 4, 2, 2, 2, 3, 2, 2, 2, 4}, bits_v[16] = {0, 4, 3, 2, 0, 4, 3, 1, 0, 4, 3, 2, 0, 4, 3, 5};
    unsigned char longueurs[ALPHABET], l[18];
    int k, i, saut = (int)lire(z, 2), nb = 0, dernier = 0, reste = 32, avant = 8, repete = 0, longueur_repetee = 0;
    long place = 32768;
    struct Code petit;
    for (i = 0; i < n; i++) longueurs[i] = 0;
    if (saut == 1) {                                     /* un à quatre symboles */
        static const unsigned char formes[5][4] = {{0, 0, 0, 0}, {1, 1, 0, 0}, {1, 2, 2, 0}, {2, 2, 2, 2}, {1, 2, 3, 3}};
        int s[4], bits = 0, forme;
        while (1 << bits < n) bits++;
        nb = (int)lire(z, 2) + 1;
        for (k = 0; k < nb; k++) {
            if ((s[k] = (int)lire(z, bits)) >= n) return z->faute = BROTLI_ABIME;
            for (i = 0; i < k; i++) if (s[i] == s[k]) return z->faute = BROTLI_ABIME;
        }
        forme = nb < 4 ? nb - 1 : lire(z, 1) ? 4 : 3;
        for (k = 0; k < nb; k++) longueurs[s[k]] = formes[forme][k];
        if (construire(z, h, longueurs, n)) return z->faute;
        if (nb == 1) h->seul = s[0];
        return abime(z);
    }
    for (k = 0; k < 18; k++) l[k] = 0;
    for (k = saut; k < 18 && reste > 0; k++) {           /* les longueurs des codes des longueurs */
        unsigned v;
        if (z->nb_bits < 4) remplir(z);
        v = (unsigned)(z->bits & 15);
        z->bits >>= bits_l[v];
        z->nb_bits -= bits_l[v];
        if (!(l[ordre[k]] = bits_v[v])) continue;
        reste -= 32 >> bits_v[v];
        dernier = ordre[k];
        nb++;
    }
    if (abime(z) || !(nb == 1 || !reste)) return z->faute = BROTLI_ABIME;
    {
        unsigned char *t = z->travail;                   /* cette petite table ne reste pas */
        unsigned long nt = z->n_travail;
        if (construire(z, &petit, l, 18)) return z->faute;
        if (nb == 1) petit.seul = dernier;
        for (i = 0; i < n && place > 0;) {
            int s = decoder(z, &petit), b, v, r;
            if (abime(z)) return z->faute;
            if (s < 16) {
                repete = 0;
                longueurs[i++] = (unsigned char)s;
                if (s) avant = s, place -= 32768 >> s;
                continue;
            }
            b = s - 14;
            v = s == 16 ? avant : 0;
            if (longueur_repetee != v) repete = 0, longueur_repetee = v;
            r = repete;
            if (repete > 0) repete = (repete - 2) << b;
            repete += (int)lire(z, b) + 3;
            r = repete - r;
            if (r > n - i) return z->faute = BROTLI_ABIME;
            if (v) place -= (long)r << (15 - v);
            while (r--) longueurs[i++] = (unsigned char)v;
        }
        z->travail = t;
        z->n_travail = nt;
    }
    if (abime(z) || place) return z->faute = BROTLI_ABIME;
    return construire(z, h, longueurs, n);
}

/* --- les blocs --- */

static int nombre_varie(struct Brotli *z)                /* 1 à 256 */
{
    int n;
    if (!lire(z, 1)) return 1;
    n = (int)lire(z, 3);
    return 1 + (1 << n) + (int)lire(z, n);
}

static unsigned long longueur_bloc(struct Brotli *z, const struct Code *h)
{
    static const unsigned short base[26] = {1, 5, 9, 13, 17, 25, 33, 41, 49, 65, 81, 97, 113, 145, 177, 209, 241, 305, 369, 497, 753, 1265, 2289, 4337, 8433, 16625};
    static const unsigned char extra[26] = {2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 7, 8, 9, 10, 11, 12, 13, 24};
    int s = decoder(z, h);
    return base[s] + lire(z, extra[s]);
}

static void bloc_suivant(struct Brotli *z, struct Blocs *b)
{
    int s = decoder(z, &b->types), t = s == 0 ? b->avant : s == 1 ? b->type + 1 : s - 2;
    if (t >= b->nb) t -= b->nb;
    b->avant = b->type;
    b->type = t;
    b->reste = longueur_bloc(z, &b->longueurs);
}

static int carte_lire(struct Brotli *z, unsigned char *carte, int n, int *arbres)   /* quel arbre pour chaque contexte */
{
    struct Code h;
    unsigned char *t = z->travail, rangs[256];
    unsigned long nt = z->n_travail;
    int series, i, k;
    *arbres = nombre_varie(z);
    for (i = 0; i < n; i++) carte[i] = 0;
    if (*arbres < 2) return abime(z);
    series = lire(z, 1) ? (int)lire(z, 4) + 1 : 0;
    if (code_lire(z, &h, *arbres + series)) return z->faute;
    for (i = 0; i < n;) {
        int s = decoder(z, &h);
        if (abime(z)) return z->faute;
        if (!s) i++;
        else if (s > series) carte[i++] = (unsigned char)(s - series);
        else {
            k = (1 << s) + (int)lire(z, s);
            if (k > n - i) return z->faute = BROTLI_ABIME;
            i += k;
        }
    }
    if (lire(z, 1)) {                                    /* le dernier vu d'abord */
        for (i = 0; i < 256; i++) rangs[i] = (unsigned char)i;
        for (i = 0; i < n; i++) {
            unsigned char v = rangs[k = carte[i]];
            for (carte[i] = v; k; k--) rangs[k] = rangs[k - 1];
            rangs[0] = v;
        }
    }
    z->travail = t;
    z->n_travail = nt;
    return abime(z);
}

/* Le contexte d'un littéral, selon les deux octets qui le précèdent. */
static int utf8_un(int c)
{
    static const unsigned char t[95] = {8, 12, 16, 12, 12, 20, 12, 16, 24, 28, 12, 12, 32, 12, 36, 12, 44, 44, 44, 44, 44, 44, 44, 44, 44, 44, 32, 32, 24, 40, 28, 12,
        12, 48, 52, 52, 52, 48, 52, 52, 52, 48, 52, 52, 52, 52, 52, 48, 52, 52, 52, 52, 52, 48, 52, 52, 52, 52, 52, 24, 12, 28, 12, 12,
        12, 56, 60, 60, 60, 56, 60, 60, 60, 56, 60, 60, 60, 60, 60, 56, 60, 60, 60, 60, 60, 56, 60, 60, 60, 60, 60, 24, 12, 28, 12};
    return c < 32 ? c == '\t' || c == '\n' || c == '\r' ? 4 : 0 : c < 127 ? t[c - 32] : c < 128 ? 0 : (c & 1) + (c < 192 ? 0 : 2);
}
static int utf8_deux(int c)
{
    if (c <= 32 || (c >= 127 && c < 224)) return 0;
    if (c >= 'a' && c <= 'z') return 3;
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || c >= 224 ? 2 : 1;
}
static int signe(int c) { return !c ? 0 : c < 16 ? 1 : c < 64 ? 2 : c < 128 ? 3 : c < 192 ? 4 : c < 240 ? 5 : c < 255 ? 6 : 7; }

/* --- le dictionnaire --- */

static int majuscule(unsigned char *p, int n)            /* la lettre qui commence ici ; rend ses octets */
{
    if (p[0] < 0xC0) {
        if (p[0] >= 'a' && p[0] <= 'z') p[0] ^= 32;
        return 1;
    }
    if (p[0] < 0xE0) {
        if (n > 1) p[1] ^= 32;
        return 2;
    }
    if (n > 2) p[2] ^= 5;
    return 3;
}

/* Le mot numéro m (sa transformation comprise), long de l octets avant elle, à la suite de la sortie. */
static int mot(struct Brotli *z, unsigned long m, int l, unsigned long fin)
{
    unsigned long place = 0;
    unsigned tr;
    int k, bits, debut = 0, n = l, genre;
    unsigned char b[64];
    const unsigned char *t;
    if (l < 4 || l > 24 || !(bits = mots_bits[l])) return z->faute = BROTLI_ABIME;
    tr = (unsigned)(m >> bits);
    if (m >> bits >= 121) return z->faute = BROTLI_ABIME;
    if (!z->mots) return z->faute = BROTLI_DICTIONNAIRE;
    for (k = 4; k < l; k++) place += (unsigned long)k << mots_bits[k];
    place += (m & ((1UL << bits) - 1)) * (unsigned long)l;
    genre = transformations[3 * tr + 1];
    if (genre >= 1 && genre <= 9) n = l - genre;
    else if (genre >= 12) debut = genre - 11;
    t = textes + transformations[3 * tr];
    for (bits = 0; bits < t[0]; bits++) b[bits] = t[bits + 1];
    for (k = debut; k < n; k++) b[bits++] = z->mots[place + (unsigned long)k];
    if (genre == 10 && n > 0) majuscule(b + t[0], n);
    else if (genre == 11) for (k = 0; k < n;) k += majuscule(b + t[0] + k, n - k);
    t = textes + transformations[3 * tr + 2];
    for (k = 0; k < t[0]; k++) b[bits++] = t[k + 1];
    if ((unsigned long)bits > fin - z->pos) return z->faute = BROTLI_ABIME;
    for (k = 0; k < bits; k++) z->sortie[z->pos++] = b[k];
    return 0;
}

/* --- un métabloc compressé --- */

static int metabloc(struct Brotli *z, unsigned long fin)
{
    static const unsigned short base_i[24] = {0, 1, 2, 3, 4, 5, 6, 8, 10, 14, 18, 26, 34, 50, 66, 98, 130, 194, 322, 578, 1090, 2114, 6210, 22594};
    static const unsigned char extra_i[24] = {0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 7, 8, 9, 10, 12, 14, 24};
    static const unsigned short base_c[24] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14, 18, 22, 30, 38, 54, 70, 102, 134, 198, 326, 582, 1094, 2118};
    static const unsigned char extra_c[24] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 7, 8, 9, 10, 24};
    static const unsigned char rang_i[11] = {0, 0, 0, 0, 8, 8, 0, 16, 8, 16, 16}, rang_c[11] = {0, 8, 0, 8, 0, 8, 16, 0, 16, 8, 16};
    static const unsigned char proche_n[16] = {0, 1, 2, 3, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1};
    static const signed char proche_e[16] = {0, 0, 0, 0, -1, 1, -2, 2, -3, 3, -1, 1, -2, 2, -3, 3};
    unsigned char modes[256], *carte_l, *carte_d;
    struct Code *litteraux, *commandes, *distances;
    struct Blocs *bl = &z->blocs[0], *bi = &z->blocs[1], *bd = &z->blocs[2];
    int k, na_l, na_d, repli, directes, alphabet;
    for (k = 0; k < 3; k++) {
        struct Blocs *b = &z->blocs[k];
        b->nb = nombre_varie(z);
        b->type = 0;
        b->avant = 1;
        b->reste = 0xFFFFFFFFUL;
        if (b->nb < 2) continue;
        if (code_lire(z, &b->types, b->nb + 2) || code_lire(z, &b->longueurs, 26)) return z->faute;
        b->reste = longueur_bloc(z, &b->longueurs);
    }
    repli = (int)lire(z, 2);
    directes = (int)lire(z, 4) << repli;
    alphabet = 16 + directes + (48 << repli);
    for (k = 0; k < bl->nb; k++) modes[k] = (unsigned char)lire(z, 2);
    if (abime(z) || !(carte_l = (unsigned char *)prendre(z, 64UL * (unsigned long)bl->nb)) || carte_lire(z, carte_l, 64 * bl->nb, &na_l)) return z->faute;
    if (!(carte_d = (unsigned char *)prendre(z, 4UL * (unsigned long)bd->nb)) || carte_lire(z, carte_d, 4 * bd->nb, &na_d)) return z->faute;
    if (!(litteraux = (struct Code *)prendre(z, (unsigned long)na_l * sizeof(struct Code)))) return z->faute;
    for (k = 0; k < na_l; k++) if (code_lire(z, &litteraux[k], 256)) return z->faute;
    if (!(commandes = (struct Code *)prendre(z, (unsigned long)bi->nb * sizeof(struct Code)))) return z->faute;
    for (k = 0; k < bi->nb; k++) if (code_lire(z, &commandes[k], 704)) return z->faute;
    if (!(distances = (struct Code *)prendre(z, (unsigned long)na_d * sizeof(struct Code)))) return z->faute;
    for (k = 0; k < na_d; k++) if (code_lire(z, &distances[k], alphabet)) return z->faute;
    while (z->pos < fin) {
        int s, ci, cc, implicite;
        unsigned long ni, nc, distance, loin;
        if (!bi->reste) bloc_suivant(z, bi);
        bi->reste--;
        s = decoder(z, &commandes[bi->type]);
        implicite = s < 128;
        ci = rang_i[s >> 6] + (s >> 3 & 7);
        cc = rang_c[s >> 6] + (s & 7);
        ni = base_i[ci] + lire(z, extra_i[ci]);
        nc = base_c[cc] + lire(z, extra_c[cc]);
        if (abime(z) || ni > fin - z->pos) return z->faute = z->faute ? z->faute : BROTLI_ABIME;
        while (ni--) {                                   /* des littéraux */
            int a = z->pos ? z->sortie[z->pos - 1] : 0, b = z->pos > 1 ? z->sortie[z->pos - 2] : 0, x;
            if (!bl->reste) bloc_suivant(z, bl);
            bl->reste--;
            switch (modes[bl->type]) {
            case 0: x = a & 63; break;
            case 1: x = a >> 2; break;
            case 2: x = utf8_un(a) | utf8_deux(b); break;
            default: x = signe(a) << 3 | signe(b); break;
            }
            z->sortie[z->pos++] = (unsigned char)decoder(z, &litteraux[carte_l[64 * bl->type + x]]);
        }
        if (abime(z)) return z->faute;
        if (z->pos >= fin) break;
        s = 0;
        if (!implicite) {
            if (!bd->reste) bloc_suivant(z, bd);
            bd->reste--;
            s = decoder(z, &distances[carte_d[4 * bd->type + (nc > 4 ? 3 : (int)nc - 2)]]);
        }
        if (s < 16) {                                    /* l'une des quatre dernières, ou tout près */
            long d = z->distances[proche_n[s]] + proche_e[s];
            if (d <= 0) return z->faute = BROTLI_ABIME;
            distance = (unsigned long)d;
        } else if (s < 16 + directes) {
            distance = (unsigned long)(s - 15);
        } else {
            int c = s - directes - 16, haut = c >> repli, bas = c & ((1 << repli) - 1), bits = 1 + (c >> (repli + 1));
            distance = ((((2UL + (unsigned long)(haut & 1)) << bits) - 4 + lire(z, bits)) << repli) + (unsigned long)bas + (unsigned long)directes + 1;
        }
        if (abime(z)) return z->faute;
        loin = z->pos < z->fenetre ? z->pos : z->fenetre;
        if (distance > loin) {
            if (mot(z, distance - loin - 1, nc > 24 ? 0 : (int)nc, fin)) return z->faute;
            continue;
        }
        if (s) {
            for (k = 3; k; k--) z->distances[k] = z->distances[k - 1];
            z->distances[0] = (long)distance;
        }
        if (nc > fin - z->pos) return z->faute = BROTLI_ABIME;
        while (nc--) z->sortie[z->pos] = z->sortie[z->pos - distance], z->pos++;
    }
    return abime(z);
}

int brotli_lire(const unsigned char *d, unsigned long n, unsigned char *sortie, unsigned long *taille, const unsigned char *mots, void *travail,
                unsigned long n_travail)
{
    struct Brotli *z = (struct Brotli *)travail;
    unsigned char *libre;
    unsigned long n_libre, w, k;
    int dernier;
    if (n_travail < sizeof(struct Brotli) + 8) return BROTLI_MEMOIRE;
    libre = (unsigned char *)travail + ((sizeof(struct Brotli) + 7) & ~7UL);
    n_libre = n_travail - ((sizeof(struct Brotli) + 7) & ~7UL);
    z->p = d;
    z->fin = d + n;
    z->bits = 0;
    z->nb_bits = z->exces = z->faute = 0;
    z->sortie = sortie;
    z->pos = 0;
    z->taille = *taille;
    z->mots = mots;
    z->distances[0] = 4;
    z->distances[1] = 11;
    z->distances[2] = 15;
    z->distances[3] = 16;
    *taille = 0;
    w = 16;                                              /* la fenêtre */
    if (lire(z, 1)) {
        if ((k = lire(z, 3)) != 0) w = 17 + k;
        else if ((k = lire(z, 3)) == 1) return BROTLI_ABIME;
        else w = k ? 8 + k : 17;
    }
    z->fenetre = (1UL << w) - 16;
    do {
        unsigned long longueur = 0;
        int chiffres;
        z->travail = libre;                              /* les tables du métabloc d'avant ne servent plus */
        z->n_travail = n_libre;
        dernier = (int)lire(z, 1);
        if (dernier && lire(z, 1)) break;
        chiffres = (int)lire(z, 2);
        if (chiffres == 3) {                             /* des octets à sauter */
            if (dernier || lire(z, 1)) return BROTLI_ABIME;
            k = lire(z, 2);
            for (w = 0; w < k; w++) longueur |= lire(z, 8) << 8 * w;
            if (k) longueur++;
            lire(z, z->nb_bits & 7);
            if (abime(z)) return z->faute;
            while (longueur--) if (lire(z, 8), abime(z)) return z->faute;
            continue;
        }
        for (k = 0; k < (unsigned long)chiffres + 4; k++) longueur |= lire(z, 4) << 4 * k;
        longueur++;
        if (abime(z) || longueur > z->taille - z->pos) return BROTLI_ABIME;
        if (!dernier && lire(z, 1)) {                    /* pas compressé */
            lire(z, z->nb_bits & 7);
            while (longueur--) {
                z->sortie[z->pos++] = (unsigned char)lire(z, 8);
                if (abime(z)) return z->faute;
            }
            continue;
        }
        if (metabloc(z, z->pos + longueur)) return z->faute;
    } while (!dernier);
    if (abime(z)) return z->faute;
    *taille = z->pos;
    return BROTLI_OK;
}
