/* test_gzip.inc : ce que les serveurs envoient compressé (S194). Vecteurs faits par zlib : un texte de 3000 octets, son en-tête avec tous ses champs ; et le vide. */
#include "inflate.h"
static const unsigned char gzip_plein[491] = {
    31, 139, 8, 28, 0, 0, 0, 0, 2, 3, 5, 0, 101, 120, 116, 114, 97, 110, 111, 109, 46, 99, 115, 115, 0, 117, 110, 32,
    99, 111, 109, 109, 101, 110, 116, 97, 105, 114, 101, 0, 149, 86, 89, 110, 2, 49, 12, 253, 247, 41, 114, 132, 238, 155, 218, 254,
    244, 36, 17, 68, 8, 41, 130, 106, 104, 231, 7, 245, 238, 101, 154, 78, 189, 61, 135, 169, 16, 67, 136, 19, 47, 207, 246, 243,
    212, 114, 72, 148, 202, 238, 99, 40, 233, 184, 218, 215, 253, 240, 52, 148, 245, 87, 122, 94, 111, 199, 180, 170, 249, 112, 120, 201,
    175, 105, 151, 199, 237, 230, 179, 164, 183, 60, 228, 177, 212, 90, 140, 252, 61, 111, 126, 244, 212, 211, 115, 250, 106, 41, 157, 62,
    122, 231, 226, 242, 234, 250, 230, 246, 238, 254, 225, 241, 215, 244, 116, 169, 173, 72, 10, 217, 222, 236, 65, 59, 196, 251, 205, 178,
    253, 31, 90, 195, 75, 125, 220, 131, 225, 195, 111, 103, 244, 189, 41, 134, 102, 94, 168, 118, 27, 42, 62, 105, 68, 9, 38, 93,
    82, 104, 3, 244, 62, 210, 159, 151, 236, 71, 123, 206, 251, 243, 175, 246, 26, 39, 26, 69, 239, 146, 102, 157, 194, 224, 122, 240,
    120, 21, 66, 33, 11, 42, 78, 182, 141, 140, 132, 172, 162, 60, 72, 240, 248, 168, 52, 29, 173, 219, 157, 37, 229, 67, 58, 219,
    236, 155, 3, 169, 83, 48, 140, 0, 174, 130, 0, 56, 120, 160, 23, 174, 118, 61, 10, 30, 53, 21, 74, 39, 182, 129, 110, 183,
    61, 15, 112, 127, 199, 107, 117, 240, 69, 173, 42, 11, 170, 173, 43, 116, 0, 168, 66, 61, 33, 215, 158, 240, 154, 42, 116, 175,
    6, 72, 84, 209, 167, 236, 58, 5, 78, 122, 244, 144, 45, 23, 144, 46, 173, 56, 245, 61, 250, 130, 228, 12, 233, 60, 154, 21,
    166, 63, 250, 71, 81, 23, 72, 172, 52, 195, 105, 93, 22, 71, 232, 122, 100, 90, 207, 27, 18, 105, 146, 106, 207, 12, 171, 40,
    115, 20, 246, 146, 141, 83, 198, 74, 198, 169, 26, 18, 90, 56, 254, 44, 149, 178, 138, 48, 150, 184, 76, 16, 136, 214, 19, 95,
    211, 120, 10, 121, 185, 127, 105, 232, 115, 3, 194, 28, 215, 173, 239, 30, 76, 8, 128, 10, 230, 106, 128, 165, 31, 189, 162, 196,
    124, 75, 103, 219, 233, 191, 172, 189, 100, 64, 233, 25, 89, 5, 37, 128, 73, 111, 26, 103, 233, 232, 180, 26, 113, 115, 17, 130,
    15, 191, 212, 68, 5, 201, 173, 0, 81, 35, 199, 226, 11, 131, 89, 90, 184, 232, 69, 75, 51, 4, 110, 97, 82, 167, 124, 105,
    75, 74, 227, 24, 217, 246, 55, 187, 49, 71, 162, 184, 11, 0, 0
};
static const unsigned char gzip_vide[20] = {
    31, 139, 8, 0, 0, 0, 0, 0, 2, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
#define GZIP_TEXTE 3000
#define GZIP_EMPREINTE 0x5C41A82CUL

static struct { const unsigned char *o; unsigned long n, de, pas; } source_gzip;
static int suite_gzip(void *ctx, const unsigned char **debut, const unsigned char **fin)
{
    (void)ctx;
    if (source_gzip.de >= source_gzip.n) return 0;
    *debut = source_gzip.o + source_gzip.de;
    source_gzip.de += source_gzip.pas;
    if (source_gzip.de > source_gzip.n) source_gzip.de = source_gzip.n;
    *fin = source_gzip.o + source_gzip.de;
    return 1;
}
static unsigned long recus_gzip, empreinte_gzip;
static int sortie_gzip(void *ctx, const unsigned char *o, unsigned long n)
{
    (void)ctx;
    for (; n; n--, recus_gzip++) empreinte_gzip = ((empreinte_gzip ^ *o++) * 16777619UL) & 0xFFFFFFFFUL;
    return 0;
}

static void essais_gzip(void)
{
    static struct Inflate z;
    static unsigned char fenetre[GZIP_FENETRE + INFLATE_MARGE], tout[GZIP_TEXTE + 16];
    unsigned long n = sizeof(gzip_plein), k, ecrits = 0;
    unsigned char *copie = malloc(n);
    /* d'un coup, dans la place juste */
    VERIFIER(gzip_longueur(gzip_plein, n) == GZIP_TEXTE && gzip_longueur(gzip_vide, sizeof(gzip_vide)) == 0);
    VERIFIER(gzip_ouvrir(&z, gzip_plein, n, tout, GZIP_TEXTE, &ecrits) == INFLATE_OK && ecrits == GZIP_TEXTE);
    recus_gzip = 0, empreinte_gzip = 2166136261UL;
    sortie_gzip(0, tout, GZIP_TEXTE);
    VERIFIER(empreinte_gzip == GZIP_EMPREINTE);
    VERIFIER(gzip_ouvrir(&z, gzip_vide, sizeof(gzip_vide), tout, 0, &ecrits) == INFLATE_OK && !ecrits);
    VERIFIER(gzip_ouvrir(&z, gzip_plein, n, tout, GZIP_TEXTE - 1, &ecrits) != INFLATE_OK);
    /* au fil de l'eau, par morceaux de toutes tailles */
    for (source_gzip.pas = 1; source_gzip.pas < 40; source_gzip.pas += 3) {
        source_gzip.o = gzip_plein, source_gzip.n = n, source_gzip.de = 0;
        recus_gzip = 0, empreinte_gzip = 2166136261UL;
        VERIFIER(inflate_gzip(&z, suite_gzip, 0, fenetre, sortie_gzip, 0) == INFLATE_OK && recus_gzip == GZIP_TEXTE && empreinte_gzip == GZIP_EMPREINTE);
    }
    /* tronqué partout, puis abîmé : refusé, ou lu sans sortir de ses bornes */
    for (k = 0; k < n; k++) {
        unsigned char *court = malloc(k + 1);
        memcpy(court, gzip_plein, k);
        VERIFIER(gzip_ouvrir(&z, court, k, tout, GZIP_TEXTE, &ecrits) != INFLATE_OK || k >= n - 8);
        source_gzip.o = court, source_gzip.n = k, source_gzip.de = 0, source_gzip.pas = 7;
        (void)inflate_gzip(&z, suite_gzip, 0, fenetre, sortie_gzip, 0);
        free(court);
        memcpy(copie, gzip_plein, n);
        copie[k] ^= (unsigned char)(1U << (k & 7));
        (void)gzip_ouvrir(&z, copie, n, tout, GZIP_TEXTE, &ecrits);
        VERIFIER(ecrits <= GZIP_TEXTE);
    }
    free(copie);
}

/* --- À la demande, par des morceaux (bouts.h) --- */

/* Un petit compresseur, en Huffman fixe : des lettres et des copies au hasard, de toutes longueurs, jusqu'à 32 Kio en arrière ; quelques blocs stockés. */
struct EcrireGzip { unsigned char *o, *t; unsigned long n, m; unsigned bits; int nb; };
static unsigned tirage_gzip = 1;
static unsigned tirer_gzip(unsigned n)
{
    tirage_gzip = tirage_gzip * 1103515245u + 12345u;
    return (tirage_gzip >> 8) % n;
}
static void bits_gzip(struct EcrireGzip *e, unsigned v, int n)
{
    e->bits |= v << e->nb;
    for (e->nb += n; e->nb >= 8; e->nb -= 8, e->bits >>= 8) e->o[e->n++] = (unsigned char)e->bits;
}
static void code_gzip(struct EcrireGzip *e, unsigned c, int n)   /* un code de Huffman : à l'envers */
{
    unsigned v = 0;
    int k;
    for (k = 0; k < n; k++) v |= (c >> k & 1) << (n - 1 - k);
    bits_gzip(e, v, n);
}
static void symbole_gzip(struct EcrireGzip *e, unsigned s)
{
    if (s < 144) code_gzip(e, 0x30 + s, 8);
    else if (s < 256) code_gzip(e, 0x190 + s - 144, 9);
    else if (s < 280) code_gzip(e, s - 256, 7);
    else code_gzip(e, 0xC0 + s - 280, 8);
}
static void copie_gzip(struct EcrireGzip *e, unsigned l, unsigned d)   /* l octets, pris d octets plus tôt */
{
    unsigned s, base, plus, k;
    if (l == 258) {
        symbole_gzip(e, 285);
    } else {
        for (s = 257, base = 3, plus = 0; l >= base + (1u << plus); plus = s < 265 ? 0 : (s - 261) / 4) base += 1u << plus, s++;   /* RFC 1951, 3.2.5 */
        symbole_gzip(e, s);
        bits_gzip(e, l - base, (int)plus);
    }
    for (s = 0, base = 1, plus = 0; d >= base + (1u << plus); plus = s < 4 ? 0 : s / 2 - 1) base += 1u << plus, s++;
    code_gzip(e, s, 5);
    bits_gzip(e, d - base, (int)plus);
    for (k = 0; k < l; k++, e->m++) e->t[e->m] = e->t[e->m - d];
}
static void faire_gzip(struct EcrireGzip *e, unsigned long taille)   /* o : le gzip ; t : son texte, m octets */
{
    static const unsigned char tete[10] = {0x1F, 0x8B, 8};
    unsigned long k;
    memcpy(e->o, tete, 10);
    e->n = 10, e->m = 0, e->bits = 0, e->nb = 0;
    while (e->m < taille) {
        const unsigned long fin = e->m + 1 + tirer_gzip(60000);
        if (!tirer_gzip(4)) {                            /* un bloc stocké */
            const unsigned n = 1 + tirer_gzip(3000);
            bits_gzip(e, 0, 3);
            if (e->nb) bits_gzip(e, 0, 8 - e->nb);
            bits_gzip(e, n, 16);
            bits_gzip(e, n ^ 0xFFFF, 16);
            for (k = 0; k < n; k++) bits_gzip(e, e->t[e->m++] = (unsigned char)tirer_gzip(256), 8);
            continue;
        }
        bits_gzip(e, 2, 3);
        while (e->m < fin) {
            if (e->m < 40 || tirer_gzip(3)) {
                const unsigned c = tirer_gzip(8) ? 'a' + tirer_gzip(26) : tirer_gzip(256);
                e->t[e->m++] = (unsigned char)c;
                symbole_gzip(e, c);
            } else {
                const unsigned long d = 1 + tirer_gzip(tirer_gzip(2) ? 9 : 32768);
                copie_gzip(e, tirer_gzip(6) ? 3 + tirer_gzip(20) : 3 + tirer_gzip(256), (unsigned)(d > e->m ? e->m : d));
            }
        }
        symbole_gzip(e, 256);
    }
    bits_gzip(e, 3, 3);                                  /* le dernier, vide */
    symbole_gzip(e, 256);
    if (e->nb) bits_gzip(e, 0, 8 - e->nb);
    for (k = 0; k < 4; k++) bits_gzip(e, 0, 8);          /* son CRC-32 n'est pas vérifié */
    for (k = 0; k < 4; k++) bits_gzip(e, (unsigned)(e->m >> 8 * k & 255), 8);
}

static struct Bout *couper_gzip(const unsigned char *o, unsigned long n, unsigned grand)
{
    struct Bout *premier = 0, **fin = &premier;
    while (n) {
        unsigned long k = 1 + tirer_gzip(grand);
        if (k > n) k = n;
        *fin = malloc(sizeof(struct Bout) + k);
        (*fin)->suivant = 0;
        (*fin)->n = k;
        memcpy((*fin)->o, o, k);
        fin = &(*fin)->suivant;
        o += k, n -= k;
    }
    return premier;
}
static void rendre_bouts(struct Bout *b)
{
    while (b) {
        struct Bout *q = b->suivant;
        free(b);
        b = q;
    }
}

/* Lit tout par une fenêtre qui glisse, et compare à t s'il est donné ; rend le nombre d'octets, -1 : abîmé, -2 : autre chose que t. */
static long lire_bouts_gzip(const struct Bout *b, int gzip, const unsigned char *t, unsigned long n)
{
    static struct LectureBouts l;
    static unsigned char fenetre[2 * GZIP_FENETRE];
    unsigned long garde = 0, total = 0;
    long k;
    bouts_commencer(&l, b, gzip);
    for (;;) {
        unsigned long max = garde + 512 + tirer_gzip((unsigned)(sizeof(fenetre) - garde - 511));
        if ((k = bouts_lire(&l, fenetre, garde, max)) <= 0) return k < 0 ? -1 : (long)total;
        if ((unsigned long)k > max - garde || (t && (total + (unsigned long)k > n || memcmp(fenetre + garde, t + total, (size_t)k)))) return -2;
        total += (unsigned long)k;
        garde += (unsigned long)k;
        if (garde > GZIP_FENETRE + 512 && (tirer_gzip(2) || garde > sizeof(fenetre) - 512)) {   /* juste ce qui est promis */
            memmove(fenetre, fenetre + garde - GZIP_FENETRE, GZIP_FENETRE);
            garde = GZIP_FENETRE;
        }
        if (!t && total > 4000000) return -3;            /* il tourne en rond */
    }
}

static void essais_bouts(void)
{
    struct EcrireGzip e;
    struct Bout *b;
    int k, i;
    e.o = malloc(1200000), e.t = malloc(500000);
    for (k = 0; k < 40; k++) {
        faire_gzip(&e, k * 7000UL);
        b = couper_gzip(e.o, e.n, k % 3 ? 9000 : 30);
        VERIFIER(bouts_longueur(b, 1) == e.m || e.m < e.n / 2);
        VERIFIER(lire_bouts_gzip(b, 1, e.t, e.m) == (long)e.m);
        rendre_bouts(b);
        b = couper_gzip(e.t, e.m, k % 2 ? 40000 : 100);  /* le texte même */
        VERIFIER(bouts_longueur(b, 0) == e.m);
        VERIFIER(lire_bouts_gzip(b, 0, e.t, e.m) == (long)e.m);
        rendre_bouts(b);
        for (i = 0; i < 6; i++) {                        /* tronqué, ou un bit changé : jamais au-delà des bornes, et il s'arrête */
            unsigned char *mal = malloc(e.n);
            unsigned long m = e.n;
            memcpy(mal, e.o, e.n);
            if (i & 1) mal[tirer_gzip((unsigned)e.n)] ^= (unsigned char)(1U << tirer_gzip(8));
            else m = tirer_gzip((unsigned)e.n);
            b = couper_gzip(mal, m, 5000);
            VERIFIER(lire_bouts_gzip(b, 1, 0, 0) >= -1);
            rendre_bouts(b);
            free(mal);
        }
    }
    b = couper_gzip(gzip_plein, sizeof(gzip_plein), 20);
    VERIFIER(lire_bouts_gzip(b, 1, 0, 0) == GZIP_TEXTE);
    rendre_bouts(b);
    free(e.o);
    free(e.t);
}

/* Des octets souvent nuls (masque.h), relus d'un trait puis en s'arrêtant n'importe où. */
static void essais_masque(void)
{
    unsigned char t[700], o[700 + 88 + MASQUE_GROUPE], r[701];
    int k;
    for (k = 0; k < 3000; k++) {
        const unsigned long n = tirer_gzip(700);
        const unsigned nuls = tirer_gzip(101);
        unsigned long i, m, reste = n;
        const unsigned char *p = o;
        unsigned char *d = r;
        for (i = 0; i < n; i++) t[i] = (unsigned char)(tirer_gzip(100) < nuls ? 0 : tirer_gzip(256));
        memset(o, 0x5A, sizeof(o));
        m = masque_ecrire(o, t, n);
        VERIFIER(m <= n + (n + 7) / 8 && o[m] == 0x5A);
        r[n] = 0x5A;
        if (k & 1) {                                     /* chaque arrêt est entre deux groupes */
            while (reste) {
                const unsigned long avant = reste;
                p = masque_lire(p, p + MASQUE_GROUPE + tirer_gzip(20) < o + sizeof(o) ? p + MASQUE_GROUPE + tirer_gzip(20) : o + sizeof(o), &d, &reste);
                if (reste >= avant) break;
            }
        } else {
            p = masque_lire(p, o + sizeof(o), &d, &reste);
        }
        VERIFIER(!reste && p == o + m && d == r + n && !memcmp(r, t, n) && r[n] == 0x5A);
    }
}
