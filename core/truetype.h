/* truetype.h : les polices TrueType (RF85, sonde S159) : celles de la page (Liberation, la police de Chrome sous Linux, réduite
 * au Latin-1) et les polices d'icônes des sites (TTF, ou WOFF 1).
 *
 * Lues en place, sans allocation : l'appelant donne les octets du fichier, qui doivent durer autant que la police. Seules les
 * tables head, hhea, hmtx, maxp, cmap, loca, glyf et kern sont lues ; pas d'instructions de hinting : les lignes de base, hauteur
 * d'x et des capitales sont calées sur des rangées entières (tt_caler), ce qui rend les lettres nettes. Tout accès est borné : un
 * fichier abîmé donne un glyphe vide, jamais une lecture au-dehors. */
#ifndef TRUETYPE_H
#define TRUETYPE_H
#include "contour.h"

#define TT_PAIRES 6
struct Tt {
    const unsigned char *d;
    unsigned long n;
    unsigned long loca, glyf, n_glyf, hmtx, cmap, kern, n_kern;
    unsigned long paires[TT_PAIRES];                     /* GPOS : les listes de paires de sa fonction « kern » ; elles passent avant la table kern */
    int nb_paires;
    unsigned long seule;                                 /* et la liste qui y change l'avance de glyphes seuls ; 0 sans */
    int format_cmap, loca_long, nb, nb_hm, unites;       /* unites : par cadratin */
    int montee, descente, interligne;                    /* hhea, en unités ; descente positive vers le bas */
    int haut_x, haut_cap;                                /* le haut plat de « x » et de « H », 0 sans */
    short zones[5][2];                                   /* les hauteurs que les lettres partagent, plates et rondes : jambages, ligne de base, « x », capitales, hampes */
    int trait;                                           /* l'épaisseur de ses traits horizontaux */
    int pas;                                             /* 10 : les tailles px10 sont en dixièmes de pixel ; 64 (à l'appelant de le mettre) : en 64es, ceux de FreeType */
};

/* Rend 0 si le fichier n'est pas une police lisible (OpenType CFF compris). */
int tt_ouvrir(struct Tt *t, const unsigned char *d, unsigned long n);
/* Un fichier WOFF 1 : la taille de la police dépliée (0 : pas un WOFF), puis son dépliage dans sortie ; travail : TT_WOFF_TRAVAIL
   octets. Rend 0 s'il est abîmé. */
#define TT_WOFF_TRAVAIL 40000UL
unsigned long tt_woff_taille(const unsigned char *d, unsigned long n);
int tt_woff(const unsigned char *d, unsigned long n, unsigned char *sortie, unsigned long taille, void *travail);

int tt_glyphe(const struct Tt *t, unsigned long point);  /* le numéro du glyphe d'un point de code, 0 sans */
/* L'avance d'un glyphe, en 64es de pixel, à la taille px10 (en dixièmes de pixel). */
long tt_avance(const struct Tt *t, int glyphe, int px10);
long tt_avance_fine(const struct Tt *t, int glyphe, int px10);   /* S160 : en 4 096es de pixel */
long tt_echelle_fine(const struct Tt *t, long unites, int px10);
/* Ses crénages en unités de la police avec ceux de ces 256 glyphes de droite, par leur numéro (t->nb cases, à zéro à l'appel) ; puis l'un d'eux à l'échelle. */
long tt_paire(const struct Tt *t, int gauche, int droite);   /* le crénage d'une paire, en unités de la police */
void tt_crenages(const struct Tt *t, int gauche, const unsigned short *droites, short *rang);
long tt_echelle(const struct Tt *t, long unites, int px10);
/* Met à 1 ceux de ces n glyphes qui ont au moins une paire à leur droite, 0 aux autres. */
void tt_crenes(const struct Tt *t, unsigned char *par_glyphe, int n);
/* La boîte de l'encre d'un glyphe à cette taille, en pixels, depuis l'origine sur la ligne de base (y vers le bas) ; 0 s'il est
   vide. */
int tt_boite(const struct Tt *t, int glyphe, int px10, int *x, int *y, int *l, int *h);
/* Son contour dans c, dont le coin en haut à gauche est le point (x, y) de la boîte ; decalage : 256es de pixel vers la droite. */
void tt_dessiner(const struct Tt *t, int glyphe, int px10, int x, int y, int decalage, struct Contour *c);
#endif
