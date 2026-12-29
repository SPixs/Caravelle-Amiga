/* mise_en_page.h : du texte stylé aux lignes à dessiner, au fil du flux (choix A2, A4, A8).
 *
 * La mise en page ne connaît ni l'Amiga ni le PC : elle reçoit un gabarit (largeur utile, hauteur d'une ligne,
 * chasse de chaque caractère dans chaque style) et rend des lignes faites de morceaux positionnés. Avec le même
 * gabarit, le PC et l'Amiga produisent exactement les mêmes lignes (choix A8).
 * Chaque ligne terminée est rangée aussitôt : l'interface peut la dessiner pendant que la suite arrive.
 * Toute la mémoire vient de la réserve de la page ; quand elle s'épuise, la mise en page s'arrête et le dit. */
#ifndef MISE_EN_PAGE_H
#define MISE_EN_PAGE_H
#include "lisse.h"
#include "reserve.h"

enum {
    STYLE_GRAS = 1,
    STYLE_ITALIQUE = 2,          /* les deux premiers bits choisissent la table de chasse */
    STYLE_SOULIGNE = 4,
    STYLE_LIEN = 8,
    STYLE_PRE = 16,
    STYLE_TITRE = 32,            /* texte d'un titre h1 à h6 : l'interface le dessine dans sa couleur (S17) */
    STYLE_IMAGE = 64,            /* une tranche d'image : morceau sans texte, n = numéro de l'image (S21) */
    STYLE_FOND = 128             /* une bande de fond : morceau sans texte, de x à x + n, couleur reserve_ (S26) ;
                                    RF43 : interligne non nul, un trait de cette épaisseur centré dans la ligne */
};

/* Le style passé à mep_texte peut porter une couleur de la page (S26) : style | MEP_COULEUR(indice), indice de 1 à
   255 dans la table des couleurs de la page, 0 pour la couleur par défaut. Elle est rangée dans reserve_ du
   morceau de texte. */
#define MEP_COULEUR(indice) ((indice) << 8)

/* Un morceau d'image (STYLE_IMAGE) porte la tranche numéro reserve_ (de hauteur_ligne pixels) de l'image numéro
   n, posée à son x ; son lien est celui de l'image ; il n'a pas de texte. Une ligne d'image ne porte que de tels
   morceaux (une bande d'images côte à côte, S24 ; reserve_ de la ligne : la tranche de la première). Une ligne de
   texte composée (rangée de tableau) peut en porter aussi, au milieu de morceaux de texte (S24). */
enum { LIGNE_TEXTE, LIGNE_REGLE, LIGNE_IMAGE };

struct Gabarit {
    int largeur;                 /* largeur utile, en pixels */
    int hauteur_ligne;           /* en pixels */
    int hauteur_pixel;           /* 2 : pixels deux fois plus hauts que larges (Classic) ; sinon 1 (S21) */
    unsigned char chasse[32][256];/* avance de chaque caractère Latin-1 : tables 0 à 3, la police de la page en
                                    normal, gras, italique, gras italique ; 4 à 7, la même chose pour le texte
                                    préformaté, écrit avec la police de l'écran (S31) ; 8 à 11 et 12 à 15, les
                                    tailles « grand » et « très grand » de la police de la page (S43) ; 16 à 19, la
                                    taille « petit » (RF7) ; 20 à 23, la taille « titre » (RF39) ; 24 à 27, la taille
                                    « géant » (RF40) ; 28 à 31, la taille « intertitre » (RF61). Voir MEP_TABLE et
                                    MEP_TABLE_T (MEP_TABLES). */
    int ligne_taille[7];         /* la hauteur de ligne de chaque taille (S43) ; [0] = hauteur_ligne (MEP_TAILLES) */
    struct Lisse *lisse;         /* RF85 : les lettres lissées (Rivage Horizon), à leur vraie taille ; NULL : les tables chasse */
    int interligne_css;          /* RF11 : 1 si une ligne prend aussi le line-height de ses morceaux (Horizon) */
    int au_pixel;                /* S200 : 1 si des polices en points se mettent aussi en page au pixel (RF90) ; les lettres lissées, toujours */
};

/* La table de chasse d'un style : le gras et l'italique (deux bits), et la police du texte préformaté (S31). */
#define MEP_TABLES 32
#define MEP_TAILLES 7                /* RF7 : normal, grand, très grand, petit (numéro 3) ; RF39 : titre (numéro 4) ;
                                        RF40 : géant (numéro 5) ; RF61 : intertitre (numéro 6) */
#define MEP_TABLE(style) (((style) & 3) | (((style) & STYLE_PRE) ? 4 : 0))
/* La taille d'un morceau de texte (S44) : 0 normal, 1 grand, 2 très grand (3 petit, 4 titre, 5 géant). Elle voyage avec le style passé à
   mep_texte, dans les bits 5 à 7 de l'octet de la couleur (MEP_COULEUR : les couleurs tiennent dans 5 bits), et se
   range dans reserve_ du morceau avec elle. */
