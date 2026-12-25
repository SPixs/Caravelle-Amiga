/* rvb.h : la zone de la page en vraies couleurs dans une fenêtre d'Intuition (sonde S165), sur un écran RTG de plus de 8 plans : un bloc de pixels RVB de
 * 24 bits que le cœur peint (core/peinture.h), donné à la carte par Picasso96API.library, ou par cybergraphics.library. Rivage Horizon a la sienne (horizon.h). */
#ifndef RVB_H
#define RVB_H
#include <intuition/intuition.h>

/* Le bloc, de largeur × hauteur pixels. Rend 0, et ne garde rien, si l'écran n'est pas celui d'une carte, si aucune des deux bibliothèques n'est là, ou si
   la mémoire manquerait ensuite à la page. */
int rvb_ouvrir(const struct Screen *s, int largeur, int hauteur);
/* Pourquoi rvb_ouvrir a rendu 0 (S168). */
enum { RVB_PLANS, RVB_BIBLIOTHEQUE, RVB_MEMOIRE };
int rvb_raison(void);
void rvb_fermer(void);
UBYTE *rvb_pixels(void);
LONG rvb_pas(void);                 /* octets d'une rangée à la suivante */
/* Un rectangle du bloc, copié dans la fenêtre à (dx, dy) ; ce qui la recouvre reste devant. */
void rvb_presenter(struct RastPort *rp, int x, int y, int dx, int dy, int largeur, int hauteur);
#endif
