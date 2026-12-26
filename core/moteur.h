/* moteur.h : le moteur de page de Rivage Horizon (sonde S160) : le document (arbre.h), ses feuilles de styles (cascade.h), ses boîtes
 * (disposer.h) et ce qu'elles peignent (affiche.h), tenus ensemble pour une page qui arrive par morceaux.
 *
 * L'appelant donne les octets de la page, demande au moteur les feuilles et les images qu'il veut, les lui apporte dans n'importe
 * quel ordre, et refait la mise en page quand il veut (moteur_disposer) : rien n'est relu, seules les boîtes sont refaites. */
#ifndef MOTEUR_H
#define MOTEUR_H
#include "affiche.h"
#include "page.h"

#define MOTEUR_SITES 3
enum { FEUILLE_VOULUE, FEUILLE_DEMANDEE, FEUILLE_RECUE, FEUILLE_LUE };
struct FeuilleMoteur {
    struct FeuilleMoteur *suivante;  /* dans l'ordre où elles valent */
    const char *adresse;             /* telle qu'écrite ; NULL : un <style> */
    const char *depuis;              /* l'adresse absolue de la feuille qui l'importe ; NULL : la page */
    const char *absolue;             /* la sienne, une fois reçue */
    const char *media, *texte;
    unsigned long n;
    unsigned char etat, importee, demandee, cadre;   /* cadre : arbre.h, AT_CADRE */
};

struct PlaceImage { struct PlaceImage *suivante; int y; };
struct ImageMoteur {
    struct ImagePage ip;             /* ce que l'interface en lit ; ip.lignes : elle est dans la dernière mise en page */
    struct ImageMoteur *homonyme;
    unsigned numero, fond;           /* fond : RVB derrière elle */
    struct Partie cadre;              /* la partie de l'image qui s'y voit (echelle.h) */
    int y;                           /* AFFICHE_JAMAIS : aucun point ne s'en voit, elle n'est pas à charger */
    struct PlaceImage *places;       /* toutes ses places dans la page, dans la réserve de la liste */
    void *fichier;                   /* à l'appelant */
};
struct TailleVoulue { struct TailleVoulue *suivante; const char *src; int y; unsigned char demandee, place, liste; int ratio; void *fichier; };
                                     /* place : celle des boîtes en dépend ; 2 : si ses proportions ne sont pas ratio ; liste : la liste en dépend ; fichier : à l'appelant */

/* Une famille de lettres que la page apporte : ses fichiers par style (gras 1, italique 2). */
enum { POLICE_RIEN, POLICE_VOULUE, POLICE_DEMANDEE, POLICE_LA, POLICE_ECHEC };
struct PoliceMoteur { unsigned famille; const char *src[4]; unsigned char etat[4], optique[4]; short poids[4], corps[4]; };   /* poids, corps : la graisse et la taille demandées, qu'une police variable prend ; optique : variable_optique */

/* S173 : les règles de la même page, mise en page plusieurs fois (places.h) : lues une fois tant que ses feuilles sont les mêmes.
   Elles ont leur arbre, vide : ses mots durent autant qu'elles. Un signe hors du Latin-1 dans un « content » n'y a pas toujours sa largeur. */
#define REGLES_FEUILLES 160
struct FeuilleLue { unsigned long cle; unsigned de, a; unsigned char traits; };   /* ses règles : de + 1 à a ; traits : cascade_traits, et 64 ou 128 : un morceau en a apporté des polices, des couches */
struct ReglesGardees {
    struct Reserve r;
    struct Arbre arbre;
    struct Cascade c;
    unsigned long cle, base;
    unsigned ordre, navigateur;                          /* celui de la dernière règle, avant celles du dernier morceau ; de la dernière du navigateur */
    int pretes;
    struct FeuilleLue lues[REGLES_FEUILLES];             /* dans leur ordre ; nb_lues -1 : trop, on ne les suit plus */
    int nb_lues;
};

