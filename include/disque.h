/* disque.h : lire sur les disques de la machine ce qu'une adresse « file: » désigne (S167), dans la tâche d'un chargeur, comme rivagehttp.library lit le
 * réseau. Un fichier demandé comme page : du HTML tel quel, une image ou un texte habillés en HTML ; un tiroir, ou la liste des volumes : une page de liens. */
#ifndef DISQUE_H
#define DISQUE_H
#include <dos/dos.h>
#include <exec/types.h>

struct Disque {
    BPTR f;
    UBYTE *tete;                    /* ce qui vient avant le fichier, ou toute la page : n octets, lus jusqu'à pos */
    ULONG taille, n, pos;
    int texte;                      /* un texte : ses < et ses & sont écrits en HTML */
};

/* Ouvre ce que désigne ce chemin (url.h). brut : le fichier tel quel, pour une image ou une feuille. Rend 200, CHARGEUR_ABSENT, CHARGEUR_ILLISIBLE ou
   RH_MEMORY ; *octets : la taille du fichier, 0 si on ne l'a pas ; type (40 octets au moins) : le Content-Type d'une page en Latin-1 qui ne le dit pas. */
LONG disque_ouvrir(struct Disque *d, const char *chemin, int brut, ULONG *octets, char *type);
/* La suite, au plus n octets ; 0 à la fin, négatif si la lecture échoue. */
LONG disque_lire(struct Disque *d, UBYTE *t, ULONG n);
void disque_fermer(struct Disque *d);
#endif
