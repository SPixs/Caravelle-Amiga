/* mesure.h : où passe le temps d'un chargement (essais, CARAVELLE_MESURES seulement) : des chronomètres au dixième de milliseconde. */
#ifndef MESURE_H
#define MESURE_H
#ifdef CARAVELLE_MESURES
#include <devices/timer.h>
enum { M_LECTURE, M_DISPOSER, M_PEINDRE, M_IMAGE, M_AVANCER, M_RETOUR, M_STYLES, M_BOITES, M_LISTE, M_DECODER, M_OUVRIR, M_NB };
extern ULONG mesures_temps[M_NB], mesures_fois[M_NB];
ULONG mesure_debut(void);
void mesure_fin(int quoi, ULONG debut);
int profil_ouvrir(ULONG debut, ULONG fin);           /* profil.c */
void profil_marcher(int oui);
void profil_ecrire(const char *nom);
void profil_fermer(void);
#define MESURER(quoi, code) do { ULONG d_ = mesure_debut(); code; mesure_fin(quoi, d_); } while (0)
#else
#define MESURER(quoi, code) do { code; } while (0)
#endif
#endif
