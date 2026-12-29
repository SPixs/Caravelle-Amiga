/* page.h : une page, des octets reçus aux lignes à dessiner (choix A2, A3, A4).
 *
 * La page enchaîne le lecteur HTML (html.h) et la mise en page (mise_en_page.h). Entre les deux, elle ne garde
 * que la pile des éléments ouverts (au plus PAGE_PROFONDEUR) : pas d'arbre du document. Toute sa mémoire variable
 * (lignes, textes, liens) vient d'une réserve bornée par un budget ; la structure elle-même a une taille fixe.
 *
 * Utilisation : page_ouvrir, puis page_lire à chaque morceau reçu (les lignes déjà terminées sont lisibles
 * aussitôt), page_terminer à la fin du flux, page_fermer pour tout rendre. */
#ifndef PAGE_H
#define PAGE_H
#include "html.h"
#include "journal.h"
#include "mise_en_page.h"
#include "reserve.h"
#include "rangee.h"
#include "tableau.h"

#define PAGE_PROFONDEUR 64
#define PAGE_LIENS_PAQUET 256
#define PAGE_LIENS_PAQUETS 255   /* 65 280 liens au plus */
#define PAGE_TITRE 96
#define PAGE_IMAGES_PAQUET 64
#define PAGE_IMAGES_PAQUETS 32   /* 2 048 images au plus */
#define PAGE_SANS_TAILLE 256     /* les images sans taille notées (S47 ; RC7 : 187 sur canalplus.com) */
#define PAGE_COULEURS 32         /* couleurs de la page, indices 1 à 31 ; au-delà, la couleur par défaut (S26) */
#define PAGE_FORMULAIRES 32      /* formulaires et champs gardés (S38) ; au-delà, ignorés */
#define PAGE_CHAMPS 128
#define PAGE_MENU "caravelle:menu"   /* RF83 : l'adresse d'un bouton de menu ; l'appelant relit la page avec page_menus */
#define PAGE_NAVS 8              /* RF83 : menus dont le premier lien est connu, pour ne pas en montrer deux fois un */
#define CHAMP_MAX 200            /* octets tapés dans un champ d'une ligne, au plus ; un champ caché garde toute sa valeur */
#define ZONE_MAX 4000            /* dans une zone de texte */

/* Un formulaire (S38) : son adresse d'envoi telle qu'écrite (vide : la page), sa méthode. */
struct Formulaire {
    char *action;
    unsigned char post;
};

/* Un champ (S38). Un champ de texte ou de mot de passe est un lien sans adresse (lien), posé comme un mot
   insécable de taille « _ » ; un champ caché n'est pas montré (lien 0) mais part avec son formulaire. */
enum { CHAMP_TEXTE, CHAMP_MOTDEPASSE, CHAMP_CACHE, CHAMP_CHOIX,
/* un menu déroulant : son option, choisie dans une liste ; une zone de texte de plusieurs lignes (moteur en arbre) ; une case, un bouton rond */
       CHAMP_ZONE, CHAMP_CASE, CHAMP_RADIO };
struct Champ {
    char *nom;
    char *valeur;                /* max + 1 octets, Latin-1, terminée par zéro */
    char *indication;            /* RF46 : le texte d'aide (placeholder), montré champ vide ; NULL sans */
    unsigned char fond, encre;   /* RF46 : ses couleurs de la page (CSS background, color), 0 sans */
    unsigned short lien;
    unsigned char formulaire;    /* indice dans la table, 255 hors formulaire */
    unsigned char genre, taille;
    unsigned char coche, coche_page;   /* une case ou un bouton rond : cochés ; comme la page les a écrits */
    unsigned char fixe;          /* il se voit, mais ne se change pas (disabled, readonly) */
    unsigned short max;
    short choix;                 /* le rang de l'option d'un menu déroulant */
    unsigned char haut;          /* RF59 : la hauteur de sa boîte CSS en pixels, 0 : celle d'une ligne */
    short largeur;               /* RF59 : sa largeur en pixels, 0 : celle de son texte de « _ » */
};

/* Une image de la page (S21) : son adresse telle qu'écrite, sa taille à l'écran en pixels, ses lignes. */
struct ImagePage {
    char *src;
    char *alt;                   /* texte de remplacement, vide s'il n'y en a pas */
    short largeur, hauteur;
    unsigned short lignes, lien;
    unsigned char fond;          /* RF57 : le fond de son bloc sous ses pixels transparents (indice), 0 : la page */
    unsigned char sur;           /* RF81 : l'indice de ce fond si c'est un fond à image, 0 sinon */
};

