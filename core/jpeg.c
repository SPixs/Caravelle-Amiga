/* jpeg.c : le décodeur JPEG de Caravelle (jpeg.h).
 *
 * Lecture des segments, tables de Huffman (accès direct sur 9 bits, puis code par code), blocs déquantifiés,
 * transformée inverse à la taille voulue : 8×8 en entiers comme la méthode « islow » de l'IJG ; les autres tailles
 * (4, 2 ou 1 échantillon par côté, et les rectangles de la couleur sous-échantillonnée) par la moyenne des pixels,
 * calculée sur les basses fréquences. Comme dans libjpeg, la couleur sous-échantillonnée est décodée à une taille
 * double aux échelles réduites, pour n'avoir rien à agrandir ; à l'échelle 1/1, elle est agrandie par
 * interpolation (« fancy upsampling » de l'IJG), avec la ligne voisine de la rangée de MCU d'avant ou d'après.
 * Puis conversion YCbCr vers RVB par tables. Tout le calcul est en entiers : rien ne dépend d'un coprocesseur, et
 * le PC rend les mêmes pixels que l'Amiga.
 *
 * JPEG progressif (RC3) : chaque balayage (composante continue ou bande de fréquences, premier passage ou
 * raffinement d'un bit) complète les coefficients quantifiés de toute l'image, gardés en mémoire ; après le dernier,
 * les blocs passent par la même transformée et la même sortie qu'un JPEG de base. Un fichier tronqué rend ce que ses
 * balayages complets donnent, avec le code JPEG_ABIME. Aux échelles réduites, seules les fréquences que la transformée lit
 * sont gardées, et pour chacune des 63 autres un bit, « déjà non nulle », que les raffinements demandent ; un balayage dont
 * rien ne servira est sauté. Les pixels sont les mêmes, pour jusqu'à soixante-quatre fois moins de mémoire. */
#include "jpeg.h"
#include "reserve.h"

#define COMPOSANTES 3

struct Huffman {
    unsigned short direct[512];  /* code de 9 bits au plus : (longueur << 8) | symbole ; 0 : code plus long */
    long maxcode[18];            /* le plus grand code de chaque longueur, -1 sans code */
    long decalage[17];           /* indice du symbole = decalage[longueur] + code */
    unsigned char valeurs[256];
    int nb;                      /* symboles ; 0 : table absente */
};

struct Composante {
    int id, h, v, tq, td, ta;
    int pred;
    int cx, cy;                  /* échantillons par bloc, en largeur et en hauteur */
    int dx, dy;                  /* agrandissement restant : un échantillon couvre 2^dx × 2^dy pixels */
    int largeur;                 /* échantillons par ligne des tampons (MCU entiers) */
    int utile, utile_h;          /* échantillons réels par ligne, et lignes réelles, sans le remplissage des MCU */
    unsigned char *tampon[2];    /* deux rangées de MCU de v × cy lignes */
    unsigned char *dessus;       /* dernière ligne de la rangée de MCU qui précède celle qu'on rend */
    /* Progressif : les coefficients quantifiés (ordre naturel) de blocs_l × blocs_h blocs, MCU entiers ; un balayage
       d'une seule composante ne parcourt que ses vrais_l × vrais_h blocs. */
    short **coefs;               /* une rangée de blocs chacun */
    int pas;                     /* entiers par bloc : 64 ; réduit, cx × cy puis les 64 bits « non nul » ; 1, la composante continue seule */
    signed char rang[64];        /* réduit : la place du k-ième coefficient (ordre du fichier), -1 s'il n'est pas gardé */
    int blocs_l, blocs_h, vrais_l, vrais_h;
};

struct Decodeur {
    const unsigned char *p, *fin;
    unsigned long acc;           /* bits à lire, alignés à gauche sur 32 bits */
    int nbits, marqueur;
    int largeur, hauteur, nc, hmax, vmax, reprise, vu_sof;
    int echelle, cote, mcus_x, mcus_y, ns;
    int progressif, ss, se, ah, al;  /* SOF2 ; le balayage en cours (bande ss..se, bits ah puis al) */
    long eobrun;                 /* blocs sans coefficient restant à sauter (progressif) */
    struct Composante c[COMPOSANTES];
    struct Composante *scan[COMPOSANTES];
    unsigned short qt[4][64];    /* ordre naturel */
    int qt_lue[4];
    struct Huffman dc[4], ac[4];
    int r_cr[256], g_cb[256], g_cr[256], b_cb[256];
    unsigned char *rvb, *ligne[COMPOSANTES];
};

static const unsigned char zigzag[64 + 16] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21,
    28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61,
    54, 47, 55, 62, 63,
    63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63   /* débordement d'une suite trop longue */
};

static unsigned lire16(const unsigned char *p) { return ((unsigned)p[0] << 8) | p[1]; }

/* ---- lecture des bits ---- */

static void remplir(struct Decodeur *d)
{
    while (d->nbits <= 24) {
        unsigned c = 0;
        if (!d->marqueur && d->p < d->fin) {
            c = *d->p;
            if (c == 0xFF) {
                unsigned suivant = d->p + 1 < d->fin ? d->p[1] : 0xD9;
                if (suivant == 0x00) d->p += 2;
                else {
                    d->marqueur = 1;             /* un marqueur : on ne le lit pas, des zéros suivent */
                    c = 0;
                }
            } else {
                d->p++;
            }
        }
        d->acc |= (unsigned long)c << (24 - d->nbits);
        d->nbits += 8;
    }
}

static void consommer(struct Decodeur *d, int n)
{
    d->acc = (d->acc << n) & 0xFFFFFFFFUL;
    d->nbits -= n;
}

static int symbole(struct Decodeur *d, const struct Huffman *h)
{
    if (d->nbits < 16) remplir(d);
    unsigned e = h->direct[(d->acc >> 23) & 511];
    if (e) {
        consommer(d, (int)(e >> 8));
        return (int)(e & 255);
    }
    int l;
    for (l = 10; l <= 16; l++) {
        long code = (long)(d->acc >> (32 - l));
        if (code <= h->maxcode[l]) {
            consommer(d, l);
            return h->valeurs[(h->decalage[l] + code) & 255];
        }
    }
    return -1;
}

