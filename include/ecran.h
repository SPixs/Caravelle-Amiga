/* ecran.h : l'écran public, ses stylos, sa géométrie et la mesure des textes, pour les fenêtres des modèles du kit
   (Intuition, jeu, GadTools). Source commune du kit, dans modeles/commun/ : amiga-new la copie dans le projet, les
   exemples du kit la compilent directement.
   Ni libc ni libnix : seulement intuition.library et graphics.library V39, dont le programme définit et ouvre les
   bases (IntuitionBase, GfxBase). Un programme sans libc, comme les outils de Rivage, peut donc la compiler.

   Le contenu raisonne en unités logiques, celles d'un écran 640 × 256 non entrelacé : une unité horizontale vaut un
   pixel partout, une unité verticale vaut facteur lignes. dri_Resolution vaut 22 × 44 sur un écran 640 × 256
   (ClassicWB, Classic de Rivage) et 22 × 22 sur l'écran entrelacé 640 × 512 de Studio (mesuré le 15/12/2026). */
#ifndef ECRAN_H
#define ECRAN_H
#include <exec/types.h>
#include <graphics/rastport.h>
#include <intuition/screens.h>

struct Ecran {
    struct Screen *ecran;      /* l'écran public par défaut, verrouillé tant que la structure est ouverte */
    struct DrawInfo *dri;      /* ses stylos (dri_Pens), sa police (dri_Font) et sa résolution */
    WORD facteur;              /* lignes par unité verticale : 1, ou 2 si ses pixels sont moins de deux fois plus
                                  hauts que larges (écran entrelacé ou à balayage double) */
};

/* Déclarer la structure à zéro (struct Ecran e = {0};) : ecran_fermer s'appelle alors sur tous les chemins. */
BOOL ecran_ouvrir(struct Ecran *e);    /* sur une structure fermée ; FALSE : rien n'est gardé, elle reste fermée */
void ecran_fermer(struct Ecran *e);    /* le DrawInfo rendu, puis l'écran déverrouillé ; sans effet si fermée */

/* Une distance verticale en unités logiques, convertie en lignes, pour le dessin comme pour les clics : objet est une
   struct Ecran, ou la struct Cadre des modèles Intuition et jeu (contenu.h). */
#define LIGNES(objet, unites) ((WORD)((unites) * (objet)->facteur))

/* La largeur d'un texte en pixels, dans la police du RastPort : la police de l'écran fait de 8 à 21 lignes selon le
   bureau, on mesure, on ne compte pas en caractères. */
WORD texte_largeur(struct RastPort *rp, const char *texte);
/* La ligne de base qui centre verticalement la police du RastPort dans une bande de hauteur lignes commençant à la
   ligne haut, d'après sa hauteur (TxHeight) et sa ligne de base (TxBaseline). L'alignement horizontal reste au
   contenu. */
WORD texte_ligne_de_base(const struct RastPort *rp, WORD haut, WORD hauteur);
#endif