/* RF81 : le fond d'un bloc (ou de la page) à image. Partout où passe l'indice d'une couleur de fond (page_fond, reserve_ d'une
   bande STYLE_FOND), PAGE_COULEURS + k désigne le fond k de cette table : sa couleur, puis son image par-dessus. Le bloc et
   les carreaux sont en pixels de la page, connus quand elle est terminée (numero : l'image, à la taille d'un carreau). */
#define PAGE_FONDS 224               /* fonds à image d'une page */
#define PAGE_FONDS_IMAGES 32         /* images différentes, au plus */
struct FondImage {
    char *src;
    long y, h;                   /* le haut du bloc et sa hauteur */
    long position, taille;       /* JB_FOND_POSITION et JB_FOND_TAILLE (html.h) */
    short x, l;                  /* son bord gauche et sa largeur */
    short nat_l, nat_h;          /* la taille de l'image */
    short dx, dy;                /* le premier carreau, depuis le coin du bloc */
    unsigned short numero;       /* 0 : pas (encore) d'image */
    short haut_css;              /* sa hauteur CSS en pixels, 0 sans */
    unsigned long ligne;         /* la première ligne de la page depuis son ouverture */
    unsigned char couleur, repete;   /* indice d'une couleur de la page ; 1 répétée en largeur, 2 en hauteur */
    unsigned char page;          /* celui de la page : sa hauteur est celle de la vue s'il le faut */
};

/* Une image dont la page ne donne pas toute la taille (S47) : son adresse telle qu'écrite et ce que la page donne
   (0 si absent). */
struct SansTaille {
    char *src;
    unsigned long empreinte;     /* RC7 : celle de src (page_empreinte), pour la retrouver sans tout comparer */
    long y;                      /* RC7 : le bas de ce qui était posé quand elle a été lue : elle sera à cette ordonnée
                                    ou plus bas, avec ou sans la taille des autres */
    short largeur, hauteur;
};
unsigned long page_empreinte(const char *src);

/* La taille à pleine échelle d'une image d'après son adresse telle qu'écrite (S47) ; 1 si elle est connue. */
typedef int (*TailleImage)(void *ctx, const char *src, int *largeur, int *hauteur);

/* S200 : ce qui est à zéro quand un élément s'ouvre : ensemble, pour l'être d'un coup.
   bande, mep_boite : RF90, le rectangle de son fond (NULL sans), et la mise en page de sa boîte à hauteur CSS (ou de son fond).
   repere_mep : RF20, où son dernier enfant en ligne commence (repere_x, repere_ligne).
   haut_boite : la hauteur CSS de sa boîte, remplissages compris (0 sans) ; ecart_flex : gap d'une rangée flex ; cale : la hauteur d'un bloc en ligne, remplissages compris ;
   largeur_css : width en pixels.
   trait_h : RF87, la hauteur du trait de son ::before ; fixe : RF92, un bloc fixé au haut de la fenêtre, 1 accroché à gauche, 2 à droite ; ouvert : un bloc en « display: inline »,
   ses blocs passent à la ligne ; croit : une rangée flex, 1 : un enfant y prend la place libre, 2 : ce qui le suit va au bord droit.
   images : RF92, ses images (ce ne sont pas des enfants pour RF15) ; texte_apres : RF90, du texte seul a suivi ses enfants (une rangée flex) ; sous_flottant : clear l'a descendu
   sous des flottants ; image_posee : son image de fond est posée comme une image (RF35) ; boite_large : un inline-block à width, trait dit où il commence.
   fond : sa couleur de fond (bgcolor), S26 ; bord_bas : RF15, sa bordure du bas (CSS), RF43 : son épaisseur (1 à 7 pixels), plus 8 fois sa couleur de la page (0 : celle des
   traits) ; separe : RF51, bordure du bas fine, la hauteur de la ligne de son filet (padding-bottom, bordure, padding-top) ; remb_bas : RF55, son padding-bottom, hors des colonnes.
   cadre : RF60, un cadre, épaisseur plus 8 fois sa couleur ; enfants : RF15, ses éléments enfants ouverts jusqu'ici (255 au plus) ; titre_premier : le premier est un titre ;
   justifie : RF20, une rangée flex space-between (2) ou flex-end (3) ; RF48 : 5, RF31 ; RF30 : 4 pour un flottant à droite sans largeur (repere_* : où il commence) ;
   flotte_g : RF58, un flottant à gauche rendu en ligne ; insecable : dans une case, ses blancs ne coupent pas (white-space: nowrap) ; voulue_dite : il a changé
   Page.voulue (voulue_avant) ; sans_guillemets : un <q> dont le CSS donne les guillemets. */
