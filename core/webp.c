/* webp.c : le décodeur WebP de Caravelle (webp.h).
 *
 * VP8 avec perte suit le décodeur de référence de la RFC 6386 (« dixie », ses tables dans vp8_tables.h ; la
 * licence BSD de ce code est reproduite là et livrée avec le programme dans VP8.licence) : un lecteur booléen par partition, les modes de chaque macrobloc lus dans la première,
 * ses coefficients dans la partition de sa rangée, déquantifiés à la lecture ; prédiction intra sur l'image déjà
 * reconstruite (bords : 127 au-dessus, 129 à gauche), transformées inverses (Walsh-Hadamard pour les composantes
 * continues des blocs de luminance, DCT 4 × 4), puis le filtre de boucle de la rangée d'avant, une fois la suivante
 * prédite : la prédiction voit des pixels non filtrés, comme dans libvpx et libwebp. Les trois plans Y, U, V de
 * l'image entière sont gardés dans la zone de travail, avec une bordure d'un pixel en haut et à gauche et quatre
 * à droite (les pixels au-dessus à droite des blocs 4 × 4). */
#include "webp.h"
#include "vp8l.h"
#include "couleur.h"
#include "vp8_tables.h"

static unsigned long arrondi(unsigned long n) { return (n + 7) & ~7UL; }
static unsigned long le32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}
static unsigned long le24(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16);
}
static int fourcc(const unsigned char *p, const char *t)
{
    return p[0] == (unsigned char)t[0] && p[1] == (unsigned char)t[1] && p[2] == (unsigned char)t[2] &&
           p[3] == (unsigned char)t[3];
}
static unsigned char borne8(int v)
{
    return (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
}

/* ---- l'enveloppe ---- */

struct Enveloppe {
    const unsigned char *vp8, *alph;     /* les données des blocs « VP8 »/« VP8L » et « ALPH » */
    unsigned long n_vp8, n_alph;
    int sans_perte;                      /* « VP8L » */
    int largeur, hauteur, alpha;
};

int webp_signature(const unsigned char *o, unsigned long n)
{
    return n >= 12 && fourcc(o, "RIFF") && fourcc(o + 8, "WEBP");
}

/* Les blocs de l'enveloppe ; la taille vient de l'en-tête de l'image (VP8, VP8L) ou de VP8X. */
static int enveloppe(const unsigned char *o, unsigned long n, struct Enveloppe *e)
{
    unsigned long i = 12, fin;
    int vp8x = 0;
    if (!webp_signature(o, n)) return JPEG_ABIME;
    fin = le32(o + 4) + 8;
    if (fin > n) fin = n;                                /* un fichier tronqué : ce qui est là */
    e->vp8 = e->alph = 0;
    e->n_vp8 = e->n_alph = 0;
    e->sans_perte = e->alpha = 0;
    e->largeur = e->hauteur = 0;
    while (i + 8 <= fin) {
        const unsigned char *b = o + i + 8;
        unsigned long t = le32(o + i + 4), dispo = fin - (i + 8);
        if (t > dispo) t = dispo;
        if (fourcc(o + i, "VP8X")) {
            if (t < 10) return JPEG_ABIME;
            if (b[0] & 0x02) return JPEG_NON_PRIS;       /* une animation */
            e->alpha = (b[0] >> 4) & 1;
            e->largeur = (int)le24(b + 4) + 1;
            e->hauteur = (int)le24(b + 7) + 1;
            vp8x = 1;
        } else if (fourcc(o + i, "ALPH")) {
            e->alph = b;
            e->n_alph = t;
        } else if (fourcc(o + i, "VP8 ") || fourcc(o + i, "VP8L")) {
            e->vp8 = b;
            e->n_vp8 = t;
            e->sans_perte = o[i + 3] == 'L';
            break;
        } else if (fourcc(o + i, "ANIM") || fourcc(o + i, "ANMF")) {
            return JPEG_NON_PRIS;
        }
        i += 8 + t + (t & 1);
    }
    if (!e->vp8) return JPEG_ABIME;
    if (e->sans_perte) {
        int l, h, a;
        if (vp8l_info(e->vp8, e->n_vp8, &l, &h, &a) != VP8L_OK) return JPEG_ABIME;
        e->largeur = l;
        e->hauteur = h;
        e->alpha = a;
        e->alph = 0;
    } else {
        const unsigned char *v = e->vp8;
        if (e->n_vp8 < 10 || (v[0] & 1) || v[3] != 0x9D || v[4] != 0x01 || v[5] != 0x2A) return JPEG_ABIME;
        if (vp8x && (e->largeur != (int)((v[6] | (v[7] << 8)) & 0x3FFF) ||
                     e->hauteur != (int)((v[8] | (v[9] << 8)) & 0x3FFF)))
            return JPEG_ABIME;                           /* l'image et le canevas n'ont pas la même taille */
        e->largeur = (v[6] | (v[7] << 8)) & 0x3FFF;
        e->hauteur = (v[8] | (v[9] << 8)) & 0x3FFF;
        e->alpha = e->alph != 0;
    }
    if (e->largeur < 1 || e->hauteur < 1 || e->largeur > 16383 || e->hauteur > 16383) return JPEG_ABIME;
    return JPEG_OK;
}

int webp_dimensions(const unsigned char *o, unsigned long n, int *largeur, int *hauteur)
{
    if (n < 30 || !webp_signature(o, n)) return 0;
    if (fourcc(o + 12, "VP8X")) {
        *largeur = (int)le24(o + 24) + 1;
        *hauteur = (int)le24(o + 27) + 1;
    } else if (fourcc(o + 12, "VP8L")) {
        if (o[20] != 0x2F) return 0;
        *largeur = 1 + (o[21] | ((o[22] & 0x3F) << 8));
        *hauteur = 1 + ((o[22] >> 6) | (o[23] << 2) | ((o[24] & 0x0F) << 10));
    } else if (fourcc(o + 12, "VP8 ")) {
        if (o[23] != 0x9D || o[24] != 0x01 || o[25] != 0x2A) return 0;
        *largeur = (o[26] | (o[27] << 8)) & 0x3FFF;
        *hauteur = (o[28] | (o[29] << 8)) & 0x3FFF;
    } else {
        return 0;
    }
    return *largeur > 0 && *hauteur > 0;
}

/* ---- le lecteur booléen (RFC 6386, 7) ---- */

struct Booleen {
    const unsigned char *p, *fin;
    unsigned valeur, etendue;
    int bits;
};

static void bool_ouvrir(struct Booleen *b, const unsigned char *p, unsigned long n)
{
    b->valeur = 0;
    b->p = p + n;
    if (n >= 2) {
        b->valeur = ((unsigned)p[0] << 8) | p[1];
        b->p = p + 2;
    }
    b->fin = p + n;
    b->etendue = 255;
    b->bits = 0;
}

static int bool_lire(struct Booleen *b, int prob)
{
    unsigned partage = 1 + (((b->etendue - 1) * (unsigned)prob) >> 8), seuil = partage << 8;
    int r;
    if (b->valeur >= seuil) {
        r = 1;
        b->etendue -= partage;
        b->valeur -= seuil;
    } else {
        r = 0;
        b->etendue = partage;
    }
    while (b->etendue < 128) {
        b->valeur <<= 1;
        b->etendue <<= 1;
        if (++b->bits == 8) {
            b->bits = 0;
            if (b->p < b->fin) b->valeur |= *b->p++;
        }
    }
    return r;
}

static int bool_nombre(struct Booleen *b, int bits)
{
    int z = 0;
    while (bits--) z = (z << 1) | bool_lire(b, 128);
    return z;
}

/* Un nombre signé précédé d'un bit de présence (0 sans). */
static int bool_peut_etre(struct Booleen *b, int bits)
{
    int z;
    if (!bool_lire(b, 128)) return 0;
    z = bool_nombre(b, bits);
    return bool_lire(b, 128) ? -z : z;
}

static int bool_arbre(struct Booleen *b, const signed char *arbre, const unsigned char *probs)
{
    int i = 0;
    while ((i = arbre[i + bool_lire(b, probs[i >> 1])]) > 0) {}
    return -i;
}

/* ---- les modes ---- */

enum { M_DC, M_V, M_H, M_TM, M_B };                       /* 16 × 16 (et 8 × 8 pour la couleur) */
enum { B_DC, B_TM, B_VE, B_HE, B_LD, B_RD, B_VR, B_VL, B_HD, B_HU };   /* 4 × 4 */

static const signed char arbre_y_cle[8] = {-M_B, 2, 4, 6, -M_DC, -M_V, -M_H, -M_TM};
static const signed char arbre_uv[6] = {-M_DC, 2, -M_V, 4, -M_H, -M_TM};
static const signed char arbre_b[18] = {-B_DC, 2, -B_TM, 4, -B_VE, 6, 8, 12, -B_HE, 10, -B_RD, -B_VR, -B_LD, 14,
                                        -B_VL, 16, -B_HD, -B_HU};
static const unsigned char probs_y_cle[4] = {145, 156, 163, 128};
static const unsigned char probs_uv_cle[3] = {142, 114, 183};
static const unsigned char mode_b_de_y[4] = {B_DC, B_VE, B_HE, B_TM};   /* le mode 4 × 4 que vaut un mode 16 × 16 */

/* ---- le décodeur ---- */

#define PARTITIONS 8

struct Mb {                                  /* ce que le filtre de boucle doit savoir d'un macrobloc */
    unsigned char segment, b_pred, coefs;
};

struct Vp8 {
    int largeur, hauteur, mbl, mbh;
    struct Booleen tete, part[PARTITIONS];
    int nb_part;
    /* segments, filtre, quantification */
    int seg_actif, seg_carte, seg_absolu;
    int seg_q[4], seg_f[4];
    unsigned char seg_probs[3];
    int filtre_simple, filtre_niveau, nettete, deltas, delta_ref0, delta_mode0;
    short dq[4][3][2];                       /* par segment : Y1, Y2, UV ; composante continue, autres */
    unsigned char probs[4][8][3][11];
    int saut_actif, saut_prob;
    /* plans (avec bordure) */
    unsigned char *y, *u, *v;
    int pas_y, pas_uv;
    /* contextes */
    unsigned char *haut_b;                   /* modes 4 × 4 du bas des macroblocs du dessus : 4 par colonne */
    unsigned char gauche_b[4];
    unsigned char *haut_nz;                  /* coefficients non nuls du dessus : 9 par colonne */
    unsigned char gauche_nz[9];
    struct Mb *mb[2];                        /* les rangées courante et précédente, pour le filtre */
};

static void quantif(struct Vp8 *d, int q_index, int d_y1dc, int d_y2dc, int d_y2ac, int d_uvdc, int d_uvac)
{
    int s;
    for (s = 0; s < 4; s++) {
        int q = q_index, x;
        if (d->seg_actif) q = d->seg_absolu ? d->seg_q[s] : q + d->seg_q[s];
#define Q(n) ((n) < 0 ? 0 : (n) > 127 ? 127 : (n))
        d->dq[s][0][0] = vp8_quant_dc[Q(q + d_y1dc)];
        d->dq[s][0][1] = vp8_quant_ac[Q(q)];
        d->dq[s][1][0] = (short)(vp8_quant_dc[Q(q + d_y2dc)] * 2);
        x = vp8_quant_ac[Q(q + d_y2ac)] * 155 / 100;
        d->dq[s][1][1] = (short)(x < 8 ? 8 : x);
        x = vp8_quant_dc[Q(q + d_uvdc)];
        d->dq[s][2][0] = (short)(x > 132 ? 132 : x);
        d->dq[s][2][1] = vp8_quant_ac[Q(q + d_uvac)];
#undef Q
    }
}

/* L'en-tête de l'image clé et de la première partition (RFC 6386, 9 et 19.2). */
static int entete_vp8(struct Vp8 *d, const unsigned char *v, unsigned long n)
{
    unsigned long etiquette, p0, reste;
    int i, j, k, l, q_index, d_y1dc, d_y2dc, d_y2ac, d_uvdc, d_uvac;
    const unsigned char *parts;
    if (n < 10) return JPEG_ABIME;
    etiquette = le24(v);
    if (etiquette & 1) return JPEG_ABIME;                /* pas une image clé */
    if (((etiquette >> 1) & 7) > 3) return JPEG_NON_PRIS;
    p0 = etiquette >> 5;
    d->largeur = (v[6] | (v[7] << 8)) & 0x3FFF;
    d->hauteur = (v[8] | (v[9] << 8)) & 0x3FFF;
    d->mbl = (d->largeur + 15) / 16;
    d->mbh = (d->hauteur + 15) / 16;
    if (p0 > n - 10) return JPEG_ABIME;
    bool_ouvrir(&d->tete, v + 10, p0);
    bool_nombre(&d->tete, 2);                            /* espace de couleurs et bornage : sans effet ici */
    d->seg_actif = bool_lire(&d->tete, 128);
    d->seg_carte = 0;
    for (i = 0; i < 4; i++) d->seg_q[i] = d->seg_f[i] = 0;
    for (i = 0; i < 3; i++) d->seg_probs[i] = 255;
    d->seg_absolu = 0;
    if (d->seg_actif) {
        int maj_donnees;
        d->seg_carte = bool_lire(&d->tete, 128);
        maj_donnees = bool_lire(&d->tete, 128);
        if (maj_donnees) {
            d->seg_absolu = bool_lire(&d->tete, 128);
            for (i = 0; i < 4; i++) d->seg_q[i] = bool_peut_etre(&d->tete, 7);
            for (i = 0; i < 4; i++) d->seg_f[i] = bool_peut_etre(&d->tete, 6);
        }
        if (d->seg_carte)
            for (i = 0; i < 3; i++) d->seg_probs[i] = (unsigned char)(bool_lire(&d->tete, 128) ? bool_nombre(&d->tete, 8) : 255);
    }
    d->filtre_simple = bool_lire(&d->tete, 128);
    d->filtre_niveau = bool_nombre(&d->tete, 6);
    d->nettete = bool_nombre(&d->tete, 3);
    d->deltas = bool_lire(&d->tete, 128);
    d->delta_ref0 = d->delta_mode0 = 0;
    if (d->deltas && bool_lire(&d->tete, 128)) {
        int ref[4], mode[4];
        for (i = 0; i < 4; i++) ref[i] = bool_peut_etre(&d->tete, 6);
        for (i = 0; i < 4; i++) mode[i] = bool_peut_etre(&d->tete, 6);
        d->delta_ref0 = ref[0];                          /* image clé : la référence « image courante », */
        d->delta_mode0 = mode[0];                        /* et le mode 4 × 4 */
    }
    d->nb_part = 1 << bool_nombre(&d->tete, 2);
    parts = v + 10 + p0;
    reste = n - 10 - p0;
    if (reste < 3UL * (unsigned long)(d->nb_part - 1)) return JPEG_ABIME;
    {
        const unsigned char *t = parts, *donnees = parts + 3 * (d->nb_part - 1);
        unsigned long dispo = reste - 3UL * (unsigned long)(d->nb_part - 1);
        for (i = 0; i < d->nb_part; i++) {
            unsigned long taille = i < d->nb_part - 1 ? le24(t + 3 * i) : dispo;
            if (taille > dispo) taille = dispo;          /* tronqué : la suite manque, lue comme des zéros */
            bool_ouvrir(&d->part[i], donnees, taille);
            donnees += taille;
            dispo -= taille;
        }
    }
    q_index = bool_nombre(&d->tete, 7);
    d_y1dc = bool_peut_etre(&d->tete, 4);
    d_y2dc = bool_peut_etre(&d->tete, 4);
    d_y2ac = bool_peut_etre(&d->tete, 4);
    d_uvdc = bool_peut_etre(&d->tete, 4);
    d_uvac = bool_peut_etre(&d->tete, 4);
    quantif(d, q_index, d_y1dc, d_y2dc, d_y2ac, d_uvdc, d_uvac);
    bool_lire(&d->tete, 128);                            /* refresh_entropy_probs : sans effet sur une image */
    for (i = 0; i < 4; i++)
        for (j = 0; j < 8; j++)
            for (k = 0; k < 3; k++)
                for (l = 0; l < 11; l++)
                    d->probs[i][j][k][l] = bool_lire(&d->tete, vp8_maj_coefs[i][j][k][l])
                                           ? (unsigned char)bool_nombre(&d->tete, 8) : vp8_coefs_defaut[i][j][k][l];
    d->saut_actif = bool_lire(&d->tete, 128);
    d->saut_prob = d->saut_actif ? bool_nombre(&d->tete, 8) : 0;
    return JPEG_OK;
}

/* ---- les coefficients (RFC 6386, 13) ---- */

static const unsigned char bande[16] = {0, 1, 2, 3, 6, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 7};
static const unsigned char zigzag4[16] = {0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15};
static const unsigned char cat3[] = {173, 148, 140, 0};
static const unsigned char cat4[] = {176, 155, 140, 135, 0};
static const unsigned char cat5[] = {180, 157, 141, 134, 130, 0};
static const unsigned char cat6[] = {254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129, 0};

/* Un bloc de 16 coefficients, de la position c à la fin (ou à la fin de bloc), déquantifiés en ordre naturel.
   Rend 1 s'il a lu au moins un jeton avant la fin de bloc. */
static int bloc_coefs(struct Booleen *b, const unsigned char (*p)[3][11], int ctx, int c, const short *dq, short *sortie)
{
    const unsigned char *pr = p[bande[c]][ctx];
    if (!bool_lire(b, pr[0])) return 0;
    for (;;) {
        int v, ctx2;
        while (!bool_lire(b, pr[1])) {                   /* un zéro : pas de fin de bloc à lire ensuite */
            if (++c == 16) return 1;
            pr = p[bande[c]][0];
        }
        if (!bool_lire(b, pr[2])) {
            v = 1;
            ctx2 = 1;
        } else {
            if (!bool_lire(b, pr[3])) {
                v = !bool_lire(b, pr[4]) ? 2 : 3 + bool_lire(b, pr[5]);
            } else if (!bool_lire(b, pr[6])) {
                if (!bool_lire(b, pr[7])) {
                    v = 5 + bool_lire(b, 159);
                } else {
                    v = 7 + 2 * bool_lire(b, 165);
                    v += bool_lire(b, 145);
                }
            } else {
                const unsigned char *t;
                int e = 0;
                if (!bool_lire(b, pr[8])) {
                    if (!bool_lire(b, pr[9])) t = cat3, v = 11;
                    else t = cat4, v = 19;
                } else if (!bool_lire(b, pr[10])) {
                    t = cat5, v = 35;
                } else {
                    t = cat6, v = 67;
                }
                while (*t) e = 2 * e + bool_lire(b, *t++);
                v += e;
            }
            ctx2 = 2;
        }
        sortie[zigzag4[c]] = (short)((bool_lire(b, 128) ? -v : v) * dq[c > 0]);
        if (++c == 16) return 1;
        pr = p[bande[c]][ctx2];
        if (!bool_lire(b, pr[0])) return 1;
    }
}

/* Les 25 blocs d'un macrobloc (16 Y, 4 U, 4 V, et Y2 sans le mode 4 × 4). Rend 1 si l'un a des coefficients. */
static int mb_coefs(struct Vp8 *d, struct Booleen *b, unsigned char *haut, int b_pred, int seg, short *coefs)
{
    unsigned char *gauche = d->gauche_nz;
    int nz = 0, i, debut = 0, type = 3;
    for (i = 0; i < 25 * 16; i++) coefs[i] = 0;
    if (!b_pred) {
        int t = bloc_coefs(b, d->probs[1], gauche[8] + haut[8], 0, d->dq[seg][1], coefs + 24 * 16);
        gauche[8] = haut[8] = (unsigned char)t;
        nz |= t;
        debut = 1;
        type = 0;
    }
    for (i = 0; i < 16; i++) {
        int x = i & 3, y = i >> 2;
        int t = bloc_coefs(b, d->probs[type], gauche[y] + haut[x], debut, d->dq[seg][0], coefs + 16 * i);
        gauche[y] = haut[x] = (unsigned char)t;
        nz |= t;
    }
    for (i = 16; i < 24; i++) {
        int j = i < 20 ? 4 : 6, x = j + (i & 1), y = j + ((i - (i < 20 ? 16 : 20)) >> 1);
        int t = bloc_coefs(b, d->probs[2], gauche[y] + haut[x], 0, d->dq[seg][2], coefs + 16 * i);
        gauche[y] = haut[x] = (unsigned char)t;
        nz |= t;
    }
    return nz;
}

/* ---- transformées inverses (RFC 6386, 14) ---- */

static void walsh(const short *e, short *s)
{
    int i, t[16];
    for (i = 0; i < 4; i++) {
        int a1 = e[i] + e[12 + i], b1 = e[4 + i] + e[8 + i], c1 = e[4 + i] - e[8 + i], d1 = e[i] - e[12 + i];
        t[i] = a1 + b1;
        t[4 + i] = c1 + d1;
        t[8 + i] = a1 - b1;
        t[12 + i] = d1 - c1;
    }
    for (i = 0; i < 4; i++) {
        const int *r = t + 4 * i;
        int a1 = r[0] + r[3], b1 = r[1] + r[2], c1 = r[1] - r[2], d1 = r[0] - r[3];
        s[4 * i] = (short)((a1 + b1 + 3) >> 3);
        s[4 * i + 1] = (short)((c1 + d1 + 3) >> 3);
        s[4 * i + 2] = (short)((a1 - b1 + 3) >> 3);
        s[4 * i + 3] = (short)((d1 - c1 + 3) >> 3);
    }
}

#define MULT1(x) ((x) + (((x) * 20091) >> 16))           /* × cos(π/8)·√2 */
#define MULT2(x) (((x) * 35468) >> 16)                   /* × sin(π/8)·√2 */

/* La DCT inverse d'un bloc, ajoutée à la prédiction déjà en place (pas : celui du plan). */
static void idct_ajouter(const short *c, unsigned char *o, int pas)
{
    int i, t[16];
    int seul_dc = 1;
    for (i = 1; i < 16; i++)
        if (c[i]) {
            seul_dc = 0;
            break;
        }
    if (seul_dc) {
        int dc = (c[0] + 4) >> 3, x, y;
        if (!dc) return;
        for (y = 0; y < 4; y++, o += pas)
            for (x = 0; x < 4; x++) o[x] = borne8(o[x] + dc);
        return;
    }
    for (i = 0; i < 4; i++) {                            /* colonnes */
        int a1 = c[i] + c[8 + i], b1 = c[i] - c[8 + i];
        int c1 = MULT2(c[4 + i]) - MULT1(c[12 + i]), d1 = MULT1(c[4 + i]) + MULT2(c[12 + i]);
        t[i] = a1 + d1;
        t[12 + i] = a1 - d1;
        t[4 + i] = b1 + c1;
        t[8 + i] = b1 - c1;
    }
    for (i = 0; i < 4; i++, o += pas) {                  /* rangées */
        const int *r = t + 4 * i;
        int a1 = r[0] + r[2], b1 = r[0] - r[2];
        int c1 = MULT2(r[1]) - MULT1(r[3]), d1 = MULT1(r[1]) + MULT2(r[3]);
        o[0] = borne8(o[0] + ((a1 + d1 + 4) >> 3));
        o[3] = borne8(o[3] + ((a1 - d1 + 4) >> 3));
        o[1] = borne8(o[1] + ((b1 + c1 + 4) >> 3));
        o[2] = borne8(o[2] + ((b1 - c1 + 4) >> 3));
    }
}

/* ---- prédiction (RFC 6386, 12) ---- */

static void pred_dc(unsigned char *p, int pas, int n)
{
    int i, j, s = 0, dc, decalage = n == 16 ? 5 : n == 8 ? 4 : 3;
    for (i = 0; i < n; i++) s += p[i * pas - 1] + p[i - pas];
    dc = (s + (1 << (decalage - 1))) >> decalage;
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++) p[i * pas + j] = (unsigned char)dc;
}

