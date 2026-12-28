/* disposer.h : la mise en boîtes du moteur de Rivage Horizon (sonde S160), comme Chrome : de l'arbre et de ses styles aux boîtes
 * placées. Blocs, lignes et flottants, flex, grilles, tableaux, positions absolues.
 *
 * Toutes les longueurs sont en 64es de pixel. La place d'une boîte est celle du coin de sa bordure, depuis le coin de la bordure de sa
 * boîte parente. Le contenu en ligne n'a pas de boîtes : c'est une suite d'items (texte, début et fin d'un élément en ligne, boîte d'un
 * seul tenant…), que la mise en lignes découpe en fragments. */
#ifndef DISPOSER_H
#define DISPOSER_H
#include "cascade.h"
#include "lisse.h"

enum { I_TEXTE, I_OUVRE, I_FERME, I_ATOME, I_FLOTTANT, I_ABSOLU, I_SAUT, I_CESURE };
struct Item {
    struct Item *suivant;
    const struct Style *s;
    struct Noeud *n;                 /* l'élément, ou celui du texte */
    struct Boite *b;                 /* I_ATOME, I_FLOTTANT, I_ABSOLU */
    const char *t;                   /* I_TEXTE : ses blancs déjà réduits ; un « \n » coupe la ligne */
    int nb;
    unsigned short lien;             /* numéro de lien, 0 sans */
    unsigned char genre, sorte;      /* sorte : ses lettres (lisse.h) */
    unsigned char suite;             /* I_OUVRE, I_FERME : 1 au milieu d'un élément coupé par un bloc : pas de bord ici */
    int x, y, l, h;                  /* I_OUVRE d'un élément positionné : sa place, depuis la boîte des lignes */
};

struct Frag {                        /* un morceau de ligne : du texte, ou une boîte (item->b) */
    struct Frag *suivant;
    const struct Item *item;
    const char *t;
    int n;
    int x, l;                        /* depuis le bord gauche du contenu de la boîte des lignes */
    int dy;                          /* sa ligne de base sous celle de la ligne */
};
struct Deco {                        /* le fond et les bords d'un élément en ligne, sur une ligne */
    struct Deco *suivant;
    const struct Item *item;
    int x, l, dy;
    unsigned char premier, dernier;
};
struct LigneB {
    struct LigneB *suivante;
    int y, h, base;                  /* depuis le haut du contenu ; base : depuis y */
    int dx;                          /* dans une autre colonne que la boîte : de combien */
    int blanc;                       /* text-align: justify : ce que gagne chaque espace */
    struct Frag *frags;
    struct Deco *decos;
};

enum { G_BLOC, G_LIGNES, G_FLEX, G_GRILLE, G_TABLE, G_RANGEE, G_REMPLACE };   /* une case de tableau : un bloc ou des lignes dont le parent est une rangée */
enum { R_IMAGE = 1, R_SVG, R_ICONE, R_CHAMP, R_CADRE, R_COCHE };      /* un élément remplacé */

