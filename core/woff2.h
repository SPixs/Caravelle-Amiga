/* woff2.h : les polices WOFF 2 des pages (sonde S170), dépliées en TrueType pour truetype.c.
 *
 * Le fichier est un seul flux Brotli, où la table des contours est rangée autrement. Seules les tables que truetype.c lit sont
 * reconstruites ; les programmes de calage (hinting) sont laissés de côté. Tout accès est borné : un fichier abîmé est refusé. */
#ifndef WOFF2_H
#define WOFF2_H

/* Les octets qu'il faut pour la police dépliée (0 : pas un WOFF 2 lisible), et la mémoire de travail. */
unsigned long woff2_taille(const unsigned char *d, unsigned long n);
unsigned long woff2_travail(const unsigned char *d, unsigned long n);
/* La déplie dans sortie ; mots : le dictionnaire de brotli.h, ou NULL. Rend 1 ; 0 si elle est abîmée ; -1 si le dictionnaire lui manque. */
int woff2_lire(const unsigned char *d, unsigned long n, unsigned char *sortie, unsigned long taille, const unsigned char *mots, void *travail);
#endif