static int recevoir(struct Decodeur *d, int s)
{
    if (!s) return 0;
    if (d->nbits < s) remplir(d);
    int v = (int)(d->acc >> (32 - s));
    consommer(d, s);
    return v < (1 << (s - 1)) ? v - (1 << s) + 1 : v;
}

static int un_bit(struct Decodeur *d)
{
    if (d->nbits < 1) remplir(d);
    int v = (int)(d->acc >> 31);
    consommer(d, 1);
    return v;
}

static long bits_bruts(struct Decodeur *d, int n)
{
    if (d->nbits < n) remplir(d);
    long v = (long)(d->acc >> (32 - n));
    consommer(d, n);
    return v;
}

/* ---- segments ---- */

static int table_huffman(struct Huffman *h, const unsigned char *compte, const unsigned char *valeurs)
{
    int l, i, k = 0, nb = 0;
    long code = 0;
    for (l = 1; l <= 16; l++) nb += compte[l - 1];
    if (nb > 256) return JPEG_ABIME;
    for (i = 0; i < nb; i++) h->valeurs[i] = valeurs[i];
    for (i = 0; i < 512; i++) h->direct[i] = 0;
    for (l = 1; l <= 16; l++) {
        int n = compte[l - 1];
        h->decalage[l] = k - code;
        for (i = 0; i < n; i++, k++, code++) {
            if (code >= (1L << l)) return JPEG_ABIME;
            if (l <= 9) {
                int s, suffixes = 1 << (9 - l);
                for (s = 0; s < suffixes; s++)
                    h->direct[(code << (9 - l)) | s] = (unsigned short)((l << 8) | h->valeurs[k]);
            }
        }
        h->maxcode[l] = n ? code - 1 : -1;
        code <<= 1;
    }
    h->maxcode[17] = 0x7FFFFFFFL;
    h->nb = nb;
    return JPEG_OK;
}

#define JPEG_FIN 1               /* (interne) la fin de l'image, après le dernier balayage d'un progressif */

/* Lit les segments jusqu'au début des données du balayage suivant : depuis le début du fichier (debut), ou depuis la
   fin d'un balayage (progressif ; JPEG_FIN à la fin de l'image). */
static int entetes(struct Decodeur *d, int debut)
{
    const unsigned char *p = d->p, *fin = d->fin;
    if (debut) {
        if (fin - p < 4 || p[0] != 0xFF || p[1] != 0xD8) return JPEG_ABIME;
        p += 2;
    }
    for (;;) {
        while (p < fin && *p != 0xFF) p++;
        while (p < fin && *p == 0xFF) p++;
        if (p >= fin) return JPEG_ABIME;
        unsigned m = *p++;
        if (m == 0x00 || m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) continue;   /* 0xFF00 : une donnée */
        if (m == 0xD9) return debut ? JPEG_ABIME : JPEG_FIN; /* fin d'image (avant les données : abîmé) */
        if (fin - p < 2) return JPEG_ABIME;
        unsigned long lg = lire16(p);
        if (lg < 2 || lg > (unsigned long)(fin - p)) return JPEG_ABIME;
        const unsigned char *s = p + 2, *fs = p + lg;
        p = fs;
        if (m == 0xC0 || m == 0xC1 || m == 0xC2) {           /* de base, séquentiel étendu, progressif */
            int i;
            if (!debut || d->vu_sof) return JPEG_ABIME;
            d->progressif = m == 0xC2;
            if (fs - s < 6) return JPEG_ABIME;
            if (s[0] != 8) return JPEG_NON_PRIS;                /* 12 bits */
            d->hauteur = (int)lire16(s + 1);
            d->largeur = (int)lire16(s + 3);
            d->nc = s[5];
            if (d->largeur < 1 || d->hauteur < 1 || d->largeur > 16384 || d->hauteur > 16384) return JPEG_ABIME;
            if (d->nc != 1 && d->nc != 3) return JPEG_NON_PRIS;
            if (fs - s < 6 + 3 * d->nc) return JPEG_ABIME;
            d->hmax = d->vmax = 1;
            for (i = 0; i < d->nc; i++) {
                struct Composante *c = &d->c[i];
                c->id = s[6 + 3 * i];
                c->h = s[7 + 3 * i] >> 4;
                c->v = s[7 + 3 * i] & 15;
                c->tq = s[8 + 3 * i];
                if (c->h < 1 || c->h > 4 || c->v < 1 || c->v > 4 || c->h == 3 || c->v == 3 || c->tq > 3)
                    return c->h == 3 || c->v == 3 ? JPEG_NON_PRIS : JPEG_ABIME;
                if (c->h > d->hmax) d->hmax = c->h;
                if (c->v > d->vmax) d->vmax = c->v;
            }
            d->vu_sof = 1;
        } else if ((m >= 0xC3 && m <= 0xCF) && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            return JPEG_NON_PRIS;                            /* sans perte, hiérarchique, arithmétique */
        } else if (m == 0xC4) {                              /* tables de Huffman */
            while (s < fs) {
                int i, nb = 0;
                if (fs - s < 17) return JPEG_ABIME;
                int classe = s[0] >> 4, numero = s[0] & 15;
                if (classe > 1 || numero > 3) return JPEG_ABIME;
                for (i = 1; i <= 16; i++) nb += s[i];
                if (fs - s < 17 + nb) return JPEG_ABIME;
                int r = table_huffman(classe ? &d->ac[numero] : &d->dc[numero], s + 1, s + 17);
                if (r) return r;
                s += 17 + nb;
            }
        } else if (m == 0xDB) {                              /* tables de quantification */
            while (s < fs) {
                int k, precision = s[0] >> 4, numero = s[0] & 15;
                if (numero > 3 || precision > 1 || fs - s < 1 + 64 * (precision + 1)) return JPEG_ABIME;
                for (k = 0; k < 64; k++)
                    d->qt[numero][zigzag[k]] = (unsigned short)(precision ? lire16(s + 1 + 2 * k) : s[1 + k]);
                d->qt_lue[numero] = 1;
                s += 1 + 64 * (precision + 1);
            }
        } else if (m == 0xDD) {                              /* intervalle de reprise */
            if (fs - s < 2) return JPEG_ABIME;
            d->reprise = (int)lire16(s);
        } else if (m == 0xDA) {                              /* début d'un balayage */
            int i, k;
            if (!d->vu_sof || fs - s < 1) return JPEG_ABIME;
            d->ns = s[0];
            if (d->ns < 1 || d->ns > d->nc || fs - s < 4 + 2 * d->ns) return JPEG_ABIME;
            d->ss = s[1 + 2 * d->ns];
            d->se = s[2 + 2 * d->ns];
            d->ah = s[3 + 2 * d->ns] >> 4;
            d->al = s[3 + 2 * d->ns] & 15;
            if (!d->progressif) {
                if (d->ns != d->nc) return JPEG_NON_PRIS;    /* plusieurs balayages d'un JPEG de base : non pris */
                d->ss = 0;
                d->se = 63;
                d->ah = d->al = 0;
            } else if (d->ss > d->se || d->se > 63 || (d->ss == 0 && d->se != 0) || (d->ss > 0 && d->ns != 1) ||
                       d->ah > 13 || d->al > 13) {
                return JPEG_ABIME;
            }
            for (i = 0; i < d->ns; i++) {
                struct Composante *c = 0;
                for (k = 0; k < d->nc; k++) if (d->c[k].id == s[1 + 2 * i]) c = &d->c[k];
                if (!c) return JPEG_ABIME;
                c->td = s[2 + 2 * i] >> 4;
                c->ta = s[2 + 2 * i] & 15;
                if (c->td > 3 || c->ta > 3 || !d->qt_lue[c->tq]) return JPEG_ABIME;
                /* les tables que ce balayage emploie : DC au premier passage de la composante continue, AC pour
                   une bande de fréquences ; un JPEG de base emploie les deux */
                if ((d->ss == 0 && d->ah == 0 && !d->dc[c->td].nb) || ((d->ss > 0 || !d->progressif) &&
                                                                       !d->ac[c->ta].nb))
                    return JPEG_ABIME;
                d->scan[i] = c;
            }
            d->p = p;
            return JPEG_OK;
        }
    }
}