struct Boite {
    struct Boite *parent, *premiere, *derniere, *suivante;
    struct Noeud *n;                 /* NULL : boîte anonyme */
    const struct Style *s, *s0;      /* s0 : le sien, si s en est une copie (bords fondus d'un tableau) */
    unsigned char genre, remplace;
    unsigned char niveau_ligne;      /* d'un seul tenant dans une ligne */
    unsigned char hors_flux;         /* absolue ou fixe */
    unsigned char marque;            /* un élément de liste : sa marque est dehors */
    unsigned char racine_flux;       /* contient ses flottants, ne fond pas ses marges avec ses enfants */
    unsigned char vide;              /* sans ligne ni hauteur : ses marges se fondent à travers elle */
    unsigned char fait;              /* disposée pour cle_* */
    unsigned char statique_ligne;    /* absolue : elle était dans une ligne */
    unsigned char solide;            /* data-cvl-boite (arbre.h) : vide, elle se dispose comme si ce qu'elle contenait y était encore */
    unsigned char hauteur_auto;      /* height ne la dit pas (min-height peut-être) : les pour-cent de ses enfants n'ont pas de base */
    unsigned char gene;              /* 1 : un flottant d'avant elle lui prend de la place ; 2 : un des siens dépasse d'elle, et gêne la suite */
    unsigned short lien, rang;       /* rang : le numéro d'un élément de liste */
    short colonne, etendue, rangs;   /* une case de tableau : sa place, colspan et rowspan */
    int dy_contenu;                  /* son contenu, descendu : le milieu d'une case, d'un bouton */
    int x, y, l, h;                  /* sa bordure */
    int m[4], r[4], b[4];            /* marges, remplissages, bords, en 64es ; marge auto : résolue */
    int mini, maxi;                  /* sa largeur la plus étroite et la plus large, bordure comprise ; -1 : pas encore */
    int base, base_fin;              /* sa première et sa dernière ligne de base, depuis le haut de sa bordure ; -1 sans */
    int haut_pos, haut_neg, bas_pos, bas_neg, bas_dur;   /* ses marges fondues avec celles de ses enfants */
    int cle_l, cle_h, cle_fl, cle_fh;
    int contenu_h;                   /* la hauteur de son contenu, avant height */
    struct Boite *absolue_suivante;
    struct Item *conteneur;          /* absolue dans un élément en ligne positionné */
    union {
        struct { struct Item *items; struct LigneB *lignes; } f;            /* G_LIGNES */
        struct { const struct Style *groupe; } g;                           /* G_RANGEE */
        struct { struct Colonne *col; int nb; } t;                          /* G_TABLE */
        struct { const char *src; int nat_l, nat_h; unsigned char manque, souple; } i;   /* G_REMPLACE : son image et sa taille naturelle (pixels), 0 inconnue ; manque : sa place en dépend, 2 : de peu, ses attributs donnent ses proportions */
    } u;
};
struct Colonne { struct Lg l; int mini, maxi, x, lf; };

struct Flottant { int x0, x1, y0, y1, cote; };           /* dans le contexte de flux, marges comprises */
struct Flux { struct Flottant *f; int nb, places; int bas[2]; };

#define LIENS_BLOC 256
#define COMPTEURS 48
/* L'adresse d'un élément qu'un script veut voir cliqué (data-cvl, S173) : ce code, son numéro, une fin de ligne, l'adresse sans lui (vide sans). */
#define PAGE_SCRIPT 2
struct Disposition {
    struct Cascade *c;
    struct Reserve *r;               /* celle des boîtes : vidée à chaque mise en page */
    struct Lisse *lisse;
    /* La taille naturelle d'une image d'adresse src, 1 si elle est connue. */
    int (*taille)(void *ctx, const char *src, int *l, int *h);
    /* La famille de lettres (lisse.h) de ce style, dont la première police vient de la page ; NULL sans. */
    int (*police)(void *ctx, const struct Style *s);
    /* L'adresse du lien d'un bouton qui envoie son formulaire (page.h, PAGE_ENVOI) ; NULL sans. */
    const char *(*envoi)(void *ctx, const struct Noeud *n);
    void *ctx;
    int rang;                        /* le numéro de l'élément de liste en construction */
    unsigned short tour;             /* la mise en page en cours, de 2 à 65 535 (style.retenu) */
    struct Boite *racine;
    struct { unsigned nom; int v; } compteurs[COMPTEURS];   /* ceux de counter(), en construisant */
    int nb_compteurs, base_compteurs;
    struct Boite *absolues;
    const char **liens[256];         /* adresse de chaque lien */
    unsigned nb_liens;
    unsigned char partie;            /* un morceau de page (moteur.h) : des boîtes solides s'y trouvent */
    unsigned char sans_liens;        /* S173 : seulement mesurée : data-cvl n'y fait pas de liens */
    int vue_l, vue_h;                /* 64es */
    int bas, droite;                 /* ce que la page occupe */
    unsigned long nb_boites, nb_items, nb_frags;
    int plein;
};

