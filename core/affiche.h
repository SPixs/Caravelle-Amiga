/* affiche.h : la liste d'affichage du moteur de Rivage Horizon (sonde S160) : ce qu'une page peint, dans l'ordre où Chrome le peint
 * (contextes d'empilement, z-index, flottants, lignes), en pixels de la page. Le peintre (peintre.c) la parcourt à chaque dessin,
 * le clic la parcourt à l'envers. */
#ifndef AFFICHE_H
#define AFFICHE_H
#include "disposer.h"
#include "echelle.h"

enum {
    OP_FOND = 1,                     /* un rectangle plein ; p : ses coins (struct Coins), NULL sans */
    OP_CADRE,                        /* des bords : p : struct Coins */
    OP_TEXTE,                        /* n codes en p, x et l en 64es de pixel, y : sa ligne de base */
    OP_IMAGE,                        /* l'image n */
    OP_FOND_IMAGE,                   /* l'image n en carreaux : p : struct Carreau */
    OP_MASQUE,                       /* la couleur, à travers l'opacité de l'image n en carreaux : p : struct Carreau */
    OP_DEGRADE,                      /* p : struct Degrade */
    OP_PUCE,                         /* style : 1 disque, 2 cercle, 3 carré */
    OP_CHAMP,                        /* le texte du champ n, dans sa boîte de contenu ; p : struct Retrait */
    OP_COCHE,                        /* une case à cocher ; n : 1 ronde, plus 2 si elle est cochée, plus 4 fois (son champ plus un) */
    OP_OMBRE,                        /* p : struct OmbreOp ; son rectangle : tout ce qu'elle touche */
    OP_OMBRE_TEXTE,                  /* l'ombre d'un texte, p : struct OmbreLettres ; son rectangle : tout ce qu'elle touche */
    OP_OMBRE_IMAGE,                  /* celle de l'image n, posée en p : struct Carreau (sans répétition) ; style : son écart type, en pixels */
    OP_LIEN                          /* rien à voir : la surface d'un lien de bloc */
};
enum { TRAIT_SOUS = 4, TRAIT_BARRE = 8, TRAIT_SUR = 16,         /* avec STYLE_GRAS (1) et STYLE_ITALIQUE (2) */
       ENCRE_FOND = 32 };                                       /* background-clip: text : couleur est le numéro de son encre (Affiche.encres) */

struct Coins { short r[4], b[4]; unsigned c[4]; unsigned char a[4], s[4]; };   /* rayons ; épaisseurs, couleurs, opacités et traits des bords */
struct Carreau { int x, y; short l, h; unsigned char repete; int bx, by, bl, bh; };   /* repete : 1 en largeur, 2 en hauteur ; b* : la boîte de l'élément */
/* Une ombre de box-shadow : le rectangle flouté (64es de pixel), ses rayons ; la boîte, en pixels, et ses coins : l'ombre est hors d'elle, ou
   dedans seulement. */
struct OmbreOp { int x0, y0, x1, y1, flou; short rayon[4]; int bx, by, bl, bh; short r[4]; unsigned char dedans; };
#define ARRETS 8
/* rond : de centre (cx, cy) / 2 et de rayons dx / 2 et dy / 2 ; sinon, dans la direction (dx, dy). */
struct Degrade { short rond, nb; int dx, dy, cx, cy; long long base, longueur; struct { int p; unsigned c; unsigned char a; } t[ARRETS]; struct Coins *coins; };

struct Retrait { short x, y, l, h; };    /* du rectangle de l'opération à son contenu : de combien il commence plus loin, et ce qu'il perd */
struct OmbreLettres { const char *t; int n, x, y, blanc; short flou; };   /* le texte, sa place comme OP_TEXTE ; flou : l'écart type, en 64es de pixel */
struct Encre { const struct Degrade *g; int x, y, l, h; };