static void pred_v(unsigned char *p, int pas, int n)
{
    int i, j;
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++) p[i * pas + j] = p[j - pas];
}

static void pred_h(unsigned char *p, int pas, int n)
{
    int i, j;
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++) p[i * pas + j] = p[i * pas - 1];
}

static void pred_tm(unsigned char *p, int pas, int n)
{
    int i, j, coin = p[-pas - 1];
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++) p[i * pas + j] = borne8(p[i * pas - 1] + p[j - pas] - coin);
}

static void pred_16(unsigned char *p, int pas, int mode, int n)
{
    if (mode == M_DC) pred_dc(p, pas, n);
    else if (mode == M_V) pred_v(p, pas, n);
    else if (mode == M_H) pred_h(p, pas, n);
    else pred_tm(p, pas, n);
}

#define A(i) p[(i) - pas]                                /* au-dessus (A(-1) : le coin, A(4..7) : à droite) */
#define L(i) p[(i) * pas - 1]                            /* à gauche */
#define P(x, y) p[(y) * pas + (x)]
#define M3(a, b, c) (((a) + 2 * (b) + (c) + 2) >> 2)
#define M2(a, b) (((a) + (b) + 1) >> 1)

static void pred_4(unsigned char *p, int pas, int mode)
{
    int x, y;
    switch (mode) {
    case B_DC:
        pred_dc(p, pas, 4);
        break;
    case B_TM:
        pred_tm(p, pas, 4);
        break;
    case B_VE:
        for (x = 0; x < 4; x++) {
            int v = M3(A(x - 1), A(x), A(x + 1));
            for (y = 0; y < 4; y++) P(x, y) = (unsigned char)v;
        }
        break;
    case B_HE: {
        int e[4];
        e[0] = M3(A(-1), L(0), L(1));
        e[1] = M3(L(0), L(1), L(2));
        e[2] = M3(L(1), L(2), L(3));
        e[3] = M3(L(2), L(3), L(3));
        for (y = 0; y < 4; y++)
            for (x = 0; x < 4; x++) P(x, y) = (unsigned char)e[y];
        break;
    }
    case B_LD:
        for (y = 0; y < 4; y++)
            for (x = 0; x < 4; x++) {
                int k = x + y;
                P(x, y) = (unsigned char)(k < 6 ? M3(A(k), A(k + 1), A(k + 2)) : M3(A(6), A(7), A(7)));
            }
        break;
    case B_RD: {
        int e[9];                                        /* L3 L2 L1 L0 coin A0 A1 A2 A3, lissés */
        int b[9] = {L(3), L(2), L(1), L(0), A(-1), A(0), A(1), A(2), A(3)};
        for (x = 1; x < 8; x++) e[x] = M3(b[x - 1], b[x], b[x + 1]);
        for (y = 0; y < 4; y++)
            for (x = 0; x < 4; x++) P(x, y) = (unsigned char)e[4 + x - y];
        break;
    }
    case B_VR:
        P(0, 0) = P(1, 2) = (unsigned char)M2(A(-1), A(0));
        P(1, 0) = P(2, 2) = (unsigned char)M2(A(0), A(1));
        P(2, 0) = P(3, 2) = (unsigned char)M2(A(1), A(2));
        P(3, 0) = (unsigned char)M2(A(2), A(3));
        P(0, 1) = P(1, 3) = (unsigned char)M3(L(0), A(-1), A(0));
        P(1, 1) = P(2, 3) = (unsigned char)M3(A(-1), A(0), A(1));
        P(2, 1) = P(3, 3) = (unsigned char)M3(A(0), A(1), A(2));
        P(3, 1) = (unsigned char)M3(A(1), A(2), A(3));
        P(0, 2) = (unsigned char)M3(L(1), L(0), A(-1));
        P(0, 3) = (unsigned char)M3(L(2), L(1), L(0));
        break;
    case B_VL:
        P(0, 0) = (unsigned char)M2(A(0), A(1));
        P(1, 0) = P(0, 2) = (unsigned char)M2(A(1), A(2));
        P(2, 0) = P(1, 2) = (unsigned char)M2(A(2), A(3));
        P(3, 0) = P(2, 2) = (unsigned char)M2(A(3), A(4));
        P(0, 1) = (unsigned char)M3(A(0), A(1), A(2));
        P(1, 1) = P(0, 3) = (unsigned char)M3(A(1), A(2), A(3));
        P(2, 1) = P(1, 3) = (unsigned char)M3(A(2), A(3), A(4));
        P(3, 1) = P(2, 3) = (unsigned char)M3(A(3), A(4), A(5));
        P(3, 2) = (unsigned char)M3(A(4), A(5), A(6));
        P(3, 3) = (unsigned char)M3(A(5), A(6), A(7));
        break;
    case B_HD:
        P(0, 0) = P(2, 1) = (unsigned char)M2(L(0), A(-1));
        P(1, 0) = P(3, 1) = (unsigned char)M3(L(0), A(-1), A(0));
        P(2, 0) = (unsigned char)M3(A(-1), A(0), A(1));
        P(3, 0) = (unsigned char)M3(A(0), A(1), A(2));
        P(0, 1) = P(2, 2) = (unsigned char)M2(L(1), L(0));
        P(1, 1) = P(3, 2) = (unsigned char)M3(L(1), L(0), A(-1));
        P(0, 2) = P(2, 3) = (unsigned char)M2(L(2), L(1));
        P(1, 2) = P(3, 3) = (unsigned char)M3(L(2), L(1), L(0));
        P(0, 3) = (unsigned char)M2(L(3), L(2));
        P(1, 3) = (unsigned char)M3(L(3), L(2), L(1));
        break;
    default:                                             /* B_HU */
        P(0, 0) = (unsigned char)M2(L(0), L(1));
        P(1, 0) = (unsigned char)M3(L(0), L(1), L(2));
        P(2, 0) = P(0, 1) = (unsigned char)M2(L(1), L(2));
        P(3, 0) = P(1, 1) = (unsigned char)M3(L(1), L(2), L(3));
        P(2, 1) = P(0, 2) = (unsigned char)M2(L(2), L(3));
        P(3, 1) = P(1, 2) = (unsigned char)M3(L(2), L(3), L(3));
        P(2, 2) = P(3, 2) = P(0, 3) = P(1, 3) = P(2, 3) = P(3, 3) = (unsigned char)L(3);
        break;
    }
}
#undef A
#undef L
#undef P
#undef M3
#undef M2

