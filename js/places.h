/* places.h : la mise en page d'une page de scripts, pour ceux qui demandent où sont les choses (sonde S173).
 *
 * Le même moteur que Caravelle (core/moteur.h), avec ses propres lettres : la place des éléments est celle qu'elle leur donnera. Sert sur
 * l'Amiga, dans le programme des scripts, et sur le PC. */
#ifndef PLACES_H
#define PLACES_H
#include "moteur.h"
#include "url.h"
#include "texte_mesure.h"

struct FichiersMesure {
    /* Le texte d'une feuille, les octets (dépliés) d'une police : à l'appelant, bons jusqu'à mesure_fermer ; NULL sans. */
    const char *(*feuille)(void *ctx, const char *adresse, unsigned long *n);   /* ou feuille_absente, et sa longueur (moteur.h) */
    const char *(*relire)(void *ctx, const char *adresse, unsigned long *n);    /* une absente, à relire ; NULL : aucune ne l'est */
    int (*relire_morceaux)(void *ctx, const char *adresse, long (*recevoir)(void *r, const char *t, unsigned long n, int fin), void *r);   /* moteur.h ; NULL sans */
    const unsigned char *(*police)(void *ctx, const char *adresse, unsigned long *n);
    int (*taille)(void *ctx, const char *src, int *l, int *h);   /* comme Moteur.taille */
    const unsigned char *(*face)(void *ctx, int face, unsigned long *n);   /* lisse.h */
    void *ctx;
    Allouer allouer;
    Liberer liberer;
    unsigned long budget;
    Trouer trouer;                   /* reserve.h ; NULL sans */
    Combler combler;
};
struct Mesure;

struct Mesure *mesure_ouvrir(const struct FichiersMesure *f, const char *adresse, int largeur, int hauteur);
/* La géométrie (geometrie.h) d'une page en UTF-8, donnée par morceaux. debut : son adresse et sa taille ; une autre adresse que celle de
   mesure_ouvrir est la page d'un cadre. fin : nombre, son plus grand data-cvl, ou -1 pour y renoncer ; le texte, l octets en tout, est bon jusqu'au prochain appel ou à
   mesure_lue, NULL si la mémoire manque. Une hauteur négative : un morceau de la page de la dernière mesure (arbre.h, AT_BOITE), avec ses règles. */
int mesure_debut(struct Mesure *m, const char *adresse, int largeur, int hauteur);
void mesure_suite(struct Mesure *m, const char *html, unsigned long n);
const struct TexteMesure *mesure_fin(struct Mesure *m, int nombre, unsigned long *l);
void mesure_lue(struct Mesure *m);                        /* sa réponse est copiée */
int mesure_reglee(const struct Mesure *m);                /* les règles de la page sont là : une mesure ne relira pas ses feuilles */
unsigned long mesure_besoin(const struct Mesure *m);      /* les octets qu'une page entière a demandés la dernière fois, ses règles comprises s'il faut les relire */
void mesure_taille(struct Mesure *m, int largeur, int hauteur);   /* la fenêtre a changé */
/* Une feuille de la dernière mesure de cette page nomme-t-elle « .classe » ou « [attribut » ? 1 dans le doute. Précédé de « + » ou de « ^ », « .classe »,
   « #identifiant » ou « [attribut=valeur » : le style d'un de ses frères en dépend-il, ou celui de n'importe quel élément (:has) ? */
int mesure_nomme(const struct Mesure *m, const char *adresse, const char *nom);
/* Les feuilles arrivées avec le dernier morceau visent-elles cet élément ? Montrés dans l'ordre du document, prof : sous combien d'autres. p NULL : 0 s'il n'y
   a pas de règle neuve, -1 si elles visent tout. */
int mesure_vise(struct Mesure *m, int prof, const struct Passant *p);
int mesure_porte(const struct Mesure *m, const char *nom, const struct Passant *e, int nb, unsigned char *qui);   /* cascade_portent ; -1 sans règles */
/* Les lettres que cette page montre (moteur_lettres), et ses feuilles demandées ; 0 si la mémoire a manqué. */
unsigned long mesure_lettres(struct Mesure *m, const char *html, unsigned long n);
void mesure_lettres_debut(struct Mesure *m);              /* la page venant par morceaux : mesure_suite, puis fin */
unsigned long mesure_lettres_fin(struct Mesure *m);
int mesure_feuille_sert(const char *texte, unsigned long n);   /* une fois lue, son texte sert-il encore ? Sinon il peut devenir absent */
void mesure_taire(struct Mesure *m);                      /* et le texte de la dernière mesure, ses lettres : plus aucune ne viendra de sitôt */
void mesure_alleger(struct Mesure *m);                    /* rend les règles gardées d'une mise en page à l'autre : la prochaine les relira */
void mesure_fermer(struct Mesure *m);
#endif
