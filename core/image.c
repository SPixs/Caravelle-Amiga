/* image.c : d'un fichier JPEG, PNG, GIF ou WebP à l'image affichée, en stylos ou en RVB24 (image.h). */
#include <string.h>
#include "image.h"
#include "echelle.h"
#include "gif.h"
#include "png.h"
#include "reduire.h"
#include "svg.h"
#include "webp.h"

static unsigned long arrondi(unsigned long n) { return (n + 7) & ~7UL; }

/* L'échelle la plus petite (8, 4, 2, puis 1) dont l'image décodée couvre encore la taille affichée. */
static int choisir(const struct JpegInfo *info, int largeur, int hauteur)
{
    int s;
    for (s = 8; s > 1; s /= 2)
        if ((info->largeur + s - 1) / s >= largeur && (info->hauteur + s - 1) / s >= hauteur) return s;
    return 1;
}

/* Pour un écran à palette, dont les points peuvent être plus hauts que larges : chaque dimension a la sienne. La zone de travail de choisir suffit toujours. */
static int moitie_de(int taille, int voulue)
{
    int s;
    for (s = 8; s > 1; s /= 2) if ((taille + s - 1) / s >= voulue) return s;
    return 1;
}
#define CHOISIR_ECRAN(info, l, h) JPEG_ECRAN(moitie_de((info)->largeur, l), moitie_de((info)->hauteur, h))

/* Pour un écran à palette, ces décodeurs-là rendent des voies (trame.h) ; les autres, du RVB ou des indices. */
#define EN_VOIES(format) ((format) == IMAGE_JPEG || (format) == IMAGE_WEBP)

/* Ce que rend le décodeur : une image de nl × nh pixels, réduite fx × fy fois, en sl × sh. */
struct Forme { int nl, nh, fx, fy, sl, sh; };
static struct Forme forme(int l, int h, int fx, int fy)
{
    const struct Forme f = {l, h, fx, fy, (l + fx - 1) / fx, (h + fy - 1) / fy};
    return f;
}

/* Les tampons entre lui et l'image affichée : en couleurs vraies, la réduction ; pour un écran à palette, la sienne, puis la trame. */
static unsigned long suite_vraies(int largeur)
{
    return arrondi(sizeof(struct Echelle)) + arrondi((unsigned long)largeur * 3 * sizeof(long)) + arrondi((unsigned long)largeur * 3) + arrondi((unsigned long)largeur * sizeof(short));
}
static unsigned long suite_ecran(const struct Forme *f, int largeur, int hauteur, int rvb)
{
    return arrondi(sizeof(struct Reduire)) + arrondi(sizeof(struct Trame)) + arrondi((unsigned long)largeur * sizeof(unsigned)) + (rvb ? 256 * sizeof(unsigned) : 0) + reduire_travail(f->nl, f->nh, f->fx, f->fy, f->sl, largeur, hauteur, rvb);
}

int image_format(const unsigned char *o, unsigned long n)
{
    if (n >= 3 && o[0] == 0xFF && o[1] == 0xD8 && o[2] == 0xFF) return IMAGE_JPEG;
    if (png_signature(o, n)) return IMAGE_PNG;
    if (gif_signature(o, n)) return IMAGE_GIF;
    if (webp_signature(o, n)) return IMAGE_WEBP;
    if (svg_signature(o, n)) return IMAGE_SVG;
    return IMAGE_INCONNU;
}

/* La taille à pleine échelle et le travail du décodeur (PNG, GIF et WebP). */
static int sans_echelle(const unsigned char *octets, unsigned long n, int format, int *l, int *h,
                        unsigned long *travail)
{
    int r;
    if (format == IMAGE_WEBP) {
        struct WebpInfo info;
        r = webp_info(octets, n, &info);
        *l = info.largeur;
        *h = info.hauteur;
        *travail = info.travail;
    } else if (format == IMAGE_PNG) {
        struct PngInfo info;
        r = png_info(octets, n, &info);
        *l = info.largeur;
        *h = info.hauteur;
        *travail = info.travail;
    } else {
        struct GifInfo info;
        r = gif_info(octets, n, &info);
        *l = info.largeur;
        *h = info.hauteur;
        *travail = info.travail;
    }
    return r;
}

static unsigned lire16(const unsigned char *o) { return ((unsigned)o[0] << 8) | o[1]; }

