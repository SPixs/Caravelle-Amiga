/* raster.h : remplir et déplacer des rectangles d'une fenêtre d'un écran à plans de bits, par le processeur (S200). Sur un AGA avec une carte accélératrice, il écrit la mémoire
   Chip deux à quatre fois plus vite que le blitter, que l'affichage de huit plans ralentit. */
#ifndef RASTER_H
#define RASTER_H
#include <graphics/rastport.h>
/* Rendent 0 sans rien faire quand une partie du rectangle n'est pas à découvert : à graphics.library alors. Coordonnées de la fenêtre, bords compris. plans : ceux à écrire. */
int raster_remplir(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, UBYTE stylo, UBYTE plans);
/* Des pixels (numéros de stylos), rangee octets d'une rangée à la suivante. */
int raster_pixels(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, const UBYTE *pixels, ULONG rangee);
/* Les rangées d'une image gardée en plans (plans.h), rangee octets de l'une à la suivante : x, le rang, dans la première, du pixel qui va en x0 ; profondeur, ses plans. */
int raster_image(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, const UBYTE *rangees, ULONG rangee, LONG x, int profondeur);
/* Ce qu'une rangée a de différent du fond de la page : de l'abscisse g à d (d < g : rien), dans ces plans ; et de ig à id, des images, qui les prennent tous. */
struct RasterRang {
    WORD g, d, ig, id;
    UBYTE plans, reserve_;
};
static inline int raster_memes(const struct RasterRang *a, const struct RasterRang *b)
{
    return a->g == b->g && a->d == b->d && a->ig == b->ig && a->id == b->id && a->plans == b->plans;
}
/* Ce que ces plans-là couvrent : les images comprises. */
static inline void raster_etendue(const struct RasterRang *r, LONG *g, LONG *d)
{
    *g = r->g > r->d || (r->ig <= r->id && r->ig < r->g) ? r->ig : r->g;
    *d = r->g > r->d || (r->ig <= r->id && r->id > r->d) ? r->id : r->d;
}
/* Le contenu d'un rectangle monte de d rangées (d < 0 : descend) : dans chacune, seulement ce qui y était et ce qui y vient (rangs, d'y0 à y1). Les rangées découvertes gardent ce
   qu'elles avaient. Rend 0 aussi quand plus des deux tiers seraient à recopier : le blitter, qui prend tout d'un coup, va alors plus vite. */
int raster_deplacer(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, LONG d, const struct RasterRang *rangs);
/* Le même déplacement de tout, au blitter, par bandes : quand presque tout bouge. */
int raster_glisser(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1, LONG d);
#endif