enum { SOLIDE_H, SOLIDE_HAUT, SOLIDE_BAS, SOLIDE_MINI, SOLIDE_MAXI, SOLIDE_BASE, SOLIDE_BASE_FIN };   /* la hauteur de son contenu, ses marges fondues, ses largeurs, ses lignes de base ; en 64es */
int solide(const struct Boite *b, int champ);
int attend_defilement(const struct Boite *b);   /* S171 : une section cachée que rien ne viendra montrer */
/* Construit les boîtes (cascade_styler fait), puis les place dans une fenêtre de vue_l × vue_h pixels. */
int disposer(struct Disposition *d);

/* --- entre les fichiers du moteur --- */

#define PX 64
struct Espace {                      /* où une boîte se dispose */
    int l, h;                        /* le contenu de son conteneur ; h : -1 si sa hauteur n'est pas connue d'avance */
    int fl, fh;                      /* sa bordure imposée (flex, grille, étirée), -1 sinon */
    struct Flux *flux;               /* le contexte de flux où elle est, et sa place dedans */
    int fx, fy;
    int incertaine;                  /* fh vient d'un conteneur dont la hauteur n'est pas dite : elle ne sert pas de base aux pour-cent */
};
int numero_ecrire(int v, int genre, char *b);
void *d_prendre(struct Disposition *d, unsigned long n);
int construire(struct Disposition *d);
struct Boite *boite_nouvelle(struct Disposition *d, struct Boite *parent, struct Noeud *n, const struct Style *s, int genre);
void bords(struct Boite *b, int base);                                      /* m, r, b, d'après la largeur du conteneur */
int cadre_l(const struct Boite *b);                                         /* bords et remplissages, en largeur, en hauteur */
int cadre_h(const struct Boite *b);
void placer_boite(struct Disposition *d, struct Boite *b, const struct Espace *e);   /* dispose b : sa taille, son contenu */
void intrinseques(struct Disposition *d, struct Boite *b);                  /* mini et maxi */
void contributions(struct Disposition *d, struct Boite *b, int *mini, int *maxi);    /* avec ses marges et sa largeur dite, pour son conteneur */
int largeur_dite(const struct Boite *b, struct Lg l, int base);             /* une largeur en bordure, -1 sans */
int hauteur_dite(const struct Boite *b, struct Lg l, int base);
int borner_l(struct Disposition *d, struct Boite *b, int l, int base);      /* min-width et max-width */
int borner_h(const struct Boite *b, int h, int base);
int largeur_ajustee(struct Disposition *d, struct Boite *b, int dispo);
int largeur_mot(struct Disposition *d, struct Boite *b, struct Lg l, int base);   /* min-content, max-content, fit-content ; -1 sinon */     /* au contenu, dans la place */
/* La <legend> d'un <fieldset>, posée sur son bord du haut ; NULL sans. */
struct Boite *legende_de(const struct Boite *b);
int remplacee_taille(struct Disposition *d, struct Boite *b, int base_l, int base_h, int *l, int *h);
void disposer_lignes(struct Disposition *d, struct Boite *b, int cl, int ch, struct Flux *f, int fx, int fy, int *h);
void lignes_intrinseques(struct Disposition *d, struct Boite *b, int *mini, int *maxi);
void disposer_flex(struct Disposition *d, struct Boite *b, int cl, int ch, int *h);
void flex_intrinseques(struct Disposition *d, struct Boite *b, int *mini, int *maxi);
void disposer_grille(struct Disposition *d, struct Boite *b, int cl, int ch, int *h);
void grille_intrinseques(struct Disposition *d, struct Boite *b, int *mini, int *maxi);
void disposer_table(struct Disposition *d, struct Boite *b, const struct Espace *e);
void table_intrinseques(struct Disposition *d, struct Boite *b, int *mini, int *maxi);
void flux_bords(const struct Flux *f, int y, int h, int *g, int *dr, int *suite);
void flottant_placer(struct Disposition *d, struct Boite *b, struct Flux *f, int g, int dr, int y, int base_h, int ox, int oy);
int flux_degager(const struct Flux *f, int degage, int y);
int hauteur_ligne(const struct Disposition *d, const struct Style *s, int sorte, int *montee, int *descente);   /* line-height, et ce qu'il y a de part et d'autre */
int sorte_de(struct Disposition *d, const struct Style *s);
#endif