#define ELEMENT_ZEROS \
    struct BandeFond *bande; \
    struct MiseEnPage *mep_boite, *repere_mep; \
    short haut_boite, ecart_flex, cale, largeur_css; \
    unsigned char trait_h, fixe, ouvert, croit, images, texte_apres, sous_flottant, image_posee, boite_large, fond, bord_bas, separe, remb_bas, cadre, enfants, titre_premier, \
        justifie, flotte_g, insecable, voulue_dite, sans_guillemets;
struct ElementZeros { ELEMENT_ZEROS };

struct ElementOuvert {
    unsigned char balise;
    unsigned char court;         /* S200 : ouvert par le chemin court (page.c) : 1 ; 2, il a changé les lettres */
    unsigned char casse_avant;   /* RF29 : text-transform avant lui (dans l'octet libre avant effets) */
    unsigned long effets;        /* ce qu'il faut défaire en le refermant */
    union {
        struct { ELEMENT_ZEROS };
        struct ElementZeros zeros;
    };
    short marge_avant;
    short droite_avant;          /* le bord droit de la zone avant lui (RF4) */
    short fond_d;                /* RF57 : et son bord droit */
    short fond_x;                /* RF5 : le bord gauche de sa bande de fond (celui de sa boîte, sinon la marge d'avant) */
    unsigned char famille_avant; /* RF85 : la famille et l'interlettrage avant lui (Page.famille, Page.espacement) */
    short espacement_avant;
    short police_avant;          /* RF5 : la taille de police avant lui, en dixièmes de pixel */
    long interligne_avant;       /* RF11 : le line-height avant lui (Page.interligne) */
    short ligne_bloc_avant;
    short espace_apres;          /* RF5 : lignes vides après lui (margin-bottom), -1 : celles de sa balise ; RF90 : des pixels */
    unsigned long ligne_boite;   /* ses premières lignes, et le fond d'avant elles, pour les descendre au milieu */
    struct BandeFond *bande_boite;
    unsigned char boite_milieu;
    unsigned long posees;        /* RF90 : les lignes de sa mise en page à son ouverture */
    long y_boite;                /* l'ordonnée de sa boîte, et sa hauteur CSS, remplissages compris (0 sans) */
    unsigned char marge_cases;   /* RF90 : cellpadding d'un tableau */
    unsigned char texte_centre;  /* RF87 : text-align: center sur lui, pour une icône */
    signed char coupe_avant;     /* S200 : un bloc à hauteur maximale : celui qui l'était avant lui dans la pile (Page.coupe) ; son bas, dans la mise en page coupe_mep */
    long coupe_y;
    struct MiseEnPage *coupe_mep;
    short large_case;            /* S200 : la largeur demandée d'une case d'un tableau en colonnes, 0 sans */
    short fixe_haut;
    unsigned char trait_couleur; /* RF87 : le trait de son ::before (trait_h) : où l'élément commence, sa place */
    short trait_x, trait_l, trait_dy;
    struct Marque trait;
    unsigned short lien_avant;
    unsigned short compteur;     /* <ol> : numéro du prochain <li> ; 0 pour <ul> */
    unsigned char couleur_avant; /* la couleur du texte avant lui (S26) */
    long voulue_avant;           /* S200 : Page.voulue avant lui (voulue_dite) */
    unsigned char cadre_h;       /* RF60 : la hauteur de son cadre */
    short cadre_l;               /* RF60 : sa largeur */
    unsigned long cadre_ligne;   /* RF60 : la ligne de la mise en page où il commence */
    unsigned char niveau_col;    /* RF17 : le niveau de rangée de sa colonne (F_COLONNE) */
    short repere_x;              /* RF20 : où son dernier enfant en ligne commence (mep_repere), dans repere_mep */
    unsigned long repere_ligne;
    /* RF16 : un tableau, son numéro et ses rangées ; une rangée (tr), son rang dans son tableau, le numéro de celui-ci,
       si sa case de contenu est venue, et les largeurs des cases à largeur qui l'ont suivie (colonnes à droite).
       RF23 : pour un tableau, contenu_vu dit qu'un tableau intérieur l'a déroulé, droites[0] le plus de rangées de ses
       tableaux intérieurs. RF25 : pour une colonne (F_COLONNE), droites[1] le nombre de lignes de sa hauteur CSS.
       RF32 : pour un élément qui contient ses flottants (F_CONTIENT), droites[2] le nombre de flottants posés dans sa
       mise en page à son ouverture. RF33 : pour un bloc en ligne (F_EN_LIGNE), droites[3] sa marge droite en pixels. */
    unsigned short numero, rangs, rang;
    unsigned char contenu_vu, nb_droites;
    short droites[4];
    unsigned char taille_avant;  /* la taille du texte avant lui (S44) */
    unsigned char alignement_avant;   /* l'alignement des lignes avant lui (S52) */
    unsigned char alignement_html_avant;   /* RF5 : celui du HTML avant lui */
    unsigned char aligne_css_avant;
    signed char gras_avant, italique_avant, souligne_avant, pre_avant;   /* les styles de texte avant lui (RC5) */
    signed char sans_marque_avant;
    unsigned long produits_avant;   /* RF83 : Page.produits à son ouverture (un bouton de menu) */
    int cache_avant;             /* RF83 : Page.cache avant un menu caché que la page montre */
};