struct Moteur {
    struct Reserve doc, boites, liste;   /* le document, ses styles, ses images ; la mise en page ; la liste d'affichage : refaites */
    struct Reserve styles;               /* les règles et les styles à part : une autre largeur les refait */
    struct Arbre arbre;
    struct Cascade cascade;
    struct Disposition d;
    struct Affiche affiche;
    struct Page *page;               /* ses champs et ses formulaires */
    struct FeuilleMoteur *feuilles;
    struct ImageMoteur **images;     /* par numéro */
    unsigned nb_images, places_images, images_d_avant;   /* d_avant : celles des listes précédentes */
    struct ImageMoteur *par_src[256];
    struct TailleVoulue *tailles;
    const char *sites[MOTEUR_SITES]; /* où la page ira chercher ses images : « //hote/… », un par site */
    int nb_sites;
    struct PoliceMoteur polices[LISSE_WEBS];
    int nb_polices;
    int (*taille)(void *ctx, const char *src, int *l, int *h);
    void *ctx;
    const struct Noeud *noeuds_champs[PAGE_CHAMPS];
    const struct Noeud *formulaires[PAGE_FORMULAIRES];
    int places_seules;              /* une mesure : la liste de ce qui se peint ne sert pas */
    int partie;                     /* un morceau de page (AT_BOITE) : les règles gardées, et à leur suite celles des feuilles qu'il contient */
    struct ReglesGardees *gardees;   /* NULL : la page lit ses feuilles elle-même, au fil de leur arrivée */
    int pret;                        /* une mise en page est faite */
    int a_styler, finie;
    int restyles;                    /* de suite, sans relire les feuilles : leurs styles s'ajoutent */
    unsigned long octets;
    void (*instant)(void *ctx, int etape);   /* pour les essais : 1 les styles sont faits, 2 les boîtes, 3 la liste ; NULL sans */
};

/* La distance de l'image à la fenêtre [y0, y1[ de la page, à la plus proche de ses places : 0 si elle s'y voit (S170). */
int moteur_image_loin(const struct ImageMoteur *i, int y0, int y1);
void moteur_ouvrir(struct Moteur *m, struct Page *p, struct Lisse *l, int vue_l, int vue_h, Allouer allouer, Liberer liberer, void *ctx, unsigned long budget);
void moteur_lire(struct Moteur *m, const unsigned char *octets, unsigned long n);
void moteur_terminer(struct Moteur *m);
void moteur_fermer(struct Moteur *m);
/* La fenêtre a une autre taille : les règles (@media) et les styles se referont à la prochaine moteur_disposer. */
void moteur_taille(struct Moteur *m, int l, int h);
/* Une feuille à demander (elle passe à FEUILLE_DEMANDEE), NULL sans ; puis son texte, copié (NULL : elle ne viendra pas). */
struct FeuilleMoteur *moteur_feuille(struct Moteur *m);
void moteur_feuille_venue(struct Moteur *m, struct FeuilleMoteur *f, const char *texte, unsigned long n, const char *absolue);
/* De même, sans copie : l'appelant garde ce texte tant que la page est là. */
void moteur_feuille_tenue(struct Moteur *m, struct FeuilleMoteur *f, const char *texte, unsigned long n, const char *absolue);
/* La police voulue (polices[rang], style) est arrivée : ses octets, dépliés, doivent durer autant que la page (NULL : elle ne viendra pas). */
void moteur_police_venue(struct Moteur *m, int rang, int style, const unsigned char *d, unsigned long n);
/* Toutes les feuilles vues jusqu'ici sont-elles lues ? Chrome ne montre rien avant. */
int moteur_feuilles_finies(struct Moteur *m);
/* Styles, boîtes, liste d'affichage. Rend 0 si la mémoire manque. */
int moteur_disposer(struct Moteur *m);
/* L'ordonnée, en pixels, de l'élément id=nom (ou <a name=nom>) ; -1 sans. */
long moteur_ancre(const struct Moteur *m, const char *nom);
/* Le numéro de data-cvl du champ k de la page, 0 sans (S173). */
long moteur_champ_script(const struct Moteur *m, int k);
/* L'option de ce rang du menu déroulant k : 1 et son texte, 0 après la dernière. moteur_choisir la prend : 1 si le choix a changé. */
int moteur_option(struct Moteur *m, int k, int rang, const char **texte);
int moteur_choisir(struct Moteur *m, int k, int rang);
/* Combien de lettres la page montre : blancs, lettres transparentes et lettres hors de leur découpe ne comptent pas (S173). */
unsigned long moteur_lettres(const struct Moteur *m);
/* Un repère de lecture (S173) : le premier texte assez long à partir de l'ordonnée y ; puis où il est dans la même page, refaite. */
struct Repere { char t[48]; int n, y, rang; };   /* rang : combien de textes pareils le précèdent */
int moteur_repere(const struct Moteur *m, int y, struct Repere *r);      /* 0 sans */
int moteur_retrouver(const struct Moteur *m, const struct Repere *r);    /* l'ordonnée qui lui correspond, -1 sans */
/* La liste seule, quand des tailles d'images qui ne déplacent rien sont arrivées. */
int moteur_lister(struct Moteur *m);
#endif
