/* presse.h : le presse-papiers du système (clipboard.device, un texte IFF FTXT), par iffparse.library. */
#ifndef CARAVELLE_PRESSE_H
#define CARAVELLE_PRESSE_H

#include <exec/types.h>

/* Y met ces n octets ; 0 si le système refuse. */
int presse_ecrire(const char *t, LONG n);
/* Le texte qui s'y trouve, taille - 1 octets au plus, fini par un zéro ; rend sa longueur, 0 sans texte. */
LONG presse_lire(char *t, LONG taille);

#endif