struct Op {
    unsigned char genre, alpha, sorte, style;
    unsigned short lien, coupe;      /* coupe : son rectangle de découpe, 0 sans */
    int x, y, l, h;
    unsigned couleur;
    int n;
    const void *p;
};
struct Coupe { int x0, y0, x1, y1; short r[4]; };

#define AFFICHE_PAQUET 64
struct PaquetOps { int y0, y1, nb; struct Op op[AFFICHE_PAQUET]; };       /* y0, y1 : ce que ses opérations couvrent */

#define SUR_IMAGE 0x1000000u
#define AFFICHE_ENCRES 64
#define AFFICHE_JAMAIS 0x7FFFFFFF
#define AFFICHE_CACHEE 0x7FFFFFFE    /* pas à l'écran, même en défilant ; mais la page a besoin de sa taille */
enum { AFFICHE_PLACE = 0, AFFICHE_LISTE = -1, AFFICHE_RETOUCHE = -2 };
#define IMAGE_COTE_MAX 8000          /* une image décodée n'a pas de plus grand côté (moteur.c) */
struct Affiche {
    struct Reserve *r;
    struct PaquetOps **paquets;
    int nb_paquets, places;
    unsigned long nb;
    struct Coupe *coupes;
    int nb_coupes, places_coupes;
    struct Encre encres[AFFICHE_ENCRES];   /* S171 : les fonds qui ne se voient qu'à travers des lettres */
    int nb_encres;
    unsigned fond;                   /* celui de la toile */
    int fond_dit;                    /* la page en dit un */
    int hauteur, largeur;            /* de la page, en pixels */
    int plein;
    const struct Lisse *lisse;
    /* L'image src à cette taille, sur cette couleur (plus SUR_IMAGE si une image ou un dégradé est dessous : ses pixels à demi transparents
       demandent alors leur opacité, image.h), à l'ordonnée y (AFFICHE_JAMAIS : aucun point ne s'en voit) : son numéro, 0 pour ne rien poser ; l nul :
       sa taille manque, et la place des boîtes en dépend (AFFICHE_PLACE), ou cette liste seulement (AFFICHE_LISTE), ou les
       boîtes un peu, si ses proportions ne sont pas h / 65536 sur h % 65536 (AFFICHE_RETOUCHE). */
    unsigned (*image)(void *ctx, const char *src, int l, int h, const struct Partie *k, unsigned fond, unsigned lien, int y);   /* k : la partie de l'image qui s'y voit (echelle.h), NULL entière */
    /* La même image, déjà posée à cette taille ou à un pixel près (les proportions de ses attributs, puis les siennes) : son numéro, et sa
       taille dans *l et *h ; 0 sans. */
    unsigned (*proche)(void *ctx, const char *src, int *l, int *h, unsigned fond, unsigned lien, int y);
    /* S194 : l'usage qui vient d'être posé ne montre que ces lignes de l'image : [de, a), aucune si a <= de ; sans cet appel, toutes. NULL : sans intérêt. */
    void (*lignes)(void *ctx, unsigned numero, int de, int a);
    /* Le champ de cet élément (<input>, <select>, <textarea>) : son numéro plus un, 0 sans ; *lien : son numéro de lien. */
    int (*champ)(void *ctx, struct Noeud *n, const struct Boite *b, unsigned *lien);
    void *ctx;
};

/* Fait la liste d'une page disposée ; tout vient de r. Rend 0 si la mémoire manque. */
int affiche_faire(struct Affiche *a, struct Disposition *d, struct Reserve *r);
/* L'opération la plus haute qui porte un lien sous ce point de la page ; NULL sans. */
const struct Op *affiche_a(const struct Affiche *a, int x, int y);
/* Le rectangle d'une opération, en pixels de la page. */
void affiche_rect(const struct Affiche *a, const struct Op *o, int *x, int *y, int *l, int *h);
/* Ce qu'un lien occupe (hors découpe) : rend 0 s'il n'est pas dans la page. */
int affiche_lien(const struct Affiche *a, unsigned lien, int *x, int *y, int *l, int *h);
#endif