#define MEP_TAILLE(t) ((t) << 13)
/* RF11 : le line-height de Chrome du texte (pixels, 0 à 255 ; 0 : normal), dans les bits 16 à 23 du style passé à
   mep_texte ; il se range dans le champ interligne du morceau. */
#define MEP_INTERLIGNE(px) ((px) << 16)
/* RF85 : la sorte des lettres lissées (lisse.h : taille, famille, interlettrage), dans les bits 24 à 30 ; elle se range dans le
   champ police du morceau, et passe avant la taille. */
#define MEP_POLICE(sorte) ((sorte) << 24)
#define MEP_POLICE_DE(style) (((style) >> 24) & 0x7F)
#define MEP_TAILLE_DE(style) ((((style) >> 13) & 7) > 6 ? 3 : (((style) >> 13) & 7))
#define MORCEAU_TAILLE(m) (((m)->reserve_ >> 5) > 6 ? 3 : ((m)->reserve_ >> 5))
#define MORCEAU_COULEUR(m) ((m)->reserve_ & 0x1F)
/* Le style complet d'un morceau de texte (taille et couleur comprises), comme passé à mep_texte. */
#define MORCEAU_STYLE(m) ((m)->style | ((m)->reserve_ << 8) | MEP_POLICE((m)->police))
/* La table d'un style dans une taille (S43) : le préformaté garde la police de l'écran, toujours en taille 0. */
#define MEP_TABLE_T(style, taille) \
    (((style) & STYLE_PRE) || !(taille) ? MEP_TABLE(style) : 4 + 4 * (taille) + ((style) & 3))

struct Morceau {
    short x;                     /* depuis le bord gauche de la zone utile */
    unsigned short n;            /* octets de texte */
    unsigned char style;
    unsigned char reserve_;
    unsigned char interligne;    /* RF11 : le line-height de Chrome de son texte, en pixels (0 : normal) */
    unsigned char police;        /* RF85 : la sorte de ses lettres lissées, 0 sans */
    unsigned short lien;         /* numéro de lien, 0 sans lien */
    char *texte;                 /* Latin-1, sans zéro final */
};

struct Ligne {
    long y;                      /* haut de la ligne, en pixels depuis le haut de la page */
    unsigned short nb;           /* morceaux */
    unsigned char type;
    unsigned char reserve_;
    unsigned short hauteur;      /* en pixels (S42) ; celle du gabarit jusqu'aux tailles de texte */
    struct Morceau *morceaux;
};

/* RF90 : avec les lettres lissées, la mise en page est au pixel : les vides demandés (mep_bloc) sont des pixels, chaque ligne
   d'une colonne garde son ordonnée et sa hauteur (deux lignes de colonnes voisines se chevauchent en hauteur ; l'index reste trié
   par ordonnée), et le fond d'un bloc est un rectangle à part, dans l'ordre de leurs ouvertures : ceux des parents d'abord. */
struct BandeFond {
    struct BandeFond *suivante;
    long y, h;                   /* y : -1 tant que rien n'est posé dans le bloc */
    short x, l;
    unsigned char couleur, bord, rayon;   /* indice de fond, 0 : rien que son cadre ; jusqu'aux bords de la vue (RF57) ; coins arrondis (RF89) */
    unsigned char cadre, trait;  /* S200 : la couleur de sa bordure (indice de la page, 0 sans), et son épaisseur en pixels du CSS */
};

/* S200 : ce qu'une rangée d'un cadre a de peint, pour les deux peintres (peinture.c, src/vue.c) : le même, au point près. Un coin rond prend les points dont le centre est dedans ; hp :
   la hauteur d'un point de l'écran en pixels du CSS. */
static inline int mep_retrait_coin(int r, int hp, int j)     /* ce que le coin laisse vide dans sa rangée j, comptée du bord */
{
    const long dy = 2L * r - (2L * j + 1) * hp;
    int i = 0;
    while (i < r && (2L * (r - i) - 1) * (2L * (r - i) - 1) + dy * dy > 4L * r * r) i++;
    return i;
}
struct CadreRangee { int g0, d0, g1, d1; };                  /* peint de g0 à d0, sauf de g1 à d1 (d1 < g1 : tout) */
static inline void mep_cadre_rangee(int l, int h, int hp, int rayon, int trait, int y, struct CadreRangee *c)
{
    const int ey = (trait + hp - 1) / hp, max = (l < h * hp ? l : h * hp) / 2, b = h - 1 - y, j = y < b ? y : b;   /* j : du bord le plus proche */
    int r = rayon & 31, k;
    if (r > max) r = max;
    if (rayon & (y < b ? 0x20 : 0x40)) r = 0;                /* des coins carrés */
    c->g0 = j * hp < r ? mep_retrait_coin(r, hp, j) : 0;
    c->d0 = l - 1 - c->g0;
    c->g1 = 1, c->d1 = 0;
    if (j < ey) return;
    k = r - trait;
    c->g1 = trait + (k > 0 && (j - ey) * hp < k ? mep_retrait_coin(k, hp, j - ey) : 0);
    c->d1 = l - 1 - c->g1;
}

