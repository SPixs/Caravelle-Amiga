/* scripts.h : une page a-t-elle des scripts qui valent d'être exécutés (sonde S173) ? */
#ifndef SCRIPTS_H
#define SCRIPTS_H
#include "url.h"
/* Publicité, mesure d'audience : leurs scripts ne sont jamais demandés. */
int scripts_traceur(const char *adresse, int n);
/* 1 si la page (ses octets, tels que reçus) a un script à exécuter : ni un traceur, ni des données. */
int scripts_utiles(const char *html, unsigned long n);
/* Le fichier de script suivant que la page lira, à partir de *i : son adresse telle qu'écrite et sa longueur ; NULL sans. */
const char *scripts_suivant(const char *html, unsigned long n, unsigned long *i, int *l);
/* Cette adresse, absolue, dans a ; 0 si elle ne peut pas l'être. */
int scripts_adresse(const struct Url *base, const char *v, int l, char *a, int taille);
/* Les lettres écrites dans cette page, cachées ou non : faute de place pour la mettre en page et compter celles qui se voient. */
unsigned long scripts_texte(const char *html, unsigned long n);
/* Les mêmes, la page venant par morceaux : c à zéro d'abord ; le compte est dans nb. */
struct TexteCompte { unsigned long nb; unsigned char etat, n, muet; char avant, nom[12]; };
void scripts_texte_suite(struct TexteCompte *c, const char *t, unsigned long n);
/* Le filet : la page que ses scripts ont faite, qui montre apres lettres, remplace-t-elle celle qui en montrait avant ? Les textes : ce que chacune
   contient, caché ou non (scripts_texte). */
int scripts_acceptable(unsigned long avant, unsigned long apres, unsigned long texte_avant, unsigned long texte_apres);
#endif
