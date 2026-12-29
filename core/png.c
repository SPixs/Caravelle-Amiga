/* png.c : le décodeur PNG (png.h). */
#include <string.h>
#include "png.h"
#include "inflate.h"

static const unsigned char adam7[7][4] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
                                          {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};

struct Png {
    struct Inflate z;
    const unsigned char *o;
    unsigned long n;
    int largeur, hauteur, profondeur, couleur, entrelace, canaux, bpp;
    unsigned palette[256];               /* 0xRRVVBB00, déjà fondue avec le fond selon tRNS */
    unsigned trns[3];                    /* tRNS gris (trns[0]) ou RVB, à la profondeur de l'image */
    int a_trns;
    unsigned char fond[3];
    unsigned long idat;                  /* le bloc qui suit le dernier IDAT donné à inflate */
    int passe, y, largeur_passe, hauteur_passe;
    unsigned long octets_rangee, rempli; /* octet de filtre compris ; ce qui est là d'une rangée en morceaux */
    unsigned char *tampons[2];           /* deux rangées à nous : octet de filtre, puis données sur un mot long */
    int libre;                           /* celui que la rangée d'avant n'occupe pas */
    const unsigned char *precedente;     /* la rangée d'avant, défiltrée : dans l'autre, ou encore dans la fenêtre du décompresseur */
    unsigned char *rvb, *image;
    JpegLigne ligne;
    LigneIndices indices;                /* NULL : l'image sort en RVB */
    void *ctx;
    int etat;                            /* 0 en cours, 1 fini, JPEG_ARRETE, JPEG_ABIME */
};

static unsigned long be32(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | p[3];
}

static unsigned long arrondi(unsigned long n) { return (n + 7) & ~7UL; }

static int type_bloc(const unsigned char *p, const char *t)
{
    return p[0] == (unsigned char)t[0] && p[1] == (unsigned char)t[1] && p[2] == (unsigned char)t[2] &&
           p[3] == (unsigned char)t[3];
}

int png_signature(const unsigned char *o, unsigned long n)
{
    return n >= 8 && o[0] == 0x89 && o[1] == 'P' && o[2] == 'N' && o[3] == 'G' && o[4] == 13 && o[5] == 10 &&
           o[6] == 26 && o[7] == 10;
}

static int canaux(int couleur) { return couleur == 2 ? 3 : couleur == 4 ? 2 : couleur == 6 ? 4 : 1; }

static unsigned long octets_rangee(long largeur, int couleur, int profondeur)
{
    return ((unsigned long)largeur * (unsigned long)canaux(couleur) * (unsigned long)profondeur + 7) / 8;
}

/* Un pixel : ses trois composantes en haut d'un mot de 32 bits. LIRE4 et ECRIRE3 s'accommodent de toute adresse ; ECRIRE3 peut écrire un octet de trop, que le pixel suivant recouvre. */
#define RVB(r, v, b) ((unsigned)(r) << 24 | (unsigned)(v) << 16 | (unsigned)(b) << 8)
#ifdef __mc68020__
typedef unsigned __attribute__((may_alias)) Long;
#define LIRE4(s) (*(const Long *)(s))
#define ECRIRE4(d, v) (*(Long *)(d) = (v))
#define ECRIRE3(d, v) ECRIRE4(d, v)
#else
#define LIRE4(s) (RVB((s)[0], (s)[1], (s)[2]) | (s)[3])
#define ECRIRE3(d, v) ((d)[0] = (unsigned char)((v) >> 24), (d)[1] = (unsigned char)((v) >> 16), (d)[2] = (unsigned char)((v) >> 8))
#define ECRIRE4(d, v) (ECRIRE3(d, v), (d)[3] = (unsigned char)(v))
#endif

/* Le pixel p, d'opacité a sur 255, sur le fond. */
static unsigned fondre(const struct Png *e, unsigned p, unsigned a)
{
    unsigned r = 0;
    int k;
    for (k = 0; k < 3; k++) {
        const int f = e->fond[k];
        const unsigned x = (unsigned)((short)((int)(p >> 24) - f) * (short)a + 255 * f + 128);   /* c a + f (255 - a), en un produit */
        r = r << 8 | (x + (x >> 8)) >> 8;
        p <<= 8;
    }
    return r << 8;
}

