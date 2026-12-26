/* telecharge_disque.h : un fichier du réseau rangé sur le disque. Il porte un nom provisoire tant qu'il n'est pas
   entier : coupé ou arrêté, il est effacé. */
#ifndef CARAVELLE_TELECHARGE_DISQUE_H
#define CARAVELLE_TELECHARGE_DISQUE_H

#include <intuition/intuition.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include "chargeur.h"
#include "telecharge.h"

#define TELE_TIROIR 256

/* Ce que fait le chargeur du téléchargement. */
enum { TELE_LIBRE, TELE_DEMANDE, TELE_ECRIT, TELE_LAISSE };

struct Telechargement {
    struct Chargement *c;
    struct MsgPort *port;               /* le sien : une page qui se charge ou s'en va ne lui prend aucun message */
    int etat;
    int entier;                         /* « Enregistrer la page » : même une page est gardée */
    int page;                           /* la réponse est une page : à montrer quand le chargeur aura fini */
    int renonce;                        /* arrêté par l'utilisateur */
    int redirections;
    struct Url url;
    struct DateStamp montre;            /* la dernière fois que son avancée a été montrée */
    BPTR f;
    LONG erreur;                        /* l'écriture a échoué : le code d'AmigaDOS */
    ULONG ecrits;
    int remplacer;                      /* un fichier de ce nom existe, son remplacement est accepté */
    char tiroir[TELE_TIROIR], nom[FICHIER_NOM], partiel[FICHIER_NOM];
};

/* Demande où ranger le fichier (sauf dans le tiroir de ENV:CaravelleTiroir : il y va, sous un nom libre), et ouvre le
   fichier provisoire. 1 si c'est fait, 0 si l'utilisateur renonce, -1 si AmigaDOS refuse (t->erreur). */
int tele_choisir(struct Telechargement *t, struct Window *fenetre, const char *nom);

/* 0 si l'écriture échoue (t->erreur). */
int tele_ecrire(struct Telechargement *t, const UBYTE *octets, LONG n);

/* Ferme le fichier ; entier, il prend son nom, sinon il est effacé. Rend 1 s'il est là, sous son nom. */
int tele_finir(struct Telechargement *t, int entier);

/* Une question à deux réponses, sur l'écran de la fenêtre : 1 pour la première. */
int question(struct Window *fenetre, const char *texte, const char *oui, const char *non);

#endif
