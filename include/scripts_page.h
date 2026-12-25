/* scripts_page.h : les scripts de la page affichée, vus de Caravelle (sonde S173) : le programme Caravelle.js, lancé au premier besoin, les
 * octets de la page qu'il lira, et les ordres qui l'attendent. */
#ifndef SCRIPTS_PAGE_H
#define SCRIPTS_PAGE_H
#include "ressources.h"
#include "scripts_js.h"

#define SCRIPTS_SOURCE (16UL * 1024UL * 1024UL)   /* une page plus longue garde sa version sans scripts */
#define SCRIPTS_ORDRES 8
struct ScriptsPage {
    struct LiaisonJs js;
    UBYTE lance;                     /* le programme existe */
    UBYTE occupe;                    /* il tient un ordre */
    UBYTE perime;                    /* cet ordre est pour une page qui n'est plus là */
    UBYTE la;                        /* il tient la page affichée : les clics lui vont */
    UBYTE absent;                    /* il n'a pas pu être lancé : ne plus essayer */
    UBYTE prevus;                    /* les fichiers de ses scripts ont été demandés */
    UBYTE vus;                       /* les scripts de cette page ont été examinés */
    UBYTE *source;                   /* la page, telle que reçue (AllocVec) ; NULL sans, ou trop longue */
    ULONG n, place;
    UBYTE *tenue;                    /* celle que lit l'ordre en cours */
    struct { UWORD genre; LONG numero; char valeur[256]; } file[SCRIPTS_ORDRES];
    int nb_file;
};

void scripts_source(struct ScriptsPage *s, const UBYTE *t, ULONG n);   /* un paquet de la page */
/* Une autre page : l'ordre en cours s'arrête, ce qui attendait est oublié. */
void scripts_oublier(struct ScriptsPage *s, struct Ressources *r);
/* Donne la page au programme ; 0 s'il n'est pas là. Il prend source. */
int scripts_lancer(struct ScriptsPage *s, struct MsgPort *port, const char *adresse, const char *agent, int utf8, int largeur, int hauteur, ULONG memoire);
/* Un clic, une valeur tapée, Entrée : maintenant, ou à la suite. */
void scripts_ordre(struct ScriptsPage *s, int genre, LONG numero, const char *valeur);
/* Un message du port : 0 s'il n'est pas de lui, 1 s'il est traité, 2 si l'ordre s.js.ordre est fini pour cette page (scripts_rendre ensuite). */
int scripts_message(struct ScriptsPage *s, struct Ressources *r, struct Message *m);
void scripts_refuser(struct ScriptsPage *s);             /* ce qu'il a apporté ne servira pas, ni la page qu'il tient */
void scripts_rendre(struct ScriptsPage *s);              /* ce que l'ordre fini a apporté est lu ; le suivant part */
void scripts_fermer(struct ScriptsPage *s, struct Ressources *r, struct MsgPort *port);   /* le programme s'en va ; avant res_fermer */
#endif