/* Les en-têtes jusqu'au premier IDAT : la taille, et, si e n'est pas NULL, la palette et tRNS. Rend la position
   du premier IDAT dans *idat. */
static int entetes(const unsigned char *o, unsigned long n, struct PngInfo *info, struct Png *e,
                   unsigned long *idat)
{
    unsigned long pos = 8, alpha_nb = 0;
    const unsigned char *alpha = 0;
    int vu_ihdr = 0, i;
    if (!png_signature(o, n)) return JPEG_ABIME;
    if (e) {
        for (i = 0; i < 256; i++) e->palette[i] = 0;
        e->a_trns = 0;
    }
    while (pos + 8 <= n) {
        unsigned long len = be32(o + pos), donnees = pos + 8;
        const unsigned char *t = o + pos + 4, *d = o + donnees;
        if (len > n - donnees && !type_bloc(t, "IDAT")) return JPEG_ABIME;
        if (!vu_ihdr) {                                   /* IHDR d'abord */
            if (!type_bloc(t, "IHDR") || len < 13) return JPEG_ABIME;
            info->largeur = (int)(be32(d) > 0x7FFF ? 0x7FFF : be32(d));
            info->hauteur = (int)(be32(d + 4) > 0x7FFF ? 0x7FFF : be32(d + 4));
            info->profondeur = d[8];
            info->couleur = d[9];
            info->entrelace = d[12];
            if (info->largeur <= 0 || info->hauteur <= 0 || d[10] || d[11] || d[12] > 1) return JPEG_ABIME;
            int p = d[8], c = d[9];
            int juste = (c == 0 && (p == 1 || p == 2 || p == 4 || p == 8 || p == 16)) ||
                        (c == 3 && (p == 1 || p == 2 || p == 4 || p == 8)) ||
                        ((c == 2 || c == 4 || c == 6) && (p == 8 || p == 16));
            if (!juste) return JPEG_ABIME;
            if (info->largeur > PNG_LARGEUR_MAX) return JPEG_NON_PRIS;
            vu_ihdr = 1;
        } else if (type_bloc(t, "PLTE")) {
            if (e)
                for (i = 0; i < 256 && (unsigned long)(3 * i + 2) < len; i++) e->palette[i] = RVB(d[3 * i], d[3 * i + 1], d[3 * i + 2]);
        } else if (type_bloc(t, "tRNS")) {
            if (e && info->couleur == 3) {
                alpha = d;
                alpha_nb = len;
            } else if (e && info->couleur == 0 && len >= 2) {
                e->trns[0] = (unsigned)((d[0] << 8) | d[1]);
                e->a_trns = 1;
            } else if (e && info->couleur == 2 && len >= 6) {
                for (i = 0; i < 3; i++) e->trns[i] = (unsigned)((d[2 * i] << 8) | d[2 * i + 1]);
                e->a_trns = 1;
            }
        } else if (type_bloc(t, "IDAT")) {
            *idat = pos;
            if (e) {                                      /* la palette fondue avec le fond */
                for (i = 0; i < 256 && (unsigned long)i < alpha_nb; i++) e->palette[i] = fondre(e, e->palette[i], alpha[i]);
            }
            return JPEG_OK;
        } else if (type_bloc(t, "IEND")) {
            break;
        }
        pos = donnees + len + 4;
    }
    return JPEG_ABIME;                                    /* pas d'IDAT */
}

/* Les données d'un IDAT, bornées par la fin du fichier. */
static void donnees_idat(const unsigned char *o, unsigned long n, unsigned long pos, const unsigned char **debut,
                         const unsigned char **fin)
{
    unsigned long len = be32(o + pos), d = pos + 8;
    *debut = o + d;
    *fin = o + (len > n - d ? n : d + len);
}

static int suite_idat(void *ctx, const unsigned char **debut, const unsigned char **fin)
{
    struct Png *e = (struct Png *)ctx;
    unsigned long pos = e->idat;
    if (pos + 8 > e->n || !type_bloc(e->o + pos + 4, "IDAT")) return 0;
    donnees_idat(e->o, e->n, pos, debut, fin);
    unsigned long len = be32(e->o + pos);
    e->idat = len > e->n - pos - 8 ? e->n : pos + 12 + len;
    return 1;
}