/* RF4 : une grille CSS ouverte : l'élément (indice dans la pile), sa zone, ses pistes (CSS_PISTE_*), son écart entre
   colonnes, ses zones nommées (CSS_ZONES*) et la colonne du prochain enfant placé d'office. */
#define PAGE_GRILLES 4
struct GrilleCss {
    short niveau, marge, largeur, ecart, suivante, nb, egales;   /* egales : S200, autant de pistes égales, 0 sans (pistes n'en dit rien) */
    unsigned short pistes[4];
    unsigned long zones[4];
    /* RF80 : contenu : des pistes à la taille de leur contenu, à côté de pistes en fr (1) ou seules et centrées (2) ; elles
       sont mises en page à la suite, avec toute la place qui reste, puis glissent à leur place à la fin de la rangée.
       milieu : align-items: center. Pour chaque piste : sa colonne dans la rangée plus un (0 sans), et sa zone d'avant. */
    unsigned char contenu, milieu;
    short col[4], zone_g[4], zone_d[4];
};

/* RF17 : un niveau de rangée (RF4) : la rangée et son état. RF19 : trois niveaux (deux avant). */
#define PAGE_NIVEAUX 3
struct NiveauRangee {
    struct Rangee r;
    int niveau;                  /* l'indice dans la pile du parent de ses colonnes, -1 sans rangée */
    int colonne;                 /* la colonne de grille de la dernière colonne commencée (pour passer à la ligne) */
    int gauche, droite;          /* la place libre entre les flottants de la rangée, à gauche et à droite */
    int cote;                    /* ses colonnes : 1 flottants à gauche, 2 flottants à droite, 3 autres ou mêlées */
    struct GrilleCss *grille;    /* RF80 : la grille de ses colonnes, si elles restent à placer ; NULL sinon */
    int franchie;                /* RF45 : elle a survécu à la fermeture de son parent (un bloc sans autre contenu) ;
                                    seul un flottant la continue, le reste la pose comme cette fermeture l'aurait fait */
    int absolue;                 /* RF90 : sa dernière colonne est une image en position absolue */
};