#define MEP_PAQUET 256           /* lignes par paquet de l'index */
#define MEP_PAQUETS 512          /* donc 131 072 lignes au plus */
#define MEP_MOT 48               /* un mot plus long est coupé */
/* La ligne en cours : assez d'octets et de morceaux pour 1920 pixels de lettres de 2 pixels (G2, S76). Une ligne
   rangée ne prend que sa taille exacte. Si une ligne ne peut plus prendre un mot entier, elle est rangée avant lui
   (placer_mot) : une limite de stockage ne coupe jamais un mot qui tient en largeur. */
#define MEP_LIGNE 1024           /* octets de texte de la ligne en cours */
#define MEP_MORCEAUX 1024        /* morceaux de la ligne en cours */
#define MEP_DETACHE 6            /* RF58 : morceaux et caractères d'un flottant à droite détaché de sa ligne */
#define MEP_DETACHE_TEXTE 96
/* RF63 : les rangées du haut d'une police de h rangées qui n'ont jamais d'encre, hors lettres accentuées (contrôlé par
   tests/polices.py) : une ligne serrée par son line-height les laisse déborder sur celle du dessus. */
#define MEP_HAUT_LIBRE(h) ((h) / 8)
#define MEP_NIVEAU_TABLEAU 1000  /* RF57 : le niveau du fond des cases d'un tableau, plus profond que la page */
#define MEP_BANDE 16             /* images côte à côte dans une bande ; au-delà, une autre bande commence */
#define MEP_COLONNE 128          /* lignes d'une colonne mise de côté (S28) */
#define MEP_FLOTTANT 256         /* RF13 : lignes d'un flottant (RF4), une colonne de tableau déroulé comprise */
#define MEP_COLONNE_CASE 32      /* lignes mises de côté pour une colonne à gauche (S28) */

