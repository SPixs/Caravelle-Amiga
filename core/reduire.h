/* reduire.h : une image à la taille affichée, pour un écran à palette (S200), au fil des lignes.
 *
 * Comme Chrome : des moitiés tant que l'image est deux fois trop grande (chaque pixel est la moyenne exacte de deux, ou de quatre), puis chaque pixel d'arrivée est pris entre les deux
 * plus proches, dans chaque sens, au quart près : un pixel est un mot de 32 bits, trois composantes de dix bits (VOIES, trame.h), et ces parts-là ne demandent que des additions et des décalages, qui valent pour les
 * trois à la fois. Une image qui a déjà sa taille passe telle quelle. Aucune allocation : l'appelant fournit les tampons. */
#ifndef REDUIRE_H
#define REDUIRE_H
#include "trame.h"

typedef void (*ReduireSortie)(void *ctx, int y, const unsigned *voies);

#define REDUIRE_ETAGES 5             /* au plus : une image trente-deux fois trop grande */
struct Reduire {
    int sl, sh;                      /* ce qui arrive */
    int nx, ny;                      /* moitiés */
    int mh, dl, dh;                  /* lignes après elles ; taille affichée */
    long nh, fh;                     /* la hauteur de l'image entière, et fois combien les lignes après les moitiés en sont plus petites */
    unsigned *etages[REDUIRE_ETAGES];/* la ligne que chaque moitié prépare */
    int droit;                       /* les colonnes sont déjà les bonnes */
    unsigned char *pas;              /* dl : pour chaque colonne, de combien avancer depuis la précédente (<< 2), et la part du pixel suivant, en quarts */
    unsigned *rangs[2], *ligne;      /* dl chacun : les deux dernières lignes, à la bonne largeur ; leur mélange */
    int gardee;                      /* celle des deux qui tient la ligne d'avant ; -1 : aucune */
    int y;                           /* la ligne qui arrive */
    int y_arr, y0, part;             /* celle d'arrivée qui vient : entre y0 et la suivante, en quarts */
    ReduireSortie sortie;
    void *ctx;
};

/* Les octets des tampons, puis l'ouverture avec eux (alignés sur 4). Une image de nl × nh pixels, réduite déjà fx × fy fois (jpeg.h), arrive en sl × sh, en RVB ou en voies ; elle doit s'afficher en dl × dh. */
unsigned long reduire_travail(int nl, int nh, int fx, int fy, int sl, int dl, int dh, int rvb);
void reduire_ouvrir(struct Reduire *e, int nl, int nh, int fx, int fy, int sl, int sh, int dl, int dh, int rvb, void *tampons, ReduireSortie sortie, void *ctx);
/* Une ligne : sl pixels, en voies, en RVB de 24 bits ou en indices ; de haut en bas. Ouvert pour des voies, rien d'autre ; ouvert pour du RVB, tout. */
void reduire_voies(struct Reduire *e, const unsigned *voies);
void reduire_rvb(struct Reduire *e, const unsigned char *rvb);
void reduire_indices(struct Reduire *e, const unsigned char *indices, const unsigned *voies);   /* leurs 256 couleurs */
#endif
