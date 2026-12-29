/* couleur.h : de la luminance et de la couleur (YCbCr) aux pixels en voies (trame.h), pour un écran à palette (S200) : JPEG et WebP.
 *
 * Ce que la couleur ajoute à la luminance tient dans un mot, comme un pixel : une addition fait les trois composantes. L'interpolation de la couleur sous-échantillonnée, trois quarts de l'échantillon le plus
 * proche, un quart du suivant, les fait aussi ensemble. */
#ifndef COULEUR_H
#define COULEUR_H
#include "trame.h"

/* Trois tables : un gris par luminance ; ce que Cr, puis Cb, y ajoutent, 256 de plus dans chaque voie pour leur somme, qui reste alors entre 0 et 511. */
struct Couleurs { const unsigned *gris, *rouge, *bleu; };

/* Trois quarts de a, un quart de b. */
static inline unsigned trois_quarts(unsigned a, unsigned b)
{
    const unsigned m = (a + b + PARTOUT(1)) >> 1 & PARTOUT(511);
    return (a + m) >> 1 & PARTOUT(511);
}

/* Un pixel de plus en *o, de la luminance *l et de cette couleur. */
#define PIXEL_VOIES(o, l, gris, couleur)            \
    do {                                            \
        unsigned x_ = (gris)[*(l)++] + (couleur);   \
        BORNER_VOIES(x_);                           \
        *(o)++ = x_;                                \
    } while (0)

/* ow pixels, de n échantillons de couleur, un pour deux : sur leur ligne (b, r), ou, si deux, entre elle et sa voisine (b2, r2). */
static inline __attribute__((always_inline)) void couleur_double(unsigned *o, const unsigned char *l, const struct Couleurs *t, const unsigned char *b, const unsigned char *r, const unsigned char *b2, const unsigned char *r2,
                                                                 int n, int ow, const int deux)
{
    const unsigned *const gris = t->gris, *const rouge = t->rouge, *const bleu = t->bleu;
#define COULEUR (deux ? trois_quarts(rouge[*r++] + bleu[*b++], rouge[*r2++] + bleu[*b2++]) : rouge[*r++] + bleu[*b++])
    unsigned ici = COULEUR, avant = ici;                 /* la couleur de l'échantillon d'avant, de celui-ci ; au bord, il se répète */
    for (; ow > 1; ow -= 2) {
        const unsigned suit = --n > 0 ? COULEUR : ici;
        PIXEL_VOIES(o, l, gris, trois_quarts(ici, avant));
        PIXEL_VOIES(o, l, gris, trois_quarts(ici, suit));
        avant = ici, ici = suit;
    }
    if (ow) PIXEL_VOIES(o, l, gris, trois_quarts(ici, avant));
#undef COULEUR
}
#endif
