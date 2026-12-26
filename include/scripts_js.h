/* scripts_js.h : ce que Caravelle et le programme des scripts (Caravelle.js) se disent (sonde S173).
 *
 * Caravelle charge Caravelle.js au premier besoin, le lance avec l'adresse d'une struct LiaisonJs, et lui donne un ordre à la fois (ordre) ;
 * il le rend sur le port de l'interface quand c'est fait. Pendant ce temps, il demande ce qui lui manque par besoin, un à la fois aussi ;
 * Caravelle y répond quand elle peut. Les octets rendus dans un besoin sont à lui (FreeVec), sauf prêtés ; ceux d'un ordre rendu, à Caravelle. */
#ifndef SCRIPTS_JS_H
#define SCRIPTS_JS_H
#include <exec/ports.h>
#include <exec/tasks.h>

#define LIAISON_VERSION 9            /* un programme d'une autre version ne répond pas : rendu -2 */
#define LIAISON_ADRESSE 4300
struct MorceauJs { struct MorceauJs *suivant; ULONG n; UBYTE t[4]; };   /* n octets */
enum { ORDRE_PAGE = 1, ORDRE_CLIC, ORDRE_VALEUR, ORDRE_ENTREE, ORDRE_TAILLE, ORDRE_DEFILER, ORDRE_OUBLIER, ORDRE_FIN };
struct OrdreJs {
    struct Message msg;
    UWORD genre;
    /* ORDRE_PAGE */
    char adresse[LIAISON_ADRESSE];
    const char *agent;
    const UBYTE *html;               /* tels que reçus ; rendus par le programme des scripts dès qu'il les a lus : NULL alors */
    ULONG n;
    WORD utf8;                       /* leur codage ; sinon Windows-1252 */
    WORD largeur, hauteur;
    ULONG memoire, patience, total;  /* en octets ; en ms de calcul, d'un seul tenant et pour l'ordre */
    WORD mesures;
    /* les autres ; ORDRE_TAILLE : largeur << 16 | hauteur ; ORDRE_DEFILER : le haut de la fenêtre dans la page */
    LONG numero;
    char valeur[256];
    /* le retour : 1 la page change (sortie : la page, en UTF-8), 0 non, -1 arrêté ou sans mémoire, -2 pas de programme */
    LONG rendu;
    struct MorceauJs *sortie;       /* par morceaux ; chacun à rendre par FreeVec */
    ULONG sortie_n;
    ULONG lettres;                   /* celles que la nouvelle page montre */
    ULONG texte;                     /* et celles qu'elle contient, cachées ou non */
    char *aller;                     /* une adresse demandée par un script : « get ADRESSE » ; NULL sans */
    ULONG prise, ms, ms_mesures;     /* la mémoire tenue, le temps passé : pour les essais */
    ULONG ms_compile, utiles, tenue, tenue_max, feuilles;   /* et la mise en page comprise, au plus haut ; les feuilles et les polices gardées */
    WORD nb_mesures, erreurs;
};
enum { BESOIN_SCRIPT = 1, BESOIN_DONNEES, BESOIN_FEUILLE, BESOIN_POLICE, BESOIN_TAILLE, BESOIN_PREVOIR, BESOIN_COMPILE, BESOIN_MEMOIRE };   /* BESOIN_MEMOIRE : que Caravelle rende ce qu'elle peut de ses caches */
struct BesoinJs {
    struct Message msg;
    UWORD genre;
    const char *adresse;             /* absolue ; BESOIN_TAILLE : telle qu'écrite dans la page ; BESOIN_PREVOIR : une par ligne */
    LONG statut;                     /* le code HTTP, 0 si rien n'est venu */
    char type[128];
    char finale[LIAISON_ADRESSE];    /* après une redirection */
    UBYTE *octets;
    ULONG n;
    /* BESOIN_SCRIPT : compile, à la demande, veut dire « compilé, si tu l'as » ; au retour, il l'est. BESOIN_COMPILE : octets, un script de cette
       adresse une fois compilé, passe à Caravelle ; NULL : celui qu'elle a rendu ne vaut rien. */
    WORD compile;
    /* BESOIN_DONNEES : ce qu'un script envoie avec sa demande, copié par Caravelle avant d'attendre. poste : par POST. */
    WORD poste;
    const UBYTE *corps;
    ULONG corps_n;
    const char *champs;              /* des lignes « Nom: valeur\r\n » ; NULL sans */
    WORD prete;                      /* octets reste à Caravelle, bon jusqu'à ORDRE_OUBLIER */
    int l, h, r;                     /* BESOIN_TAILLE : res_taille */
};
struct LiaisonJs {
    UWORD version;
    struct MsgPort *port;            /* celui de l'interface */
    struct MsgPort *ici;             /* celui du programme, dès le retour du premier ordre */
    volatile UBYTE arret;            /* posé par Caravelle : l'ordre en cours s'arrête au plus vite */
    struct OrdreJs ordre;
    struct BesoinJs besoin;
};
#endif
