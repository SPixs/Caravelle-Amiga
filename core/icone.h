/* icone.h : une icône d'une police de la page (RF87, sonde S159), posée comme une image.
 *
 * Son adresse est celle de la police, suivie de « #icone-point-taille-couleur-largeur » : le point de code et la couleur (RRVVBB)
 * en hexadécimal, la taille en dixièmes de pixel, la largeur voulue en pixels (0 : celle du glyphe) et « c » si le glyphe y est au
 * milieu. Son image fait cette largeur sur une taille de haut, le glyphe sur sa ligne de base, comme avec line-height: 1. */
#ifndef ICONE_H
#define ICONE_H

struct Icone {
    unsigned long point;         /* 0 : pas une icône */
    int px10, largeur, centre;
    unsigned char encre[3];
};

int icone_lue(const char *src, struct Icone *i);         /* rend 0 (et point 0) pour une adresse ordinaire */
/* Le fichier d'une police (TrueType, WOFF 1 ou 2) : ses octets une fois déplié (0 : ce n'en est pas une) et la mémoire de travail qu'il y
   faut ; son dépliage dans police : 1, 0 s'il est abîmé, -1 si le dictionnaire mots (brotli.h), NULL, lui manque. */
unsigned long icone_police_taille(const unsigned char *o, unsigned long n);
unsigned long icone_police_travail(const unsigned char *o, unsigned long n);
int icone_police(const unsigned char *o, unsigned long n, unsigned char *police, unsigned long taille, const unsigned char *mots, void *travail);
/* La taille de l'image de l'icône, dans une police dépliée ; 0 si le glyphe manque. */
int icone_dimensions(const unsigned char *police, unsigned long n, const struct Icone *i, int *l, int *h);
unsigned long icone_travail(int l, int h);
/* L'image en RVB24, l × h pixels, une rangée tous les pas octets, sur la couleur fond. */
int icone_dessiner(const unsigned char *police, unsigned long n, const struct Icone *i, int l, int h, const unsigned char *fond,
                   void *travail, unsigned char *rvb, long pas);
#endif
