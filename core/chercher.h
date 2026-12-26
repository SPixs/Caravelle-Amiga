/* chercher.h : trouver un mot dans la page montrée, sans tenir compte des capitales ni des accents, avec le moteur en
   arbre (affiche.h) comme avec la mise en page au fil du flux. Sans AmigaOS. */
#ifndef CARAVELLE_CHERCHER_H
#define CARAVELLE_CHERCHER_H

#define MOT_MAX 64
#define TROUVE_PARTS 6

struct Page;
struct Gabarit;
/* Un morceau de texte de la page qui porte une part du mot trouvé : n octets depuis t ; sa place dans la page, en pixels. */
struct Part { const char *t; int n; long x, y; int l, h; };
/* Le mot n° rang (depuis 0) sur total ; plusieurs parts s'il passe d'un morceau ou d'une ligne à l'autre. */
struct Trouvaille { int total, rang, nb; struct Part parts[TROUVE_PARTS]; };

/* Le mot sans capitales ni accents, ses blancs réduits à un seul ; rend sa longueur. */
int mot_preparer(char *sortie, const char *mot);

/* Cherche un mot préparé. rang : lequel (au-delà du dernier, le premier) ; -1 : le premier à l'ordonnée depuis ou plus
   bas, sinon le premier de la page. Rend le nombre de fois où il est dans la page. */
int page_chercher(const struct Page *p, const struct Gabarit *g, const char *mot, int rang, long depuis, struct Trouvaille *t);

/* La k-ième part (depuis 0) de cette liste qui est dans ces n octets de la page, NULL sans. */
const struct Part *trouve_part(const struct Part *parts, int nb, const char *texte, int n, int k);

/* Une place dans le texte de la page : avant l'octet o du j-ième morceau du paquet ou de la ligne i. */
struct Ancre { unsigned long i; int j, o; };
#define ANCRE_FIN ((struct Ancre){(unsigned long)-1, 0, 0})   /* après tout le texte */

/* La place la plus proche de ce point de la page ; 0 si elle n'a pas de texte. */
int page_ancre(const struct Page *p, const struct Gabarit *g, long x, long y, struct Ancre *a);
/* Le mot où est cette place : a va à son début, b à sa fin. */
void page_ancre_mot(const struct Page *p, struct Ancre *a, struct Ancre *b);
/* Le texte d'une place à l'autre, dans un sens ou dans l'autre : ses parts entre deux hauteurs de la page, max au plus. */
int page_choisir(const struct Page *p, const struct Gabarit *g, const struct Ancre *a, const struct Ancre *b, long haut, long bas,
                 struct Part *parts, int max);
/* Le même texte en Latin-1, une ligne de la page par ligne : rend sa longueur, même si taille est trop petite. Sans zéro
   à la fin. */
long page_texte_choisi(const struct Page *p, const struct Gabarit *g, const struct Ancre *a, const struct Ancre *b, char *sortie, long taille);

#endif