int image_dimensions(const unsigned char *o, unsigned long n, int *largeur, int *hauteur)
{
    unsigned long i;
    if (webp_signature(o, n)) return webp_dimensions(o, n, largeur, hauteur);   /* RC4 */
    if (n >= 10 && gif_signature(o, n)) {                 /* l'écran logique, petit-boutiste */
        *largeur = o[6] | (o[7] << 8);
        *hauteur = o[8] | (o[9] << 8);
        return *largeur > 0 && *hauteur > 0;
    }
    if (n >= 24 && png_signature(o, n)) {                 /* IHDR, le premier bloc */
        if (o[12] != 'I' || o[13] != 'H' || o[14] != 'D' || o[15] != 'R' || o[16] || o[17] || o[20] || o[21])
            return 0;
        *largeur = (int)lire16(o + 18);
        *hauteur = (int)lire16(o + 22);
        return *largeur > 0 && *hauteur > 0;
    }
    if (svg_signature(o, n)) return svg_dimensions(o, n, largeur, hauteur);   /* RF88 */
    if (n < 4 || o[0] != 0xFF || o[1] != 0xD8) return 0;
    for (i = 2; i + 4 <= n;) {                            /* les segments jusqu'au premier SOF */
        unsigned m;
        if (o[i] != 0xFF) return 0;
        while (i < n && o[i] == 0xFF) i++;               /* les octets de remplissage */
        if (i + 3 > n) return 0;
        m = o[i++];
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;   /* sans longueur */
        if (m == 0xD9 || m == 0xDA) return 0;            /* fin ou balayage avant tout SOF */
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            if (i + 7 > n) return 0;
            *hauteur = (int)lire16(o + i + 3);
            *largeur = (int)lire16(o + i + 5);
            return *largeur > 0 && *hauteur > 0;
        }
        i += lire16(o + i);                              /* la longueur compte ses deux octets */
    }
    return 0;
}

void image_cle(unsigned char *p, int transparente, unsigned char *fond)
{
    fond[2] ^= 1;
    p[0] = (unsigned char)transparente;
    p[1] = fond[0];
    p[2] = fond[1];
    p[3] = fond[2];
}

void image_opacite(unsigned char *rvb, const unsigned char *blanc, long pixels, unsigned char *opacite)
{
    for (; pixels > 0; pixels--, rvb += 3, blanc += 3) {
        int k, d = 255;
        for (k = 0; k < 3; k++) if (blanc[k] - rvb[k] < d) d = blanc[k] - rvb[k];
        if (d < 0) d = 0;
        d = 255 - d;
        *opacite++ = (unsigned char)d;
        if (d && d < 255) for (k = 0; k < 3; k++) {
            int v = rvb[k] * 255 / d;
            rvb[k] = (unsigned char)(v > 255 ? 255 : v);
        }
    }
}

int image_couvre(const struct ImageBandes *q, const unsigned long *sert)
{
    long k;
    for (k = 0; k < q->nb; k++) if (!q->b[k] && (!sert || image_sert(sert, k << q->dec, (k + 1) << q->dec))) return 0;
    return 1;
}

int image_transparente(const unsigned char *o, unsigned long n)
{
    unsigned long i;
    if (png_signature(o, n)) {                           /* RVBA, gris et alpha, ou un tRNS avant les données */
        if (n < 33) return 0;
        if (o[25] == 4 || o[25] == 6) return 2;
        for (i = 8; i + 8 <= n && !(o[i + 4] == 'I' && o[i + 5] == 'D');) {
            if (o[i + 4] == 't' && o[i + 5] == 'R') return 2;
            if (o[i] || o[i + 1]) return 0;
            i += 12 + (((unsigned long)o[i + 2] << 8) | o[i + 3]);
        }
        return 0;
    }
    if (gif_signature(o, n)) {                           /* l'extension de contrôle de la première image */
        i = 13 + (n > 10 && (o[10] & 0x80) ? 3UL << ((o[10] & 7) + 1) : 0);
        while (i + 8 <= n && o[i] == 0x21) {
            if (o[i + 1] == 0xF9) return o[i + 3] & 1;
            for (i += 2; i < n && o[i]; i += o[i] + 1UL) {}
            i++;
        }
        return 0;
    }
    if (svg_signature(o, n)) return 2;
    if (webp_signature(o, n) && n > 25) {
        if (o[12] == 'V' && o[15] == 'X') return o[20] & 0x10 ? 2 : 0;
        if (o[12] == 'V' && o[15] == 'L') return o[24] & 0x10 ? 2 : 0;
    }
    return 0;
}