struct MiseEnPage {
    const struct Gabarit *g;
    struct Reserve *reserve;
    struct Ligne *paquets[MEP_PAQUETS];
    unsigned long nb_lignes;
    long y;                      /* haut de la prochaine ligne */
    int espace_avant;            /* lignes vides demandées avant le prochain bloc */
    int marge;                   /* marge gauche du bloc en cours, en pixels */
    int pleine;                  /* plus de mémoire, ou plus de place dans l'index : tout le reste est ignoré */
    /* la ligne en cours */
    char texte[MEP_LIGNE];
    int n_texte;
    struct Morceau morceaux[MEP_MORCEAUX];
    int nb_morceaux;
    int x;                       /* position du prochain caractère, depuis la marge */
    int marge_ligne;             /* marge de la ligne en cours, fixée à son premier caractère */
    /* le mot en cours */
    char mot[MEP_MOT];           /* l'espace insécable y est déjà une espace : il ne coupe pas le mot */
    int n_mot;
    struct SegmentMot {          /* caractères consécutifs du mot de même style (couleur comprise) et même lien */
        unsigned char debut;
        int style;                  /* RF11 : avec le line-height (bits 16 à 23) */
        unsigned short lien;
        long largeur;               /* RF85 : en 64es de pixel */
    } segments[MEP_MOT];
    int nb_segments;
    long largeur_mot;            /* RF85 : en 64es de pixel, comme reste, ce qui dépasse x (0 à 63) */
    int reste;
    int espace;                  /* un blanc attend entre le mot précédent et le suivant */
    int espace_style;
    unsigned short espace_lien;
    /* la zone : de 0 à la largeur du gabarit pour la page ; une colonne pour une case de tableau (tableau.h) */
    int gauche, droite;
    /* si non nul, chaque ligne terminée lui est donnée (morceaux en position définitive, texte valable le temps de
       l'appel ; vides : lignes vides demandées avant elle) au lieu d'être rangée ; une ligne vide a nb = 0 */
    void (*sortie)(void *ctx, int vides, const struct Morceau *morceaux, int nb);
    void *ctx_sortie;
    /* RF90 : le mode au pixel, et la sortie d'une colonne dans ce mode : une ligne finie, ses morceaux et leur texte dans la
       réserve, à l'ordonnée y de la colonne. */
    int pixels;
    void (*sortie_px)(void *ctx, long y, int h, int type, struct Morceau *morceaux, int nb);
    struct Ligne *flot[2];       /* les lignes à venir du flottant à gauche (0) et à droite (1), triées */
    int nb_flot[2], suite_flot[2];
    int flot_absolu;             /* celui de gauche est une image en position absolue : clear ne la voit pas */
    long bas_flot[2];            /* leur bas, 0 sans flottant */
    struct BandeFond *bandes, *derniere_bande, *bande_attente;   /* celles dont y attend la prochaine ligne : de là à la fin */
    int haut_texte, haut_max;    /* la hauteur de la dernière ligne de texte ; de la plus haute ligne de la page */
    int etend_g, etend_d;        /* ce que ses lignes occupent, remplissages des éléments en ligne compris (d < 0 : rien) */
    int coupures;                /* lignes coupées faute de place */
    int inserees;                /* RF92 : lignes ajoutées parmi celles déjà posées (mep_inserer) */
    int ouvertes;                /* les fonds de blocs ouverts autour d'ici */
    int dernier_h;               /* et sa hauteur */
    long dernier_y;              /* l'ordonnée de la dernière ligne posée (mep_joindre_dessus) */
    int en_zone;                 /* RF74 : la zone est une colonne d'une rangée (rangee.h) : ses lignes s'y alignent */
    /* la bande d'images en attente (S24) : des images qui se suivent sans texte se posent côte à côte ; la bande
       devient des lignes d'image dès que du texte, un bloc, un saut ou la fin arrive */
    struct ImageBande {
        unsigned short numero, lien;
        short x, largeur;
        unsigned char lignes;
    } bande[MEP_BANDE];
    int nb_bande;
    int bande_x;                 /* bord droit de la dernière image de la bande */
    int trop_large;              /* une image plus large que la zone a été posée (une case trop étroite) */
    /* La hauteur en pixels de l'image numéro n (S46), donnée par la page : une ligne faite seulement d'images prend
       celle de sa plus haute tranche. Sans elle (0), une telle ligne garde la hauteur de ligne. */
    int (*hauteur_image)(void *ctx, unsigned numero);
    int (*largeur_image)(void *ctx, unsigned numero);   /* sa largeur, pour aligner une ligne (S52) */
    void *ctx_image;
    int alignement;              /* des lignes finies de la page (S52) : 2 centre, 3 droite (ALIGNE_* de html.h) */
    unsigned long finies;        /* RF20 : les lignes finies (pour savoir si un repère est encore sur la ligne en cours) */
    int couper;                  /* RF20 : le prochain caractère commence un morceau (au repère) */
    int pousse_x;                /* RF20 : à la fin de la ligne en cours, ses morceaux depuis ce x (depuis sa marge) vont
                                    au bord droit ; -1 sans */
    int pousse_fin;              /* RF30 : -1, ou seuls ceux de pousse_x à ce x y vont (un flottant à droite) ; ceux
                                    d'après prennent leur place */
    unsigned short nb_flottants; /* RF32 : les flottants posés (mep_flottant) */
    /* RF58 : la ligne en cours a commencé par un flottant à gauche en ligne (flot_ligne : son numéro, comme finies), le
       dernier finit à flot_fin ; en_flottants : la dernière ligne finie n'était faite que d'eux ; droite_m, droite_t :
       les morceaux et le texte d'un flottant à droite détaché (mep_detacher_droite). */
    unsigned long flot_ligne, apres_image;   /* apres_image : la ligne en cours suit une image posée (son numéro) */
    int flot_fin;
    unsigned char en_flottants;
    struct Morceau droite_m[MEP_DETACHE];
    char droite_t[MEP_DETACHE_TEXTE];
    short *elastique;            /* RF59 : la largeur d'un champ qui remplira sa ligne (mep_elargir), ou 0 */
    int elastique_rang, elastique_plein;   /* son rang dans la ligne en cours ; toute la place, ou 72 pixels au plus */
    unsigned long elastique_ligne;
    int champ_fin;               /* le bord droit du dernier champ élargi, et sa ligne (comme finies) */
    unsigned long champ_ligne;
    unsigned char apres_bouton;  /* RF46 : un bouton vient d'être posé (mep_bande_derriere) */
    /* le fond en cours (S26) : chaque ligne de la page en porte une bande, de fond_x au bord droit ; les lignes
       vides entre deux lignes de même fond en portent une aussi */
    int fond, fond_x;
    /* RF57 : son bord droit (0 : celui de la zone), la profondeur de son élément dans la page (-1 sans fond), et s'il va
       jusqu'aux bords de la vue ; vides : le fond des lignes vides demandées, le moins profond depuis la dernière ligne
       (les marges entre deux boîtes sont à leur parent). */
    int fond_d, fond_niveau, fond_bord;
    struct FondVides {
        int fond, x, d, niveau, bord;
    } vides;
    int fond_page;               /* la couleur du fond de la page : un fond de cette couleur n'est pas posé */
    unsigned long posees;        /* lignes rangées, dans l'index ou mises de côté (la première n'a pas de vide) */
    /* La colonne à gauche (S28). Pendant une mise de côté, les lignes de la page vont dans mises[] au lieu de
       l'index (et y avance comme si elles étaient posées) ; elles attendent ensuite d'être posées telles quelles
       (mep_poser) ou de devenir la colonne (mep_colonne) : chaque ligne suivante de la page porte alors, devant
       ses morceaux, ceux de la ligne de même rang de la colonne, tant qu'il en reste. */
    int mise_de_cote;            /* une mise de côté est en cours */
    struct BandeFond *bande_cote, *bande_colonne;   /* S200 : le dernier fond posé avant elle ; celui de la colonne, jusqu'à ce qu'elle finisse */
    struct BandeFond *bande_suite;                  /* S203 : celui de ce qui est à côté d'elle, de même */
    int limite;                  /* au-delà de ce bord droit, la mise de côté s'arrête : trop large */
    struct Ligne mises[MEP_COLONNE];
    unsigned char mises_alignement[MEP_COLONNE];   /* l'alignement de chacune, appliqué si elle est posée (S52) */
    int nb_mises;
    long mises_y;                /* ordonnée de la première */
    struct Ligne colonne[MEP_FLOTTANT];
    int nb_colonne, colonne_suivante;
    long colonne_y;
    int haut_de_case;            /* la prochaine ligne est la première à côté de la colonne : pas de vide avant */
    long colonne_rang;           /* les rangs posés à côté de la colonne, lignes et vides (S44 : pas l'ordonnée) */
    /* RF4 : la colonne est celle d'un flottant (mep_flottant) : 1 à gauche, 2 à droite (0 : S28) ; tant qu'il en
       reste une ligne au rang de la ligne en cours, celle-ci commence après cote_x (à gauche) ou s'arrête avant
       (à droite) : le texte contourne le flottant. */
    int cote, cote_x;
    /* RF4 : un flottant à droite, à côté du précédent (à gauche, dans colonne) : ses lignes, leur rang, et le bord
       droit des lignes à côté de lui. */
    struct Ligne droite_l[MEP_FLOTTANT];
    int nb_droite, droite_suivante, droite_x;
    long droite_y, droite_rang;
    /* RF38 : un flottant fait des seules tranches d'une image (une vignette) finit à la hauteur de l'image : les
       pixels des rangs posés à côté de lui depuis son premier (colonne_px), et cette hauteur (colonne_fin ; 0 : un
       autre flottant, qui finit après sa dernière ligne). De même à droite. */
    long colonne_px, droite_px;
    int colonne_fin, droite_fin;
};