int png_info(const unsigned char *o, unsigned long n, struct PngInfo *info)
{
    unsigned long idat = 0;
    int r = entetes(o, n, info, 0, &idat);
    if (r != JPEG_OK) return r;
    const unsigned char *d, *f;
    donnees_idat(o, n, idat, &d, &f);
    unsigned long fenetre = f - d >= 2 ? inflate_fenetre(d) : 32768;
    if (!fenetre) return JPEG_ABIME;
    unsigned long rangee = octets_rangee(info->largeur, info->couleur, info->profondeur) + 1;
    unsigned long image = 0;
    if (info->entrelace) {
        image = (unsigned long)info->largeur * (unsigned long)info->hauteur * 3;
        if (image > PNG_ENTRELACE_MAX) return JPEG_NON_PRIS;
    }
    info->travail = arrondi(sizeof(struct Png)) + arrondi(fenetre + INFLATE_MARGE) + 2 * arrondi(rangee + 3) +
                    arrondi((unsigned long)info->largeur * 3 + 1) + arrondi(image);
    return JPEG_OK;
}

/* La passe suivante (une seule sans entrelacement) ; 0 quand il n'y en a plus. */
static int passe_suivante(struct Png *e)
{
    for (;;) {
        long lp, hp;
        e->passe++;
        if (!e->entrelace) {
            if (e->passe > 0) return 0;
            lp = e->largeur;
            hp = e->hauteur;
        } else {
            if (e->passe >= 7) return 0;
            const unsigned char *a = adam7[e->passe];
            lp = e->largeur > a[0] ? (e->largeur - a[0] + a[2] - 1) / a[2] : 0;
            hp = e->hauteur > a[1] ? (e->hauteur - a[1] + a[3] - 1) / a[3] : 0;
            if (lp <= 0 || hp <= 0) continue;             /* une passe vide n'a aucune rangée */
        }
        e->largeur_passe = (int)lp;
        e->hauteur_passe = (int)hp;
        e->octets_rangee = octets_rangee(lp, e->couleur, e->profondeur) + 1;
        e->y = 0;
        e->rempli = 0;
        memset(e->tampons[0], 0, e->octets_rangee);
        e->precedente = e->tampons[0] + 1;
        e->libre = 1;
        return 1;
    }
}

/* Une rangée de n octets : s, défiltrée dans d (qui peut être s), d'après celle d'avant, p. L'octet « à gauche » est celui du même rang dans le pixel d'avant : il reste dans une variable. */
#define SUIVRE(bpp)                                                                                     \
    for (; i + (bpp) <= n; i += (bpp)) {                                                                \
        d[i] = a0 = (unsigned char)(a0 + s[i]);                                                         \
        if ((bpp) > 1) d[i + 1] = a1 = (unsigned char)(a1 + s[i + 1]);                                  \
        if ((bpp) > 2) d[i + 2] = a2 = (unsigned char)(a2 + s[i + 2]);                                  \
        if ((bpp) > 3) d[i + 3] = a3 = (unsigned char)(a3 + s[i + 3]);                                  \
    }
