/* contour.h : des contours fermés à l'aire couverte de chaque pixel (RF85, sonde S159), pour les lettres lissées, les
 * icônes, les SVG simples et les coins arrondis.
 *
 * Tout est en entiers : le même dessin, au bit près, sur l'Amiga et sur le PC. Les coordonnées sont en 256es de pixel, l'origine
 * en haut à gauche. Chaque trait ajoute, dans les pixels qu'il traverse, la hauteur qu'il y parcourt et l'aire à sa gauche ; une
 * somme de gauche à droite donne ensuite la part couverte, de 0 à 255 (règle du « non nul » ; deux contours superposés de même
 * sens comptent une fois). Rien n'est écrit hors de la surface : ce qui dépasse à gauche compte, le reste est ignoré. */
#ifndef CONTOUR_H
#define CONTOUR_H

struct ContourCase { long couvert, aire; };
struct Contour {
    struct ContourCase *cases;   /* (l + 1) × h, mises à zéro par contour_ouvrir */
    int l, h;
};
#define CONTOUR_CASES(l, h) (((unsigned long)(l) + 1) * (unsigned long)(h))

void contour_ouvrir(struct Contour *c, struct ContourCase *cases, int l, int h);
void contour_trait(struct Contour *c, long x0, long y0, long x1, long y1);
/* Une courbe de Bézier quadratique (TrueType, SVG Q) ou cubique (SVG C), en traits. */
void contour_quadratique(struct Contour *c, long x0, long y0, long cx, long cy, long x1, long y1);
void contour_cubique(struct Contour *c, long x0, long y0, long ax, long ay, long bx, long by, long x1, long y1);
/* La part couverte de chaque pixel, une rangée tous les pas octets. */
void contour_rendre(const struct Contour *c, unsigned char *parts, int pas);
/* La même, des contours pris un par un selon la règle « pair-impair » (SVG fill-rule: evenodd). */
void contour_rendre_pair(const struct Contour *c, unsigned char *parts, int pas);
#endif