struct Page {
    const struct Gabarit *g;
    struct Reserve reserve;
    struct LecteurHtml lecteur;
    struct MiseEnPage mep;
    struct ElementOuvert pile[PAGE_PROFONDEUR];
    int profondeur;
    int trop_profond;            /* éléments ouverts au-delà de la pile, ignorés */
    int gras, italique, souligne, pre, cache, entete;
    int sans_marque;             /* list-style-type: none : les <li> sans puce ni numéro (RC5) */
    unsigned char casse;         /* RF29 : text-transform (CSS_CASSE : 0 aucun, 1 majuscules, 2 minuscules, 3 initiales) */
    /* RF73 : un lien présenté comme un bouton (display: inline-block et un fond) : son texte d'un seul tenant, sur une
       bande de ce fond. bouton : sa place dans la pile plus un, 0 sans ; bouton_n : ses caractères, -1 s'il est trop long
       ou porte une image ; bouton_marge : son remplissage gauche. */
    int bouton, bouton_n, bouton_blanc, bouton_marge;
    int corps_droite;                            /* RF91 : le bord droit de <body> */
    int bouton_droite, bouton_haut, bouton_rayon, bouton_coins;   /* RF90 : son remplissage droit, sa hauteur, ses coins */
    struct Marque bouton_marque;
    char bouton_nom[24];         /* RF84 : son nom accessible (vide s'il est plus long), montré s'il n'a ni texte ni image (une icône de police) */
    unsigned char casse_mot;     /* RF29 : le prochain caractère commence un mot (capitalize) */
    unsigned lien;
    int dans_titre;
    char titre[PAGE_TITRE];
    int n_titre;
    int marge;                   /* retrait gauche courant, en pixels */
    int droite;                  /* RF4 : le bord droit de la zone courante (celle d'un bloc à largeur ou marges) */
    struct GrilleCss grilles[PAGE_GRILLES];
    int nb_grilles;
    /* RF4, RF17 : des blocs côte à côte (rangee.h), sur deux niveaux : le second dans une colonne du premier ; rg, le
       niveau en cours. */
    struct NiveauRangee niv[PAGE_NIVEAUX];
    struct NiveauRangee *rg;
    int boite_voulue;            /* RF18 : la largeur que voulait la dernière boîte de zone(), avant d'être ramenée à la
                                    place */
    int case_flottante;          /* RF13 : l'indice de la rangée de tableau (tr) dont les colonnes sont devenues un
                                    flottant de la page, que sa fin dégage ; -1 sans */
    int dans_ligne;              /* RF4 : blocs en ligne ouverts (F_EN_LIGNE) : leur contenu reste en ligne */
    long voulue;                 /* S200 : la couleur que le CSS veut pour le texte courant, écartée parce qu'elle ne se lisait pas sur le fond d'alors ; -1 sans */
    int police;                  /* RF5 : la taille de police courante, en dixièmes de pixel (160 : 16 pixels) */
    unsigned char famille;       /* RF85 : LISSE_SANS, LISSE_SERIF ou LISSE_MONO */
    int espacement;              /* RF85 : letter-spacing, en 64es de pixel */
    int standard;                /* RF90 : la page n'est pas dans le mode « quirks » de Chrome */
    int ligne_bloc;              /* RF90 : le line-height du bloc courant, en pixels : une ligne n'est pas plus basse ; 0 sans */
    short il;                    /* S200 : l'interligne du texte courant, -1 quand il faut le refaire (page.c, interligne_px) */
    long interligne;             /* RF11 : le line-height courant : CSS_IL_NORMAL, CSS_IL_FACTEUR (hérité comme
                                    facteur) ou des dixièmes de pixel */
    int centre_blocs;            /* RF5 : <center> ou align=center ouverts : ils centrent aussi les blocs (text-align non) */
    int boite_g, boite_d;        /* les bords extérieurs (marges comprises) de la dernière zone faite (zone()) */
    int bord_g, bord_d;          /* RF5, RF57 : les bords de sa boîte (retraits compris, marges non) */
    struct Tableau tab;          /* le tableau mis en colonnes (tableau.h) */
    int grille;                  /* son indice dans la pile, -1 sans tableau en colonnes */
    char langue[12];             /* <html lang>, première partie ; vide si inconnue */
    char puce[8];                /* la puce du <li> ouvert, écrite avec son premier contenu (S18) */
    int n_puce, puce_li;         /* puce_li : indice de ce <li> dans la pile, -1 sans puce en attente */
    struct {                     /* RF47 : le menu déroulant ouvert : son indice dans la pile (-1 sans), son nom, ses
                                    couleurs CSS, sa première option (sa valeur, son texte) */
        int niveau, option, pris, n;
        long fond, encre;
        char nom[64], valeur[64], texte[64];
        long boite[7];           /* RF59 : sa boîte CSS (boites_choix dans page.c), et lesquelles sont posées */
        unsigned char boite_pose;
    } choix;
    char **liens[PAGE_LIENS_PAQUETS];
    unsigned nb_liens;
    struct ImagePage *images[PAGE_IMAGES_PAQUETS];
    unsigned nb_images;
    unsigned long octets;        /* octets reçus */
    /* Les couleurs (S26) : la table de la page, la couleur du texte en cours, celle des liens (body link), le fond
       de la page (body bgcolor) ; des indices dans la table, 0 pour la couleur par défaut. */
    unsigned char couleurs[PAGE_COULEURS][3];
    int nb_couleurs;
    int couleur, couleur_lien, fond_page;
    /* RF82 : la marge haute du premier bloc, en pixels, et le nombre de lignes de la page juste après elle : tant qu'il n'y
       en a pas d'autre, un premier enfant à plus grande marge la complète (elles se fondent, comme dans Chrome). */
    /* RF83 : un menu caché derrière un bouton que seul JavaScript anime. menus : les montrer (page_menus) ; boutons_menu : les
       boutons ☰ posés ; produits : le nombre de textes, d'images et de champs montrés, pour savoir si un bouton est vide ;
       nav : l'indice dans la pile du menu ouvert dont le premier lien est attendu, -1 sans ; navs : l'empreinte du premier
       lien de ceux déjà montrés. */
    int menus, boutons_menu, nav, nb_navs;
    int coupe;                   /* S200 : l'élément ouvert à hauteur maximale le plus proche (sa place dans la pile), -1 sans */
    unsigned long produits, navs[PAGE_NAVS];
    int tete_px;
    unsigned long tete_lignes;
    struct FondImage *fonds;     /* RF81 : PAGE_FONDS places, prises avec la première */
    int nb_fonds, nb_fonds_images;
    int bord_a_bord;             /* RF57 : <body> sans marge à gauche ni à droite */
    /* La colonne à gauche (S28) : rien, la première case d'une rangée déroulée mise de côté, ses lignes en attente
       de la case suivante, ou la colonne posée (la case suivante est à sa droite) ; la rangée et la case en jeu
       (indices dans la pile). */
    int colonne, colonne_tr, colonne_td, colonne_fond;
    /* Les formulaires et les champs (S38) ; formulaire : celui qui est ouvert, -1 sans. */
    struct Formulaire formulaires[PAGE_FORMULAIRES];
    int nb_formulaires, formulaire;
    int taille;                  /* la taille du texte en cours : 0 normal, 1 grand, 2 très grand (S44) */
    int alignement;              /* des lignes en cours : ALIGNE_* de html.h (S52) */
    int alignement_html;         /* RF5 : celui qui vient du HTML (<center>, align) : seul il place un tableau (S53) */
    int aligne_css;              /* S200 : alignement vient de text-align : un tableau en hérite, pas de l'autre (comme Chrome) */
    int valign_rangee;           /* le valign de la rangée ouverte : VALIGNE_* (S54) */
    unsigned nb_tableaux;        /* les <table> ouverts, pour numéroter leurs mesures (S56) */
    int largeur_page;            /* la largeur de la page élargie, connue d'une lecture précédente ; 0 sans (S56) */
    struct Champ champs[PAGE_CHAMPS];
    int nb_champs;
    /* Les images sans taille (S47) : celles que la fonction de l'appelant ne connaît pas encore. */
    TailleImage taille_image;
    void *ctx_taille;
    struct SansTaille sans_taille[PAGE_SANS_TAILLE];
    unsigned nb_sans_taille;
    struct Journal *journal;     /* les jetons reçus y sont gardés (S64) ; NULL sans */
    struct Moteur *moteur;       /* S160 : le moteur de Rivage Horizon (moteur.h) à la place de la mise en page au fil du flux ; NULL sans */
};
struct Moteur;
/* S160 : après page_ouvrir : cette page passe par le moteur d'Horizon, déjà ouvert (moteur_ouvrir) ; page_fermer le ferme. */
void page_moteur(struct Page *p, struct Moteur *m);