/* Les pixels hors de l'image (dixie, fixup_left et fixup_above) : 129 à gauche, 127 au-dessus ; pour le mode DC,
   la rangée du dessus recopiée à gauche (ou la colonne de gauche au-dessus) quand elle existe, ce qui rend la
   moyenne des seuls bords présents. */
static void bord_gauche(unsigned char *p, int n, int pas, int rangee, int mode)
{
    int i;
    if (mode == M_DC && rangee) {
        for (i = 0; i < n; i++) p[i * pas - 1] = p[i - pas];
    } else {
        for (i = -1; i < n; i++) p[i * pas - 1] = 129;
    }
}

static void bord_haut(unsigned char *p, int n, int pas, int colonne, int mode)
{
    int i;
    if (mode == M_DC && colonne) {
        for (i = 0; i < n; i++) p[i - pas] = p[i * pas - 1];
    } else {
        for (i = -1; i < n; i++) p[i - pas] = 127;
    }
    for (i = 0; i < 4; i++) p[n + i - pas] = 127;        /* au-dessus à droite, pour les modes 4 × 4 */
}

static void reconstruire(struct Vp8 *d, int rangee, int col, int y_mode, int uv_mode, const unsigned char *modes4,
                         short *coefs)
{
    unsigned char *py = d->y + (long)rangee * 16 * d->pas_y + col * 16;
    unsigned char *pu = d->u + (long)rangee * 8 * d->pas_uv + col * 8;
    unsigned char *pv = d->v + (long)rangee * 8 * d->pas_uv + col * 8;
    int i;
    if (col == 0) {
        bord_gauche(py, 16, d->pas_y, rangee, y_mode);
        bord_gauche(pu, 8, d->pas_uv, rangee, uv_mode);
        bord_gauche(pv, 8, d->pas_uv, rangee, uv_mode);
        if (rangee == 0) py[-d->pas_y - 1] = 127;
    }
    if (rangee == 0) {
        bord_haut(py, 16, d->pas_y, col, y_mode);
        bord_haut(pu, 8, d->pas_uv, col, uv_mode);
        bord_haut(pv, 8, d->pas_uv, col, uv_mode);
    }
    if (y_mode == M_B) {
        int k;
        unsigned char *ar = py + 16 - d->pas_y;          /* au-dessus à droite du bloc 3, aussi pour 7, 11 et 15 */
        for (k = 0; k < 4; k++) ar[4 * d->pas_y + k] = ar[8 * d->pas_y + k] = ar[12 * d->pas_y + k] = ar[k];
        for (i = 0; i < 16; i++) {
            unsigned char *b = py + (i >> 2) * 4 * d->pas_y + (i & 3) * 4;
            pred_4(b, d->pas_y, modes4[i]);
            idct_ajouter(coefs + 16 * i, b, d->pas_y);
        }
    } else {
        short dc[16];
        pred_16(py, d->pas_y, y_mode, 16);
        walsh(coefs + 24 * 16, dc);
        for (i = 0; i < 16; i++) {
            coefs[16 * i] = dc[i];
            idct_ajouter(coefs + 16 * i, py + (i >> 2) * 4 * d->pas_y + (i & 3) * 4, d->pas_y);
        }
    }
    pred_16(pu, d->pas_uv, uv_mode, 8);
    pred_16(pv, d->pas_uv, uv_mode, 8);
    for (i = 0; i < 4; i++) {
        idct_ajouter(coefs + 16 * (16 + i), pu + (i >> 1) * 4 * d->pas_uv + (i & 1) * 4, d->pas_uv);
        idct_ajouter(coefs + 16 * (20 + i), pv + (i >> 1) * 4 * d->pas_uv + (i & 1) * 4, d->pas_uv);
    }
    if (col == d->mbl - 1) {                             /* au-dessus à droite du dernier macrobloc, rangée suivante */
        unsigned char *der = py + 15 * d->pas_y;
        for (i = 16; i < 20; i++) der[i] = der[15];
    }
}

