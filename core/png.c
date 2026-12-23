/* png.c : le décodeur PNG (png.h). */
#include "png.h"
#include "inflate.h"

static const unsigned char adam7[7][4] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
                                          {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};

struct Png {
    struct Inflate z;
    const unsigned char *o;
    unsigned long n;
    int largeur, hauteur, profondeur, couleur, entrelace, canaux, bpp;
    unsigned char palette[256][3];       /* déjà fondue avec le fond selon tRNS */
    unsigned trns[3];                    /* tRNS gris (trns[0]) ou RVB, à la profondeur de l'image */
    int a_trns;
    unsigned char fond[3];
    unsigned long idat;                  /* le bloc qui suit le dernier IDAT donné à inflate */
    int passe, y, largeur_passe, hauteur_passe;
    unsigned long octets_rangee, rempli; /* octet de filtre compris */
    unsigned char *courante, *precedente, *rvb, *image;
    JpegLigne ligne;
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
        for (i = 0; i < 256; i++) e->palette[i][0] = e->palette[i][1] = e->palette[i][2] = 0;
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
                for (i = 0; i < 256 && (unsigned long)(3 * i + 2) < len; i++) {
                    e->palette[i][0] = d[3 * i];
                    e->palette[i][1] = d[3 * i + 1];
                    e->palette[i][2] = d[3 * i + 2];
                }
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
                for (i = 0; i < 256; i++) {
                    unsigned a = (unsigned long)i < alpha_nb ? alpha[i] : 255, k;
                    for (k = 0; k < 3; k++) {
                        unsigned x = e->palette[i][k] * a + e->fond[k] * (255 - a) + 128;
                        e->palette[i][k] = (unsigned char)((x + (x >> 8)) >> 8);
                    }
                }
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
    info->travail = arrondi(sizeof(struct Png)) + arrondi(fenetre) + 2 * arrondi(rangee) +
                    arrondi((unsigned long)info->largeur * 3) + arrondi(image);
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
        unsigned long i;
        for (i = 0; i < e->octets_rangee; i++) e->precedente[i] = 0;
        return 1;
    }
}

static int defiltrer(unsigned char *r, const unsigned char *p, unsigned long n, int bpp, int filtre)
{
    unsigned long i;
    switch (filtre) {
    case 0:
        break;
    case 1:
        for (i = (unsigned long)bpp; i < n; i++) r[i] = (unsigned char)(r[i] + r[i - bpp]);
        break;
    case 2:
        for (i = 0; i < n; i++) r[i] = (unsigned char)(r[i] + p[i]);
        break;
    case 3:
        for (i = 0; i < (unsigned long)bpp && i < n; i++) r[i] = (unsigned char)(r[i] + (p[i] >> 1));
        for (; i < n; i++) r[i] = (unsigned char)(r[i] + ((r[i - bpp] + p[i]) >> 1));
        break;
    case 4:
        for (i = 0; i < (unsigned long)bpp && i < n; i++) r[i] = (unsigned char)(r[i] + p[i]);
        for (; i < n; i++) {
            int a = r[i - bpp], b = p[i], c = p[i - bpp];
            int pa = b - c, pb = a - c, pc;
            pc = pa + pb;
            if (pa < 0) pa = -pa;
            if (pb < 0) pb = -pb;
            if (pc < 0) pc = -pc;
            r[i] = (unsigned char)(r[i] + (pa <= pb && pa <= pc ? a : pb <= pc ? b : c));
        }
        break;
    default:
        return 0;
    }
    return 1;
}

static inline unsigned char fondre(unsigned c, unsigned f, unsigned a)
{
    unsigned x = c * a + f * (255 - a) + 128;
    return (unsigned char)((x + (x >> 8)) >> 8);
}

/* Une rangée défiltrée (n pixels) vers le RVB 8 bits. Les valeurs lues dans la structure sont copiées dans des
   variables locales : chaque octet écrit (unsigned char) obligerait sinon à les relire (sonde S22). */
