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
 * raffinement d'un bit) complète les coefficients quantifiés de toute l'image, gardés en mémoire sans leurs zéros ; après le dernier,
 * les blocs passent par la même transformée et la même sortie qu'un JPEG de base. Un fichier tronqué rend ce que ses
 * balayages complets donnent, avec le code JPEG_ABIME. Aux échelles réduites, seules les fréquences que la transformée lit
 * sont gardées, et pour chacune des 63 autres un bit, « déjà non nulle », que les raffinements demandent ; un balayage dont
 * rien ne servira est sauté. Les pixels sont les mêmes, pour jusqu'à soixante-quatre fois moins de mémoire. */
#include <string.h>
#include "jpeg.h"
#include "reserve.h"
#include "couleur.h"

#define COMPOSANTES 3
#define LIMITES 1024                 /* limites_faire */
#define MILIEU 384

struct Huffman {
    unsigned short direct[512];  /* code de 9 bits au plus : (longueur << 8) | symbole ; 0 : code plus long */
    long maxcode[18];            /* le plus grand code de chaque longueur, -1 sans code */
    long decalage[17];           /* indice du symbole = decalage[longueur] + code */
    unsigned char valeurs[256];
    int nb;                      /* symboles ; 0 : table absente */
};
/* Un code et les bits du coefficient qui le suit, quand tout tient en 9 bits, presque toujours : (coefficient << 8) | (zéros avant lui << 4) | bits pris. Un coefficient nul :
   la fin du bloc. 0 : par struct Huffman. */
struct Courts { short direct[512]; };

/* S194 : les coefficients d'une composante, sauf la continue : une suite, bloc après bloc, dans l'ordre où tous les balayages les visitent. Pour chaque bloc, leur nombre, puis pour
   chacun sa place dans le fichier (1 à 63) et sa valeur, sur un octet, ou -128 puis deux octets. Un balayage lit cette suite et en écrit une autre, complétée. Les zéros, presque tous, n'y
   prennent rien : cinq à dix fois moins de mémoire que 64 valeurs par bloc, et moins de temps. */
#define SUITE_PLACE 4056         /* un morceau : le plus petit bloc d'une réserve en tient un */
#define SUITE_BLOC 254           /* le plus long qu'un bloc puisse écrire, et la marque (255) après laquelle la suite est au morceau suivant */
struct MorceauSuite { struct MorceauSuite *suivant; unsigned char o[SUITE_PLACE]; };
struct Suite { struct MorceauSuite *premier, *dernier; unsigned char *p; };

struct Composante {
    int id, h, v, tq, td, ta;
    int pred;
    int cx, cy;                  /* échantillons par bloc, en largeur et en hauteur */
    int dx, dy;                  /* agrandissement restant : un échantillon couvre 2^dx × 2^dy pixels */
    int largeur;                 /* échantillons par ligne des tampons (MCU entiers) */
    int utile, utile_h;          /* échantillons réels par ligne, et lignes réelles, sans le remplissage des MCU */
    unsigned char *tampon[2];    /* deux rangées de MCU de v × cy lignes */
    unsigned char *dessus;       /* dernière ligne de la rangée de MCU qui précède celle qu'on rend */
    /* Progressif : la composante continue quantifiée de blocs_l × blocs_h blocs, MCU entiers, et les autres coefficients de ses vrais_l × vrais_h blocs : un balayage d'une seule
       composante ne parcourt que ceux-là. */
    short **continue_;           /* une rangée de blocs chacun */
    struct Suite suite;
    signed char rang[64];        /* celui du k-ième coefficient (ordre du fichier) sert-il à cette échelle ? -1 sinon */
    int blocs_l, blocs_h, vrais_l, vrais_h;
    unsigned ordre[64];          /* pour un écran à palette : ecran_facteurs */
    int glisse;
};

struct Decodeur {
    const unsigned char *p, *fin;
    unsigned long acc;           /* bits à lire, alignés à gauche sur 32 bits */
    int nbits, marqueur;
    int largeur, hauteur, nc, hmax, vmax, reprise, vu_sof;
    int ex, ey, ecran, mcus_x, mcus_y, ns;   /* l'échelle de chaque dimension ; pour un écran à palette ? */
    int progressif, ss, se, ah, al;  /* SOF2 ; le balayage en cours (bande ss..se, bits ah puis al) */
    long eobrun;                 /* blocs sans coefficient restant à sauter (progressif) */
    struct Composante c[COMPOSANTES];
    struct Composante *scan[COMPOSANTES];
    unsigned short qt[4][64];    /* ordre naturel */
    int qt_lue[4];
    struct Huffman dc[4], ac[4];
    struct Courts courts[4];     /* de ac */
    int r_cr[256], g_cb[256], g_cr[256], b_cb[256];
    unsigned char limite[LIMITES];
    unsigned char *rvb, *ligne[COMPOSANTES];
    unsigned long taille;        /* du fichier */
    struct MorceauSuite *libres;
    struct Reserve *reserve;     /* d'où viennent les morceaux ; NULL : de place à bout */
    JpegLigne demande;           /* pour un écran à palette : faut-il s'arrêter ? NULL : jamais */
    void *demande_ctx;
    unsigned char *place, *bout;
};

static const unsigned char zigzag[64 + 16] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21,
    28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61,
    54, 47, 55, 62, 63,
    63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63   /* débordement d'une suite trop longue */
};

static unsigned lire16(const unsigned char *p) { return ((unsigned)p[0] << 8) | p[1]; }

/* ---- lecture des bits ---- */

