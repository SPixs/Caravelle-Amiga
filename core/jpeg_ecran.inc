/* jpeg_ecran.inc : les blocs d'un JPEG pour un écran à palette (S200). Inclus par jpeg.c.
 *
 * Ses pixels passeront par une trame : la transformée n'a pas à rendre ceux de l'IJG à l'unité près, et elle peut en revanche donner à chaque dimension son échelle (JPEG_ECRAN) : 8 × 4 échantillons par bloc
 * sur un écran dont les points sont deux fois plus hauts que larges.
 * C'est celle d'Arai, Agui et Nakajima : cinq produits pour huit valeurs, au lieu de douze, parce qu'une partie des facteurs, une fois pour toutes, est dans les tables de quantification. Pour quatre, deux ou une
 * valeur, la moyenne de chaque groupe de 2, 4 ou 8 pixels, sur les plus basses fréquences, comme base4 et ses sœurs. Tout tient en 16 bits, dont 5 après la virgule : le 68020 multiplie 16 bits en moitié moins de temps
 * que 32. Contre le calcul exact, l'écart ne dépasse pas une unité ou deux (essais_ecran, tests/coeur/test_aga.inc). */

/* Les facteurs d'une dimension, × 65536, pour 1, 2, 4 et 8 valeurs. */
static const unsigned short facteurs[4][8] = {
    {23170}, {23170, 20995}, {23170, 29692, 21407, 25172}, {23170, 32138, 30274, 27246, 23170, 18205, 12540, 6393}
};

/* Le produit de deux nombres de 16 bits. gcc le fait en 32 dès qu'il sait que l'un d'eux tient en 16. */
static inline int fois16(int a, unsigned b)
{
#ifdef __mc68020__
    __asm__("muls%.w %1,%0" : "+d"(a) : "d"(b) : "cc");
    return a;
#else
    return (int)(short)a * (short)b;
#endif
}

/* Pour chaque coefficient, dans l'ordre du fichier : ce qui le déquantifie et le met à l'échelle, × 2^glisse, en haut ; la colonne qu'il réveille (un bit, de 8 à 15), sauf s'il est sur la première rangée ; sa place
   dans le bloc, ou 64 s'il ne sert pas. */
static void ecran_facteurs(struct Composante *c, const unsigned short *q)
{
    const unsigned short *const fx = facteurs[log2_petit(c->cx)], *const fy = facteurs[log2_petit(c->cy)];
    unsigned long f[64], plus = 0;
    int k;
    for (k = 0; k < 64; k++) {
        const int z = zigzag[k], u = z & 7, v = z >> 3;
        f[k] = u < c->cx && v < c->cy ? ((unsigned long)fx[u] * fy[v] >> 10) * (q[z] > 2047 ? 2047U : q[z]) : 0;   /* × 2^22 */
        if (f[k] > plus) plus = f[k];
    }
    c->glisse = 12;
    while (c->glisse > 0 && plus >> (17 - c->glisse) >= 32767) c->glisse--;
    for (k = 0; k < 64; k++) {
        const int z = zigzag[k];
        c->ordre[k] = !f[k] ? 64U : (unsigned)((f[k] + (1UL << (16 - c->glisse))) >> (17 - c->glisse)) << 16 | (z >> 3 ? 256U << (z & 7) : 0U) | (unsigned)z;
    }
}
#define ECRAN_COEF(e, v, glisse) (short)(fois16(v, (e) >> 16) >> (glisse))

/* x k / 65536, k sous 32768. */
#define PART(x, k) ((int)(short)(x) * (k) >> 16)
/* Huit valeurs, espacées de n ; A à H reçoivent les sorties. */
#define HUIT_VALEURS(w, n)                                                                                                          \
    int a0 = (w)[0] + (w)[4 * (n)], a1 = (w)[0] - (w)[4 * (n)], a3 = (w)[2 * (n)] + (w)[6 * (n)], a2 = (w)[2 * (n)] - (w)[6 * (n)]; \
    int o7 = (w)[n], o6 = (w)[3 * (n)], o5 = (w)[5 * (n)], o4 = (w)[7 * (n)];                                                       \
    a2 += PART(a2, 27146) - a3;                                                                                                     \
    a0 += a3, a3 = a0 - 2 * a3, a1 += a2, a2 = a1 - 2 * a2;                                                                         \
    if (o7 | o6 | o5 | o4) {                                                                                                        \
        const int z13 = o5 + o6, z10 = o5 - o6, z11 = o7 + o4, z12 = o7 - o4, z5 = 2 * (z10 + z12) - PART(z10 + z12, 9977);         \
        o7 = z11 + z13;                                                                                                             \
        o6 = z5 - 3 * z10 + PART(z10, 25354) - o7;                                                                                  \
        o5 = z11 - z13 + PART(z11 - z13, 27146) - o6;                                                                               \
        o4 = z12 + PART(z12, 5400) - z5 + o5;                                                                                       \
    }