static void convertir(const struct Png *e, const unsigned char *s, int n, unsigned char *d)
{
    int x, p = e->profondeur, trns = e->a_trns;
    const unsigned f0 = e->fond[0], f1 = e->fond[1], f2 = e->fond[2];
    const unsigned t0 = e->trns[0], t1 = e->trns[1], t2 = e->trns[2];
    const unsigned char(*pal)[3] = e->palette;
    if (p < 8) {                                          /* gris ou palette en 1, 2 ou 4 bits */
        unsigned masque = (1u << p) - 1, echelle = 255 / masque, bit = 0;
        int palette = e->couleur == 3;
        for (x = 0; x < n; x++, d += 3, bit += (unsigned)p) {
            unsigned v = (s[bit >> 3] >> (8 - p - (bit & 7))) & masque;
            if (palette) {
                d[0] = pal[v][0];
                d[1] = pal[v][1];
                d[2] = pal[v][2];
            } else if (trns && v == t0) {
                d[0] = (unsigned char)f0;
                d[1] = (unsigned char)f1;
                d[2] = (unsigned char)f2;
            } else {
                d[0] = d[1] = d[2] = (unsigned char)(v * echelle);
            }
        }
        return;
    }
    int o = p == 16 ? 2 : 1;                              /* octets par échantillon ; le premier est le fort */
    switch (e->couleur) {
    case 0:
        for (x = 0; x < n; x++, s += o, d += 3) {
            unsigned brut = o == 2 ? (unsigned)((s[0] << 8) | s[1]) : s[0];
            if (trns && brut == t0) {
                d[0] = (unsigned char)f0;
                d[1] = (unsigned char)f1;
                d[2] = (unsigned char)f2;
            } else {
                d[0] = d[1] = d[2] = s[0];
            }
        }
        break;
    case 2:
        if (!trns && o == 1) {                            /* le cas courant : une copie */
            for (x = 0; x < n; x++, s += 3, d += 3) {
                d[0] = s[0];
                d[1] = s[1];
                d[2] = s[2];
            }
            break;
        }
        for (x = 0; x < n; x++, s += 3 * o, d += 3) {
            if (trns && (o == 2 ? (unsigned)((s[0] << 8) | s[1]) == t0 && (unsigned)((s[2] << 8) | s[3]) == t1 &&
                                      (unsigned)((s[4] << 8) | s[5]) == t2
                                : s[0] == t0 && s[1] == t1 && s[2] == t2)) {
                d[0] = (unsigned char)f0;
                d[1] = (unsigned char)f1;
                d[2] = (unsigned char)f2;
            } else {
                d[0] = s[0];
                d[1] = s[o];
                d[2] = s[2 * o];
            }
        }
        break;
    case 3:
        for (x = 0; x < n; x++, d += 3) {
            const unsigned char *c = pal[s[x]];
            d[0] = c[0];
            d[1] = c[1];
            d[2] = c[2];
        }
        break;
    case 4:
        for (x = 0; x < n; x++, s += 2 * o, d += 3) {
            unsigned a = s[o];
            d[0] = fondre(s[0], f0, a);
            d[1] = fondre(s[0], f1, a);
            d[2] = fondre(s[0], f2, a);
        }
        break;
    default:
        for (x = 0; x < n; x++, s += 4 * o, d += 3) {
            unsigned a = s[3 * o];
            if (a == 255) {
                d[0] = s[0];
                d[1] = s[o];
                d[2] = s[2 * o];
            } else {
                d[0] = fondre(s[0], f0, a);
                d[1] = fondre(s[o], f1, a);
                d[2] = fondre(s[2 * o], f2, a);
            }
        }
        break;
    }
}

/* Une rangée complète : défiltrée, convertie, puis envoyée (ou rangée dans l'image entrelacée). Rend non zéro
   pour arrêter la décompression. */
static int rangee(struct Png *e)
{
    unsigned char *t;
    if (!defiltrer(e->courante + 1, e->precedente + 1, e->octets_rangee - 1, e->bpp, e->courante[0])) {
        e->etat = JPEG_ABIME;
        return 1;
    }
    convertir(e, e->courante + 1, e->largeur_passe, e->rvb);
    if (!e->entrelace) {
        if (e->ligne(e->ctx, e->y, e->rvb, e->largeur)) {
            e->etat = JPEG_ARRETE;
            return 1;
        }
    } else {
        const unsigned char *a = adam7[e->passe];
        unsigned char *d = e->image + ((unsigned long)(a[1] + e->y * a[3]) * e->largeur + a[0]) * 3;
        const unsigned char *s = e->rvb;
        int x;
        for (x = 0; x < e->largeur_passe; x++, s += 3, d += 3 * a[2]) {
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
        }
    }
    t = e->precedente;
    e->precedente = e->courante;
    e->courante = t;
    e->rempli = 0;
    if (++e->y >= e->hauteur_passe && !passe_suivante(e)) {
        e->etat = 1;
        return 1;
    }
    return 0;
}

static int recevoir(void *ctx, const unsigned char *o, unsigned long n)
{
    struct Png *e = (struct Png *)ctx;
    while (n) {
        unsigned long k = e->octets_rangee - e->rempli;
        unsigned char *d = e->courante + e->rempli;
        if (k > n) k = n;
        e->rempli += k;
        n -= k;
        while (k--) *d++ = *o++;
        if (e->rempli == e->octets_rangee && rangee(e)) return 1;
    }
    return 0;
}

int png_decoder(const unsigned char *o, unsigned long n, const unsigned char *fond, void *travail,
                unsigned long taille, JpegLigne ligne, void *ctx)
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
    z += arrondi(fenetre);
    unsigned long rang = octets_rangee(info.largeur, info.couleur, info.profondeur) + 1;
    e->courante = z;
    z += arrondi(rang);
    e->precedente = z;
    z += arrondi(rang);
    e->rvb = z;
    z += arrondi((unsigned long)info.largeur * 3);
    e->image = info.entrelace ? z : 0;
    if (e->image)                                         /* ce qui ne sera pas décodé reste au fond */
        for (x = 0; x < info.largeur * info.hauteur; x++) {
            e->image[3 * x] = fond[0];
            e->image[3 * x + 1] = fond[1];
            e->image[3 * x + 2] = fond[2];
        }
    e->ligne = ligne;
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
