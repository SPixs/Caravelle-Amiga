/* machine.h : ce que Caravelle sait de la machine (S168), une ligne à la fois : pour la page « À propos de cette machine » et pour le Shell. */
#ifndef MACHINE_H
#define MACHINE_H
#include <devices/timer.h>
#include <intuition/intuition.h>

struct Machine {
    const struct Window *fenetre;
    struct Device *horloge;         /* timer.device ouvert, ou NULL : sans les temps */
    const char *rendu;              /* fidèle ou simplifié, et pourquoi */
    void (*copier)(void *);         /* toute la fenêtre donnée à la carte ; NULL en rendu simplifié */
    void *copie;
    void (*ligne)(void *ctx, const char *nom, const char *valeur);
    void *ctx;
};
void machine_decrire(const struct Machine *m);
/* La durée du calcul témoin, en microsecondes : 279 000 sur un A1200 à 14 MHz ; 0 sans horloge. */
ULONG machine_calcul(struct Device *horloge);
#endif