/* ---- le filtre de boucle (RFC 6386, 15) ---- */

#define ABS(x) ((x) < 0 ? -(x) : (x))
static int s8(int x) { return x < -128 ? -128 : x > 127 ? 127 : x; }

static int seuil_simple(const unsigned char *p, int pas, int limite)
{
    return ABS(p[-pas] - p[0]) * 2 + (ABS(p[-2 * pas] - p[pas]) >> 1) <= limite;
}

static int seuil_normal(const unsigned char *p, int pas, int e, int i)
{
    int p3 = p[-4 * pas], p2 = p[-3 * pas], p1 = p[-2 * pas], p0 = p[-pas];
    int q0 = p[0], q1 = p[pas], q2 = p[2 * pas], q3 = p[3 * pas];
    return seuil_simple(p, pas, 2 * e + i) && ABS(p3 - p2) <= i && ABS(p2 - p1) <= i && ABS(p1 - p0) <= i &&
           ABS(q3 - q2) <= i && ABS(q2 - q1) <= i && ABS(q1 - q0) <= i;
}

static int variance(const unsigned char *p, int pas, int seuil)
{
    return ABS(p[-2 * pas] - p[-pas]) > seuil || ABS(p[pas] - p[0]) > seuil;
}

static void filtre_commun(unsigned char *p, int pas, int externes)
{
    int p1 = p[-2 * pas], p0 = p[-pas], q0 = p[0], q1 = p[pas], a, f1, f2;
    a = 3 * (q0 - p0);
    if (externes) a += s8(p1 - q1);
    a = s8(a);
    f1 = (a + 4 > 127 ? 127 : a + 4) >> 3;
    f2 = (a + 3 > 127 ? 127 : a + 3) >> 3;
    p[-pas] = borne8(p0 + f2);
    p[0] = borne8(q0 - f1);
    if (!externes) {
        a = (f1 + 1) >> 1;
        p[-2 * pas] = borne8(p1 + a);
        p[pas] = borne8(q1 - a);
    }
}

