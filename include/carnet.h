/* carnet.h : ce que Caravelle retient d'une séance à l'autre, un petit fichier de texte par sujet à côté du programme. */
#ifndef CARNET_H
#define CARNET_H
#include <exec/types.h>

#define CARNET_COOKIES "PROGDIR:Caravelle.cookies"
#define CARNET_SIGNETS "PROGDIR:Caravelle.signets"
#define CARNET_HISTORIQUE "PROGDIR:Caravelle.historique"

/* Lit le fichier dans sortie, taille octets au plus ; rend sa longueur, 0 sans fichier. */
LONG carnet_lire(const char *nom, char *sortie, LONG taille);
/* Écrit le fichier à côté, puis le met à la place de l'ancien : une coupure de courant laisse l'un des deux entier. 0 si le disque refuse. */
int carnet_ecrire(const char *nom, const char *octets, LONG n);
#endif