/* RF2 : les symboles (symboles.h) prennent, dans chaque table, la chasse du chiffre « 0 ». À appeler une fois les
   tables remplies, partout où un gabarit est fait (vue, description, rendu). */
void gabarit_symboles(struct Gabarit *g);
void mep_ouvrir(struct MiseEnPage *m, const struct Gabarit *g, struct Reserve *reserve);
/* Les fonctions qui donnent la hauteur (S46) et la largeur (S52) d'une image, après mep_ouvrir. */
void mep_hauteurs_images(struct MiseEnPage *m, int (*hauteur)(void *ctx, unsigned numero),
                         int (*largeur)(void *ctx, unsigned numero), void *ctx);
/* L'alignement des lignes finies à partir de maintenant (S52) : MEP_CENTRE, MEP_DROITE, sinon à gauche. Seules les
   lignes de la page bougent (pas celles d'une case mise en page à part, ni les rangées composées d'un tableau). */
#define MEP_CENTRE 2
#define MEP_DROITE 3
void mep_aligner(struct MiseEnPage *m, int alignement);
/* Le bord droit des lignes de la page (S56) : la largeur de la vue, ou celle de la page élargie par un tableau. */
void mep_largeur(struct MiseEnPage *m, int droite);
/* Une mise en page de case : la zone [gauche, droite), ses lignes données à sortie, sans réserve ni index. */
void mep_ouvrir_zone(struct MiseEnPage *m, const struct Gabarit *g, int gauche, int droite,
                     void (*sortie)(void *ctx, int vides, const struct Morceau *morceaux, int nb), void *ctx);
/* Du texte en flux : les blancs sont déjà réduits à des espaces simples, sauf avec STYLE_PRE (\n coupe la ligne). */
void mep_texte(struct MiseEnPage *m, const char *texte, int n, int style, unsigned lien);
/* RF90 : la ligne qui commence dépasse de px pixels à gauche de sa marge (la puce d'une liste) ; le blanc en attente est oublié
   (entre deux enfants d'une rangée flex). */
void mep_suspendre(struct MiseEnPage *m, int px);
void mep_sans_blanc(struct MiseEnPage *m);
/* RF87 : où en est la ligne : ce qui suit y commence (le blanc en attente est posé). */
struct Marque { struct MiseEnPage *m; unsigned long ligne; short x, i; };
void mep_marquer(struct MiseEnPage *m, struct Marque *q);
/* RF89, RF90 : la boîte d'un bouton derrière ce qui suit la marque, posée avant sa marge gauche (gauche) ; droite, l'autre marge ;
   hauteur (0 : la ligne) ; rayon et coins (BOITE_COINS). */