static void filtre_bord_mb(unsigned char *p, int pas)
{
    int p2 = p[-3 * pas], p1 = p[-2 * pas], p0 = p[-pas], q0 = p[0], q1 = p[pas], q2 = p[2 * pas], w, a;
    w = s8(s8(p1 - q1) + 3 * (q0 - p0));
    a = (27 * w + 63) >> 7;
    p[-pas] = borne8(p0 + a);
    p[0] = borne8(q0 - a);
    a = (18 * w + 63) >> 7;
    p[-2 * pas] = borne8(p1 + a);
    p[pas] = borne8(q1 - a);
    a = (9 * w + 63) >> 7;
    p[-3 * pas] = borne8(p2 + a);
    p[2 * pas] = borne8(q2 - a);
}

/* Un bord de n pixels : pas entre les deux côtés du bord, avance d'un pixel du bord au suivant. */
static void bord_mb(unsigned char *p, int pas, int avance, int n, int e, int i, int hev)
{
    for (; n--; p += avance)
        if (seuil_normal(p, pas, e, i)) {
            if (variance(p, pas, hev)) filtre_commun(p, pas, 1);
            else filtre_bord_mb(p, pas);
        }
}

static void bord_sous(unsigned char *p, int pas, int avance, int n, int e, int i, int hev)
{
    for (; n--; p += avance)
        if (seuil_normal(p, pas, e, i)) filtre_commun(p, pas, variance(p, pas, hev));
}

static void bord_simple(unsigned char *p, int pas, int avance, int limite)
{
    int n;
    for (n = 0; n < 16; n++, p += avance)
        if (seuil_simple(p, pas, limite)) filtre_commun(p, pas, 1);
}

static void filtrer_rangee(struct Vp8 *d, int rangee)
{
    const struct Mb *mb = d->mb[rangee & 1];
    int col;
    for (col = 0; col < d->mbl; col++) {
        const struct Mb *m = &mb[col];
        int niveau = d->filtre_niveau, interieur, hev, k, sous = m->coefs || m->b_pred;
        unsigned char *py = d->y + (long)rangee * 16 * d->pas_y + col * 16;
        unsigned char *pu = d->u + (long)rangee * 8 * d->pas_uv + col * 8;
        unsigned char *pv = d->v + (long)rangee * 8 * d->pas_uv + col * 8;
        if (d->seg_actif) niveau = d->seg_absolu ? d->seg_f[m->segment] : niveau + d->seg_f[m->segment];
        niveau = niveau < 0 ? 0 : niveau > 63 ? 63 : niveau;
        if (d->deltas) {
            niveau += d->delta_ref0;
            if (m->b_pred) niveau += d->delta_mode0;
            niveau = niveau < 0 ? 0 : niveau > 63 ? 63 : niveau;
        }
        if (!niveau) continue;
        interieur = niveau;
        if (d->nettete) {
            interieur >>= d->nettete > 4 ? 2 : 1;
            if (interieur > 9 - d->nettete) interieur = 9 - d->nettete;
        }
        if (interieur < 1) interieur = 1;
        hev = niveau >= 40 ? 2 : niveau >= 15 ? 1 : 0;
        if (d->filtre_simple) {
            int lim_mb = (niveau + 2) * 2 + interieur, lim_b = niveau * 2 + interieur;
            if (col) bord_simple(py, 1, d->pas_y, lim_mb);
            if (sous)
                for (k = 4; k < 16; k += 4) bord_simple(py + k, 1, d->pas_y, lim_b);
            if (rangee) bord_simple(py, d->pas_y, 1, lim_mb);
            if (sous)
                for (k = 4; k < 16; k += 4) bord_simple(py + k * d->pas_y, d->pas_y, 1, lim_b);
            continue;
        }
        if (col) {
            bord_mb(py, 1, d->pas_y, 16, niveau + 2, interieur, hev);
            bord_mb(pu, 1, d->pas_uv, 8, niveau + 2, interieur, hev);
            bord_mb(pv, 1, d->pas_uv, 8, niveau + 2, interieur, hev);
        }
        if (sous) {
            for (k = 4; k < 16; k += 4) bord_sous(py + k, 1, d->pas_y, 16, niveau, interieur, hev);
            bord_sous(pu + 4, 1, d->pas_uv, 8, niveau, interieur, hev);
            bord_sous(pv + 4, 1, d->pas_uv, 8, niveau, interieur, hev);
        }
        if (rangee) {
            bord_mb(py, d->pas_y, 1, 16, niveau + 2, interieur, hev);
            bord_mb(pu, d->pas_uv, 1, 8, niveau + 2, interieur, hev);
            bord_mb(pv, d->pas_uv, 1, 8, niveau + 2, interieur, hev);
        }
        if (sous) {
            for (k = 4; k < 16; k += 4) bord_sous(py + k * d->pas_y, d->pas_y, 1, 16, niveau, interieur, hev);
            bord_sous(pu + 4 * d->pas_uv, d->pas_uv, 1, 8, niveau, interieur, hev);
            bord_sous(pv + 4 * d->pas_uv, d->pas_uv, 1, 8, niveau, interieur, hev);
        }
    }
}