/* ---- géométrie et travail ---- */

static int log2_petit(int x)
{
    return x == 1 ? 0 : x == 2 ? 1 : x == 4 ? 2 : x == 8 ? 3 : -1;
}

static int geometrie(struct Decodeur *d, int echelle)
{
    int i;
    d->echelle = echelle;
    d->cote = 8 / echelle;
    if (d->nc == 1) d->c[0].h = d->c[0].v = d->hmax = d->vmax = 1;   /* un seul plan : un bloc par MCU */
    d->mcus_x = (d->largeur + 8 * d->hmax - 1) / (8 * d->hmax);
    d->mcus_y = (d->hauteur + 8 * d->vmax - 1) / (8 * d->vmax);
    for (i = 0; i < d->nc; i++) {
        struct Composante *c = &d->c[i];
        if (d->hmax % c->h || d->vmax % c->v) return JPEG_NON_PRIS;
        int ex = d->cote * (d->hmax / c->h), ey = d->cote * (d->vmax / c->v);   /* échantillons voulus par bloc */
        c->cx = ex > 8 ? 8 : ex;
        c->cy = ey > 8 ? 8 : ey;
        c->dx = log2_petit(ex / c->cx);
        c->dy = log2_petit(ey / c->cy);
        if (c->dx < 0 || c->dy < 0 || log2_petit(d->hmax / c->h) < 0 || log2_petit(d->vmax / c->v) < 0)
            return JPEG_NON_PRIS;
        c->largeur = d->mcus_x * c->h * c->cx;
        c->utile = (int)(((long)d->largeur * c->h + d->hmax - 1) / d->hmax);
        c->utile = (c->utile * c->cx + 7) / 8;
        c->utile_h = (int)(((long)d->hauteur * c->v + d->vmax - 1) / d->vmax);
        c->vrais_l = (int)(((long)d->largeur * c->h + d->hmax - 1) / d->hmax + 7) / 8;   /* avant la réduction */
        c->vrais_h = (c->utile_h + 7) / 8;
        c->utile_h = (c->utile_h * c->cy + 7) / 8;
        c->blocs_l = d->mcus_x * c->h;
        c->blocs_h = d->mcus_y * c->v;
        c->pas = c->cx * c->cy == 64 ? 64 : c->cx * c->cy == 1 ? 1 : c->cx * c->cy + 4;
        for (int k = 0; k < 64; k++) {
            int u = zigzag[k] & 7, v = zigzag[k] >> 3;
            c->rang[k] = (signed char)(u < c->cx && v < c->cy ? v * c->cx + u : -1);
        }
    }
    return JPEG_OK;
}

static unsigned long arrondi(unsigned long n) { return (n + 7) & ~7UL; }

static unsigned long besoin(const struct Decodeur *d, unsigned long *coefs)
{
    unsigned long n = arrondi(sizeof(struct Decodeur)), ow = (unsigned long)(d->largeur + d->echelle - 1) / d->echelle;
    int i;
    *coefs = 0;
    for (i = 0; i < d->nc; i++) {
        n += 2 * arrondi((unsigned long)d->c[i].largeur * d->c[i].v * d->c[i].cy) +
             arrondi((unsigned long)d->c[i].largeur) + arrondi(ow + 2);
        if (!d->progressif) continue;
        n += arrondi(d->c[i].blocs_h * sizeof(short *));
        *coefs += arrondi((unsigned long)d->c[i].blocs_l * d->c[i].pas * sizeof(short)) * d->c[i].blocs_h;
    }
    return n + arrondi(ow * 3);
}

static void ouvrir(struct Decodeur *d, const unsigned char *octets, unsigned long n)
{
    int i;
    d->p = octets;
    d->fin = octets + n;
    d->acc = 0;
    d->nbits = d->marqueur = 0;
    d->reprise = d->vu_sof = 0;
    d->progressif = 0;
    d->eobrun = 0;
    for (i = 0; i < 4; i++) d->qt_lue[i] = d->dc[i].nb = d->ac[i].nb = 0;
}

