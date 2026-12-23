/* description.h : la mise en page d'une page, écrite en texte.
 *
 * Le PC et l'Amiga écrivent la même description avec le même gabarit (choix A8) : les essais comparent les deux
 * fichiers octet par octet. Le gabarit y figure en entier, pour que le PC refasse la mise en page avec les chasses
 * mesurées sur l'Amiga. Format, une ligne par enregistrement, en Latin-1 :
 *   CARAVELLE-MISE-EN-PAGE 1
 *   GABARIT <largeur> <hauteur de ligne>
 *   CHASSE <table 0 à 7> <256 avances>          (4 à 7 : le texte préformaté, S31 ; absentes : copies de 0 à 3)
 *   TITRE <titre>
 *   RESUME <lignes> <hauteur> <tronquée 0|1> <liens>
 *   MOTEUR 1 <opérations> <hauteur de la page> <hauteur de la vue>      (le moteur d'Horizon, S160 : pas de lignes, sa liste d'affichage)
 *   <genre> <x> <y> <l> <h> <opacité> <couleur> <sorte> <style> <lien> [coupe <x0> <y0> <x1> <y1> <rayon>] [: texte | image]
 *   L <y> <type> <morceaux>
 *   M <x> <style> <lien> <couleur> <texte>      (couleur : indice dans la table de la page, 0 sans ; S26)
 *   I <x> <lien> <image> <tranche>              (une tranche d'image ; S21, S24)
 *   F <x> <largeur> <couleur>                   (une bande de fond ; S26)
 *   LIEN <numéro> <adresse>
 *   IMAGE <numéro> <largeur> <hauteur> <lignes> <adresse>
 *   COULEUR <indice> <rrggbb>                   (S26)
 *   FOND <indice>                               (le fond de la page, s'il y en a un ; S26)
 */
#ifndef DESCRIPTION_H
#define DESCRIPTION_H
#include "page.h"

typedef void (*Ecrire)(void *ctx, const char *texte, int n);

void page_decrire(const struct Page *p, Ecrire ecrire, void *ctx);
/* Relit le gabarit d'une description (lignes GABARIT et CHASSE) ; rend 0 si elles sont complètes. Le texte doit
   être terminé par un zéro. */
int gabarit_lire(struct Gabarit *g, const char *description);
/* RF85 : le dernier gabarit lu demande les lettres lissées (LISSE 1) : à l'appelant de les ouvrir et de les y mettre. */
int gabarit_lisse(void);
#endif
