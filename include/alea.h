/* alea.h : l'heure et la graine de HTTPS.
 *
 * L'heure vient de l'horloge de l'Amiga, prise pour l'heure UTC (le fuseau n'est pas appliqué : voir alea.c).
 * La graine est tirée d'un réservoir SHA-256 nourri de mesures qui varient : l'heure à la microseconde, la position
 * du faisceau, les instants et positions des événements du clavier et de la souris, l'arrivée des paquets du
 * réseau. Limite connue : sur un vrai Amiga, ces mesures sont moins imprévisibles qu'un générateur matériel. */
#ifndef ALEA_H
#define ALEA_H

unsigned long heure_unix(void);
void alea_melanger(const void *d, unsigned long n);   /* ajoute au réservoir (un événement, un paquet…) */
void alea_instant(void);                              /* ajoute l'instant présent */
void alea_graine(unsigned char graine[32]);           /* 32 octets neufs à chaque appel */
#endif
