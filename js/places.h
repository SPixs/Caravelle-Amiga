/* places.h : la mise en page d'une page de scripts, pour ceux qui demandent où sont les choses (sonde S173).
 *
 * Le même moteur que Caravelle (core/moteur.h), avec ses propres lettres : la place des éléments est celle qu'elle leur donnera. Sert sur
 * l'Amiga, dans le programme des scripts, et sur le PC. */
#ifndef PLACES_H
#define PLACES_H
#include "moteur.h"
#include "url.h"

struct FichiersMesure {
    /* Le texte d'une feuille, les octets (dépliés) d'une police : à l'appelant, bons jusqu'à mesure_fermer ; NULL sans. */
    const char *(*feuille)(void *ctx, const char *adresse, unsigned long *n);
    const unsigned char *(*police)(void *ctx, const char *adresse, unsigned long *n);
    int (*taille)(void *ctx, const char *src, int *l, int *h);   /* comme Moteur.taille */
    const unsigned char *(*face)(void *ctx, int face, unsigned long *n);   /* lisse.h */
    void *ctx;
    Allouer allouer;
    Liberer liberer;
    unsigned long budget;
};
struct Mesure;

struct Mesure *mesure_ouvrir(const struct FichiersMesure *f, const char *adresse, int largeur, int hauteur);
/* La géométrie (geometrie.h) de cette page, en UTF-8 ; bonne jusqu'au prochain appel ; NULL si la mémoire manque. */
const char *mesure_faire(struct Mesure *m, const char *html, unsigned long n, unsigned long *l);
void mesure_taille(struct Mesure *m, int largeur, int hauteur);   /* la fenêtre a changé */
/* La même pour la page d'un cadre : son adresse et sa taille. */
const char *mesure_cadre(struct Mesure *m, const char *html, unsigned long n, const char *adresse, int largeur, int hauteur, unsigned long *l);
/* Une feuille de la dernière mesure de cette page nomme-t-elle « .classe » ou « [attribut » ? 1 dans le doute. */
int mesure_nomme(const struct Mesure *m, const char *adresse, const char *nom);
/* Les lettres que cette page montre (moteur_lettres), et ses feuilles demandées. */
unsigned long mesure_lettres(struct Mesure *m, const char *html, unsigned long n);
void mesure_fermer(struct Mesure *m);
#endif