void page_ouvrir(struct Page *p, const struct Gabarit *g, Allouer allouer, Liberer liberer, void *ctx,
                 unsigned long budget);
/* Le jeu de caractères de l'en-tête Content-Type (« text/html; charset=ISO-8859-1 ») : appliqué s'il est
   reconnu, avant les premiers octets ; rend 1 s'il l'a été. */
int page_type(struct Page *p, const char *content_type);
/* Rend le nombre d'octets lus : moins que n quand une feuille de styles externe est attendue (RF1, page_feuille) ;
   le reste est à redonner après page_reprendre. */
unsigned long page_lire(struct Page *p, const unsigned char *octets, unsigned long n);
/* Les feuilles de styles externes (RF1). page_feuille : l'adresse telle qu'écrite de la feuille attendue (un <link
   rel="stylesheet"> dont le media vaut, ou un @import d'un <style> ou d'une feuille ; à résoudre sur l'adresse de la
   page, ou sur celle de la feuille qui l'importe), NULL sans. L'appelant fait alors page_reprendre, puis donne le
   texte de la feuille par page_feuille_lire (qui rend les octets lus : moins quand un @import de cette feuille est
   à son tour attendu) et sa fin par page_feuille_finie ; une feuille qui ne vient pas est simplement sautée. */