void mep_bouton(struct MiseEnPage *m, const struct Marque *q, int couleur, int gauche, int droite, int hauteur, int rayon, int coins);
/* RF90 : ce qui suit la marque prend au moins cette largeur (un inline-block à width) ; centre : son contenu au milieu. */
void mep_largeur_min(struct MiseEnPage *m, const struct Marque *q, int largeur, int centre);
/* RF90 : un filet vertical dans la ligne en cours. */
void mep_filet(struct MiseEnPage *m, int couleur, int largeur, int hauteur);
/* RF92 : la ligne en cours fait au moins cette hauteur (un inline-block et ses remplissages). */
void mep_haut_ligne(struct MiseEnPage *m, int hauteur);
/* RF87 : un trait sous (ou sur) ce qui suit la marque : de x pixels après elle, long de largeur (0 : jusqu'ici), haut de h, dy
   pixels sous la ligne de base. */
void mep_trait_sous(struct MiseEnPage *m, const struct Marque *q, int couleur, int x, int largeur, int h, int dy);
#define FOND_TRAIT 0x40              /* dans police d'un morceau STYLE_FOND : un trait, sa hauteur (1 à 31), dy + 1 024 dans lien */
#define FOND_BOITE 0x80              /* dans police d'un morceau STYLE_FOND : une boîte, ses coins (0 à 31), sa hauteur dans lien */
/* RF90 : le fond d'un bloc de x à d ; il commence à sa première ligne, et mep_bande_fermer lui donne sa hauteur. */
struct BandeFond *mep_bande_ouvrir(struct MiseEnPage *m, int couleur, int x, int d, int bord, int rayon);
void mep_bande_fermer(struct MiseEnPage *m, struct BandeFond *b);
void mep_bande_poser(struct MiseEnPage *m, int couleur, int x, int d, long y, long h);   /* déjà placée : une case */
/* RF90 : les vides demandés sont posés : l'ordonnée de ce qui suit. */
long mep_ordonnee(struct MiseEnPage *m);
/* RF90 : les lignes et les fonds d'une rangée (rangee.c), déjà dans la réserve et triés par ordonnée, sont posés à partir
   d'ici ; puis la page reprend h pixels plus bas. */
void mep_poser_ligne(struct MiseEnPage *m, long y, int h, int type, struct Morceau *morceaux, int nb);
void mep_poser_bandes(struct MiseEnPage *m, struct BandeFond *b, long y);
void mep_descendre(struct MiseEnPage *m, long h);
/* RF92 : nb lignes (dans la réserve, triées) à leur place parmi celles de la page, déjà posées. Rend 0 sans mémoire. */
int mep_inserer(struct MiseEnPage *m, const struct Ligne *lignes, int nb);
/* RF92 : une ligne de la page porte-t-elle du texte ou une image dans ce rectangle ? */
int mep_occupe(const struct MiseEnPage *m, long y, long h, int g, int d);
/* RF90 : les lignes posées depuis ligne0 (nb_lignes d'alors) et les fonds depuis b0 (derniere_bande d'alors) descendent de dy. */
void mep_decaler_depuis(struct MiseEnPage *m, unsigned long ligne0, const struct BandeFond *b0, long dy);
/* RF90 : un flottant de nb lignes (triées, y depuis son haut) et de h pixels. */
int mep_flottant_px(struct MiseEnPage *m, struct Ligne *lignes, int nb, int cote, int x, long h);
/* Un nouveau bloc : termine la ligne, demande lignes_avant lignes vides (les demandes se fondent : on garde la plus
   grande) et fixe la marge gauche du bloc, en pixels. */
void mep_bloc(struct MiseEnPage *m, int lignes_avant, int marge);
void mep_saut(struct MiseEnPage *m);          /* <br> : termine la ligne, ou ajoute une ligne vide */
/* Le fond des lignes suivantes : couleur (0 : aucun) à partir de x ; la ligne en cours est d'abord terminée. Un fond
   de la couleur fond_page n'est pas posé : sous lui, il n'y a que le fond de la page (même image). */
void mep_fond(struct MiseEnPage *m, int couleur, int x, int d, int niveau, int bord);
/* RF57 : la bande du fond en cours (style STYLE_FOND), pour une ligne posée par un autre (rangee_hauteur_min). */
void mep_bande_du_fond(const struct MiseEnPage *m, struct Morceau *d);
/* La colonne à gauche (S28). mep_mettre_de_cote : les lignes suivantes sont mises de côté (rend 0 si une mise de
   côté ou une colonne est déjà en cours) ; elle s'arrête d'elle-même, en posant tout, au-delà de MEP_COLONNE
   lignes ou si une ligne dépasse limite. mep_fin_de_cote : termine la ligne en cours et arrête la mise de côté ;
   rend le nombre de lignes qui attendent. mep_poser : les pose telles quelles. mep_colonne : elles deviennent la
   colonne (bandes de fond coupées à largeur) ; la page reprend à l'ordonnée de la première. mep_fin_colonne :
   termine la ligne en cours et pose les lignes de la colonne qui restent. */
