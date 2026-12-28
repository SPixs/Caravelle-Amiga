/* depot_lecture.h : lire un fichier gardé sur le disque (depot.h), d'un trait ou par morceaux. Les deux programmes l'ont, chacun lit lui-même : quand la mémoire manque, un script
 * relit ses feuilles sans qu'aucune ait à tenir entière. */
#ifndef DEPOT_LECTURE_H
#define DEPOT_LECTURE_H
#include <dos/dos.h>
#include <exec/types.h>
#include "bouts.h"

#define DEPOT_NOM 40
#define DEPOT_TIROIR "PROGDIR:Cache"
#define DEPOT_MARQUE 0x43564431UL      /* « CVD1 » */
#define DEPOT_MARQUE_GZIP 0x43565A31UL /* « CVZ1 » : ses octets sont dans un gzip, comme il est venu (un script, S195) */
struct TeteDepot { ULONG marque, n, jusque, somme; UWORD adresse, type; };   /* puis l'adresse, le type, les octets */
struct LectureDepot { BPTR f; ULONG reste, somme, attendue, jusque; UBYTE gzip; };

void depot_nom(const char *adresse, char nom[DEPOT_NOM]);   /* celui du fichier de cette adresse, qu'il y soit ou non */
/* 1 si le fichier est bon, et encore valable à l'heure ici (0 : peu importe) ; reste : ses octets. Puis chaque morceau, d'une place multiple de 4 ; 0 : c'est fini, -1 : il est
   abîmé, ou illisible. depot_finir dans tous les cas où depot_commencer a rendu 1. */
int depot_commencer(struct LectureDepot *l, const char *nom, const char *adresse, char *type, int place_type, ULONG ici);
LONG depot_suite(struct LectureDepot *l, UBYTE *o, ULONG place);
void depot_finir(struct LectureDepot *l);
/* Une feuille, par morceaux, sans jamais la tenir entière. recevoir en rend ce qu'il a lu, le reste revient en tête du suivant ; fin : c'est le dernier ; -1 : arrêter là.
   Rend 1 : toute donnée ; 0 : le fichier n'y est pas, rien n'est donné ; -1 : arrêtée en chemin (mémoire, disque) ; -2 : par recevoir. */
int depot_morceaux(const char *nom, const char *adresse, ULONG ici, long (*recevoir)(void *ctx, const char *t, unsigned long n, int fin), void *ctx);

/* Les morceaux d'un script (bouts.h), chacun un AllocVec : l'un ou l'autre des deux programmes les rend. *place, un multiple de 4, se réduit si la mémoire est en miettes ; NULL sous
   4 Kio. */
#define BOUT_OCTETS 32752UL             /* 32 Kio, avec son en-tête et celui d'AllocVec */
struct Bout *bout_prendre(ULONG *place);
void bouts_rendre(const struct Bout *b);

/* Pour depot.c */
APTR depot_taire(void);                /* aucune fenêtre « Insérez le volume » ; rend ce que depot_reparler remettra */
void depot_reparler(APTR avant);
void depot_cles(const char *t, ULONG cle[2]);
void depot_nommer(const ULONG cle[2], char *nom);
ULONG depot_somme(ULONG s, const UBYTE *t, ULONG n);   /* par morceaux de 4 octets, sauf le dernier ; s : la longueur de tout, puis ce qu'elle a rendu */
#endif
