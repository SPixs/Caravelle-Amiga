/* tableau.h : les tableaux en colonnes (sonde S15).
 *
 * Seul le tableau le plus intérieur est mis en colonnes : un tableau qui en contient un autre sert à placer des
 * blocs ; il est déroulé, une case après l'autre (tableau_lineariser). Les commandes de mise en page d'une rangée
 * (texte, bloc, saut) sont gardées dans un tampon. Les largeurs des colonnes sont fixées sur les premières rangées
 * (TABLEAU_ECHANTILLON au plus), puis chaque rangée est mise en page dès qu'elle est complète : on lit le début du
 * tableau pendant que la suite arrive (choix A2). Chaque case est mise en page dans sa colonne, et les lignes des
 * cases d'une rangée sont posées côte à côte. Si une rangée seule dépasse le tampon, le tableau est déroulé ; si
 * ses lignes dépassent TABLEAU_LIGNES ou TABLEAU_MORCEAUX, cette rangée est déroulée : rien ne se perd.
 * La mémoire (tampon et morceaux) vient de la réserve de la page, une fois, au premier tableau. */
#ifndef TABLEAU_H
#define TABLEAU_H
#include "mise_en_page.h"

#define TABLEAU_TAMPON 6144      /* octets de commandes des rangées pas encore mises en page */
#define TABLEAU_ECHANTILLON 8    /* rangées lues avant de fixer les largeurs */
#define TABLEAU_COLONNES 16      /* au-delà, les cases suivantes rejoignent la dernière colonne */
#define TABLEAU_CASES 32         /* cases distinguées par rangée ; au-delà, elles rejoignent la dernière */
#define TABLEAU_MORCEAUX 256     /* morceaux des lignes d'une rangée */
#define TABLEAU_LIGNES 128       /* lignes de case d'une rangée */
#define TABLEAU_PAR_LIGNE 64     /* morceaux d'une ligne composée */
#define TABLEAU_CONNUS 32        /* tableaux dont la mesure complète est retenue pour une relecture (S56) */
#define TABLEAU_RANGEES 8        /* RF21 : places que les mesures de largeur laissent aux mesures des rangées (RF16) */

/* La mesure de toutes les rangées d'un tableau (S56) : son numéro dans la page (ses <table> dans l'ordre, à partir
   de 1), ses colonnes, leur plus long mot et leur ligne entière. */
struct MesureTableau {
    unsigned short numero, nb;
    short mini[TABLEAU_COLONNES], maxi[TABLEAU_COLONNES];
};

struct LigneCase {
    short fente;                 /* rang de la ligne dans la rangée */
    short debut, nb;             /* ses morceaux dans morceaux[] */
};

/* RF90 : une ligne d'une case, à son ordonnée dans la rangée. */
struct LigneCasePx {
    struct LigneCasePx *suivante;
    long y;
    struct Morceau *morceaux;
    unsigned short h, nb;
    unsigned char type;
};

struct Tableau {
    struct MiseEnPage *page;     /* la mise en page de la page */
    struct Reserve *reserve;
    unsigned char *tampon;
    struct Morceau *morceaux;
    unsigned long n;             /* octets de commandes dans le tampon */
    unsigned long debut;         /* début de la rangée en cours */
    unsigned long dernier;       /* dernière commande de texte, pour y ajouter la suite ; TABLEAU_AUCUN sinon */
    int actif, en_rangee, en_case, rangees, fixe;
    int base;                    /* marge gauche du tableau, en pixels */
    int fond;                    /* couleur de fond du tableau (indice de la page, 0 sans ; S26) */
    int ecart;                   /* entre deux colonnes, en pixels */
    int nb_colonnes;
    short largeur[TABLEAU_COLONNES], x[TABLEAU_COLONNES];
    struct MiseEnPage cellule;   /* met en page une case dans sa colonne */
    struct LigneCase lignes[TABLEAU_LIGNES];
    int nb_lignes, nb_morceaux, fente;
    int deborde;                 /* la rangée en cours ne tient pas dans lignes[] ou morceaux[] */
    struct Morceau composee[TABLEAU_PAR_LIGNE];
    int place;                   /* MEP_CENTRE, MEP_DROITE ou 0 (S53) */
    int bord;                    /* son bord droit s'il a été décalé ou s'il déborde, 0 sinon : la dernière case
                                    s'y arrête */
    /* Comme Chrome (S56) : la largeur demandée (width, en pixels ou en % de la place ; 0 sans), le numéro du tableau,
       la mesure de toutes ses rangées, celles retenues pour une relecture et celles données par l'appelant, et le
       bord droit du tableau le plus large de la page. */
    int cible_px, cible_pc;
    unsigned numero;
    int connu;
    int mini_tout[TABLEAU_COLONNES], maxi_tout[TABLEAU_COLONNES], nb_tout;
    int mini_ech[TABLEAU_COLONNES], maxi_ech[TABLEAU_COLONNES], nb_ech;   /* celle de l'échantillon */
    struct MesureTableau retenues[TABLEAU_CONNUS];
    int nb_retenues;
    int differences;             /* tableaux dont la mesure complète diffère de celle qui a servi (S60) */
    const struct MesureTableau *connues;
    int nb_connues;
    int sures;                   /* les mesures connues viennent des mêmes octets (la relecture) : pas à refaire (S62) */
    int droite_max;
    /* RF90 : entre deux rangées, en pixels ; la case en cours de mise en page. */
    int ecart_rangs, commence;
    struct LigneCasePx *premiere_px, *derniere_px;
};