/* ---- l'image entière ---- */

/* Les octets de travail de VP8, plans et contextes (sans la sortie). */
static unsigned long travail_vp8(int largeur, int hauteur)
{
    unsigned long mbl = (unsigned long)(largeur + 15) / 16, mbh = (unsigned long)(hauteur + 15) / 16;
    unsigned long pas_y = mbl * 16 + 5, pas_uv = mbl * 8 + 5;
    return arrondi(sizeof(struct Vp8)) + arrondi(pas_y * (mbh * 16 + 1)) + 2 * arrondi(pas_uv * (mbh * 8 + 1)) +
           arrondi(mbl * 4) + arrondi(mbl * 9) + 2 * arrondi(mbl * sizeof(struct Mb)) + arrondi(25 * 16 * sizeof(short));
}

/* Rendre une ligne RVBA : vers rvba (essais), ou fondue sur fond vers ligne(). */
struct Rendu {
    const unsigned char *fond;
    JpegLigne ligne;
    void *ctx;
    unsigned char *rvba, *tampon;
    int largeur, ecran;                                  /* pour un écran à palette : en voies, sans lissage */
};

static int decoder_vp8(const unsigned char *v, unsigned long n, unsigned char *zone, unsigned long taille,
                       const struct Rendu *rd, struct Vp8 **sortie)
{
    struct Vp8 *d = (struct Vp8 *)zone;
    unsigned char *z = zone + arrondi(sizeof(struct Vp8));
    short *coefs;
    int r, rangee, col, i;
    if (taille < arrondi(sizeof(struct Vp8))) return JPEG_TRAVAIL;
    if ((r = entete_vp8(d, v, n)) != JPEG_OK) return r;
    if (travail_vp8(d->largeur, d->hauteur) > taille) return JPEG_TRAVAIL;
    if (rd->ecran) d->filtre_niveau = 0;
    d->pas_y = d->mbl * 16 + 5;
    d->pas_uv = d->mbl * 8 + 5;
    d->y = z + d->pas_y + 1;                             /* une rangée et une colonne de bordure */
    z += arrondi((unsigned long)d->pas_y * (d->mbh * 16 + 1));
    d->u = z + d->pas_uv + 1;
    z += arrondi((unsigned long)d->pas_uv * (d->mbh * 8 + 1));
    d->v = z + d->pas_uv + 1;
    z += arrondi((unsigned long)d->pas_uv * (d->mbh * 8 + 1));
    d->haut_b = z;
    z += arrondi((unsigned long)d->mbl * 4);
    d->haut_nz = z;
    z += arrondi((unsigned long)d->mbl * 9);
    d->mb[0] = (struct Mb *)z;
    z += arrondi((unsigned long)d->mbl * sizeof(struct Mb));
    d->mb[1] = (struct Mb *)z;
    z += arrondi((unsigned long)d->mbl * sizeof(struct Mb));
    coefs = (short *)z;
    for (i = 0; i < d->mbl * 4; i++) d->haut_b[i] = B_DC;
    for (i = 0; i < d->mbl * 9; i++) d->haut_nz[i] = 0;
    for (rangee = 0; rangee < d->mbh; rangee++) {
        struct Booleen *part = &d->part[rangee & (d->nb_part - 1)];
        struct Mb *mbr = d->mb[rangee & 1];
        if (rd->ecran && rd->ligne(rd->ctx, -1, 0, 0)) return JPEG_ARRETE;
        for (i = 0; i < 4; i++) d->gauche_b[i] = B_DC;
        for (i = 0; i < 9; i++) d->gauche_nz[i] = 0;
        for (col = 0; col < d->mbl; col++) {
            unsigned char modes4[16], *haut_b = d->haut_b + col * 4, *haut_nz = d->haut_nz + col * 9;
            int seg = 0, saut = 0, y_mode, uv_mode, nz = 0;
            if (d->seg_carte)
                seg = bool_lire(&d->tete, d->seg_probs[0]) ? 2 + bool_lire(&d->tete, d->seg_probs[2])
                                                          : bool_lire(&d->tete, d->seg_probs[1]);
            if (d->saut_actif) saut = bool_lire(&d->tete, d->saut_prob);
            y_mode = bool_arbre(&d->tete, arbre_y_cle, probs_y_cle);
            if (y_mode == M_B) {
                for (i = 0; i < 16; i++) {
                    int a = i < 4 ? haut_b[i] : modes4[i - 4], g = (i & 3) ? modes4[i - 1] : d->gauche_b[i >> 2];
                    modes4[i] = (unsigned char)bool_arbre(&d->tete, arbre_b, vp8_modes4_cle[a][g]);
                }
            } else {
                for (i = 0; i < 16; i++) modes4[i] = mode_b_de_y[y_mode];
            }
            for (i = 0; i < 4; i++) {
                haut_b[i] = modes4[12 + i];
                d->gauche_b[i] = modes4[4 * i + 3];
            }
            uv_mode = bool_arbre(&d->tete, arbre_uv, probs_uv_cle);
            if (saut) {
                for (i = 0; i < 25 * 16; i++) coefs[i] = 0;
                for (i = 0; i < 8; i++) d->gauche_nz[i] = haut_nz[i] = 0;
                if (y_mode != M_B) d->gauche_nz[8] = haut_nz[8] = 0;
            } else {
                nz = mb_coefs(d, part, haut_nz, y_mode == M_B, seg, coefs);
            }
            mbr[col].segment = (unsigned char)seg;
            mbr[col].b_pred = y_mode == M_B;
            mbr[col].coefs = (unsigned char)nz;
            reconstruire(d, rangee, col, y_mode, uv_mode, modes4, coefs);
        }
        if (d->filtre_niveau && rangee) filtrer_rangee(d, rangee - 1);
    }
    if (d->filtre_niveau) filtrer_rangee(d, d->mbh - 1);
    *sortie = d;
    return JPEG_OK;
}

/* ---- YUV vers RVB, comme libwebp (src/dsp/yuv.h et upsampling.c) ---- */

static int clip_yuv(int v)
{
    return (v & ~16383) == 0 ? v >> 6 : v < 0 ? 0 : 255;
}

static void yuv_rvb(int y, int u, int v, unsigned char *o)
{
    int yy = (y * 19077) >> 8;
    o[0] = (unsigned char)clip_yuv(yy + ((v * 26149) >> 8) - 14234);
    o[1] = (unsigned char)clip_yuv(yy - ((u * 6419) >> 8) - ((v * 13320) >> 8) + 8708);
    o[2] = (unsigned char)clip_yuv(yy + ((u * 33050) >> 8) - 17685);
}