const char *page_feuille(const struct Page *p);
void page_reprendre(struct Page *p);
unsigned long page_feuille_lire(struct Page *p, const char *texte, unsigned long n);
void page_feuille_finie(struct Page *p);
/* RF1 : les règles CSS dans un jeu de l'appelant (css_ouvrir) au lieu de la réserve de la page : elles survivent à
   la page, pour sa relecture (relu : 1, les <style> et les <link> ne sont alors pas relus). */
void page_css(struct Page *p, struct Css *c, int relu);
/* Le journal des jetons (S64) : page_journal y fait garder les jetons lus (NULL : plus), jusqu'à page_terminer
   compris ; page_rejouer en rejoue au plus max octets dans une page neuve, à la place de page_lire, et rend le
   nombre d'octets rejoués (0 à la fin) ; page_rejoue, avant page_terminer, rend à la page ce que la lecture aurait
   laissé : le nombre d'octets lus et le codage du lecteur (page_codage, pris à la première lecture). */
void page_journal(struct Page *p, struct Journal *j);
unsigned long page_rejouer(struct Page *p, struct LectureJournal *l, unsigned long max);
void page_rejoue(struct Page *p, unsigned long octets, int codage);
int page_codage(const struct Page *p);
/* La fonction qui donne la taille d'une image dont la page ne donne pas toute la taille (S47), après page_ouvrir.
   Une image qu'elle connaît est posée comme si la page avait donné sa taille (complétée par image_taille_html) ;
   les autres restent en texte de remplacement et sont notées : page_nb_sans_taille, page_sans_taille. */
void page_tailles(struct Page *p, TailleImage taille, void *ctx);
unsigned page_nb_sans_taille(const struct Page *p);
/* Comme Chrome (S56) : la mesure de toutes les rangées de chaque tableau (S60 : de tous, pas seulement de ceux qui
   diffèrent de leur échantillon), à donner à une relecture avec la largeur de la page (page_mesures_connues, après
   page_ouvrir ; la page garde le pointeur) ; la largeur de la page : celle de la vue, ou plus si un tableau
   déborde. */
int page_nb_mesures(const struct Page *p);
const struct MesureTableau *page_mesure(const struct Page *p, int i);
/* sures : les mesures viennent d'une lecture des mêmes octets (la relecture) ; sinon (un souvenir, S60), elles
   sont vérifiées contre le contenu (S62). */
void page_mesures_connues(struct Page *p, const struct MesureTableau *m, int nb, int largeur, int sures);
int page_largeur(const struct Page *p);
/* La page doit-elle être relue (S60) : la mesure d'un tableau diffère de celle qui a servi, ou un tableau dépasse la
   largeur qui a servi ? page_nb_mesures donne alors la mesure de tous ses tableaux, à donner à la relecture. */
int page_a_relire(const struct Page *p);
const struct SansTaille *page_sans_taille(const struct Page *p, unsigned i);   /* i de 0 à nb - 1, ou NULL */
/* RF83 : montrer (1) ou non (0) les menus cachés (<nav>, role="navigation"), après page_ouvrir ; page_boutons_menu : le nombre
   de boutons ☰ de la page (un lien vers PAGE_MENU). */
void page_menus(struct Page *p, int montrer);
int page_boutons_menu(const struct Page *p);
void page_terminer(struct Page *p);
void page_fermer(struct Page *p);