#define TABLEAU_AUCUN 0xFFFFFFFFUL

void tableau_ouvrir(struct Tableau *t, struct MiseEnPage *page, struct Reserve *reserve);
/* Commence un tableau en colonnes, de marge gauche base et de fond donné ; rend 0 sans mémoire (le tableau reste
   déroulé). */
/* place : MEP_CENTRE ou MEP_DROITE pour un tableau placé au centre ou à droite de la page (S53), 0 sinon. */
int tableau_debut(struct Tableau *t, int base, int fond, int place);
/* La largeur demandée du tableau qui commence (S56) : width en pixels, ou en % de la place (0 sans), et son
   numéro dans la page ; après tableau_debut. */
void tableau_cible(struct Tableau *t, int px, int pc, unsigned numero);
/* Les mesures connues d'une lecture précédente (S56), après tableau_ouvrir ; le tableau garde le pointeur. */
void tableau_connues(struct Tableau *t, const struct MesureTableau *m, int nb, int sures);
int tableau_actif(const struct Tableau *t);
/* fond : indice de couleur de la page, 0 sans (S26) ; une case sans fond prend celui de sa rangée, puis celui du
   tableau. */
void tableau_rangee(struct Tableau *t, int fond);
/* colspan 0 : toute la largeur (légende) ; sans_coupure : <td nowrap>, sa ligne entière compte comme son plus long mot
   dans le calcul des largeurs (S39). */
/* alignement : ALIGNE_* (S41) ; valign : VALIGNE_* (S54), VALIGNE_ABSENT pour le milieu. */
void tableau_case(struct Tableau *t, int colspan, int fond, int sans_coupure, int alignement, int valign);
void tableau_fin_rangee(struct Tableau *t);
/* RF90 : l'écart des rangées du tableau qui commence ; la hauteur demandée et les remplissages, en pixels, de la rangée ou de la
   case qui vient d'être ouverte. Sans effet hors du mode au pixel. */
void tableau_ecart(struct Tableau *t, int px);
void tableau_pixels(struct Tableau *t, int hauteur, int haut, int bas);
/* Ce que la page met dans une case. Hors case, les blocs et sauts sont ignorés, et le texte ouvre une case. Si le
   tableau est déroulé en cours de route, ces appels vont directement à la mise en page de la page. */
void tableau_texte(struct Tableau *t, const char *texte, int n, int style, unsigned lien);
void tableau_bloc(struct Tableau *t, int lignes_avant, int marge);
void tableau_saut(struct Tableau *t);
void tableau_regle(struct Tableau *t);
/* Une image dans la case en cours (S24) : posée dans sa colonne, côte à côte avec les images qui la suivent sans
   texte ; une image plus large que sa case fait dérouler la rangée. */
void tableau_image(struct Tableau *t, unsigned numero, unsigned lien, int largeur, int lignes);
void tableau_lineariser(struct Tableau *t);          /* déroule ce qui est gardé ; le tableau n'est plus actif */
/* Le déroulement en morceaux (S37), pour que la rangée en cours garde la colonne à gauche de S28 :
   tableau_deux_cases rend 1 si la rangée en cours a exactement deux cases, la seconde ouverte, la première sans
   colspan, et la position de leurs commandes dans le tampon ; tableau_derouler rejoue [a, b) comme déroulé (CMD_CASE
   fait 3 octets) ; tableau_garde : la fin du tampon ; tableau_fin_deroule : le tableau n'est plus actif. */
int tableau_deux_cases(const struct Tableau *t, unsigned long *c1, unsigned long *c2);
void tableau_derouler(struct Tableau *t, unsigned long a, unsigned long b);
unsigned long tableau_garde(const struct Tableau *t);
void tableau_fin_deroule(struct Tableau *t);
void tableau_fin(struct Tableau *t);                 /* </table> : met en page ce qui reste */
#endif
