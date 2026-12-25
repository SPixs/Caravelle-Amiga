/* cadre.h : le cadre de Caravelle peint en vraies couleurs dans une fenêtre d'Intuition (sonde S166) : boutons, champ d'adresse, barres de défilement, bande
 * d'état. Il remplit le contrat de Rivage UI (UiHorizonAPI, rivage_ui_horizon.h) pour une seule fenêtre, à la place du service de Rivage Horizon : horizon.c
 * emploie l'un ou l'autre. Tout est peint dans le bloc de rvb.h, aux coordonnées de la fenêtre, puis montré par rectangles.
 * À inclure après rivage_ui.h et horizon.h. */
#ifndef CADRE_H
#define CADRE_H

/* Le cadre de la fenêtre f, dont le bloc de rvb.h est ouvert. */
const UiHorizonAPI *cadre_ouvrir(struct Window *f, UiHorizonWindow **poignee);
/* Les lettres du cadre : celles, lissées, du gabarit g ; sans elles, la police f. */
void cadre_lettres(const struct Gabarit *g, const struct TextFont *f);
#endif
