/* horizon.h : la fenêtre de Caravelle sur Rivage Horizon (G5, sonde S78), par le contrat public de Rivage UI 0.99
 * (rivage_ui_horizon.h, ABI 1). Seuls src/vue.c et src/horizon.c l'incluent, après avoir défini SCALE et DEPTH et
 * inclus les en-têtes de Rivage UI. Sans service compatible, rien n'est ouvert : la vue garde son chemin AGA ou
 * Intuition (L5). Caravelle n'emploie aucune structure privée du bureau. */
#ifndef HORIZON_H
#define HORIZON_H
#include "rivage_ui_horizon.h"
#include "peinture.h"

struct Vue;

/* La fenêtre Horizon de Caravelle (identité UI_H_CARAVELLE : son nom dans le Dock et Alt+Tab), à peu près de la
   taille demandée ; NULL si le bureau n'offre pas de service compatible. */
struct Window *horizon_ouvrir(ULONG idcmp, int largeur, int hauteur);
void horizon_fermer(void);
int horizon_actif(void);
/* Le message suivant de la fenêtre, déjà vu par Rivage UI ; *suite : VUE_MESSAGE_* (vue.h). */
struct IntuiMessage *horizon_message(int *suite);
/* Renouvelle la surface (après la vidange des messages, sur UI_H_REDRAW) : 1 si tout est à repeindre. */
int horizon_surface(void);
const UiHorizonSurface *horizon_pixels(void);
/* La zone de contenu entre la rangée d'outils et la bande d'état, et les deux rails qu'Horizon y réserve. */
UiScrollLayout horizon_disposition(void);
void horizon_presenter(Rect r);
void horizon_tout_presenter(void);
void horizon_titre(const char *titre);
/* Le cadre : la rangée d'outils, le globe et le champ d'adresse ; la bande d'état. */
Rect horizon_outil(int rang);                   /* rang 0 à 3 : précédent, suivant, recharger ou arrêter, accueil */
Rect horizon_champ(void);
void horizon_outils(int presse, int peut_reculer, int peut_avancer, int en_cours);
void horizon_champ_dessiner(UiEdit *edition, char *texte, int actif);
void horizon_champ_pointer(UiEdit *edition, const char *texte, int x);
void horizon_etat(const char *texte, int https, LONG fait, LONG total, int phase);
/* Les barres : le modèle UiScroll de Rivage UI 0.98.3, dessiné par Horizon (force : tout repeindre). */
void horizon_barre(UiScroll *s, int force);
void horizon_remplir(Rect r, ULONG rvb);
/* Une police de graphics.library vue par le peintre (core/peinture.h). */
void horizon_police(struct PoliceDessin *d, const struct TextFont *f);
#endif
