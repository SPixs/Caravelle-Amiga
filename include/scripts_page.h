/* scripts_page.h : les scripts de la page affichée, vus de Caravelle (sonde S173) : le programme Caravelle.js, lancé au premier besoin, les
 * octets de la page qu'il lira, et les ordres qui l'attendent. */
#ifndef SCRIPTS_PAGE_H
#define SCRIPTS_PAGE_H
#include "ressources.h"
#include "scripts_js.h"

#define SCRIPTS_SOURCE (16UL * 1024UL * 1024UL)   /* une page plus longue garde sa version sans scripts */
#define SCRIPTS_ORDRES 8
#define SCRIPTS_GESTES 2048
struct ScriptsPage {
    struct LiaisonJs js;
    UBYTE lance;                     /* le programme existe */
    UBYTE occupe;                    /* il tient un ordre */
    UBYTE perime;                    /* cet ordre est pour une page qui n'est plus là */
    UBYTE la;                        /* il tient la page affichée : les clics lui vont */
    UBYTE absent;                    /* il n'a pas pu être lancé : ne plus essayer */
    UBYTE prevus;                    /* les fichiers de ses scripts ont été demandés */
    UBYTE vus;                       /* les scripts de cette page ont été examinés */
    UBYTE conge;                     /* la page affichée est la leur, mais ils n'y sont plus (scripts_congedier) : un clic les fait revenir */
    UBYTE reprise;                   /* un clic l'a demandé */
    UBYTE perdu;                     /* le dernier clic n'a pas abouti */
    UBYTE utf8;                      /* le codage de la page reçue */
    UBYTE attendue;                  /* scripts_congedier : le programme laisse la page finie en partant ; 2 : même son seul début */
    UBYTE prete;                     /* S194 : Caravelle dispose sa page dans les trous de leur tas (LiaisonJs.trou) ; rendre les lui fait rendre avant tout ordre */
    void (*rendre)(void *ctx);
    void (*avant)(void *ctx);        /* la page va leur être confiée de nouveau : un clic, une valeur… */
    void *ctx;
    UBYTE *source;                   /* la page, telle que reçue (AllocVec) ; NULL sans, ou trop longue */
    ULONG n, place;
    struct MorceauJs *finie;         /* scripts_congedier : la page qu'il laisse, à montrer dès que sa mémoire est rendue */
    struct { UWORD genre; LONG numero; char valeur[256]; } file[SCRIPTS_ORDRES];
    int nb_file;
    char gestes[SCRIPTS_GESTES];     /* les clics faits sur cette page, une ligne chacun : quand ils reviennent, elle repart de son début */
};

void scripts_source(struct ScriptsPage *s, const UBYTE *t, ULONG n);   /* un paquet de la page */
/* Une autre page : l'ordre en cours s'arrête, ce qui attendait est oublié. */
void scripts_oublier(struct ScriptsPage *s, struct Ressources *r);
/* Donne la page au programme ; 0 s'il n'est pas là. Il prend source. */
int scripts_lancer(struct ScriptsPage *s, struct MsgPort *port, const char *adresse, const char *agent, int utf8, int largeur, int hauteur, ULONG memoire);
/* Un clic, une valeur tapée, Entrée : maintenant, ou à la suite. */
void scripts_ordre(struct ScriptsPage *s, int genre, LONG numero, const char *valeur);
/* Un message du port : 0 s'il n'est pas de lui, 1 s'il est traité, 2 si l'ordre s.js.ordre est fini pour cette page (scripts_rendre ensuite), 3 : scripts_congedier. */
int scripts_message(struct ScriptsPage *s, struct Ressources *r, struct Message *m);
/* La page que l'ordre fini apporte se montrera sans lui : il rend toute sa mémoire (la place manque pour les deux). Puis scripts_message rend 3 : finie l'attend.
   vide : plus rien n'est affiché, son seul début vaut mieux ; sinon, sans place pour elle toute, la page reste celle qu'on lit. */
void scripts_congedier(struct ScriptsPage *s, int vide);
void scripts_morceau_rendre(struct ScriptsPage *s, struct MorceauJs *m);
/* S190 : un clic sur un élément (moteur_chemin_script) de cette page-là : 1 s'il est pris, scripts_reprendre dès que le programme est libre. */
int scripts_geste(struct ScriptsPage *s, const char *chemin);
int scripts_noter_geste(struct ScriptsPage *s, const char *chemin);   /* S194 : ils sont là ; s'ils devaient partir ensuite */
void scripts_reprendre(struct ScriptsPage *s, int largeur, int hauteur, ULONG memoire);   /* la page redemandée, ses scripts, puis tous les gestes */
/* S194 : leur tas peut-il prêter ses trous ? Combien ; 0 sinon. Celui qui s'en sert pose prete. */
ULONG scripts_trous(const struct ScriptsPage *s);
void scripts_reveillables(struct ScriptsPage *s);        /* ce qu'elle a emprunté est rendu, maintenant */
void scripts_refuser(struct ScriptsPage *s);             /* ce qu'il a apporté ne servira pas, ni la page qu'il tient */
void scripts_rendre(struct ScriptsPage *s);              /* ce que l'ordre fini a apporté est lu ; le suivant part */
void scripts_fermer(struct ScriptsPage *s, struct Ressources *r, struct MsgPort *port);   /* le programme s'en va ; avant res_fermer */
#endif