void image_taille_html(int largeur, int hauteur, int attr_largeur, int attr_hauteur, int *l, int *h)
{
    *l = attr_largeur > 0 ? attr_largeur : largeur;
    *h = attr_hauteur > 0 ? attr_hauteur : hauteur;
    if (largeur <= 0 || hauteur <= 0) return;
    if (attr_largeur > 0 && attr_hauteur <= 0) *h = (int)(((long)hauteur * attr_largeur + largeur / 2) / largeur);
    if (attr_hauteur > 0 && attr_largeur <= 0) *l = (int)(((long)largeur * attr_hauteur + hauteur / 2) / hauteur);
    if (*l < 1) *l = 1;
    if (*h < 1) *h = 1;
}

unsigned long image_travail(const unsigned char *octets, unsigned long n, int largeur, int hauteur, int *erreur)
{
    int format = image_format(octets, n), r, l, h;
    unsigned long travail = 0, vraies, ecran;
    struct Forme f = {1, 1, 1, 1, 1, 1};
    if (largeur <= 0 || hauteur <= 0) {
        r = JPEG_ABIME;
    } else if (format == IMAGE_SVG) {
        if (erreur) *erreur = JPEG_OK;
        return svg_travail(largeur, hauteur);
    } else if (format == IMAGE_JPEG) {
        struct JpegInfo info;
        r = jpeg_info(octets, n, 1, &info);
        if (r == JPEG_OK) {
            f = forme(info.largeur, info.hauteur, moitie_de(info.largeur, largeur), moitie_de(info.hauteur, hauteur));
            r = jpeg_info(octets, n, choisir(&info, largeur, hauteur), &info);   /* autant que pour un écran à palette, ou plus */
        }
        travail = info.travail;
    } else if (format == IMAGE_PNG || format == IMAGE_GIF || format == IMAGE_WEBP) {
        r = sans_echelle(octets, n, format, &l, &h, &travail);
        if (r == JPEG_OK) f = forme(l, h, 1, 1);
    } else {
        r = JPEG_NON_PRIS;
    }
    if (erreur) *erreur = r;
    if (r != JPEG_OK) return 0;
    vraies = suite_vraies(largeur), ecran = suite_ecran(&f, largeur, hauteur, !EN_VOIES(format));
    return arrondi(travail) + (vraies > ecran ? vraies : ecran);
}

struct Chaine {
    struct Echelle *echelle;                              /* en couleurs vraies */
    struct Reduire *reduire;                              /* pour un écran à palette */
    struct Trame *trame;
    unsigned *couleurs;                                   /* celles d'une image à palette, en voies : 256, à la première ligne */
    unsigned char *stylos;
    int largeur, hauteur, rangee;
    ImageSuivi suivi;                                     /* NULL : personne */
    void *suivi_ctx;
    int arret;
};

static void suivre(struct Chaine *c, int y) { if (c->suivi && c->suivi(c->suivi_ctx, y)) c->arret = 1; }
static void sortie_vraies(void *ctx, int y, const unsigned char *rvb)   /* S81 : la ligne telle quelle */
{
    struct Chaine *c = (struct Chaine *)ctx;
    if (y >= c->hauteur || c->arret) return;
    memcpy(c->stylos + (long)y * c->rangee, rvb, (unsigned long)c->largeur * 3);
    suivre(c, y);
}
static void sortie_ecran(void *ctx, int y, const unsigned *voies)
{
    struct Chaine *c = (struct Chaine *)ctx;
    if (y >= c->hauteur || c->arret) return;
    trame_ligne(c->trame, voies, c->stylos + (long)y * c->rangee);
    suivre(c, y);
}