static int defiltrer(unsigned char *d, const unsigned char *s, const unsigned char *p, unsigned long n, int bpp, int filtre)
{
    unsigned long i = 0;
    int k;
    switch (filtre) {
    case 1: {
        unsigned char a0 = 0, a1 = 0, a2 = 0, a3 = 0;
        if (bpp == 1) SUIVRE(1)
        else if (bpp == 3) SUIVRE(3)
        else if (bpp == 4) SUIVRE(4)
        else {
            for (; i < (unsigned long)bpp && i < n; i++) d[i] = s[i];
            for (; i < n; i++) d[i] = (unsigned char)(s[i] + d[i - bpp]);
        }
        break;
    }
    case 2:                                              /* quatre additions d'octets à la fois */
        for (; i + 4 <= n; i += 4) {
            const unsigned a = LIRE4(s + i), b = LIRE4(p + i), v = ((a & 0x7F7F7F7FU) + (b & 0x7F7F7F7FU)) ^ ((a ^ b) & 0x80808080U);
            ECRIRE4(d + i, v);
        }
        for (; i < n; i++) d[i] = (unsigned char)(s[i] + p[i]);
        break;
    case 3:
        for (k = 0; k < bpp; k++) {
            unsigned a = 0;
            for (i = (unsigned long)k; i < n; i += (unsigned long)bpp) d[i] = (unsigned char)(a = (s[i] + ((a + p[i]) >> 1)) & 255);
        }
        break;
    case 4:
        for (k = 0; k < bpp; k++) {                      /* a à gauche, b au-dessus, c au-dessus à gauche : le plus proche de a + b - c */
            int a = 0, c = 0;
            for (i = (unsigned long)k; i < n; i += (unsigned long)bpp) {
                const int b = p[i];
                if (b != c) {                            /* b = c : c'est a */
                    int pa = b - c, pb = a - c, pc = pa + pb;
                    if (!pb) {
                        a = b;                           /* a = c : c'est b */
                    } else {
                        if (pa < 0) pa = -pa;
                        if (pb < 0) pb = -pb;
                        if (pc < 0) pc = -pc;
                        if (pa > pb || pa > pc) a = pb <= pc ? b : c;
                    }
                }
                a = (a + s[i]) & 255;
                d[i] = (unsigned char)a;
                c = b;
            }
        }
        break;
    default:
        return 0;
    }
    return 1;
}
#undef SUIVRE

/* Une rangée défiltrée (n pixels) en RVB 8 bits : dans e->rvb, ou où elle est si elle l'est déjà. */
static const unsigned char *convertir(const struct Png *e, const unsigned char *s, int n)
{
    int x, p = e->profondeur, trns = e->a_trns;
    unsigned char *d = e->rvb;
    const unsigned fond = RVB(e->fond[0], e->fond[1], e->fond[2]);
    const unsigned t0 = e->trns[0], t1 = e->trns[1], t2 = e->trns[2];
    const unsigned *pal = e->palette;
    if (p < 8) {                                          /* gris ou palette en 1, 2 ou 4 bits */
        unsigned masque = (1u << p) - 1, echelle = 255 / masque, bit = 0;
        int palette = e->couleur == 3;
        for (x = 0; x < n; x++, d += 3, bit += (unsigned)p) {
            unsigned v = (s[bit >> 3] >> (8 - p - (bit & 7))) & masque;
            v = palette ? pal[v] : trns && v == t0 ? fond : v * echelle * 0x01010100U;
            ECRIRE3(d, v);
        }
        return e->rvb;
    }
    int o = p == 16 ? 2 : 1;                              /* octets par échantillon ; le premier est le fort */
    switch (e->couleur) {
    case 0:
        for (x = 0; x < n; x++, s += o, d += 3) {
            unsigned brut = o == 2 ? (unsigned)((s[0] << 8) | s[1]) : s[0];
            if (trns && brut == t0) ECRIRE3(d, fond);
            else d[0] = d[1] = d[2] = s[0];
        }
        break;
    case 2:
        if (!trns && o == 1) return s;                   /* le cas courant */
        for (x = 0; x < n; x++, s += 3 * o, d += 3) {
            if (trns && (o == 2 ? (unsigned)((s[0] << 8) | s[1]) == t0 && (unsigned)((s[2] << 8) | s[3]) == t1 &&
                                      (unsigned)((s[4] << 8) | s[5]) == t2
                                : s[0] == t0 && s[1] == t1 && s[2] == t2)) {
                ECRIRE3(d, fond);
            } else {
                d[0] = s[0];
                d[1] = s[o];
                d[2] = s[2 * o];
            }
        }
        break;
    case 3:
        for (x = 0; x < n; x++, d += 3) ECRIRE3(d, pal[s[x]]);
        break;
    case 4:
        for (x = 0; x < n; x++, s += 2 * o, d += 3) {
            const unsigned a = s[o], v = a == 255 ? s[0] * 0x01010100U : a ? fondre(e, s[0] * 0x01010100U, a) : fond;
            ECRIRE3(d, v);
        }
        break;
    default:
        if (o == 1) {
            for (x = 0; x < n; x++, s += 4, d += 3) {
                unsigned v = LIRE4(s);
                const unsigned a = v & 255;
                if (a != 255) v = a ? fondre(e, v, a) : fond;
                ECRIRE3(d, v);
            }
            break;
        }
        for (x = 0; x < n; x++, s += 8, d += 3) {
            const unsigned a = s[6], v = RVB(s[0], s[2], s[4]);
            ECRIRE3(d, a == 255 ? v : a ? fondre(e, v, a) : fond);
        }
        break;
    }
    return e->rvb;
}

