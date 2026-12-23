/* rangee.h : des blocs côte à côte (RF4, sonde S92) : les colonnes d'une grille CSS ou d'une suite de flottants.
 *
 * Les colonnes arrivent l'une après l'autre, dans l'ordre de la page. Chacune est mise en page dans sa zone
 * (rangee_colonne rend la mise en page où envoyer son contenu) ; ses lignes sont gardées. À la fin de la rangée, les
 * lignes de même rang, de colonne en colonne, forment une ligne de la page (mep_ligne_composee).
 *
 * Quand les lignes gardées dépassent RANGEE_LIGNES ou RANGEE_MORCEAUX, la colonne en cours est tenue pour la
 * dernière : les rangs déjà connus sont posés, et chacune de ses lignes suivantes est posée dès qu'elle arrive, avec
 * celles des colonnes d'avant au même rang (comme la colonne à gauche de S28) : une longue colonne s'affiche au fil
 * de la lecture. Une colonne qui viendrait encore ensuite est posée sous la rangée, dans sa zone.
 * La mémoire vient de la réserve de la page : les lignes à la première rangée, les morceaux par paquets, au besoin. */
#ifndef RANGEE_H
#define RANGEE_H
#include "mise_en_page.h"

#define RANGEE_LIGNES 512        /* lignes gardées d'une rangée */
#define RANGEE_MORCEAUX 4096     /* leurs morceaux, pris par paquets de RANGEE_PAQUET (la réserve ne donne pas plus de
                                    16 Kio d'un tenant) */
#define RANGEE_PAQUET 512
#define RANGEE_COLONNES 32       /* colonnes distinguées ; au-delà, posées sous la rangée (RF18 : 8 avant) */
#define RANGEE_PAR_LIGNE 160     /* morceaux d'une ligne composée */

struct LigneRangee {
    short colonne, fente;        /* sa colonne, son rang dans la rangée */
    short debut, nb;             /* ses morceaux dans morceaux[] */
};

/* RF90 : au pixel (mise_en_page.h) : une ligne d'une colonne, ses morceaux dans la réserve, à l'ordonnée y de sa colonne. */
#define RANGEE_PX_PAQUET 256
#define RANGEE_PX_PAQUETS 64         /* 16 384 lignes d'une rangée */
struct LignePx {
    long y;
    struct Morceau *morceaux;
    short colonne;
    unsigned short h, nb;
    unsigned char type;
};

struct Rangee {
    struct MiseEnPage *page;     /* la mise en page de la page */
    struct Reserve *reserve;
    struct MiseEnPage colonne;   /* met en page la colonne en cours, dans sa zone */
    struct LigneRangee *lignes;
    struct Morceau *paquets[RANGEE_MORCEAUX / RANGEE_PAQUET];
    int nb_lignes, nb_morceaux;
    int active;                  /* une rangée est ouverte */
    int en_colonne;              /* une colonne est en cours (colonne la met en page) */
    int nb_colonnes;             /* colonnes commencées dans la rangée */
    int fente;                   /* le rang de la prochaine ligne de la colonne en cours */
    int flux;                    /* la colonne en cours est posée au fil de l'eau, avec les colonnes d'avant */
    int directe;                 /* la rangée est posée : les colonnes suivantes vont à la page, sous elle */
    int posees;                  /* les rangs déjà posés (flux) */
    int basculer;                /* la colonne en cours, posée au fil de l'eau, peut passer dans la page */
    int marge_bas;               /* RF38 : la marge basse (pixels) du dernier flottant à hauteur, ou 0 */
    int fin_vides;               /* RF54 : le rang où finit la colonne la plus basse, ses lignes vides en attente comprises */
    short col_g[RANGEE_COLONNES], col_d[RANGEE_COLONNES];   /* la zone de chaque colonne */
    struct Morceau composee[RANGEE_PAR_LIGNE];
    /* RF90 : les lignes de toutes les colonnes, dans l'ordre de leur arrivée ; la hauteur et les fonds de chaque colonne. Les
       « rangs » et les « lignes » des fonctions ci-dessous y sont des pixels. */
    int pixels, nb_px;
    struct LignePx *px[RANGEE_PX_PAQUETS];
    long haut_col[RANGEE_COLONNES];
    short etend_g[RANGEE_COLONNES], etend_d[RANGEE_COLONNES], coupures[RANGEE_COLONNES];   /* mise_en_page.h */
    struct BandeFond *bandes_col[RANGEE_COLONNES];
};