/* Les octets d'un mot de 32 bits, le premier en haut ; à n'importe quelle adresse. */
#ifdef __mc68020__
#define QUATRE_OCTETS(p) (*(const unsigned __attribute__((may_alias)) *)(p))
#else
#define QUATRE_OCTETS(p) ((unsigned)(p)[0] << 24 | (unsigned)(p)[1] << 16 | (unsigned)(p)[2] << 8 | (p)[3])
#endif
#define UN_FF(v) ((v) & (((v) & 0x7F7F7F7FU) + 0x01010101U) & 0x80808080U)   /* l'un des quatre vaut-il 0xFF ? */

static void remplir(struct Decodeur *d)
{
    if (d->fin - d->p >= 4 && !d->marqueur && d->nbits >= 0) {   /* le cas courant */
        const unsigned v = QUATRE_OCTETS(d->p);
        if (!UN_FF(v)) {
            const int k = (32 - d->nbits) >> 3;
            if (k > 0) d->acc |= (v & ~0U << (32 - 8 * k)) >> d->nbits, d->p += k, d->nbits += 8 * k;
            return;
        }
    }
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

/* Les mêmes bits, dans des variables le temps d'un bloc : BITS_OUVRIR, puis BITS_FERMER avant de rendre d à qui que ce soit. */
#define BITS_OUVRIR(d) unsigned acc = (unsigned)(d)->acc; int nb = (d)->nbits
#define BITS_FERMER(d) ((d)->acc = acc, (d)->nbits = nb)
#define BITS_AU_MOINS(d, n) do { if (nb < (n)) { BITS_FERMER(d); remplir(d); acc = (unsigned)(d)->acc; nb = (d)->nbits; } } while (0)
#define BITS_PASSER(n) (acc <<= (n), nb -= (n))

/* Un symbole en tête de acc, qui en a seize bits au moins ; sa longueur dans *l ; -1 sans. */
static int symbole_long(const struct Huffman *h, unsigned acc, int *l)
{
    int n;
    for (n = 10; n <= 16; n++) {
        long code = (long)(acc >> (32 - n));
        if (code <= h->maxcode[n]) return *l = n, h->valeurs[(h->decalage[n] + code) & 255];
    }
    return *l = 0, -1;
}
#define SYMBOLE(d, h, v)                                        \
    do {                                                        \
        unsigned e_;                                            \
        BITS_AU_MOINS(d, 16);                                   \
        e_ = (h)->direct[acc >> 23];                            \
        if (e_) {                                               \
            (v) = (int)(e_ & 255), e_ >>= 8;                    \
            BITS_PASSER((int)e_);                               \
        } else {                                                \
            int l_;                                             \
            (v) = symbole_long(h, acc, &l_);                    \
            BITS_PASSER(l_);                                    \
        }                                                       \
    } while (0)
/* Les s bits d'un coefficient (1 à 16), signés à la façon de la norme. */
#define RECEVOIR(d, s, v)                                       \
    do {                                                        \
        BITS_AU_MOINS(d, s);                                    \
        (v) = (int)(acc >> (32 - (s)));                         \
        if ((int)acc >= 0) (v) -= (1 << (s)) - 1;               \
        BITS_PASSER(s);                                         \
    } while (0)

static int symbole(struct Decodeur *d, const struct Huffman *h)
{
    int v;
    BITS_OUVRIR(d);
    SYMBOLE(d, h, v);
    BITS_FERMER(d);
    return v;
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

static void courts_faire(struct Courts *c, const struct Huffman *h)
{
    unsigned i;
    for (i = 0; i < 512; i++) {
        const unsigned e = h->direct[i], l = e >> 8, s = e & 15, zeros = e >> 4 & 15;
        int v = 0;
        c->direct[i] = 0;
        if (!e || l + s > 9 || (!s && zeros)) continue;
        if (s) {
            v = (int)(i >> (9 - l - s) & ((1U << s) - 1));
            if (v < 1 << (s - 1)) v -= (1 << s) - 1;
        }
        c->direct[i] = (short)(v * 256 + (int)(zeros << 4 | (l + s)));
    }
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
                if (classe) courts_faire(&d->courts[numero], &d->ac[numero]);
                s += 17 + nb;
            }
        } else if (m == 0xDB) {                              /* tables de quantification */
            while (s < fs) {
                int k, precision = s[0] >> 4, numero = s[0] & 15;
                if (numero > 3 || precision > 1 || fs - s < 1 + 64 * (precision + 1)) return JPEG_ABIME;
                for (k = 0; k < 64; k++)
                    {
                    const unsigned v = precision ? lire16(s + 1 + 2 * k) : s[1 + k];
                    d->qt[numero][zigzag[k]] = (unsigned short)(v > 32767 ? 32767 : v);   /* un facteur sur 16 bits ; borne_coef coupe bien avant */
                }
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
    d->ecran = echelle & 256;
    d->ex = JPEG_ECHELLE_X(echelle);
    d->ey = JPEG_ECHELLE_Y(echelle);
    if (log2_petit(d->ex) < 0 || log2_petit(d->ey) < 0) return JPEG_NON_PRIS;
    if (d->nc == 1) d->c[0].h = d->c[0].v = d->hmax = d->vmax = 1;   /* un seul plan : un bloc par MCU */
    d->mcus_x = (d->largeur + 8 * d->hmax - 1) / (8 * d->hmax);
    d->mcus_y = (d->hauteur + 8 * d->vmax - 1) / (8 * d->vmax);
    for (i = 0; i < d->nc; i++) {
        struct Composante *c = &d->c[i];
        if (d->hmax % c->h || d->vmax % c->v) return JPEG_NON_PRIS;
        int ex = 8 / d->ex * (d->hmax / c->h), ey = 8 / d->ey * (d->vmax / c->v);   /* échantillons voulus par bloc */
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
        for (int k = 0; k < 64; k++) {
            int u = zigzag[k] & 7, v = zigzag[k] >> 3;
            c->rang[k] = (signed char)(u < c->cx && v < c->cy ? v * c->cx + u : -1);
        }
    }
    return JPEG_OK;
}

static unsigned long arrondi(unsigned long n) { return (n + 7) & ~7UL; }

/* coefs : ce que les coefficients d'un progressif peuvent demander, au plus ou presque : 128 octets par bloc, ou 16 par octet du fichier, où chacun coûte au moins 2 bits. */
static unsigned long besoin(const struct Decodeur *d, unsigned long *coefs)
{
    unsigned long n = arrondi(sizeof(struct Decodeur)), ow = (unsigned long)(d->largeur + d->ex - 1) / d->ex, blocs = 0, autres;
    int i;
    *coefs = 0;
    for (i = 0; i < d->nc; i++) {
        n += 2 * arrondi((unsigned long)d->c[i].largeur * d->c[i].v * d->c[i].cy) +
             arrondi((unsigned long)d->c[i].largeur) + arrondi(ow + 2);
        if (!d->progressif) continue;
        n += arrondi(d->c[i].blocs_h * sizeof(short *));
        *coefs += arrondi((unsigned long)d->c[i].blocs_l * sizeof(short)) * d->c[i].blocs_h;
        if (d->c[i].cx * d->c[i].cy > 1) blocs += (unsigned long)d->c[i].vrais_l * d->c[i].vrais_h;
    }
    autres = blocs + (blocs * 127 / 16 < d->taille ? blocs * 127 : d->taille * 16);
    if (d->progressif && blocs) *coefs += (autres / (SUITE_PLACE - SUITE_BLOC) + 2 * d->nc + 2) * arrondi(sizeof(struct MorceauSuite));
    return n + arrondi(ow * 4);                          /* une ligne, en RVB, ou en voies pour un écran à palette */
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
    d->taille = n;
    for (i = 0; i < 4; i++) d->qt_lue[i] = d->dc[i].nb = d->ac[i].nb = 0;
}

int jpeg_info(const unsigned char *octets, unsigned long n, int echelle, struct JpegInfo *info)
{
    static struct Decodeur d;    /* jpeg_info n'est appelée que d'un processus à la fois (le chargeur) */
    int r;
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

/* Un produit par une constante. gcc, pour un 68020, en fait une dizaine de décalages et d'additions ; le produit vaut mieux partout ailleurs, et presque autant là. */
#ifdef __mc68020__
static inline long fois(long v, long f)
{
    __asm__("muls%.l %1,%0" : "+d"(v) : "i"(f) : "cc");
    return v;
}
#else
#define fois(v, f) ((v) * (f))
#endif
/* Un passage de la transformée : huit valeurs, espacées de n ; A à H reçoivent les sorties, dans l'ordre, avant leur arrondi. */
#define PASSAGE(w, n)                                                                                                   \
    long z2 = (w)[2 * (n)], z3 = (w)[6 * (n)], z1 = fois(z2 + z3, F_0_541);                                             \
    long t2 = z1 - fois(z3, F_1_847), t3 = z1 + fois(z2, F_0_765);                                                      \
    long t0 = ((long)(w)[0] + (w)[4 * (n)]) * 8192L, t1 = ((long)(w)[0] - (w)[4 * (n)]) * 8192L;                        \
    long t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2;                                                    \
    long o0 = (w)[7 * (n)], o1 = (w)[5 * (n)], o2 = (w)[3 * (n)], o3 = (w)[n];                                          \
    if (o0 | o1 | o2 | o3) {                                                                                            \
        long y1 = o0 + o3, y2 = o1 + o2, y3 = o0 + o2, y4 = o1 + o3, y5 = fois(y3 + y4, F_1_175);                       \
        o0 = fois(o0, F_0_298), o1 = fois(o1, F_2_053), o2 = fois(o2, F_3_072), o3 = fois(o3, F_1_501);                 \
        y1 = fois(y1, F_0_899), y2 = fois(y2, F_2_562);                                                                 \
        y3 = y5 - fois(y3, F_1_961), y4 = y5 - fois(y4, F_0_390);                                                       \
        o0 += y3 - y1, o1 += y4 - y2, o2 += y3 - y2, o3 += y4 - y1;                                                     \
    }

/* Les bornes d'un échantillon, 0 et 255, d'une seule lecture : limite[MILIEU + v], pour v de -384 à 639. Un fichier abîmé peut aller au-delà : l'indice est masqué. */
static void limites_faire(unsigned char *limite)
{
    int i;
    for (i = 0; i < LIMITES; i++) limite[i] = borne((long)i - MILIEU);
}
/* v : la sortie de la transformée sur 18 bits, plus BIAIS (la moitié, pour l'arrondi ; 128, le milieu des échantillons ; et la place de zéro dans la table). */
#define BIAIS ((1UL << 17) + ((128UL + MILIEU) << 18))
#define SORTIE(v) limite[(unsigned long)(v) >> 18 & (LIMITES - 1)]

static void idct8(const int *in, unsigned char *out, int pas, const unsigned char *limite)
{
    long ws[64];
    int i;
    for (i = 0; i < 8; i++) {                            /* colonnes */
        const int *c = in + i;
        long *w = ws + i;
        if (!(c[8] | c[16] | c[24] | c[32] | c[40] | c[48] | c[56])) {
            long dc = (long)c[0] * 4;
            w[0] = w[8] = w[16] = w[24] = w[32] = w[40] = w[48] = w[56] = dc;
            continue;
        }
        PASSAGE(c, 8)
        t10 += 1L << 10, t11 += 1L << 10, t12 += 1L << 10, t13 += 1L << 10;
        w[0] = (t10 + o3) >> 11;
        w[56] = (t10 - o3) >> 11;
        w[8] = (t11 + o2) >> 11;
        w[48] = (t11 - o2) >> 11;
        w[16] = (t12 + o1) >> 11;
        w[40] = (t12 - o1) >> 11;
        w[24] = (t13 + o0) >> 11;
        w[32] = (t13 - o0) >> 11;
    }
    for (i = 0; i < 8; i++) {                            /* rangées */
        const long *w = ws + 8 * i;
        unsigned char *o = out + i * pas;
        if (!(w[1] | w[2] | w[3] | w[4] | w[5] | w[6] | w[7])) {
            const unsigned q = SORTIE((unsigned long)w[0] * 8192UL + BIAIS) * 0x01010101U;
            memcpy(o, &q, 4), memcpy(o + 4, &q, 4);
            continue;
        }
        PASSAGE(w, 1)
        {
            const unsigned long u0 = (unsigned long)t10 + BIAIS, u1 = (unsigned long)t11 + BIAIS, u2 = (unsigned long)t12 + BIAIS, u3 = (unsigned long)t13 + BIAIS;
            o[0] = SORTIE(u0 + (unsigned long)o3);
            o[1] = SORTIE(u1 + (unsigned long)o2);
            o[2] = SORTIE(u2 + (unsigned long)o1);
            o[3] = SORTIE(u3 + (unsigned long)o0);
            o[4] = SORTIE(u3 - (unsigned long)o0);
            o[5] = SORTIE(u2 - (unsigned long)o1);
            o[6] = SORTIE(u1 - (unsigned long)o2);
            o[7] = SORTIE(u0 - (unsigned long)o3);
        }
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

/* idct_rect pour 4 × 4, la moitié de la taille : les mêmes sommes, chaque produit fait une fois. */
#define QUATRE(a, b, c, d)                                                                                  \
    long p0 = fois(a, 2896L), p2 = fois(c, 2676L), q0 = p0 + p2 + (1L << 12), q1 = p0 - p2 + (1L << 12);    \
    long i0 = fois(b, 3711L) + fois(d, 1303L), i1 = fois(b, 1537L) - fois(d, 3146L)
static void idct4(const int *in, unsigned char *out, int pas)
{
    long t[4][4];
    int i;
    for (i = 0; i < 4; i++) {                            /* t[x][v] */
        const int *c = in + 8 * i;
        QUATRE((long)c[0], (long)c[1], (long)c[2], (long)c[3]);
        t[0][i] = (q0 + i0) >> 13, t[1][i] = (q1 + i1) >> 13, t[2][i] = (q1 - i1) >> 13, t[3][i] = (q0 - i0) >> 13;
    }
    for (i = 0; i < 4; i++) {
        unsigned char *o = out + i;
        QUATRE(t[i][0], t[i][1], t[i][2], t[i][3]);
        o[0] = borne(((q0 + i0) >> 13) + 128), o += pas;
        o[0] = borne(((q1 + i1) >> 13) + 128), o += pas;
        o[0] = borne(((q1 - i1) >> 13) + 128), o += pas;
        o[0] = borne(((q0 - i0) >> 13) + 128);
    }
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
static void transformer(const struct Composante *c, const int *coef, unsigned char *out, const unsigned char *limite)
{
    if (c->cx == 8 && c->cy == 8) idct8(coef, out, c->largeur, limite);
    else if (c->cx == 4 && c->cy == 4) idct4(coef, out, c->largeur);
    else if (c->cx == 1 && c->cy == 1) out[0] = borne((((long)coef[0] + 4) >> 3) + 128);   /* la moyenne du bloc */
    else idct_rect(coef, out, c->largeur, c->cx, c->cy);
}

/* Un bloc qui n'a que sa composante continue, le cas de la moitié d'entre eux : d'une seule couleur, celle que donnerait la transformée. coef n'a alors que
   son premier nombre : les autres n'ont pas été écrits. */
static void uni(const struct Composante *c, long dc, unsigned char *out)
{
    unsigned q;
    int x, y;
    if ((c->cx == 8 && c->cy == 8) || c->cx * c->cy == 1) q = borne(((dc + 4) >> 3) + 128);
    else q = borne(((fois((fois(dc, 2896L) + (1L << 12)) >> 13, 2896L) + (1L << 12)) >> 13) + 128);
    if (c->cx < 4) {
        for (y = 0; y < c->cy; y++, out += c->largeur) for (x = 0; x < c->cx; x++) out[x] = (unsigned char)q;
        return;
    }
    q *= 0x01010101U;
    for (y = 0; y < c->cy; y++, out += c->largeur) {
        memcpy(out, &q, 4);
        if (c->cx == 8) memcpy(out + 4, &q, 4);
    }
}

/* La composante continue du bloc suivant, dans c->pred. */
static int dc_suivant(struct Decodeur *d, struct Composante *c)
{
    const int s = symbole(d, &d->dc[c->td]);
    if (s < 0 || s > 11) return JPEG_ABIME;
    c->pred += recevoir(d, s);
    if (c->pred > 4095 || c->pred < -4096) c->pred = c->pred > 0 ? 4095 : -4096;   /* données abîmées */
    return JPEG_OK;
}

static int bloc(struct Decodeur *d, struct Composante *c, unsigned char *out)
{
    int coef[64], k, s, r = dc_suivant(d, c), seul = 1;
    const unsigned short *q = d->qt[c->tq];
    if (r != JPEG_OK) return r;
    coef[0] = borne_coef((long)c->pred * q[0]);
    {
        const struct Huffman *h = &d->ac[c->ta];
        const short *const court = d->courts[c->ta].direct;
        BITS_OUVRIR(d);
        for (k = 1; k < 64;) {
            int rs, v, z;
            BITS_AU_MOINS(d, 16);
            v = court[acc >> 23];
            if (v) {
                BITS_PASSER(v & 15);
                k += v >> 4 & 15;
                v >>= 8;
                if (!v) break;                           /* la fin du bloc */
                if (k > 63) return JPEG_ABIME;
                z = zigzag[k++];
                if (seul) seul = 0, memset(coef + 1, 0, 63 * sizeof(*coef));
                coef[z] = borne_coef((long)(short)v * (short)q[z]);
                continue;
            }
            SYMBOLE(d, h, rs);
            if (rs < 0) return JPEG_ABIME;
            s = rs & 15, rs >>= 4;
            if (s) {
                k += rs;
                if (k > 63 || s > 10) return JPEG_ABIME;
                z = zigzag[k++];
                if (seul) seul = 0, memset(coef + 1, 0, 63 * sizeof(*coef));
                RECEVOIR(d, s, v);
                coef[z] = borne_coef((long)(short)v * (short)q[z]);
            } else {
                if (rs != 15) break;
                k += 16;
            }
        }
        BITS_FERMER(d);
    }
    if (seul) uni(c, coef[0], out);
    else transformer(c, coef, out, d->limite);
    return JPEG_OK;
}

/* ---- progressif ---- */

#include "jpeg_ecran.inc"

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

/* --- les suites --- */

static const unsigned char vide[1] = {0};
static const unsigned char *suite_lire(struct Decodeur *d, struct Suite *s)   /* le bloc suivant ; vide quand elle est finie */
{
    if (s->premier && *s->p == 255) {
        struct MorceauSuite *m = s->premier;
        if ((s->premier = m->suivant) != 0) s->p = s->premier->o;
        m->suivant = d->libres;
        d->libres = m;
    }
    return s->premier ? s->p : vide;
}

static unsigned char *suite_place(struct Decodeur *d, struct Suite *s)   /* où écrire un bloc ; NULL : la mémoire manque */
{
    if (!s->dernier || s->p + SUITE_BLOC > s->dernier->o + SUITE_PLACE) {
        struct MorceauSuite *m = d->libres;
        if (m) d->libres = m->suivant;
        else if (d->reserve) m = (struct MorceauSuite *)reserve_prendre(d->reserve, sizeof(*m));
        else if (d->place + sizeof(*m) <= d->bout) m = (struct MorceauSuite *)(void *)d->place, d->place += arrondi(sizeof(*m));
        if (!m) return 0;
        if (s->dernier) *s->p = 255, s->dernier->suivant = m;
        else s->premier = m;
        m->suivant = 0;
        s->dernier = m;
        s->p = m->o;
    }
    return s->p;
}

/* Un bloc que ce balayage complète : l'ancien en v (il lui reste reste coefficients), le nouveau en o (nb écrits). */
struct Fusion { const unsigned char *v; unsigned char *o; int reste, nb; };
static inline int valeur_lue(const unsigned char *v) { return v[1] != 0x80 ? (signed char)v[1] : (short)((unsigned)v[2] << 8 | v[3]); }
static inline void ecrire_coef(struct Fusion *f, int k, int v)
{
    unsigned char *o = f->o;
    *o++ = (unsigned char)k;
    if (v >= -127 && v <= 127) *o++ = (unsigned char)v;
    else {
        *o++ = 0x80;
        *o++ = (unsigned char)((unsigned)v >> 8);
        *o++ = (unsigned char)v;
    }
    f->o = o;
    f->nb++;
}
static inline void sauter_ancien(struct Fusion *f) { f->v += f->v[1] == 0x80 ? 4 : 2, f->reste--; }
static inline void recopier(struct Fusion *f, int k)     /* les anciens d'avant la place k, tels quels */
{
    while (f->reste && f->v[0] < k) {
        if (f->v[1] == 0x80) f->o[2] = f->v[2], f->o[3] = f->v[3];
        f->o[0] = f->v[0], f->o[1] = f->v[1];
        f->o += f->v[1] == 0x80 ? 4 : 2;
        f->nb++;
        sauter_ancien(f);
    }
}

/* Une bande de fréquences ss..se d'un bloc, premier passage. */
static int ac_premier(struct Decodeur *d, const struct Huffman *h, struct Fusion *f)
{
    const int se = d->se, al = d->al;
    int k;
    BITS_OUVRIR(d);
    for (k = d->ss; k <= se;) {
        int rs, s, v;
        SYMBOLE(d, h, rs);
        if (rs < 0) return JPEG_ABIME;
        s = rs & 15, rs >>= 4;
        if (!s) {
            if (rs < 15) {                               /* fin de bande : ce bloc, puis 2^rs - 1 + rs bits blocs */
                d->eobrun = (1L << rs) - 1;
                BITS_FERMER(d);
                if (rs) d->eobrun += bits_bruts(d, rs);
                return JPEG_OK;
            }
            k += 16;                                     /* seize zéros */
        } else {
            k += rs;
            if (k > 63 || s > 10) return JPEG_ABIME;
            RECEVOIR(d, s, v);
            if (f->reste) {
                recopier(f, k);
                if (f->reste && f->v[0] == k) sauter_ancien(f);
            }
            ecrire_coef(f, k++, coef_court((long)v * (1L << al)));
        }
    }
    BITS_FERMER(d);
    return JPEG_OK;
}

/* Une bande de fréquences ss..se d'un bloc, raffinement d'un bit (norme, G.1.2.3) : un bit de correction pour chaque
   coefficient déjà non nul, et les nouveaux coefficients (±1 au bit al) placés après r zéros. */
static int ac_raffiner(struct Decodeur *d, const struct Huffman *h, struct Fusion *f)
{
    const int bit = 1 << d->al, se = d->se;
    int k = d->ss;
/* un bit pour l'ancien coefficient, s'il en est encore dans la bande */
#define CORRIGER()                                                                                              \
    do {                                                                                                        \
        int v = valeur_lue(f->v);                                                                               \
        BITS_AU_MOINS(d, 1);                                                                                    \
        if ((int)acc < 0 && !(v & bit)) v = coef_court(v > 0 ? (long)v + bit : (long)v - bit);                  \
        BITS_PASSER(1);                                                                                         \
        ecrire_coef(f, f->v[0], v);                                                                             \
        sauter_ancien(f);                                                                                       \
    } while (0)
    recopier(f, k);
    if (d->eobrun) {
        d->eobrun--;
        if (f->reste && f->v[0] <= se) {
            BITS_OUVRIR(d);
            do CORRIGER(); while (f->reste && f->v[0] <= se);
            BITS_FERMER(d);
        }
        return JPEG_OK;
    }
    {
        BITS_OUVRIR(d);
        do {
            int r, s, nouveau = 0;
            SYMBOLE(d, h, r);
            if (r < 0) return JPEG_ABIME;
            s = r & 15, r >>= 4;
            if (!s) {
                if (r < 15) {
                    d->eobrun = (1L << r) - 1;
                    if (r) {
                        BITS_FERMER(d);
                        d->eobrun += bits_bruts(d, r);
                        acc = (unsigned)d->acc, nb = d->nbits;
                    }
                    r = 64;                              /* le reste de la bande : corrections seules */
                }
            } else {
                if (s != 1) return JPEG_ABIME;
                BITS_AU_MOINS(d, 1);
                nouveau = (int)acc < 0 ? bit : -bit;
                BITS_PASSER(1);
            }
            for (;;) {
                const int kv = f->reste && f->v[0] <= se ? f->v[0] : se + 1;   /* le prochain ancien ; d'ici là, des zéros */
                if (r < kv - k) {
                    k += r;
                    if (nouveau) ecrire_coef(f, k, nouveau);
                    k++;
                    break;
                }
                r -= kv - k;
                k = kv;
                if (k > se) break;
                CORRIGER();
                k++;
            }
        } while (k <= se);
        BITS_FERMER(d);
    }
    return JPEG_OK;
#undef CORRIGER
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

static void suite_joindre(struct Suite *s, struct Suite *reste)   /* à la suite de l'une, ce qui n'est pas lu de l'autre */
{
    struct MorceauSuite *m = reste->premier;
    long k, n;
    if (s->dernier) *s->p = 255, s->dernier->suivant = m;
    else s->premier = m;
    if (!m) return;
    n = m->o + SUITE_PLACE - reste->p;
    for (k = 0; k < n; k++) m->o[k] = reste->p[k];
    s->dernier = reste->dernier;
}

/* Un balayage d'une bande de fréquences. Des données abîmées l'arrêtent : les blocs suivants gardent ce qu'ils avaient. */
#define ARRETER(d) ((d)->demande && (d)->demande((d)->demande_ctx, -1, 0, 0))
static int balayage_ac(struct Decodeur *d, struct Composante *c)
{
    const struct Huffman *h = &d->ac[c->ta];
    struct Suite vieille = c->suite, neuve = {0, 0, 0};
    long n, tous = (long)c->vrais_l * c->vrais_h, avant = d->reprise ? d->reprise : 0;
    int r = JPEG_OK;
    if (c->cx * c->cy == 1) return JPEG_OK;              /* rien n'en servira : entetes ira au marqueur suivant */
    if (vieille.premier) vieille.p = vieille.premier->o;
    for (n = 0; n < tous && (r == JPEG_OK || vieille.premier); n++) {
        const unsigned char *ancien;
        if (!(n & 255) && ARRETER(d)) return JPEG_ARRETE;
        ancien = suite_lire(d, &vieille);
        unsigned char *o = suite_place(d, &neuve);
        struct Fusion f = {ancien + 1, o + 1, *ancien, 0};
        if (!o) {                                        /* plus de mémoire : les blocs qui restent gardent la finesse qu'ils ont */
            suite_joindre(&neuve, &vieille);
            c->suite = neuve;
            return JPEG_ABIME;
        }
        if (d->reprise && r == JPEG_OK && n) {
            if (!avant) r = reprendre(d), avant = d->reprise;
        }
        avant--;
        if (r == JPEG_OK) {
            if (d->ah) r = ac_raffiner(d, h, &f);
            else if (d->eobrun) d->eobrun--;
            else r = ac_premier(d, h, &f);
        }
        if (f.reste) recopier(&f, 64);
        *o = (unsigned char)f.nb;
        neuve.p = f.o;
        if (ancien != vide) vieille.p = (unsigned char *)f.v;
    }
    if (neuve.dernier) *neuve.p = 255;
    while (vieille.premier) {                            /* son dernier morceau */
        struct MorceauSuite *m = vieille.premier;
        vieille.premier = m->suivant;
        m->suivant = d->libres;
        d->libres = m;
    }
    c->suite = neuve;
    return r;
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
        if (d->ss) return balayage_ac(d, c);
        for (by = 0; by < c->vrais_h; by++)
            for (bx = 0; bx < c->vrais_l; bx++) {
                if (!bx && ARRETER(d)) return JPEG_ARRETE;
                if (d->reprise && compte && compte % d->reprise == 0 && (r = reprendre(d)) != JPEG_OK) return r;
                compte++;
                if ((r = dc_progressif(d, c, c->continue_[by] + bx)) != JPEG_OK) return r;
            }
        return JPEG_OK;
    }
    int mx, my;
    for (my = 0; my < d->mcus_y; my++)
        for (mx = 0; mx < d->mcus_x; mx++) {
            if (!mx && ARRETER(d)) return JPEG_ARRETE;
            if (d->reprise && compte && compte % d->reprise == 0 && (r = reprendre(d)) != JPEG_OK) return r;
            compte++;
            for (i = 0; i < d->ns; i++) {
                struct Composante *c = d->scan[i];
                int bx, by;
                for (by = 0; by < c->v; by++)
                    for (bx = 0; bx < c->h; bx++) {
                        if ((r = dc_progressif(d, c, c->continue_[my * c->v + by] + mx * c->h + bx)) != JPEG_OK) return r;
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
    limites_faire(d->limite);
    for (i = 0; i < 256; i++) {
        long x = i - 128;
        d->r_cr[i] = (int)((91881L * x + 32768L) >> 16);
        d->b_cb[i] = (int)((116130L * x + 32768L) >> 16);
        d->g_cb[i] = (int)(-22554L * x);
        d->g_cr[i] = (int)(-46802L * x + 32768L);
    }
}

/* La ligne d'une composante sous la ligne y de la rangée de MCU k (dy : 0 ou 1), et dans *loin, l'autre voisine de y quand il y en a deux pour une. */
static const unsigned char *ligne_proche(const struct Composante *c, const unsigned char *cur, const unsigned char *prec, const unsigned char *suiv, int k, int y, const unsigned char **loin)
{
    const unsigned char *pres;
    int lignes = c->v * c->cy, r = y >> 1;
    if (!c->dy) return *loin = cur + (long)y * c->largeur;
    if (c->utile_h - k * lignes < lignes) {              /* dernière rangée : le bas de l'image se répète */
        lignes = c->utile_h - k * lignes;
        suiv = 0;
    }
    pres = cur + (long)r * c->largeur;
    if (!(y & 1)) *loin = r > 0 ? pres - c->largeur : prec ? prec : pres;
    else *loin = r + 1 < lignes ? pres + c->largeur : suiv ? suiv : pres;
    return pres;
}

/* Une ligne pleine largeur de la composante c, pour la ligne y de la rangée de MCU cur ; prec : la ligne juste au-
   dessus de la rangée (ou NULL), suiv : la rangée d'après (ou NULL). Interpolation de l'IJG (« fancy ») pour la
   couleur sous-échantillonnée de moitié ; sinon, chaque échantillon est répété. */
static const unsigned char *ligne_pleine(const struct Decodeur *d, const struct Composante *c, int i,
                                         const unsigned char *cur, const unsigned char *prec,
                                         const unsigned char *suiv, int k, int y, int ow)
{
    unsigned char *o = d->ligne[i];
    int x, w = c->utile;
    if (!c->dx && !c->dy) return cur + (long)y * c->largeur;
    if (c->dx == 1 && c->dy <= 1 && w >= 2) {
        const unsigned char *loin, *const pres = ligne_proche(c, cur, prec, suiv, k, y, &loin);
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

#include "jpeg_voies.inc"

/* Rend les lignes de la rangée de MCU k ; suiv : 1 si la rangée k + 1 est décodée. */
static int rendre(struct Decodeur *d, int k, int suiv, int ow, int oh, JpegLigne ligne, void *ctx)
{
    int rangees = d->vmax * (8 / d->ey), y, x, i;
    const unsigned char *cur[COMPOSANTES], *prec[COMPOSANTES], *apres[COMPOSANTES];
    for (i = 0; i < d->nc; i++) {
        cur[i] = d->c[i].tampon[k & 1];
        prec[i] = k > 0 ? d->c[i].dessus : 0;
        apres[i] = suiv ? d->c[i].tampon[(k + 1) & 1] : 0;
    }
    for (y = 0; y < rangees; y++) {
        int sortie = k * rangees + y;
        if (sortie >= oh) break;
        if (d->ecran) {
            ligne_ecran(d, (unsigned *)(void *)d->rvb, cur, prec, apres, k, y, ow);
            if (ligne(ctx, sortie, d->rvb, ow)) return JPEG_ARRETE;
            continue;
        }
        unsigned char *o = d->rvb;
        if (d->nc == 1) {
            const unsigned char *g = ligne_pleine(d, &d->c[0], 0, cur[0], prec[0], apres[0], k, y, ow);
            for (x = 0; x < ow; x++, o += 3) o[0] = o[1] = o[2] = g[x];
        } else {
            const unsigned char *ly = ligne_pleine(d, &d->c[0], 0, cur[0], prec[0], apres[0], k, y, ow);
            const unsigned char *lb = ligne_pleine(d, &d->c[1], 1, cur[1], prec[1], apres[1], k, y, ow);
            const unsigned char *lr = ligne_pleine(d, &d->c[2], 2, cur[2], prec[2], apres[2], k, y, ow);
            const unsigned char *limite = d->limite + MILIEU;
            const int *r_cr = d->r_cr, *g_cb = d->g_cb, *g_cr = d->g_cr, *b_cb = d->b_cb;
            for (x = ow; x > 0; x--, o += 3) {
                const unsigned char *l = limite + *ly++;
                const int b = *lb++, r = *lr++;
                o[0] = l[r_cr[r]];
                o[1] = l[(g_cb[b] + g_cr[r]) >> 16];
                o[2] = l[b_cb[b]];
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
    if (!travail || taille < sizeof(struct Decodeur)) return JPEG_TRAVAIL;
    struct Decodeur *d = (struct Decodeur *)travail;
    ouvrir(d, octets, n);
    if ((r = entetes(d, 1)) != JPEG_OK || (r = geometrie(d, echelle)) != JPEG_OK) return r;
    if (besoin(d, &coefs) + (reserve ? 0 : coefs) > taille) return JPEG_TRAVAIL;
    d->libres = 0;
    d->reserve = reserve;
    d->demande = d->ecran ? ligne : 0;
    d->demande_ctx = ctx;
    d->bout = (unsigned char *)travail + taille;
    int ow = (d->largeur + d->ex - 1) / d->ex, oh = (d->hauteur + d->ey - 1) / d->ey;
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
    place += arrondi((unsigned long)ow * 4);
    int etat = JPEG_OK;                                  /* progressif : JPEG_ABIME si ses données s'arrêtent */
    if (d->progressif) {
        for (i = 0; i < d->nc; i++) {
            struct Composante *c = &d->c[i];
            c->continue_ = (short **)(void *)place;
            c->suite.premier = c->suite.dernier = 0;
            place += arrondi(c->blocs_h * sizeof(short *));
        }
        for (i = 0; i < d->nc; i++) {
            struct Composante *c = &d->c[i];
            unsigned long t = (unsigned long)c->blocs_l, k;
            for (my = 0; my < c->blocs_h; my++) {
                short *q = reserve ? (short *)reserve_grand(reserve, arrondi(t * sizeof(short))) : (short *)(void *)place;
                if (!q) return JPEG_TRAVAIL;
                if (!reserve) place += arrondi(t * sizeof(short));
                for (k = 0; k < t; k++) q[k] = 0;
                c->continue_[my] = q;
            }
        }
        d->place = place;
        etat = balayages(d);
        if (etat == JPEG_ARRETE) return JPEG_ARRETE;
        for (i = 0; i < d->nc; i++) if (d->c[i].suite.premier) d->c[i].suite.p = d->c[i].suite.premier->o;
    }
    initialiser_couleurs(d);
    if (d->ecran) {
        ecran_couleurs(d);
        for (i = 0; i < d->nc; i++) ecran_facteurs(&d->c[i], d->qt[d->c[i].tq]);
    }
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
        if (my < d->mcus_y && d->progressif) {           /* les coefficients gardés, comme les blocs d'un JPEG de base */
            for (i = 0; i < d->nc; i++) {
                struct Composante *c = &d->c[i];
                const unsigned short *q = d->qt[c->tq];
                int bx, y, coef[64];
                short petits[65];
                memset(coef, 0, sizeof(coef));
                memset(petits, 0, sizeof(petits));
                for (y = my * c->v; y < (my + 1) * c->v; y++)
                    for (bx = 0; bx < c->blocs_l; bx++) {
                        const unsigned char *s = bx < c->vrais_l && y < c->vrais_h ? suite_lire(d, &c->suite) : vide, *v = s + 1;
                        unsigned char *o = c->tampon[b] + (long)(y - my * c->v) * c->cy * c->largeur + bx * c->cx, mis[64];
                        int n = 0, k;
                        if (d->ecran) {
                            unsigned vus = 0;
                            for (k = *s; k > 0; k--, v += v[1] == 0x80 ? 4 : 2) {
                                const unsigned e = c->ordre[v[0]];
                                if ((e & 127) == 64) continue;
                                petits[e & 127] = ECRAN_COEF(e, valeur_lue(v), c->glisse);
                                vus |= e;
                                mis[n++] = (unsigned char)(e & 127);
                            }
                            if (s != vide) c->suite.p = (unsigned char *)v;
                            petits[0] = ECRAN_COEF(c->ordre[0], c->continue_[y][bx], c->glisse);
                            if (n) ecran_transformer(c, petits, vus >> 8 & 255, o, d->limite);
                            else ecran_uni(c, petits[0], o, d->limite);
                            while (n) petits[mis[--n]] = 0;
                            continue;
                        }
                        for (k = *s; k > 0; k--, v += v[1] == 0x80 ? 4 : 2)
                            if (c->rang[v[0]] >= 0) {
                                const int z = zigzag[v[0]];
                                coef[z] = borne_coef((long)valeur_lue(v) * q[z]);
                                mis[n++] = (unsigned char)z;
                            }
                        if (s != vide) c->suite.p = (unsigned char *)v;
                        coef[0] = borne_coef((long)c->continue_[y][bx] * q[0]);
                        if (!n) {
                            uni(c, coef[0], o);
                            continue;
                        }
                        transformer(c, coef, o, d->limite);
                        while (n) coef[mis[--n]] = 0;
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
                            if ((r = (d->ecran ? ecran_lire : bloc)(d, c, o)) != JPEG_OK) return r;
                        }
                }
            }
        }
        if (my >= 1 && (r = rendre(d, my - 1, my < d->mcus_y, ow, oh, ligne, ctx)) != JPEG_OK) return r;
    }
    return etat;
}