/* Les indices d'une rangée défiltrée, un par octet : dans e->rvb, ou où ils sont. */
static const unsigned char *un_octet_chacun(const struct Png *e, const unsigned char *s, int n)
{
    const unsigned p = (unsigned)e->profondeur, masque = (1U << p) - 1;
    unsigned char *d = e->rvb;
    unsigned v = 0;
    int bits = 0;
    if (p == 8) return s;
    for (; n > 0; n--) {
        if (!bits) v = *s++, bits = 8;
        bits -= (int)p;
        *d++ = (unsigned char)(v >> bits & masque);
    }
    return e->rvb;
}

/* Une rangée complète, son octet de filtre d'abord : défiltrée, convertie, puis envoyée (ou rangée dans l'image entrelacée). Rend non zéro
   pour arrêter la décompression. */
static int rangee(struct Png *e, const unsigned char *o)
{
    const unsigned char *r = o + 1, *s;
    if (o[0]) {
        unsigned char *d = e->tampons[e->libre] + 1;
        if (!defiltrer(d, o + 1, e->precedente, e->octets_rangee - 1, e->bpp, o[0])) {
            e->etat = JPEG_ABIME;
            return 1;
        }
        r = d;
    }
    if (o[0] || o == e->tampons[e->libre]) e->libre ^= 1;
    e->precedente = r;
    s = e->indices ? un_octet_chacun(e, r, e->largeur) : convertir(e, r, e->largeur_passe);
    if (!e->entrelace) {
        if (e->indices ? e->indices(e->ctx, e->y, s, e->palette, e->largeur) : e->ligne(e->ctx, e->y, s, e->largeur)) {
            e->etat = JPEG_ARRETE;
            return 1;
        }
    } else {
        const unsigned char *a = adam7[e->passe];
        unsigned char *d = e->image + ((unsigned long)(a[1] + e->y * a[3]) * e->largeur + a[0]) * 3;
        int x;
        for (x = 0; x < e->largeur_passe; x++, s += 3, d += 3 * a[2]) {
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
        }
    }
    if (++e->y >= e->hauteur_passe && !passe_suivante(e)) {
        e->etat = 1;
        return 1;
    }
    return 0;
}

/* Des octets de la fenêtre. Une rangée entière se lit où elle est ; un morceau attend la suite dans un tampon. */
static int recevoir(void *ctx, const unsigned char *o, unsigned long n)
{
    struct Png *e = (struct Png *)ctx;
    const unsigned char *const debut = o, *const fin = o + n;
    while (o < fin) {
        const unsigned long reste = e->octets_rangee - e->rempli, k = reste < (unsigned long)(fin - o) ? reste : (unsigned long)(fin - o);
        if (k == e->octets_rangee) {
            if (rangee(e, o)) return 1;
            o += k;
            continue;
        }
        if (!e->rempli && e->precedente >= debut && e->precedente < fin) {   /* deux tampons : la rangée d'avant dans l'un, ce morceau dans l'autre */
            memcpy(e->tampons[e->libre] + 1, e->precedente, e->octets_rangee - 1);
            e->precedente = e->tampons[e->libre] + 1;
            e->libre ^= 1;
        }
        memcpy(e->tampons[e->libre] + e->rempli, o, k);
        e->rempli += k;
        o += k;
        if (e->rempli < e->octets_rangee) break;
        e->rempli = 0;
        if (rangee(e, e->tampons[e->libre])) return 1;
    }
    if (e->precedente >= debut && e->precedente < fin) { /* la fenêtre va servir à autre chose */
        memcpy(e->tampons[e->libre] + 1, e->precedente, e->octets_rangee - 1);
        e->precedente = e->tampons[e->libre] + 1;
        e->libre ^= 1;
    }
    return 0;
}

