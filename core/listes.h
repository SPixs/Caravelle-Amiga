/* listes.h : une liste d'adresses avec leurs titres, les signets ou l'historique. Un texte d'une ligne par entrée, « adresse TAB titre », dans un
 * tampon de l'appelant : c'est aussi le fichier, qu'un éditeur de texte peut changer. Sans mémoire à elle ; tout est borné. */
#ifndef CARAVELLE_LISTES_H
#define CARAVELLE_LISTES_H

#define LISTE_ADRESSE 1024                               /* une adresse plus longue n'est pas gardée */
#define LISTE_TITRE 100
struct Liste {
    char *t;
    int taille, n;                                       /* le tampon, et ce qui en sert */
    int nb;
    int change;                                          /* depuis liste_ouvrir : à écrire */
};

void liste_ouvrir(struct Liste *l, char *tampon, int taille);
/* Les n premiers octets du tampon viennent d'un fichier : les lignes sans adresse ou trop longues s'en vont. Rend le nombre d'entrées. */
int liste_relire(struct Liste *l, int n);
/* Au début (l'historique) ou à la fin (les signets) ; la même adresse n'y est qu'une fois. Pleine : la dernière laisse sa place à celle qui arrive au
   début ; à la fin, 0 et rien ne change. max : entrées au plus. */
int liste_ajouter(struct Liste *l, const char *adresse, const char *titre, int au_debut, int max);
int liste_retirer(struct Liste *l, int rang);
void liste_vider(struct Liste *l);
int liste_trouver(const struct Liste *l, const char *adresse);   /* son rang, ou -1 */
/* L'entrée à l'endroit *ou (0 pour la première), coupée aux tailles données ; *ou passe à la suivante. 0 à la fin. */
int liste_suivante(const struct Liste *l, int *ou, char *adresse, int ta, char *titre, int tt);
#endif