/* Deux lignes de sortie (la seconde peut manquer) à partir de deux rangées de couleur : « fancy upsampling ». */
static void interpoler(const unsigned char *ly0, const unsigned char *ly1, const unsigned char *u0,
                       const unsigned char *v0, const unsigned char *u1, const unsigned char *v1, unsigned char *o0,
                       unsigned char *o1, int largeur)
{
    int x, dernier = (largeur - 1) >> 1;
    unsigned long tl = u0[0] | ((unsigned long)v0[0] << 16), l = u1[0] | ((unsigned long)v1[0] << 16), uv;
    uv = (3 * tl + l + 0x00020002UL) >> 2;
    yuv_rvb(ly0[0], (int)(uv & 0xFF), (int)(uv >> 16), o0);
    if (ly1) {
        uv = (3 * l + tl + 0x00020002UL) >> 2;
        yuv_rvb(ly1[0], (int)(uv & 0xFF), (int)(uv >> 16), o1);
    }
    for (x = 1; x <= dernier; x++) {
        unsigned long t = u0[x] | ((unsigned long)v0[x] << 16), c = u1[x] | ((unsigned long)v1[x] << 16);
        unsigned long moy = tl + t + l + c + 0x00080008UL;
        unsigned long d12 = (moy + 2 * (t + l)) >> 3, d03 = (moy + 2 * (tl + c)) >> 3;
        uv = (d12 + tl) >> 1;
        yuv_rvb(ly0[2 * x - 1], (int)(uv & 0xFF), (int)((uv >> 16) & 0xFF), o0 + 3 * (2 * x - 1));
        uv = (d03 + t) >> 1;
        yuv_rvb(ly0[2 * x], (int)(uv & 0xFF), (int)((uv >> 16) & 0xFF), o0 + 3 * (2 * x));
        if (ly1) {
            uv = (d03 + l) >> 1;
            yuv_rvb(ly1[2 * x - 1], (int)(uv & 0xFF), (int)((uv >> 16) & 0xFF), o1 + 3 * (2 * x - 1));
            uv = (d12 + c) >> 1;
            yuv_rvb(ly1[2 * x], (int)(uv & 0xFF), (int)((uv >> 16) & 0xFF), o1 + 3 * (2 * x));
        }
        tl = t;
        l = c;
    }
    if (!(largeur & 1)) {
        uv = (3 * tl + l + 0x00020002UL) >> 2;
        yuv_rvb(ly0[largeur - 1], (int)(uv & 0xFF), (int)(uv >> 16), o0 + 3 * (largeur - 1));
        if (ly1) {
            uv = (3 * l + tl + 0x00020002UL) >> 2;
            yuv_rvb(ly1[largeur - 1], (int)(uv & 0xFF), (int)(uv >> 16), o1 + 3 * (largeur - 1));
        }
    }
}

/* ---- le canal alpha (RFC 9649, « ALPH ») ---- */

static int alpha_decoder(const struct Enveloppe *e, unsigned char *alpha, unsigned char *zone, unsigned long taille)
{
    const unsigned char *a = e->alph;
    int w = e->largeur, h = e->hauteur, filtre, x, y;
    unsigned long n = (unsigned long)w * h, k;
    if (e->n_alph < 1) return JPEG_ABIME;
    filtre = (a[0] >> 2) & 3;
    if ((a[0] & 3) == 0) {                               /* sans compression */
        if (e->n_alph - 1 < n) return JPEG_ABIME;
        for (k = 0; k < n; k++) alpha[k] = a[1 + k];
    } else if ((a[0] & 3) == 1) {                        /* VP8L : l'alpha est dans le vert */
        unsigned long *argb = (unsigned long *)zone;
        unsigned long besoin = arrondi(n * sizeof(unsigned long));
        int r;
        r = vp8l_decoder_vert(a + 1, e->n_alph - 1, w, h, alpha, zone, taille);
        if (r == VP8L_NON_PRIS) {                        /* un codeur inconnu : par des pixels entiers, si la place y est */
            if (besoin > taille) return JPEG_TRAVAIL;
            r = vp8l_decoder_brut(a + 1, e->n_alph - 1, w, h, argb, zone + besoin, taille - besoin);
            if (r == VP8L_OK) for (k = 0; k < n; k++) alpha[k] = (unsigned char)((argb[k] >> 8) & 0xFF);
        }
        if (r != VP8L_OK) return r == VP8L_TRAVAIL ? JPEG_TRAVAIL : r == VP8L_NON_PRIS ? JPEG_NON_PRIS : JPEG_ABIME;
    } else {
        return JPEG_NON_PRIS;
    }
    if (filtre)                                          /* le défiltrage : prédiction + différence, modulo 256 */
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                unsigned char *p = alpha + (long)y * w + x;
                int pred;
                if (!x && !y) pred = 0;
                else if (!y) pred = p[-1];               /* la première rangée : à gauche */
                else if (!x) pred = p[-w];               /* la première colonne : au-dessus */
                else if (filtre == 1) pred = p[-1];
                else if (filtre == 2) pred = p[-w];
                else pred = p[-1] + p[-w] - p[-w - 1], pred = pred < 0 ? 0 : pred > 255 ? 255 : pred;
                *p = (unsigned char)(*p + pred);
            }
    return JPEG_OK;
}

/* ---- l'interface ---- */

int webp_info(const unsigned char *o, unsigned long n, struct WebpInfo *info)
{
    struct Enveloppe e;
    int r = enveloppe(o, n, &e);
    unsigned long px;
    if (r != JPEG_OK) return r;
    info->largeur = e.largeur;
    info->hauteur = e.hauteur;
    info->alpha = e.alpha;
    px = (unsigned long)e.largeur * e.hauteur;
    if (e.sans_perte) {
        info->travail = arrondi(px * sizeof(unsigned long)) + vp8l_travail(e.largeur, e.hauteur) +
                        arrondi((unsigned long)e.largeur * 4);
    } else {
        info->travail = travail_vp8(e.largeur, e.hauteur) + 2 * arrondi((unsigned long)e.largeur * 3) +
                        arrondi((unsigned long)e.largeur * 4) + 3 * 256 * sizeof(unsigned);
        if (e.alpha) info->travail += arrondi(px) + vp8l_travail(e.largeur, e.hauteur);
    }
    return JPEG_OK;
}

/* ---- pour un écran à palette (S200) ---- */

/* Les tables de couleur.h, aux constantes de libwebp : 1,1644 Y ; 1,596 et 0,813 V ; 0,3918 et 2,0172 U, en 65536es. */
static void couleurs_ecran(unsigned *gris, unsigned *rouge, unsigned *bleu)
{
    int i;
    for (i = 0; i < 256; i++) {
        const long y = (76309L * (i - 16) + 32768) >> 16, x = i - 128;
        const long r = (104597L * x + 32768) >> 16, vr = (-53279L * x + 32768) >> 16, vb = (-25675L * x + 32768) >> 16;
        long b = (132201L * x + 32768) >> 16;
        b = b < -256 ? -256 : b > 255 ? 255 : b;
        gris[i] = PARTOUT(y < 0 ? 0 : y);
        rouge[i] = PARTOUT(256) + ((unsigned)r << 20) + ((unsigned)vr << 10);
        bleu[i] = ((unsigned)vb << 10) + (unsigned)b;
    }
}

/* n pixels en voies, d'opacités a, sur le fond. */
static void fondre_voies(unsigned *o, const unsigned char *a, int n, const unsigned char *fond)
{
    const unsigned f = VOIES(fond[0], fond[1], fond[2]);
    for (; n > 0; n--, o++) {
        const int k = *a++;
        if (k == 255) continue;
        if (!k) *o = f;
        else {
            unsigned v = 0;
            int d;
            for (d = 20; d >= 0; d -= 10) {
                const int fd = (int)(f >> d & 255);
                const unsigned x = (unsigned)((short)((int)(*o >> d & 255) - fd) * (short)k + 255 * fd + 128);
                v |= (x + (x >> 8)) >> 8 << d;
            }
            *o = v;
        }
    }
}

static int rendre(struct Rendu *r, int y, const unsigned char *rvb, const unsigned char *alpha)
{
    int x;
    if (r->rvba) {
        unsigned char *o = r->rvba + (long)y * r->largeur * 4;
        for (x = 0; x < r->largeur; x++) {
            o[4 * x] = rvb[3 * x];
            o[4 * x + 1] = rvb[3 * x + 1];
            o[4 * x + 2] = rvb[3 * x + 2];
            o[4 * x + 3] = alpha ? alpha[x] : 255;
        }
        return 0;
    }
    if (alpha) {
        unsigned char *t = r->tampon;
        for (x = 0; x < r->largeur * 3; x++) {
            unsigned a = alpha[x / 3], v = rvb[x] * a + r->fond[x % 3] * (255 - a) + 128;
            t[x] = (unsigned char)((v + (v >> 8)) >> 8);
        }
        rvb = t;
    }
    return r->ligne(r->ctx, y, rvb, r->largeur);
}