int png_decoder(const unsigned char *o, unsigned long n, const unsigned char *fond, void *travail,
                unsigned long taille, JpegLigne ligne, void *ctx)
{
    return png_decoder_indices(o, n, fond, travail, taille, ligne, 0, ctx);
}

int png_decoder_indices(const unsigned char *o, unsigned long n, const unsigned char *fond, void *travail,
                        unsigned long taille, JpegLigne ligne, LigneIndices indices, void *ctx)
{
    struct PngInfo info;
    int r = png_info(o, n, &info), y, x;
    if (r != JPEG_OK) return r;
    if (info.travail > taille) return JPEG_TRAVAIL;
    unsigned char *z = (unsigned char *)travail;
    struct Png *e = (struct Png *)z;
    z += arrondi(sizeof(struct Png));
    e->o = o;
    e->n = n;
    e->fond[0] = fond[0];
    e->fond[1] = fond[1];
    e->fond[2] = fond[2];
    unsigned long idat = 0;
    entetes(o, n, &info, e, &idat);
    e->largeur = info.largeur;
    e->hauteur = info.hauteur;
    e->profondeur = info.profondeur;
    e->couleur = info.couleur;
    e->entrelace = info.entrelace;
    e->canaux = canaux(info.couleur);
    e->bpp = e->canaux * e->profondeur >= 8 ? e->canaux * e->profondeur / 8 : 1;
    const unsigned char *d, *f;
    donnees_idat(o, n, idat, &d, &f);
    unsigned long fenetre = f - d >= 2 ? inflate_fenetre(d) : 32768;
    unsigned char *fen = z;
    z += arrondi(fenetre + INFLATE_MARGE);
    unsigned long rang = octets_rangee(info.largeur, info.couleur, info.profondeur) + 1;
    e->tampons[0] = z + 3;
    z += arrondi(rang + 3);
    e->tampons[1] = z + 3;
    z += arrondi(rang + 3);
    e->rvb = z;
    z += arrondi((unsigned long)info.largeur * 3 + 1);
    e->image = info.entrelace ? z : 0;
    if (e->image)                                         /* ce qui ne sera pas décodé reste au fond */
        for (x = 0; x < info.largeur * info.hauteur; x++) {
            e->image[3 * x] = fond[0];
            e->image[3 * x + 1] = fond[1];
            e->image[3 * x + 2] = fond[2];
        }
    e->ligne = ligne;
    e->indices = (info.couleur == 3 || (info.couleur == 0 && info.profondeur <= 8)) && !info.entrelace ? indices : 0;
    if (e->indices && !info.couleur)                      /* des gris : une palette comme une autre */
        for (x = 0; x < 1 << info.profondeur; x++) {
            const unsigned g = (unsigned)x * (255U / ((1U << info.profondeur) - 1));
            e->palette[x] = e->a_trns && (unsigned)x == e->trns[0] ? RVB(fond[0], fond[1], fond[2]) : RVB(g, g, g);
        }
    e->ctx = ctx;
    e->etat = 0;
    e->passe = -1;
    passe_suivante(e);
    e->idat = (be32(o + idat) > n - idat - 8) ? n : idat + 12 + be32(o + idat);
    r = inflate_zlib(&e->z, d, f, suite_idat, e, fen, fenetre, recevoir, e);
    if (e->etat == JPEG_ARRETE) return JPEG_ARRETE;
    int abime = e->etat != 1;                             /* le flux a fini (ou s'est cassé) avant l'image */
    (void)r;
    if (e->entrelace) {
        for (y = 0; y < e->hauteur; y++)
            if (ligne(ctx, y, e->image + (unsigned long)y * e->largeur * 3, e->largeur)) return JPEG_ARRETE;
    } else if (abime) {                                   /* les rangées manquantes au fond */
        for (x = 0; x < e->largeur; x++) {
            e->rvb[3 * x] = fond[0];
            e->rvb[3 * x + 1] = fond[1];
            e->rvb[3 * x + 2] = fond[2];
        }
        for (y = e->passe == 0 ? e->y : e->hauteur; y < e->hauteur; y++)
            if (ligne(ctx, y, e->rvb, e->largeur)) return JPEG_ARRETE;
    }
    return abime ? JPEG_ABIME : JPEG_OK;
}