int jpeg_info(const unsigned char *octets, unsigned long n, int echelle, struct JpegInfo *info)
{
    static struct Decodeur d;    /* jpeg_info n'est appelée que d'un processus à la fois (le chargeur) */
    int r;
    if (echelle != 1 && echelle != 2 && echelle != 4 && echelle != 8) return JPEG_NON_PRIS;
    ouvrir(&d, octets, n);
    if ((r = entetes(&d, 1)) != JPEG_OK || (r = geometrie(&d, echelle)) != JPEG_OK) return r;
    info->largeur = d.largeur;
    info->hauteur = d.hauteur;
    info->composantes = d.nc;
    info->travail = besoin(&d, &info->coefs);
    info->travail += info->coefs;
    return JPEG_OK;
}

/* ---- transformées inverses ---- */

static inline unsigned char borne(long v)
{
    return (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* 8×8, en entiers (la méthode « islow » de l'IJG : 13 bits de constantes, 2 bits de plus au premier passage). */
#define F_0_298 2446L
#define F_0_390 3196L
#define F_0_541 4433L
#define F_0_765 6270L
#define F_0_899 7373L
#define F_1_175 9633L
#define F_1_501 12299L
#define F_1_847 15137L
#define F_1_961 16069L
#define F_2_053 16819L
#define F_2_562 20995L
#define F_3_072 25172L

static void idct8(const int *in, unsigned char *out, int pas)
{
    long ws[64];
    int i;
    for (i = 0; i < 8; i++) {                            /* colonnes */
        const int *c = in + i;
        long *w = ws + i;
        if (!c[8] && !c[16] && !c[24] && !c[32] && !c[40] && !c[48] && !c[56]) {
            long dc = (long)c[0] * 4;
            w[0] = w[8] = w[16] = w[24] = w[32] = w[40] = w[48] = w[56] = dc;
            continue;
        }
        long z2 = c[16], z3 = c[48], z1 = (z2 + z3) * F_0_541;
        long t2 = z1 - z3 * F_1_847, t3 = z1 + z2 * F_0_765;
        long t0 = ((long)c[0] + c[32]) * 8192L, t1 = ((long)c[0] - c[32]) * 8192L;
        long t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2;
        long o0 = c[56], o1 = c[40], o2 = c[24], o3 = c[8];
        long y1 = o0 + o3, y2 = o1 + o2, y3 = o0 + o2, y4 = o1 + o3, y5 = (y3 + y4) * F_1_175;
        o0 *= F_0_298; o1 *= F_2_053; o2 *= F_3_072; o3 *= F_1_501;
        y1 *= -F_0_899; y2 *= -F_2_562; y3 *= -F_1_961; y4 *= -F_0_390;
        y3 += y5; y4 += y5;
        o0 += y1 + y3; o1 += y2 + y4; o2 += y2 + y3; o3 += y1 + y4;
        w[0] = (t10 + o3 + (1L << 10)) >> 11;
        w[56] = (t10 - o3 + (1L << 10)) >> 11;
        w[8] = (t11 + o2 + (1L << 10)) >> 11;
        w[48] = (t11 - o2 + (1L << 10)) >> 11;
        w[16] = (t12 + o1 + (1L << 10)) >> 11;
        w[40] = (t12 - o1 + (1L << 10)) >> 11;
        w[24] = (t13 + o0 + (1L << 10)) >> 11;
        w[32] = (t13 - o0 + (1L << 10)) >> 11;
    }
    for (i = 0; i < 8; i++) {                            /* rangées */
        const long *w = ws + 8 * i;
        unsigned char *o = out + i * pas;
        long z2 = w[2], z3 = w[6], z1 = (z2 + z3) * F_0_541;
        long t2 = z1 - z3 * F_1_847, t3 = z1 + z2 * F_0_765;
        long t0 = (w[0] + w[4]) * 8192L, t1 = (w[0] - w[4]) * 8192L;
        long t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2;
        long o0 = w[7], o1 = w[5], o2 = w[3], o3 = w[1];
        long y1 = o0 + o3, y2 = o1 + o2, y3 = o0 + o2, y4 = o1 + o3, y5 = (y3 + y4) * F_1_175;
        o0 *= F_0_298; o1 *= F_2_053; o2 *= F_3_072; o3 *= F_1_501;
        y1 *= -F_0_899; y2 *= -F_2_562; y3 *= -F_1_961; y4 *= -F_0_390;
        y3 += y5; y4 += y5;
        o0 += y1 + y3; o1 += y2 + y4; o2 += y2 + y3; o3 += y1 + y4;
#define SORTIE(v) borne((((v) + (1L << 17)) >> 18) + 128)
        o[0] = SORTIE(t10 + o3);
        o[7] = SORTIE(t10 - o3);
        o[1] = SORTIE(t11 + o2);
        o[6] = SORTIE(t11 - o2);
        o[2] = SORTIE(t12 + o1);
        o[5] = SORTIE(t12 - o1);
        o[3] = SORTIE(t13 + o0);
        o[4] = SORTIE(t13 - o0);
#undef SORTIE
    }
}

/* Moyenne de chaque groupe de 8/n pixels d'une ligne du bloc, calculée sur les n plus basses fréquences : les
   constantes (× 8192) sont la moyenne, sur le groupe, des fonctions de base de la transformée inverse (n = 8 : la
   transformée elle-même). Rangées par sortie x puis fréquence u. */
static const short base1[1] = {2896};
static const short base2[4] = {2896, 2624, 2896, -2624};
static const short base4[16] = {
    2896, 3711, 2676, 1303, 2896, 1537, -2676, -3146, 2896, -1537, -2676, 3146, 2896, -3711, 2676, -1303
};
static const short base8[64] = {
    2896, 4017, 3784, 3406, 2896, 2276, 1567, 799, 2896, 3406, 1567, -799, -2896, -4017, -3784, -2276,
    2896, 2276, -1567, -4017, -2896, 799, 3784, 3406, 2896, 799, -3784, -2276, 2896, 3406, -1567, -4017,
    2896, -799, -3784, 2276, 2896, -3406, -1567, 4017, 2896, -2276, -1567, 4017, -2896, -799, 3784, -3406,
    2896, -3406, 1567, 799, -2896, 4017, -3784, 2276, 2896, -4017, 3784, -3406, 2896, -2276, 1567, -799
};

static const short *base(int n)
{
    return n == 8 ? base8 : n == 4 ? base4 : n == 2 ? base2 : base1;
}

/* nx × ny échantillons (1, 2, 4 ou 8 chacun) : deux passes séparées, sur les nx × ny plus basses fréquences. */
static void idct_rect(const int *in, unsigned char *out, int pas, int nx, int ny)
{
    long t[8][8];
    const short *bx = base(nx), *by = base(ny);
    int x, y, u, v;
    for (x = 0; x < nx; x++)
        for (v = 0; v < ny; v++) {
            long s = 0;
            for (u = 0; u < nx; u++) s += (long)bx[x * nx + u] * in[8 * v + u];
            t[x][v] = (s + (1L << 12)) >> 13;
        }
    for (y = 0; y < ny; y++)
        for (x = 0; x < nx; x++) {
            long s = 0;
            for (v = 0; v < ny; v++) s += (long)by[y * ny + v] * t[x][v];
            out[y * pas + x] = borne(((s + (1L << 12)) >> 13) + 128);
        }
}

/* ---- blocs, MCU, lignes ---- */

/* Un coefficient déquantifié d'une image valide reste dans ±2^11 ; borné à ±4096, il ne peut faire déborder les
   entiers de 32 bits de la transformée, même sur des données abîmées. */
static inline int borne_coef(long v)
{
    return (int)(v > 4095 ? 4095 : v < -4096 ? -4096 : v);
}

/* Les coefficients déquantifiés d'un bloc (ordre naturel) vers ses cx × cy échantillons. */
static void transformer(const struct Composante *c, const int *coef, unsigned char *out)
{
    if (c->cx == 8 && c->cy == 8) idct8(coef, out, c->largeur);
    else if (c->cx == 1 && c->cy == 1) out[0] = borne((((long)coef[0] + 4) >> 3) + 128);   /* la moyenne du bloc */
    else idct_rect(coef, out, c->largeur, c->cx, c->cy);
}

static int bloc(struct Decodeur *d, struct Composante *c, unsigned char *out)
{
    int coef[64], k;
    const unsigned short *q = d->qt[c->tq];
    for (k = 0; k < 64; k++) coef[k] = 0;
    int s = symbole(d, &d->dc[c->td]);
    if (s < 0 || s > 11) return JPEG_ABIME;
    c->pred += recevoir(d, s);
    if (c->pred > 4095 || c->pred < -4096) c->pred = c->pred > 0 ? 4095 : -4096;   /* données abîmées */
    coef[0] = borne_coef((long)c->pred * q[0]);
    for (k = 1; k < 64;) {
        int rs = symbole(d, &d->ac[c->ta]);
        if (rs < 0) return JPEG_ABIME;
        int r = rs >> 4;
        s = rs & 15;
        if (s) {
            k += r;
            if (k > 63 || s > 10) return JPEG_ABIME;
            int z = zigzag[k];
            coef[z] = borne_coef((long)recevoir(d, s) * q[z]);
            k++;
        } else {
            if (r != 15) break;
            k += 16;
        }
    }
    transformer(c, coef, out);
    return JPEG_OK;
}

/* ---- progressif ---- */

static short coef_court(long v)
{
    return (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

/* La composante continue : premier passage (la différence, décalée de al) ou raffinement d'un bit. */
static int dc_progressif(struct Decodeur *d, struct Composante *c, short *coef)
{
    if (d->ah) {
        if (un_bit(d)) coef[0] = coef_court((long)coef[0] + (1L << d->al));
        return JPEG_OK;
    }
    int s = symbole(d, &d->dc[c->td]);
    if (s < 0 || s > 11) return JPEG_ABIME;
    c->pred += recevoir(d, s);
    if (c->pred > 4095 || c->pred < -4096) c->pred = c->pred > 0 ? 4095 : -4096;   /* données abîmées */
    coef[0] = coef_court((long)c->pred * (1L << d->al));
    return JPEG_OK;
}

/* Une bande de fréquences ss..se d'un bloc, premier passage. */
static int ac_premier(struct Decodeur *d, struct Composante *c, short *coef)
{
    int k;
    if (d->eobrun) {
        d->eobrun--;
        return JPEG_OK;
    }
    for (k = d->ss; k <= d->se;) {
        int rs = symbole(d, &d->ac[c->ta]);
        if (rs < 0) return JPEG_ABIME;
        int r = rs >> 4, s = rs & 15;
        if (!s) {
            if (r < 15) {                                /* fin de bande : ce bloc, puis 2^r - 1 + r bits blocs */
                d->eobrun = (1L << r) - 1;
                if (r) d->eobrun += bits_bruts(d, r);
                break;
            }
            k += 16;                                     /* seize zéros */
        } else {
            k += r;
            if (k > 63 || s > 10) return JPEG_ABIME;
            coef[zigzag[k]] = coef_court((long)recevoir(d, s) * (1L << d->al));
            k++;
        }
    }
    return JPEG_OK;
}

/* Une bande de fréquences ss..se d'un bloc, raffinement d'un bit (norme, G.1.2.3) : un bit de correction pour chaque
   coefficient déjà non nul, et les nouveaux coefficients (±1 au bit al) placés après r zéros. */
static int ac_raffiner(struct Decodeur *d, struct Composante *c, short *coef)
{
    int bit = 1 << d->al, k = d->ss;
    if (d->eobrun) {
        d->eobrun--;
        for (; k <= d->se; k++) {
            short *p = &coef[zigzag[k]];
            if (*p && un_bit(d) && !(*p & bit)) *p = coef_court(*p > 0 ? (long)*p + bit : (long)*p - bit);
        }
        return JPEG_OK;
    }
    do {
        int rs = symbole(d, &d->ac[c->ta]);
        if (rs < 0) return JPEG_ABIME;
        int r = rs >> 4, s = rs & 15, nouveau = 0;
        if (!s) {
            if (r < 15) {
                d->eobrun = (1L << r) - 1;
                if (r) d->eobrun += bits_bruts(d, r);
                r = 64;                                  /* le reste de la bande : corrections seules */
            }
        } else {
            if (s != 1) return JPEG_ABIME;
            nouveau = un_bit(d) ? bit : -bit;
        }
        while (k <= d->se) {
            short *p = &coef[zigzag[k++]];
            if (*p) {
                if (un_bit(d) && !(*p & bit)) *p = coef_court(*p > 0 ? (long)*p + bit : (long)*p - bit);
            } else {
                if (!r) {
                    *p = (short)nouveau;
                    break;
                }
                r--;
            }
        }
    } while (k <= d->se);
    return JPEG_OK;
}

/* Les deux mêmes, quand le bloc ne garde que ses basses fréquences : le fichier se lit pareil. */
static int ac_premier_reduit(struct Decodeur *d, struct Composante *c, short *coef)
{
    unsigned short *vus = (unsigned short *)coef + c->pas - 4;
    int k;
    if (d->eobrun) {
        d->eobrun--;
        return JPEG_OK;
    }
    for (k = d->ss; k <= d->se;) {
        int rs = symbole(d, &d->ac[c->ta]);
        if (rs < 0) return JPEG_ABIME;
        int r = rs >> 4, s = rs & 15;
        if (!s) {
            if (r < 15) {
                d->eobrun = (1L << r) - 1;
                if (r) d->eobrun += bits_bruts(d, r);
                break;
            }
            k += 16;
        } else {
            k += r;
            if (k > 63 || s > 10) return JPEG_ABIME;
            r = recevoir(d, s);
            if (c->rang[k] >= 0) coef[c->rang[k]] = coef_court((long)r * (1L << d->al));
            vus[k >> 4] |= (unsigned short)(1U << (k & 15));
            k++;
        }
    }
    return JPEG_OK;
}

static int ac_raffiner_reduit(struct Decodeur *d, struct Composante *c, short *coef)
{
    unsigned short *vus = (unsigned short *)coef + c->pas - 4;
    int bit = 1 << d->al, k = d->ss, r = 64, nouveau = 0;
    if (d->eobrun) d->eobrun--;
    else r = -1;
    do {
        if (r < 0) {
            int rs = symbole(d, &d->ac[c->ta]), s = rs & 15;
            if (rs < 0) return JPEG_ABIME;
            r = rs >> 4;
            nouveau = 0;
            if (!s) {
                if (r < 15) {
                    d->eobrun = (1L << r) - 1;
                    if (r) d->eobrun += bits_bruts(d, r);
                    r = 64;
                }
            } else {
                if (s != 1) return JPEG_ABIME;
                nouveau = un_bit(d) ? bit : -bit;
            }
        }
        while (k <= d->se) {
            int rang = c->rang[k];
            unsigned short b = (unsigned short)(1U << (k & 15)), *m = &vus[k++ >> 4];
            if (*m & b) {
                if (un_bit(d) && rang >= 0 && !(coef[rang] & bit)) coef[rang] = coef_court(coef[rang] > 0 ? (long)coef[rang] + bit : (long)coef[rang] - bit);
            } else {
                if (!r) {
                    if (nouveau) *m |= b;
                    if (rang >= 0) coef[rang] = (short)nouveau;
                    break;
                }
                r--;
            }
        }
        r = -1;
    } while (k <= d->se);
    return JPEG_OK;
}

static int bloc_progressif(struct Decodeur *d, struct Composante *c, short *coef)
{
    if (d->ss == 0) return dc_progressif(d, c, coef);
    if (c->pas != 64) return d->ah ? ac_raffiner_reduit(d, c, coef) : ac_premier_reduit(d, c, coef);
    return d->ah ? ac_raffiner(d, c, coef) : ac_premier(d, c, coef);
}

/* Saute jusqu'au marqueur de reprise suivant. */
static int reprendre(struct Decodeur *d)
{
    int i;
    d->acc = 0;
    d->nbits = 0;
    d->marqueur = 0;
    while (d->p + 1 < d->fin && !(d->p[0] == 0xFF && d->p[1] >= 0xD0 && d->p[1] <= 0xD7)) d->p++;
    if (d->p + 1 >= d->fin) return JPEG_ABIME;
    d->p += 2;
    for (i = 0; i < d->nc; i++) d->c[i].pred = 0;
    d->eobrun = 0;
    return JPEG_OK;
}

/* Un balayage progressif entier : une seule composante (ses vrais blocs, un par MCU) ou plusieurs (la composante
   continue, par MCU). */
static int balayage(struct Decodeur *d)
{
    int r, i, compte = 0;
    for (i = 0; i < d->nc; i++) d->c[i].pred = 0;
    d->eobrun = 0;
    if (d->ns == 1) {
        struct Composante *c = d->scan[0];
        int bx, by;
        if (d->ss && c->pas == 1) return JPEG_OK;        /* rien n'en servira : entetes ira au marqueur suivant */
        for (by = 0; by < c->vrais_h; by++)
            for (bx = 0; bx < c->vrais_l; bx++) {
                if (d->reprise && compte && compte % d->reprise == 0 && (r = reprendre(d)) != JPEG_OK) return r;
                compte++;
                if ((r = bloc_progressif(d, c, c->coefs[by] + (long)bx * c->pas)) != JPEG_OK) return r;
            }
        return JPEG_OK;
    }
    int mx, my;
    for (my = 0; my < d->mcus_y; my++)
        for (mx = 0; mx < d->mcus_x; mx++) {
            if (d->reprise && compte && compte % d->reprise == 0 && (r = reprendre(d)) != JPEG_OK) return r;
            compte++;
            for (i = 0; i < d->ns; i++) {
                struct Composante *c = d->scan[i];
                int bx, by;
                for (by = 0; by < c->v; by++)
                    for (bx = 0; bx < c->h; bx++) {
                        short *b = c->coefs[my * c->v + by] + (long)(mx * c->h + bx) * c->pas;
                        if ((r = bloc_progressif(d, c, b)) != JPEG_OK) return r;
                    }
            }
        }
    return JPEG_OK;
}

/* Tous les balayages d'un progressif, jusqu'à la fin de l'image. Rend JPEG_OK, ou JPEG_ABIME si les données
   s'arrêtent ou se contredisent (les coefficients déjà lus restent, pour rendre l'image partielle). */
static int balayages(struct Decodeur *d)
{
    int r;
    for (;;) {
        if ((r = balayage(d)) != JPEG_OK) return r;
        d->acc = 0;                                      /* le lecteur de bits s'est arrêté au marqueur suivant */
        d->nbits = 0;
        d->marqueur = 0;
        r = entetes(d, 0);
        if (r == JPEG_FIN) return JPEG_OK;
        if (r != JPEG_OK) return r;
    }
}

static void initialiser_couleurs(struct Decodeur *d)
{
    int i;
    for (i = 0; i < 256; i++) {
        long x = i - 128;
        d->r_cr[i] = (int)((91881L * x + 32768L) >> 16);
        d->b_cb[i] = (int)((116130L * x + 32768L) >> 16);
        d->g_cb[i] = (int)(-22554L * x);
        d->g_cr[i] = (int)(-46802L * x + 32768L);
    }
}

/* Une ligne pleine largeur de la composante c, pour la ligne y de la rangée de MCU cur ; prec : la ligne juste au-
   dessus de la rangée (ou NULL), suiv : la rangée d'après (ou NULL). Interpolation de l'IJG (« fancy ») pour la
   couleur sous-échantillonnée de moitié ; sinon, chaque échantillon est répété. */
static const unsigned char *ligne_pleine(const struct Decodeur *d, const struct Composante *c, int i,
                                         const unsigned char *cur, const unsigned char *prec,
                                         const unsigned char *suiv, int k, int y, int ow)
{
    unsigned char *o = d->ligne[i];
    int x, w = c->utile, lignes = c->v * c->cy;
    if (c->utile_h - k * lignes < lignes) {              /* dernière rangée : le bas de l'image se répète */
        lignes = c->utile_h - k * lignes;
        suiv = 0;
    }
    if (!c->dx && !c->dy) return cur + (long)y * c->largeur;
    if (c->dx == 1 && c->dy <= 1 && w >= 2) {
        const unsigned char *pres, *loin;
        if (c->dy == 0) {
            pres = loin = cur + (long)y * c->largeur;
        } else {
            int r = y >> 1;
            pres = cur + (long)r * c->largeur;
            if (!(y & 1)) loin = r > 0 ? pres - c->largeur : prec ? prec : pres;
            else loin = r + 1 < lignes ? pres + c->largeur : suiv ? suiv : pres;
        }
        if (c->dy == 0) {                                /* h2v1 */
            int v = pres[0];
            o[0] = (unsigned char)v;
            o[1] = (unsigned char)((v * 3 + pres[1] + 2) >> 2);
            for (x = 1; x < w - 1; x++) {
                v = pres[x] * 3;
                o[2 * x] = (unsigned char)((v + pres[x - 1] + 1) >> 2);
                o[2 * x + 1] = (unsigned char)((v + pres[x + 1] + 2) >> 2);
            }
            v = pres[w - 1];
            o[2 * w - 2] = (unsigned char)((v * 3 + pres[w - 2] + 1) >> 2);
            o[2 * w - 1] = (unsigned char)v;
        } else {                                         /* h2v2 */
            int avant, ici = pres[0] * 3 + loin[0], apres = pres[1] * 3 + loin[1];
            o[0] = (unsigned char)((ici * 4 + 8) >> 4);
            o[1] = (unsigned char)((ici * 3 + apres + 7) >> 4);
            avant = ici;
            ici = apres;
            for (x = 1; x < w - 1; x++) {
                apres = pres[x + 1] * 3 + loin[x + 1];
                o[2 * x] = (unsigned char)((ici * 3 + avant + 8) >> 4);
                o[2 * x + 1] = (unsigned char)((ici * 3 + apres + 7) >> 4);
                avant = ici;
                ici = apres;
            }
            o[2 * w - 2] = (unsigned char)((ici * 3 + avant + 8) >> 4);
            o[2 * w - 1] = (unsigned char)((ici * 4 + 7) >> 4);
        }
        return o;
    }
    const unsigned char *l = cur + (long)(y >> c->dy) * c->largeur;
    for (x = 0; x < ow; x++) o[x] = l[x >> c->dx];
    return o;
}

/* Rend les lignes de la rangée de MCU k ; suiv : 1 si la rangée k + 1 est décodée. */
static int rendre(struct Decodeur *d, int k, int suiv, int ow, int oh, JpegLigne ligne, void *ctx)
{
    int rangees = d->vmax * d->cote, y, x, i;
    const unsigned char *cur[COMPOSANTES], *prec[COMPOSANTES], *apres[COMPOSANTES];
    for (i = 0; i < d->nc; i++) {
        cur[i] = d->c[i].tampon[k & 1];
        prec[i] = k > 0 ? d->c[i].dessus : 0;
        apres[i] = suiv ? d->c[i].tampon[(k + 1) & 1] : 0;
    }
    for (y = 0; y < rangees; y++) {
        int sortie = k * rangees + y;
        if (sortie >= oh) break;
        unsigned char *o = d->rvb;
        if (d->nc == 1) {
            const unsigned char *g = ligne_pleine(d, &d->c[0], 0, cur[0], prec[0], apres[0], k, y, ow);
            for (x = 0; x < ow; x++, o += 3) o[0] = o[1] = o[2] = g[x];
        } else {
            const unsigned char *ly = ligne_pleine(d, &d->c[0], 0, cur[0], prec[0], apres[0], k, y, ow);
            const unsigned char *lb = ligne_pleine(d, &d->c[1], 1, cur[1], prec[1], apres[1], k, y, ow);
            const unsigned char *lr = ligne_pleine(d, &d->c[2], 2, cur[2], prec[2], apres[2], k, y, ow);
            for (x = 0; x < ow; x++, o += 3) {
                int lum = ly[x], b = lb[x], r = lr[x];
                o[0] = borne(lum + d->r_cr[r]);
                o[1] = borne(lum + ((d->g_cb[b] + d->g_cr[r]) >> 16));
                o[2] = borne(lum + d->b_cb[b]);
            }
        }
        if (ligne(ctx, sortie, d->rvb, ow)) return JPEG_ARRETE;
    }
    return JPEG_OK;
}

int jpeg_decoder(const unsigned char *octets, unsigned long n, int echelle, void *travail, unsigned long taille,
                 JpegLigne ligne, void *ctx)
{
    return jpeg_decoder_reserve(octets, n, echelle, travail, taille, ligne, ctx, 0);
}

int jpeg_decoder_reserve(const unsigned char *octets, unsigned long n, int echelle, void *travail, unsigned long taille,
                         JpegLigne ligne, void *ctx, struct Reserve *reserve)
{
    unsigned long coefs;
    int r, i, mx, my;
    if (echelle != 1 && echelle != 2 && echelle != 4 && echelle != 8) return JPEG_NON_PRIS;
    if (!travail || taille < sizeof(struct Decodeur)) return JPEG_TRAVAIL;
    struct Decodeur *d = (struct Decodeur *)travail;
    ouvrir(d, octets, n);
    if ((r = entetes(d, 1)) != JPEG_OK || (r = geometrie(d, echelle)) != JPEG_OK) return r;
    if (besoin(d, &coefs) + (reserve ? 0 : coefs) > taille) return JPEG_TRAVAIL;
    int ow = (d->largeur + echelle - 1) / echelle, oh = (d->hauteur + echelle - 1) / echelle;
    unsigned char *place = (unsigned char *)travail + arrondi(sizeof(struct Decodeur));
    for (i = 0; i < d->nc; i++) {
        struct Composante *c = &d->c[i];
        unsigned long t = (unsigned long)c->largeur * c->v * c->cy;
        c->tampon[0] = place;
        c->tampon[1] = place + arrondi(t);
        c->dessus = c->tampon[1] + arrondi(t);
        d->ligne[i] = c->dessus + arrondi((unsigned long)c->largeur);
        place = d->ligne[i] + arrondi((unsigned long)ow + 2);
        c->pred = 0;
    }
    d->rvb = place;
    place += arrondi((unsigned long)ow * 3);
    int etat = JPEG_OK;                                  /* progressif : JPEG_ABIME si ses données s'arrêtent */
    if (d->progressif) {
        for (i = 0; i < d->nc; i++) {
            struct Composante *c = &d->c[i];
            c->coefs = (short **)(void *)place;
            place += arrondi(c->blocs_h * sizeof(short *));
        }
        for (i = 0; i < d->nc; i++) {
            struct Composante *c = &d->c[i];
            unsigned long t = (unsigned long)c->blocs_l * c->pas, k;
            for (my = 0; my < c->blocs_h; my++) {
                short *q = reserve ? (short *)reserve_grand(reserve, arrondi(t * sizeof(short))) : (short *)(void *)place;
                if (!q) return JPEG_TRAVAIL;
                if (!reserve) place += arrondi(t * sizeof(short));
                for (k = 0; k < t; k++) q[k] = 0;
                c->coefs[my] = q;
            }
        }
        etat = balayages(d);
    }
    initialiser_couleurs(d);
    int compte = 0;
    for (my = 0; my <= d->mcus_y; my++) {
        int b = my & 1;
        if (my >= 2)                                     /* la dernière ligne de la rangée my - 2 (qui va être */
            for (i = 0; i < d->nc; i++) {               /* écrasée) est au-dessus de la rangée my - 1, rendue ici */
                struct Composante *c = &d->c[i];
                const unsigned char *der = c->tampon[b] + (long)(c->v * c->cy - 1) * c->largeur;
                int x;
                for (x = 0; x < c->largeur; x++) c->dessus[x] = der[x];
            }
        if (my < d->mcus_y && d->progressif) {          /* les coefficients gardés, comme les blocs d'un JPEG de base */
            for (mx = 0; mx < d->mcus_x; mx++)
                for (i = 0; i < d->nc; i++) {
                    struct Composante *c = &d->c[i];
                    const unsigned short *q = d->qt[c->tq];
                    int bx, by, k;
                    for (by = 0; by < c->v; by++)
                        for (bx = 0; bx < c->h; bx++) {
                            const short *cf = c->coefs[my * c->v + by] + (long)(mx * c->h + bx) * c->pas;
                            int coef[64], v;
                            if (c->pas == 64) for (k = 0; k < 64; k++) coef[k] = borne_coef((long)cf[k] * q[k]);
                            else for (v = 0; v < c->cy; v++) for (k = 0; k < c->cx; k++) coef[8 * v + k] = borne_coef((long)*cf++ * q[8 * v + k]);
                            transformer(c, coef,
                                        c->tampon[b] + (long)by * c->cy * c->largeur + (mx * c->h + bx) * c->cx);
                        }
                }
        } else if (my < d->mcus_y) {
            for (mx = 0; mx < d->mcus_x; mx++) {
                if (d->reprise && compte && compte % d->reprise == 0 && (r = reprendre(d)) != JPEG_OK) return r;
                compte++;
                for (i = 0; i < d->ns; i++) {
                    struct Composante *c = d->scan[i];
                    int bx, by;
                    for (by = 0; by < c->v; by++)
                        for (bx = 0; bx < c->h; bx++) {
                            unsigned char *o = c->tampon[b] + (long)by * c->cy * c->largeur + (mx * c->h + bx) * c->cx;
                            if ((r = bloc(d, c, o)) != JPEG_OK) return r;
                        }
                }
            }
        }
        if (my >= 1 && (r = rendre(d, my - 1, my < d->mcus_y, ow, oh, ligne, ctx)) != JPEG_OK) return r;
    }
    return etat;
}