int mep_mettre_de_cote(struct MiseEnPage *m, int limite);
/* Le bord droit des morceaux de texte d'une ligne (les images et les bandes ne comptent pas) (S41). */
/* RF85 : la largeur d'un morceau de texte, en pixels (arrondie), avec les polices du gabarit ; celle d'un texte, en 64es. */
int mep_largeur_morceau(const struct Gabarit *g, const struct Morceau *d);
long mep_largeur64(const struct Gabarit *g, int style, const char *t, int n);
const unsigned char *mep_chasses(const struct Gabarit *g, int style);   /* les chasses d'un style, en pixels, par caractère (0xA0 : celle de l'espace) ; NULL si ses lettres sont lissées */
/* RF85 : la hauteur que demandent les textes lissés d'une ligne et, dans *base, leur ligne de base commune : chacun prend son
   line-height, partagé au-dessus et au-dessous de ses lettres, comme chez Chrome. 0 sans texte lissé. */
int mep_hauteur_lisse(const struct Gabarit *g, const struct Morceau *d, int nb, int *base);
int mep_bord_images(const struct MiseEnPage *m, const struct Morceau *morceaux, int nb);   /* RF80 : images comprises */
int mep_bord_droit(const struct MiseEnPage *m, const struct Morceau *morceaux, int nb);
int mep_fin_de_cote(struct MiseEnPage *m);
void mep_poser(struct MiseEnPage *m);
void mep_colonne(struct MiseEnPage *m, int largeur, int couleur);
/* S203 : au pixel, juste après mep_colonne : le fond de ce qui vient à côté d'elle, de x à d, jusqu'au bas de la plus haute des deux. */
void mep_fond_suite(struct MiseEnPage *m, int couleur, int x, int d);
void mep_fin_colonne(struct MiseEnPage *m);
void mep_regle(struct MiseEnPage *m);         /* <hr> */
/* RF43 : un trait épais (une bordure du bas CSS) : une ligne qui porte une bande de fond de la marge au bord, de
   couleur couleur (0 : celle des traits), épaisse de epaisseur pixels (son champ interligne), centrée dans la ligne. */
void mep_trait(struct MiseEnPage *m, int epaisseur, int couleur);
/* RF46 : une bande de fond (couleur de la page) derrière le dernier morceau de texte de la ligne en cours, de marge
   pixels de part et d'autre (un bouton) ; la suite commence marge pixels plus loin. */
void mep_bande_derriere(struct MiseEnPage *m, int couleur, int marge);
/* RF50 : une boîte de couleur de largeur × hauteur pixels posée dans la ligne en cours comme un mot (sans l'espace en
   attente), marge pixels après elle ; la ligne prend au moins sa hauteur. */
void mep_boite(struct MiseEnPage *m, int largeur, int hauteur, int couleur, int marge);
/* RF51 : un filet d'épaisseur pixels et de couleur (0 : celle des traits) dans une ligne de hauteur pixels, sous le
   bloc en cours (une bande, et une cale de largeur nulle qui donne sa hauteur à la ligne). */
void mep_separateur(struct MiseEnPage *m, int epaisseur, int couleur, int hauteur);
/* RF60 : la ligne en cours (commencée au bord) dans un cadre de largeur pixels, d'épaisseur et de couleur données
   (0 : celle des traits), haut de hauteur pixels : son texte centré dedans. */
void mep_cadre(struct MiseEnPage *m, int largeur, int epaisseur, int couleur, int hauteur);
/* RF55 : une ligne vide de hauteur pixels (une cale), après les lignes vides demandées, avec la bande du fond en cours ;
   dans la page seulement (pas une zone qui envoie ses lignes). */
void mep_ligne_cale(struct MiseEnPage *m, int hauteur);
/* RF48 : dans une zone qui envoie ses lignes, la ligne en cours, faite de la seule plage poussée au bord droit (RF30),
   est envoyée pour rejoindre la dernière ligne de texte déjà envoyée (sortie appelée avec vides = -1 ; le receveur
   la pose comme une ligne s'il ne peut pas). Rend 1 si elle est partie ainsi. */
int mep_joindre_dessus(struct MiseEnPage *m);
/* RF20 (justify-content) : un repère sur la ligne en cours, où commencera ce qui suit (le mot en cours y est posé ; un
   morceau y commence) : rend son x depuis la marge de la ligne, et la ligne (*ligne). Puis mep_pousser : si la ligne en
   cours est encore celle du repère, et que quelque chose le précède (ou seul), ce qui suit le repère ira au bord droit
   de la zone quand elle finira. */
int mep_repere(struct MiseEnPage *m, unsigned long *ligne);
void mep_pousser(struct MiseEnPage *m, unsigned long ligne, int x, int seul);
/* RF30 : comme mep_pousser (seul), mais seul ce qui va du repère jusqu'ici ira au bord droit (un flottant à droite) ;
   ce qui le suivra sur la ligne reprendra sa place. */
