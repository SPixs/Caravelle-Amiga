/* variable.h : une police variable (fvar, gvar) figée à une graisse (sonde S182). Un même fichier donne alors toutes les graisses d'une famille ; lu tel quel,
 * il n'en montre qu'une, souvent la plus maigre. La police figée est un fichier TrueType ordinaire, pour truetype.h. Sans allocation, en entiers. */
#ifndef VARIABLE_H
#define VARIABLE_H
/* La place qu'il faut pour figer cette police à cette graisse (100 à 1000) et à cette taille optique (des pixels ; 0 : la sienne), au plus ; 0 si elle n'y change
   rien. */
unsigned long variable_taille(const unsigned char *d, unsigned long n, int poids, int corps);
int variable_optique(const unsigned char *d, unsigned long n);   /* dessine-t-elle autrement les grandes lettres et les petites (axe « opsz ») ? */
unsigned long variable_travail(const unsigned char *d, unsigned long n);
/* Rend la taille écrite dans s, 0 si la police est abîmée. */
unsigned long variable_figer(const unsigned char *d, unsigned long n, int poids, int corps, unsigned char *s, unsigned long taille, void *travail);
#endif
