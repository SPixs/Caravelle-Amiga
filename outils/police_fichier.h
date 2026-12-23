/* police_fichier.h : une police bitmap Amiga lue sur le PC (le fichier d'une taille, comme Fonts/CaravelleC/20),
 * pour peindre une page comme sur l'Amiga (core/peinture.h, sonde S77). */
#ifndef POLICE_FICHIER_H
#define POLICE_FICHIER_H
#include "peinture.h"

struct PoliceFichier {
    struct PoliceDessin d;       /* ses tableaux pointent dans les blocs ci-dessous */
    unsigned char *donnees;
    unsigned short *position;
    short *chasse, *approche;
};

/* Lit un exécutable d'un segment (HUNK_HEADER puis HUNK_CODE ou HUNK_DATA) : DiskFontHeader, puis TextFont à l'octet
   58 des données ; ses pointeurs sont des décalages depuis le début des données. Rend 0, ou -1. */
int police_fichier_lire(struct PoliceFichier *pf, const char *chemin);
void police_fichier_liberer(struct PoliceFichier *pf);
#endif