unsigned long page_nb_lignes(const struct Page *p);
const struct Ligne *page_ligne(const struct Page *p, unsigned long i);
unsigned long page_ligne_a(const struct Page *p, long y);
long page_hauteur(const struct Page *p);
const char *page_lien(const struct Page *p, unsigned numero);   /* NULL si le numéro n'existe pas */
unsigned page_nb_images(const struct Page *p);
const struct ImagePage *page_image(const struct Page *p, unsigned numero);   /* de 1 à page_nb_images, ou NULL */
const char *page_titre(const struct Page *p);                    /* chaîne vide sans <title> */
const char *page_refresh(const struct Page *p);  /* le content du premier <meta http-equiv="refresh">, NULL sans */
int page_tronquee(const struct Page *p);                         /* la réserve ou l'index sont pleins */
unsigned long page_memoire(const struct Page *p);                /* octets demandés au système */
/* Les couleurs de la page (S26) : leur nombre (indices 1 à page_nb_couleurs), chacune en 0xRRGGBB (-1 pour un
   indice hors table), et l'indice du fond de la page (0 : aucun). */
int page_nb_couleurs(const struct Page *p);
long page_couleur(const struct Page *p, int indice);
int page_fond(const struct Page *p);
/* RF81 : le fond à image d'un indice de fond, NULL si c'est une couleur ; la couleur d'un indice de fond (elle-même, ou celle
   sous l'image). */
const struct FondImage *page_fond_image(const struct Page *p, int indice);
/* RF90 : les fonds des blocs, dans l'ordre où ils se peignent ; NULL sans (ou hors du mode au pixel). */
const struct BandeFond *page_bandes(const struct Page *p);
int page_au_pixel(const struct Page *p);
int page_inserees(const struct Page *p);                /* RF92 : change quand du contenu est ajouté plus haut que le bas de la page */
int page_fond_couleur(const struct Page *p, int indice);
/* Les champs (S38) : leur nombre, le champ k (0 à page_nb_champs - 1), celui d'un lien (-1 si ce lien n'est pas
   un champ). page_formulaire_adresse écrit l'adresse d'envoi du formulaire du champ k, à résoudre contre l'adresse
   de la page : l'action sans sa requête, « ? », puis nom=valeur de ses champs nommés dans l'ordre de la page, codés
   comme application/x-www-form-urlencoded (en UTF-8 si la page l'est, sinon en Latin-1). Rend la longueur, ou -1 :
   champ hors formulaire, ou plus de max - 1 octets ; PAGE_POST si la méthode est POST, l'adresse écrite quand même. */
#define PAGE_POST (-2)
int page_nb_champs(const struct Page *p);
struct Champ *page_champ(struct Page *p, int k);
const struct Champ *page_champ_lu(const struct Page *p, int k);
int page_champ_de_lien(const struct Page *p, unsigned lien);
int page_formulaire_adresse(const struct Page *p, int k, char *sortie, int max);
/* S160 : la même, pour le formulaire de ce rang, envoyé par un bouton (« nom=valeur », vide sans). L'adresse d'un lien de bouton : PAGE_ENVOI,
   le rang plus un, puis ce texte. */
#define PAGE_ENVOI 1
int page_formulaire_envoyer(const struct Page *p, int formulaire, const char *bouton, char *sortie, int max);
/* Le corps d'un envoi par POST : les mêmes nom=valeur, sans adresse. Sa longueur, ou -1. L'adresse est alors l'action, entière. */
int page_formulaire_corps(const struct Page *p, int formulaire, const char *bouton, char *sortie, int max);
/* La place que ce corps ou cette adresse peut prendre, zéro final compris. */
unsigned long page_formulaire_taille(const struct Page *p, int formulaire, const char *bouton);
/* Un clic sur une case (elle change) ou un bouton rond (il est pris, les autres du même nom sont rendus). 1 si quelque chose a changé. */
int page_cocher(struct Page *p, int k);
/* L'étiquette d'un champ (<label>) se choisit comme lui : PAGE_ETIQUETTE, puis le rang du champ en chiffres. */
#define PAGE_ETIQUETTE 3
int page_etiquette(const char *adresse);                 /* ce rang, -1 pour une autre adresse */
const struct Formulaire *page_formulaire(const struct Page *p, int f);
#endif
