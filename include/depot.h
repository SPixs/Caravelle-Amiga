/* depot.h : les fichiers des pages gardés sur le disque, d'une séance à l'autre (S178) : feuilles, scripts, images, polices.
 *
 * Un fichier par adresse, dans PROGDIR:Cache ; son nom est l'empreinte de l'adresse, écrite aussi dedans, avec sa durée et une somme de
 * contrôle. L'index (qui, combien, jusqu'à quand, vu quand) reste à l'interface, en mémoire ; il est relu au départ et écrit quand il a changé.
 * Lire et écrire un fichier se fait dans la tâche d'un chargeur. */
#ifndef DEPOT_H
#define DEPOT_H
#include <exec/types.h>
#include "bouts.h"

#ifndef DEPOT_NOM
#define DEPOT_NOM 40
#endif
#define DEPOT_DEFAUT 20                /* Mio */
#define DEPOT_EFFACER 8
#define DEPOT_TICS 35                  /* 0,7 s */
struct EntreeDepot { ULONG cle[2], taille, jusque, vue; };   /* vue : un rang, pas une heure : sans pile, l'horloge repart du même jour */
struct Depot {
    struct EntreeDepot *e;
    int nb, places;
    ULONG limite, total;               /* octets ; limite 0 : pas de dépôt */
    ULONG rang;
    ULONG debit;                       /* le meilleur vu en lisant, en octets par 1/50 s ; 0 : pas encore mesuré */
    int change, echecs;
};

/* Ouvre l'index ; mio : la limite voulue, réduite à la moitié de ce que le volume a de libre ; et à ce qui lui en laisse laisser octets. */
void depot_ouvrir(struct Depot *d, LONG mio, ULONG laisser);
/* Le fichier de cette adresse, s'il est là et encore bon : son nom ; 0 sinon. */
int depot_trouver(struct Depot *d, const char *adresse, char *nom);
/* La place pour un fichier de cette taille : son nom et ceux à effacer d'abord (au plus DEPOT_EFFACER, nb). Rend 1 : à écrire ; 0 : seulement
   effacer, puis redemander ; -1 : non. */
int depot_place(struct Depot *d, const char *adresse, ULONG taille, char *nom, char effacer[DEPOT_EFFACER][DEPOT_NOM], int *nb);
void depot_noter(struct Depot *d, const char *adresse, ULONG taille, ULONG jusque);
/* Un fichier de n octets lu en tics 1/50 s : un disque lent ne sert que ce qu'il rend plus vite que le réseau (DEPOT_TICS). */
void depot_mesurer(struct Depot *d, ULONG n, ULONG tics);
void depot_oublier(struct Depot *d, const char *adresse);
int depot_ecarter(struct Depot *d, const char *adresse, char *nom);   /* l'oublie et rend son nom, à effacer ; 0 : il n'y était pas */
void depot_ecrire_index(struct Depot *d);
void depot_vider(struct Depot *d);
void depot_fermer(struct Depot *d);

/* Dans la tâche d'un chargeur. Rend les octets (AllocVec), leur nombre, leur type et leur durée ; NULL si le fichier n'est pas bon, ou s'il l'est et que la mémoire manque (*n : ses
   octets, 0 sinon). */
UBYTE *depot_lire(const char *nom, const char *adresse, char *type, int place_type, ULONG *n, ULONG *jusque, ULONG *tics);
/* Le même, en morceaux (bouts_rendre), tel qu'il est venu : *gzip. */
struct Bout *depot_lire_bouts(const char *nom, const char *adresse, char *type, int place_type, ULONG *n, ULONG *jusque, ULONG *tics, UBYTE *gzip);
/* Tout de suite, sans chargeur : la place, le fichier, l'index. 1 s'il y est. */
int depot_deposer(struct Depot *d, const char *adresse, const char *type, const UBYTE *octets, ULONG n, ULONG jusque);
/* Les octets, ou des morceaux qui en font n (tous d'un multiple de 4, sauf le dernier). */
int depot_ecrire(const char *nom, const char *adresse, const char *type, const UBYTE *octets, const struct Bout *bouts, int gzip, ULONG n, ULONG jusque);
#endif