static int ligne_vraies(void *ctx, int y, const unsigned char *rvb, int largeur)
{
    struct Chaine *c = (struct Chaine *)ctx;
    (void)y;
    (void)largeur;
    echelle_ligne(c->echelle, rvb);
    return c->arret;
}
static int ligne_rvb(void *ctx, int y, const unsigned char *rvb, int largeur)
{
    struct Chaine *c = (struct Chaine *)ctx;
    (void)y;
    (void)largeur;
    reduire_rvb(c->reduire, rvb);
    return c->arret;
}
static int ligne_indices(void *ctx, int y, const unsigned char *indices, const unsigned *couleurs, int largeur)
{
    struct Chaine *c = (struct Chaine *)ctx;
    int i;
    (void)y;
    (void)largeur;
    if (c->couleurs[0] == ~0U) for (i = 0; i < 256; i++) c->couleurs[i] = VOIES(couleurs[i] >> 24, couleurs[i] >> 16 & 255, couleurs[i] >> 8 & 255);
    reduire_indices(c->reduire, indices, c->couleurs);
    return c->arret;
}
static int ligne_voies(void *ctx, int y, const unsigned char *voies, int largeur)   /* JPEG_ECRAN, webp_decoder_ecran */
{
    struct Chaine *c = (struct Chaine *)ctx;
    (void)largeur;
    if (y < 0) suivre(c, y);
    else reduire_voies(c->reduire, (const unsigned *)(const void *)voies);
    return c->arret;
}

int image_preparer(const unsigned char *octets, unsigned long n, int largeur, int hauteur, struct Palette *p,
                   void *travail, unsigned long taille, unsigned char *stylos, int rangee,
                   const unsigned char *fond)
{
    return image_preparer_suivie(octets, n, largeur, hauteur, p, travail, taille, stylos, rangee, fond, 0, 0);
}

int image_preparer_suivie(const unsigned char *octets, unsigned long n, int largeur, int hauteur, struct Palette *p,
                          void *travail, unsigned long taille, unsigned char *stylos, int rangee,
                          const unsigned char *fond, ImageSuivi suivi, void *ctx)
{
    int format = image_format(octets, n), r, s = 1, y, fini;
    unsigned long decodeur;
    struct Forme f;
    JpegLigne ligne;
    if (largeur <= 0 || hauteur <= 0) return JPEG_ABIME;
    if (format == IMAGE_SVG) {                           /* RF88 */
        if (p) return JPEG_NON_PRIS;
        if (svg_travail(largeur, hauteur) > taille) return JPEG_TRAVAIL;
        return svg_dessiner(octets, n, largeur, hauteur, fond, travail, stylos, rangee < largeur * 3 ? largeur * 3L : rangee) ? JPEG_OK : JPEG_ABIME;
    }
    if (format == IMAGE_JPEG) {
        struct JpegInfo info, reduite;
        if ((r = jpeg_info(octets, n, 1, &info)) != JPEG_OK) return r;
        s = p ? CHOISIR_ECRAN(&info, largeur, hauteur) : choisir(&info, largeur, hauteur);
        if ((r = jpeg_info(octets, n, s, &reduite)) != JPEG_OK) return r;
        f = forme(info.largeur, info.hauteur, JPEG_ECHELLE_X(s), JPEG_ECHELLE_Y(s));
        decodeur = reduite.travail;
    } else if (format == IMAGE_PNG || format == IMAGE_GIF || format == IMAGE_WEBP) {
        int l, h;
        if ((r = sans_echelle(octets, n, format, &l, &h, &decodeur)) != JPEG_OK) return r;
        f = forme(l, h, 1, 1);
    } else {
        return JPEG_NON_PRIS;
    }
    if (arrondi(decodeur) + (p ? suite_ecran(&f, largeur, hauteur, !EN_VOIES(format)) : suite_vraies(largeur)) > taille) return JPEG_TRAVAIL;
    unsigned char *z = (unsigned char *)travail + arrondi(decodeur);
    const int utiles = p ? largeur : largeur * 3;         /* sans palette : RVB24, trois octets par pixel (S81) */
    struct Chaine c = {0, 0, 0, 0, stylos, largeur, hauteur, rangee < utiles ? utiles : rangee, suivi, ctx, 0};
    if (p) {
        c.reduire = (struct Reduire *)(void *)z;
        z += arrondi(sizeof(struct Reduire));
        c.trame = (struct Trame *)(void *)z;
        z += arrondi(sizeof(struct Trame));
        trame_ouvrir(c.trame, p, largeur, (unsigned *)(void *)z);
        z += arrondi((unsigned long)largeur * sizeof(unsigned));
        if (!EN_VOIES(format)) {
            c.couleurs = (unsigned *)(void *)z;
            c.couleurs[0] = ~0U;
            z += 256 * sizeof(unsigned);
        }
        reduire_ouvrir(c.reduire, f.nl, f.nh, f.fx, f.fy, f.sl, f.sh, largeur, hauteur, !EN_VOIES(format), z, sortie_ecran, &c);
        ligne = EN_VOIES(format) ? ligne_voies : ligne_rvb;
    } else {
        long *sommes;
        unsigned char *moyenne;
        c.echelle = (struct Echelle *)(void *)z;
        z += arrondi(sizeof(struct Echelle));
        sommes = (long *)(void *)z;
        z += arrondi((unsigned long)largeur * 3 * sizeof(long));
        moyenne = z;
        z += arrondi((unsigned long)largeur * 3);
        echelle_ouvrir(c.echelle, f.sl, f.sh, largeur, hauteur, sommes, moyenne, (short *)(void *)z, sortie_vraies, &c);
        ligne = ligne_vraies;
    }
    if (format == IMAGE_JPEG) r = jpeg_decoder(octets, n, s, travail, decodeur, ligne, &c);
    else if (format == IMAGE_PNG) r = png_decoder_indices(octets, n, fond, travail, decodeur, ligne, p ? ligne_indices : 0, &c);
    else if (format == IMAGE_WEBP) r = (p ? webp_decoder_ecran : webp_decoder)(octets, n, fond, travail, decodeur, ligne, &c);
    else r = gif_decoder_indices(octets, n, fond, travail, decodeur, ligne, p ? ligne_indices : 0, &c);
    if (c.arret) return JPEG_ARRETE;
    fini = p ? c.reduire->y_arr : c.echelle->y_arr;
    if (fini < hauteur) {                                 /* une image tronquée : le reste en gris clair */
        const int gris = !p ? 192 : p->nb ? p->stylo[palette_proche(p, 192, 192, 192)] : 0;
        for (y = fini; y < hauteur; y++) {
            memset(stylos + (long)y * c.rangee, gris, (unsigned long)utiles);
            suivre(&c, y);
        }
    }
    return r;
}