void rangee_ouvrir(struct Rangee *r, struct MiseEnPage *page, struct Reserve *reserve);
/* Une rangée commence (rend 0 sans mémoire : rien ne change). */
int rangee_debut(struct Rangee *r);
/* Une colonne commence dans la zone [gauche, droite) : la mise en page où envoyer son contenu. */
struct MiseEnPage *rangee_colonne(struct Rangee *r, int gauche, int droite);
void rangee_fin_colonne(struct Rangee *r);
/* RF25 : la colonne en cours compte au moins lignes rangs, même vides (un flottant à hauteur CSS sans contenu : une
   vignette en image de fond). Une ligne vide est gardée au dernier rang ; rien ne change si la colonne est déjà
   assez haute, posée au fil de l'eau ou sous la rangée. */
void rangee_hauteur_min(struct Rangee *r, int lignes);
/* RF27 : la colonne en cours commence lignes rangs plus bas (la marge haute d'un flottant) ; rien si elle a déjà des
   lignes, ou si la rangée est posée sous elle-même. */
void rangee_sauter(struct Rangee *r, int lignes);
/* RF49 : les rangs de la colonne c (le dernier de ses lignes gardées, plus un). */
int rangee_rangs(const struct Rangee *r, int c);
/* RF37 : comme rangee_sauter, mais px pixels : les rangs sautés ont la hauteur des lignes que les colonnes d'avant y
   ont (la plus haute ; un rang vide : une ligne), jusqu'au rang le plus proche ; posée au fil de l'eau, px / ligne. */
void rangee_sauter_px(struct Rangee *r, long px);
/* RF80 : la place que prend le contenu de la colonne c (ses lignes gardées, sans leurs bandes de fond) ; 0 si elle est vide
   ou déjà posée. */
int rangee_etendue(const struct Rangee *r, int c, int *gauche, int *droite);
/* RF80 : la colonne c glisse de dx pixels ; ses bandes de fond sont coupées entre gauche et droite. */
void rangee_decaler(struct Rangee *r, int c, int dx, int gauche, int droite);
/* RF80 : chaque colonne au milieu de la hauteur de la plus haute (align-items: center), au rang près. */
/* RF92 : l'unique colonne de la rangée, finie, va au haut de la page, à l'ordonnée y ; la rangée est de nouveau vide. */
void rangee_en_haut(struct Rangee *r, long y);
/* RF90 : celles que la colonne en cours a reçues depuis la ligne ligne0 (nb_px d'alors) descendent de dy. */
void rangee_decaler_depuis(struct Rangee *r, int ligne0, long dy);
void rangee_au_milieu(struct Rangee *r);
/* La rangée finit : ses lignes sont posées dans la page. */
void rangee_fin(struct Rangee *r);
/* La rangée finit en flottant (mep_flottant) : ses lignes iront à côté des lignes suivantes de la page, à gauche
   (cote 1, celles-ci commençant à x) ou à droite (cote 2, s'arrêtant à x). Rend 0 si ce n'est pas possible (rien
   n'est fait : rangee_fin la pose comme d'habitude). */
int rangee_en_flottant(struct Rangee *r, int cote, int x);
/* La colonne en cours, devenue longue (basculer), passe dans la page : les lignes qui restent des colonnes d'avant
   (toutes d'un même côté d'elle) deviennent un flottant de la page, et la rangée finit ; la suite de la colonne va
   à la page, dans sa zone (à l'appelant de la lui donner). Rend 0 si ce n'est pas possible. */
int rangee_basculer(struct Rangee *r);
/* Avant la dernière colonne d'une ligne de grille, de zone [gauche, droite) : les colonnes d'avant (toutes d'un même
   côté d'elle) deviennent un flottant de la page, la rangée finit, et la dernière colonne ira à la page. Rend 0 si
   ce n'est pas possible. */
int rangee_en_cote(struct Rangee *r, int gauche, int droite);
#endif
