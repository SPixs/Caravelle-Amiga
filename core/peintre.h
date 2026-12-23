/* peintre.h : la liste d'affichage du moteur d'Horizon (affiche.h) peinte dans la surface d'un Peintre (peinture.h, sonde S160). */
#ifndef PEINTRE_H
#define PEINTRE_H
#include "affiche.h"
#include "peinture.h"
/* Les rangées [haut, bas) de la surface : le fond de la toile, puis les opérations qui les touchent. champs : ceux de la page. */
void peindre_affiche(const struct Peintre *pt, const struct Affiche *a, const struct Champ *champs, int nb_champs, int haut, int bas);
#endif