/* Quatre. */
#define QUATRE_VALEURS(w, n)                                                                       \
    const int b0 = (w)[0] + (w)[2 * (n)], b1 = (w)[0] - (w)[2 * (n)];                              \
    const int c1 = (w)[n], c3 = (w)[3 * (n)], p0 = c1 + PART(c3, 27146), p1 = PART(c1, 27146) - c3

static inline __attribute__((always_inline)) void ecran_bloc(const short *in, unsigned colonnes, unsigned char *out, int pas, const unsigned char *limite, const int cx, const int cy)
{
#define BIAIS_ECRAN (((128 + MILIEU) << 5) + 16)
#define PIXEL(v) limite[(v) >> 5 & (LIMITES - 1)]
    short ws[64];
    const int lignes = colonnes ? cy : 1;                /* aucune variation de haut en bas : une rangée, répétée */
    int i;
    for (i = 0; i < cx; i++, colonnes >>= 1) {
        const short *const c = in + i;
        short *const w = ws + i;
        if (!(colonnes & 1)) {
            const short v = c[0];
            int y;
            for (y = 0; y < lignes; y++) w[8 * y] = v;
        } else if (cy == 8) {
            HUIT_VALEURS(c, 8)
            w[0] = (short)(a0 + o7), w[56] = (short)(a0 - o7);
            w[8] = (short)(a1 + o6), w[48] = (short)(a1 - o6);
            w[16] = (short)(a2 + o5), w[40] = (short)(a2 - o5);
            w[32] = (short)(a3 + o4), w[24] = (short)(a3 - o4);
        } else if (cy == 4) {
            QUATRE_VALEURS(c, 8);
            w[0] = (short)(b0 + p0), w[24] = (short)(b0 - p0);
            w[8] = (short)(b1 + p1), w[16] = (short)(b1 - p1);
        } else {                                         /* 2 */
            w[0] = (short)(c[0] + c[8]), w[8] = (short)(c[0] - c[8]);
        }
    }
    for (i = 0; i < lignes; i++) {
        const short *const w = ws + 8 * i;
        unsigned char *const o = out + (long)i * pas;
        if (cx == 8) {
            HUIT_VALEURS(w, 1)
            a0 += BIAIS_ECRAN, a1 += BIAIS_ECRAN, a2 += BIAIS_ECRAN, a3 += BIAIS_ECRAN;
            o[0] = PIXEL(a0 + o7), o[1] = PIXEL(a1 + o6), o[2] = PIXEL(a2 + o5), o[3] = PIXEL(a3 - o4);
            o[4] = PIXEL(a3 + o4), o[5] = PIXEL(a2 - o5), o[6] = PIXEL(a1 - o6), o[7] = PIXEL(a0 - o7);
        } else if (cx == 4) {
            QUATRE_VALEURS(w, 1);
            o[0] = PIXEL(b0 + p0 + BIAIS_ECRAN), o[1] = PIXEL(b1 + p1 + BIAIS_ECRAN), o[2] = PIXEL(b1 - p1 + BIAIS_ECRAN), o[3] = PIXEL(b0 - p0 + BIAIS_ECRAN);
        } else if (cx == 2) {
            o[0] = PIXEL(w[0] + w[1] + BIAIS_ECRAN), o[1] = PIXEL(w[0] - w[1] + BIAIS_ECRAN);
        } else {
            o[0] = PIXEL(w[0] + BIAIS_ECRAN);
        }
    }
    for (; i < cy; i++) memcpy(out + (long)i * pas, out, (unsigned long)cx);
}

/* Les formes courantes, chacune à part ; les autres, d'une image très étirée. */
static void ecran_88(const short *in, unsigned colonnes, unsigned char *out, int pas, const unsigned char *limite) { ecran_bloc(in, colonnes, out, pas, limite, 8, 8); }
static void ecran_84(const short *in, unsigned colonnes, unsigned char *out, int pas, const unsigned char *limite) { ecran_bloc(in, colonnes, out, pas, limite, 8, 4); }
static void ecran_44(const short *in, unsigned colonnes, unsigned char *out, int pas, const unsigned char *limite) { ecran_bloc(in, colonnes, out, pas, limite, 4, 4); }
static void ecran_42(const short *in, unsigned colonnes, unsigned char *out, int pas, const unsigned char *limite) { ecran_bloc(in, colonnes, out, pas, limite, 4, 2); }
static void ecran_autre(const struct Composante *c, const short *in, unsigned colonnes, unsigned char *out, const unsigned char *limite) { ecran_bloc(in, colonnes, out, c->largeur, limite, c->cx, c->cy); }
static void ecran_transformer(const struct Composante *c, const short *in, unsigned colonnes, unsigned char *out, const unsigned char *limite)
{
    switch (c->cx * 16 + c->cy) {
    case 8 * 16 + 8: ecran_88(in, colonnes, out, c->largeur, limite); break;
    case 8 * 16 + 4: ecran_84(in, colonnes, out, c->largeur, limite); break;
    case 4 * 16 + 4: ecran_44(in, colonnes, out, c->largeur, limite); break;
    case 4 * 16 + 2: ecran_42(in, colonnes, out, c->largeur, limite); break;
    default: ecran_autre(c, in, colonnes, out, limite);
    }
}