/* --- à l'échelle de Chrome (S170) --- */

static struct Partie cadre_de(int l, int h, const struct Partie *k)
{
    struct Partie r;
    if (k && k->l > 0 && k->h > 0) return *k;
    r.l = l * 64;
    r.h = h * 64;
    r.x = r.y = 0;
    return r;
}

/* La taille décodée et le travail du décodeur ; l'échelle d'un JPEG dans *s. */
static int decodee(const unsigned char *octets, unsigned long n, int format, const struct Partie *k, int *nl, int *nh, int *l, int *h, int *s, unsigned long *travail, unsigned long *a_part)
{
    int r;
    *s = 1;
    if (a_part) *a_part = 0;
    if (format == IMAGE_JPEG) {
        struct JpegInfo info, reduite;
        if ((r = jpeg_info(octets, n, 1, &info)) != JPEG_OK) return r;
        *s = choisir(&info, (k->l + 63) / 64, (k->h + 63) / 64);
        if ((r = jpeg_info(octets, n, *s, &reduite)) != JPEG_OK) return r;
        *nl = info.largeur;
        *nh = info.hauteur;
        *l = (info.largeur + *s - 1) / *s;
        *h = (info.hauteur + *s - 1) / *s;
        *travail = reduite.travail - (a_part ? reduite.coefs : 0);
        if (a_part) *a_part = reduite.coefs;
        return r;
    }
    if (format != IMAGE_PNG && format != IMAGE_GIF && format != IMAGE_WEBP) return JPEG_NON_PRIS;
    r = sans_echelle(octets, n, format, l, h, travail);
    *nl = *l;
    *nh = *h;
    return r;
}

unsigned long image_travail_fin(const unsigned char *octets, unsigned long n, int largeur, int hauteur, const struct Partie *k0, int *erreur, unsigned long *a_part)
{
    struct Partie k = cadre_de(largeur, hauteur, k0);
    int format = image_format(octets, n), r, nl, nh, l, h, s;
    unsigned long travail = 0;
    if (a_part) *a_part = 0;
    if (largeur <= 0 || hauteur <= 0) r = JPEG_ABIME;
    else if (format == IMAGE_SVG) {
        int kl = (k.l + 32) / 64, kh = (k.h + 32) / 64;
        if (erreur) *erreur = JPEG_OK;
        if (PARTIE_ENTIERE(&k, largeur, hauteur)) return svg_travail(largeur, hauteur);
        return arrondi(svg_travail(kl, kh)) + (unsigned long)kl * 3 * (unsigned long)kh;
    } else r = decodee(octets, n, format, &k, &nl, &nh, &l, &h, &s, &travail, a_part);
    if (erreur) *erreur = r;
    return r == JPEG_OK ? arrondi(travail) + arrondi(sizeof(struct Fine)) + fine_travail(l, h, largeur, &k) : 0;
}