void mep_pousser_plage(struct MiseEnPage *m, unsigned long ligne, int x);
/* RF33 : un blanc de px pixels sur la ligne en cours (la marge d'un bloc en ligne), à la place de l'espace en attente ;
   rien en début de ligne. */
/* RF59 : le dernier morceau posé (un champ) s'élargit jusqu'à largeur pixels, dans la place qui reste ; *total reçoit sa
   largeur. plein : à la fin de sa ligne, il prend toute la place libre (ce qui le suit, son bouton, au bord). mep_cale :
   la ligne en cours a au moins hauteur pixels (une bande de largeur nulle). */
void mep_elargir(struct MiseEnPage *m, int largeur, short *total, int plein);
void mep_cale(struct MiseEnPage *m, int hauteur);
/* RF58 : un flottant à gauche en ligne commence (debut), ou vient de finir. */
void mep_flottant_en_ligne(struct MiseEnPage *m, int debut);
/* RF58 : un flottant à droite (mep_pousser_plage) seul sur la ligne en cours : au bout de la ligne finie juste avant si
   elle n'était faite que de flottants à gauche ; un bloc va commencer : à côté de sa première ligne. 1 si c'est fait. */
int mep_droite_au_bout(struct MiseEnPage *m);
int mep_detacher_droite(struct MiseEnPage *m);
void mep_descendre_droite(struct MiseEnPage *m, int px);   /* RF90 : le flottant à droite qui vient de naître, plus bas */
/* RF57 : comme mep_blanc, mais l'espace en attente compte, et en tête de ligne ce qui suit commence à px. */
void mep_ecart(struct MiseEnPage *m, int px);
void mep_blanc(struct MiseEnPage *m, int px);
/* RF4 : un flottant déjà mis en page (ses lignes, ordonnées depuis 0, morceaux en place et dans la réserve) à côté
   des lignes qui suivent : à gauche (cote 1, le texte commence à x) ou à droite (cote 2, il s'arrête à x). Rend 0
   (rien n'est fait) s'il y a déjà un flottant de ce côté (ou une colonne de S28, une mise de côté), ou trop de
   lignes. RF25 : une zone qui envoie ses lignes (une colonne de rangée) aussi : chaque ligne envoyée, vide ou non,
   porte alors celle du flottant à son rang. */
int mep_flottant(struct MiseEnPage *m, const struct Ligne *lignes, int nb, int cote, int x);
/* RF38 : le dernier flottant posé de ce côté (1 à gauche, 2 à droite), s'il est une image (une vignette), finit px
   pixels plus bas (sa marge basse). */
void mep_marge_vignette(struct MiseEnPage *m, int cote, int px);
/* RF4 : les lignes des flottants qui restent sont posées seules (avant un tableau). mep_degager : seulement s'ils
   empiètent sur la zone [gauche, droite). */
void mep_fin_flottant(struct MiseEnPage *m);
void mep_degager(struct MiseEnPage *m, int gauche, int droite);
/* RF32 : le bord droit du flottant à gauche (mep_flottant) qui a encore une ligne au rang de la ligne en cours, ou
   -1 sans. */
int mep_flottant_gauche(const struct MiseEnPage *m);
/* RF32 : le nombre de flottants posés (mep_flottant) depuis le début de la mise en page (modulo 65 536). */
unsigned short mep_nb_flottants(const struct MiseEnPage *m);
/* RF37 : la hauteur que prendrait une ligne de ces nb morceaux (celle de ranger). */
int mep_hauteur_ligne(const struct MiseEnPage *m, const struct Morceau *d, int nb);
void mep_terminer(struct MiseEnPage *m);      /* termine la dernière ligne */
/* Une ligne toute faite (les lignes des cases d'une rangée de tableau) : morceaux en position définitive, textes
   déjà dans la réserve ; nb = 0 : une ligne vide. La bande du fond en cours est ajoutée devant. */
void mep_ligne_composee(struct MiseEnPage *m, const struct Morceau *morceaux, int nb);
/* Une image de largeur donnée, en lignes : un bloc, une ligne par tranche, à la marge courante (S21). Des images
   qui se suivent sans texte entre elles se posent côte à côte (séparées d'une espace s'il y en a une entre elles),
   puis passent à une autre bande quand la largeur de la zone est atteinte (S24). */
void mep_image(struct MiseEnPage *m, unsigned numero, unsigned lien, int largeur, int lignes);

const struct Ligne *mep_ligne(const struct MiseEnPage *m, unsigned long i);
/* La première ligne dont le bas dépasse y (pour dessiner à partir d'une position de défilement). */
unsigned long mep_ligne_a(const struct MiseEnPage *m, long y);
long mep_hauteur(const struct MiseEnPage *m);
#endif