/* Un bloc d'une seule couleur. */
static void ecran_uni(const struct Composante *c, int dc, unsigned char *out, const unsigned char *limite)
{
    const unsigned q = PIXEL(dc + BIAIS_ECRAN) * 0x01010101U;
    int x, y;
    for (y = 0; y < c->cy; y++, out += c->largeur) {
        if (c->cx == 8) memcpy(out, &q, 4), memcpy(out + 4, &q, 4);
        else if (c->cx == 4) memcpy(out, &q, 4);
        else for (x = 0; x < c->cx; x++) out[x] = (unsigned char)q;
    }
}
#undef PIXEL
#undef BIAIS_ECRAN

/* bloc(), pour l'écran. L'état de la lecture reste dans des variables. Seize bits d'avance, toujours : deux octets d'un coup, sauf si l'un d'eux est 0xFF ou si la fin approche. */
#ifdef __mc68020__
#define DEUX_OCTETS(p) (*(const unsigned short __attribute__((may_alias)) *)(p))
#else
#define DEUX_OCTETS(p) ((unsigned)(p)[0] << 8 | (p)[1])
#endif
static int ecran_lire(struct Decodeur *d, struct Composante *c, unsigned char *out)
{
#define SEIZE_BITS()                                                                            \
    do {                                                                                        \
        if (nb < 16) {                                                                          \
            unsigned w_ = 0;                                                                    \
            if (p < fin - 1 && (w_ = DEUX_OCTETS(p), !(w_ & ((w_ & 0x7F7FU) + 0x0101U) & 0x8080U))) \
                acc |= w_ << (16 - nb), p += 2, nb += 16;                                       \
            else {                                                                              \
                d->p = p, d->acc = acc, d->nbits = nb;                                          \
                remplir(d);                                                                     \
                p = d->p, acc = (unsigned)d->acc, nb = d->nbits;                                \
            }                                                                                   \
        }                                                                                       \
    } while (0)
    /* Le symbole suivant, dans s ; ses bits passés. */
#define UN_SYMBOLE(h)                                                                           \
    do {                                                                                        \
        const unsigned e_ = (h)->direct[acc >> 23];                                             \
        int l_ = (int)(e_ >> 8);                                                                \
        s = e_ ? (int)(e_ & 255) : symbole_long(h, acc, &l_);                                   \
        BITS_PASSER(l_);                                                                        \
    } while (0)
    /* Les n bits d'un coefficient, 1 à 11, signés à la façon de la norme, dans v. */
#define SIGNES(n)                                                                               \
    do {                                                                                        \
        SEIZE_BITS();                                                                           \
        v = (int)(acc >> (32 - (n)));                                                           \
        if ((int)acc >= 0) v -= (1 << (n)) - 1;                                                 \
        BITS_PASSER(n);                                                                         \
    } while (0)
    short coef[65];
    const unsigned *const ordre = c->ordre;
    const struct Huffman *const h = &d->ac[c->ta], *const hc = &d->dc[c->td];
    const short *const court = d->courts[c->ta].direct;
    const unsigned char *p = d->p, *const fin = d->fin;
    const int glisse = c->glisse;
    unsigned acc = (unsigned)d->acc, vus = 0;
    int nb = d->nbits, k, s, v = 0, seul = 1;
    SEIZE_BITS();
    UN_SYMBOLE(hc);
    if (s < 0 || s > 11) return JPEG_ABIME;
    if (s) SIGNES(s);
    c->pred += v;
    if (c->pred > 4095 || c->pred < -4096) c->pred = c->pred > 0 ? 4095 : -4096;   /* données abîmées */
    coef[0] = ECRAN_COEF(ordre[0], c->pred, glisse);
    for (k = 1; k < 64;) {
        unsigned e;
        SEIZE_BITS();
        v = court[acc >> 23];
        if (v) {
            BITS_PASSER(v & 15);
            k += v >> 4 & 15;
            v >>= 8;
            if (!v) break;                               /* la fin du bloc */
        } else {
            UN_SYMBOLE(h);
            if (s < 0) return JPEG_ABIME;
            if (!(s & 15)) {
                if (s >> 4 != 15) break;
                k += 16;
                continue;
            }
            k += s >> 4;
            s &= 15;
            if (s > 10) return JPEG_ABIME;
            SIGNES(s);
        }
        if (k > 63) return JPEG_ABIME;
        e = ordre[k++];
        if (seul) seul = 0, memset(coef + 1, 0, sizeof(coef) - sizeof(*coef));
        vus |= e;
        coef[e & 127] = ECRAN_COEF(e, v, glisse);
    }
    d->p = p, d->acc = acc, d->nbits = nb;
    if (seul) ecran_uni(c, coef[0], out, d->limite);
    else ecran_transformer(c, coef, vus >> 8 & 255, out, d->limite);
    return JPEG_OK;
#undef SEIZE_BITS
#undef UN_SYMBOLE
#undef SIGNES
}