struct Fil { struct Fine *e; unsigned char *rvb; int largeur, hauteur; long rangee; };
static void sortie_fine(void *ctx, int y, const unsigned char *rvb)
{
    struct Fil *c = (struct Fil *)ctx;
    unsigned char *d;
    long k, n = (long)c->largeur * 3;
    if (y >= c->hauteur) return;
    d = image_ligne(c->rvb, c->rangee, y);
    if (d) for (k = 0; k < n; k++) d[k] = rvb[k];
}
static int ligne_fine(void *ctx, int y, const unsigned char *rvb, int largeur)
{
    (void)y;
    (void)largeur;
    fine_ligne(((struct Fil *)ctx)->e, rvb);
    return 0;
}

int image_preparer_fin(const unsigned char *octets, unsigned long n, int largeur, int hauteur, const struct Partie *k0, void *travail,
                       unsigned long taille, unsigned char *rvb, long rangee, const unsigned char *fond, struct Reserve *reserve)
{
    struct Partie k = cadre_de(largeur, hauteur, k0);
    int format = image_format(octets, n), r, nl, nh, sl, sh, s, y;
    unsigned long decodeur, part;
    struct Fil c;
    if (largeur <= 0 || hauteur <= 0) return JPEG_ABIME;
    if (image_travail_fin(octets, n, largeur, hauteur, &k, &r, reserve ? &part : 0) > taille) return JPEG_TRAVAIL;
    if (r != JPEG_OK) return r;
    if (format == IMAGE_SVG && rangee < 0) return JPEG_TRAVAIL;
    if (format == IMAGE_SVG) {
        int kl = (k.l + 32) / 64, kh = (k.h + 32) / 64, x, dx = (k.x + 32) / 64, dy = (k.y + 32) / 64;
        unsigned char *tout = (unsigned char *)travail + arrondi(svg_travail(kl, kh));
        if (PARTIE_ENTIERE(&k, largeur, hauteur)) return svg_dessiner(octets, n, largeur, hauteur, fond, travail, rvb, rangee) ? JPEG_OK : JPEG_ABIME;
        if (!svg_dessiner(octets, n, kl, kh, fond, travail, tout, kl * 3L)) return JPEG_ABIME;
        for (y = 0; y < hauteur; y++)
            for (x = 0; x < largeur; x++) {
                int u = x + dx < 0 ? 0 : x + dx >= kl ? kl - 1 : x + dx, v = y + dy < 0 ? 0 : y + dy >= kh ? kh - 1 : y + dy;
                for (s = 0; s < 3; s++) rvb[y * rangee + 3L * x + s] = tout[3L * ((long)v * kl + u) + s];
            }
        return JPEG_OK;
    }
    if ((r = decodee(octets, n, format, &k, &nl, &nh, &sl, &sh, &s, &decodeur, reserve ? &part : 0)) != JPEG_OK) return r;
    c.e = (struct Fine *)((unsigned char *)travail + arrondi(decodeur));
    c.rvb = rvb;
    c.largeur = largeur;
    c.hauteur = hauteur;
    c.rangee = rangee;
    fine_ouvrir(c.e, nl, nh, s, sl, sh, largeur, hauteur, &k, (unsigned char *)c.e + arrondi(sizeof(struct Fine)), sortie_fine, &c);
    if (format == IMAGE_JPEG) r = jpeg_decoder_reserve(octets, n, s, travail, decodeur, ligne_fine, &c, reserve);
    else if (format == IMAGE_PNG) r = png_decoder(octets, n, fond, travail, decodeur, ligne_fine, &c);
    else if (format == IMAGE_WEBP) r = webp_decoder(octets, n, fond, travail, decodeur, ligne_fine, &c);
    else r = gif_decoder(octets, n, fond, travail, decodeur, ligne_fine, &c);
    for (y = c.e->y_arr; y < hauteur; y++) {             /* tronquée : le reste en gris clair */
        unsigned char *q = image_ligne(rvb, rangee, y);
        for (s = 0; q && s < largeur * 3; s++) q[s] = 192;
    }
    return r;
}