static int arreter(void *ctx) { const struct Rendu *rd = (const struct Rendu *)ctx; return rd->ligne(rd->ctx, -1, 0, 0); }
static int decoder(const unsigned char *o, unsigned long n, struct Rendu *rd, void *travail, unsigned long taille)
{
    struct Enveloppe e;
    struct WebpInfo info;
    unsigned char *zone = (unsigned char *)travail;
    int r, y, x;
    if ((r = enveloppe(o, n, &e)) != JPEG_OK || (r = webp_info(o, n, &info)) != JPEG_OK) return r;
    if (info.travail > taille) return JPEG_TRAVAIL;
    rd->largeur = e.largeur;
    if (e.sans_perte) {
        unsigned long px = (unsigned long)e.largeur * e.hauteur, *argb = (unsigned long *)zone;
        unsigned char *ligne = zone + arrondi(px * sizeof(unsigned long)), *alpha;
        unsigned char *reste = ligne + arrondi((unsigned long)e.largeur * 4);
        rd->tampon = ligne;
        alpha = ligne + e.largeur * 3;
        r = vp8l_decoder_arret(e.vp8, e.n_vp8, argb, reste, taille - (unsigned long)(reste - zone), rd->ecran ? arreter : 0, rd);
        if (r == VP8L_ARRETE) return JPEG_ARRETE;
        if (r != VP8L_OK) return r == VP8L_TRAVAIL ? JPEG_TRAVAIL : r == VP8L_NON_PRIS ? JPEG_NON_PRIS : JPEG_ABIME;
        for (y = 0; y < e.hauteur; y++) {             /* la ligne RVB, et l'alpha juste après elle */
            const unsigned long *s = argb + (long)y * e.largeur;
            if (rd->ecran) {
                unsigned *v = (unsigned *)(void *)ligne, f = VOIES(rd->fond[0], rd->fond[1], rd->fond[2]);
                for (x = e.largeur; x > 0; x--) {
                    const unsigned p = (unsigned)*s++, a = p >> 24;
                    *v = (p & 0xFF0000U) << 4 | (p & 0xFF00U) << 2 | (p & 0xFFU);
                    if (e.alpha && a != 255) {
                        const unsigned char un = (unsigned char)a;
                        if (a) fondre_voies(v, &un, 1, rd->fond);
                        else *v = f;
                    }
                    v++;
                }
                if (rd->ligne(rd->ctx, y, ligne, e.largeur)) return JPEG_ARRETE;
                continue;
            }
            for (x = 0; x < e.largeur; x++) {
                ligne[3 * x] = (unsigned char)((s[x] >> 16) & 0xFF);
                ligne[3 * x + 1] = (unsigned char)((s[x] >> 8) & 0xFF);
                ligne[3 * x + 2] = (unsigned char)(s[x] & 0xFF);
                alpha[x] = (unsigned char)((s[x] >> 24) & 0xFF);
            }
            if (rendre(rd, y, ligne, e.alpha ? alpha : 0)) return JPEG_ARRETE;   /* fondue en place */
        }
        return JPEG_OK;
    }
    {
        struct Vp8 *d;
        unsigned long tv = travail_vp8(e.largeur, e.hauteur), px = (unsigned long)e.largeur * e.hauteur;
        unsigned char *l0 = zone + tv, *l1 = l0 + arrondi((unsigned long)e.largeur * 3);
        unsigned char *tampon = l1 + arrondi((unsigned long)e.largeur * 3);
        unsigned char *alpha = 0, *apres = tampon + arrondi((unsigned long)e.largeur * 4);
        int etat = JPEG_OK, h;
        rd->tampon = tampon;
        if (e.alpha) {
            alpha = apres;
            apres += arrondi(px);
            r = alpha_decoder(&e, alpha, apres, taille - (unsigned long)(apres - zone));
            if (r == JPEG_TRAVAIL || r == JPEG_NON_PRIS) return r;
            if (r != JPEG_OK) {                          /* un alpha abîmé : l'image opaque, signalée abîmée */
                alpha = 0;
                etat = JPEG_ABIME;
            }
        }
        if ((r = decoder_vp8(e.vp8, e.n_vp8, zone, tv, rd, &d)) != JPEG_OK) return r;
        h = e.hauteur;
#define LY(k) (d->y + (long)(k) * d->pas_y)
#define LU(k) (d->u + (long)(k) * d->pas_uv)
#define LV(k) (d->v + (long)(k) * d->pas_uv)
#define LA(k) (alpha ? alpha + (long)(k) * e.largeur : 0)
        if (rd->ecran) {                                 /* l0 et l1 ensemble tiennent une ligne en voies */
            unsigned *const tables = (unsigned *)(void *)((unsigned char *)travail + info.travail - 3 * 256 * sizeof(unsigned)), *const v = (unsigned *)(void *)l0;
            const struct Couleurs t = {tables, tables + 256, tables + 512};
            const int cl = (e.largeur + 1) / 2, ch = (h + 1) / 2;
            couleurs_ecran(tables, tables + 256, tables + 512);
            for (y = 0; y < h; y++) {
                const int c = y >> 1, k = y & 1 ? c + 1 < ch ? c + 1 : c : c ? c - 1 : 0;   /* la rangée de couleur la plus proche, et l'autre */
                couleur_double(v, LY(y), &t, LU(c), LV(c), LU(k), LV(k), cl, e.largeur, 1);
                if (alpha) fondre_voies(v, LA(y), e.largeur, rd->fond);
                if (rd->ligne(rd->ctx, y, l0, e.largeur)) return JPEG_ARRETE;
            }
            return etat;
        }
        interpoler(LY(0), 0, LU(0), LV(0), LU(0), LV(0), l0, 0, e.largeur);
        if (rendre(rd, 0, l0, LA(0))) return JPEG_ARRETE;
        for (y = 1; y + 1 < h; y += 2) {
            interpoler(LY(y), LY(y + 1), LU((y - 1) / 2), LV((y - 1) / 2), LU((y + 1) / 2), LV((y + 1) / 2), l0, l1,
                       e.largeur);
            if (rendre(rd, y, l0, LA(y)) || rendre(rd, y + 1, l1, LA(y + 1))) return JPEG_ARRETE;
        }
        if (!(h & 1)) {
            interpoler(LY(h - 1), 0, LU((h - 1) / 2), LV((h - 1) / 2), LU((h - 1) / 2), LV((h - 1) / 2), l0, 0, e.largeur);
            if (rendre(rd, h - 1, l0, LA(h - 1))) return JPEG_ARRETE;
        }
#undef LY
#undef LU
#undef LV
#undef LA
        return etat;
    }
}

int webp_decoder(const unsigned char *o, unsigned long n, const unsigned char *fond, void *travail,
                 unsigned long taille, JpegLigne ligne, void *ctx)
{
    struct Rendu r;
    r.fond = fond;
    r.ligne = ligne;
    r.ctx = ctx;
    r.rvba = 0;
    r.ecran = 0;
    return decoder(o, n, &r, travail, taille);
}

int webp_decoder_ecran(const unsigned char *o, unsigned long n, const unsigned char *fond, void *travail,
                       unsigned long taille, JpegLigne ligne, void *ctx)
{
    struct Rendu r;
    r.fond = fond;
    r.ligne = ligne;
    r.ctx = ctx;
    r.rvba = 0;
    r.ecran = 1;
    return decoder(o, n, &r, travail, taille);
}

int webp_decoder_rvba(const unsigned char *o, unsigned long n, void *travail, unsigned long taille,
                      unsigned char *rvba)
{
    static const unsigned char noir[3] = {0, 0, 0};
    struct Rendu r;
    r.fond = noir;
    r.ligne = 0;
    r.ctx = 0;
    r.rvba = rvba;
    r.ecran = 0;
    return decoder(o, n, &r, travail, taille);
}
