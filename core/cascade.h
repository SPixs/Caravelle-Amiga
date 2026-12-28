/* cascade.h : le CSS du moteur de Rivage Horizon (sonde S160) : les feuilles, les sélecteurs sur l'arbre du document, et le style
 * calculé de chaque élément, comme Chrome.
 *
 * Longueurs : des 64es de pixel, comme Chrome (LayoutUnit), plus une part de la place du parent, en 2^20es. Deux éléments de même
 * style partagent le même struct Style. Toute la mémoire vient de la réserve de l'arbre. */
#ifndef CASCADE_H
#define CASCADE_H
#include <stddef.h>
#include "arbre.h"
#include "passant.h"

struct Lg { int px, pc; };                               /* px + base × pc / 2^20 ; px spécial : LG_* */
#define LG_AUTO 0x7FFFFFF0
#define LG_AUCUNE 0x7FFFFFF1                             /* max-width: none */
#define LG_MIN 0x7FFFFFF2                                /* min-content, max-content, fit-content */
#define LG_MAX 0x7FFFFFF3
#define LG_FIT 0x7FFFFFF4
#define LG_CONTENU 0x7FFFFFF5                            /* flex-basis: content */
#define LG_SPECIALE(l) ((l).px >= LG_AUTO)
#define LG_UN (1 << 20)                                  /* 100 % */
static inline int lg(struct Lg l, int base) { return l.px + (l.pc ? (int)((long long)base * l.pc >> 20) : 0); }

enum { D_AUCUN, D_BLOC, D_EN_LIGNE, D_BLOC_EN_LIGNE, D_FLEX, D_FLEX_EN_LIGNE, D_GRILLE, D_GRILLE_EN_LIGNE, D_CONTENU, D_ELEMENT_LISTE, D_RACINE_FLUX,
       D_TABLE, D_TABLE_EN_LIGNE, D_RANGEE, D_GROUPE, D_ENTETE, D_PIED, D_CASE, D_COLONNE, D_COLONNES, D_LEGENDE };
enum { POS_STATIQUE, POS_RELATIVE, POS_ABSOLUE, POS_FIXE, POS_COLLANTE };
enum { F_AUCUN, F_GAUCHE, F_DROITE };
enum { DEB_VISIBLE, DEB_CACHE, DEB_DEFILE };
enum { BL_NORMAL, BL_NOWRAP, BL_PRE, BL_PRE_WRAP, BL_PRE_LINE };
enum { AL_DEBUT, AL_GAUCHE, AL_CENTRE, AL_DROITE, AL_JUSTIFIE, AL_FIN, AL_CENTRE_BLOCS, AL_DROITE_BLOCS };   /* -webkit-center (align=center) */
enum { M_AUCUNE, M_DISQUE, M_CERCLE, M_CARRE, M_DECIMAL, M_ALPHA, M_ALPHA_MAJ, M_ROMAIN, M_ROMAIN_MAJ };
enum { CA_AUCUNE, CA_MAJ, CA_MIN, CA_INITIALES };
enum { VA_BASE, VA_SOUS, VA_SUR, VA_MILIEU, VA_HAUT_TEXTE, VA_BAS_TEXTE, VA_HAUT, VA_BAS, VA_LG };
/* L'alignement des boîtes (flex, grilles). */
enum { A_NORMAL, A_DEBUT, A_FIN, A_CENTRE, A_ETIRE, A_BASE, A_ENTRE, A_AUTOUR, A_EGAL, A_AUTO };
enum { DECO_SOUS = 1, DECO_BARRE = 2, DECO_SUR = 4 };
enum { AJ_REMPLIT, AJ_CONTIENT, AJ_COUVRE, AJ_AUCUN, AJ_REDUIT };
enum { FT_AUTO, FT_COUVRE, FT_CONTIENT, FT_LG };
enum { IL_NORMAL, IL_FACTEUR, IL_PX };
enum { BS_AUCUN, BS_PLEIN, BS_POINTILLE, BS_TIRETS, BS_DOUBLE, BS_CREUX, BS_RELIEF, BS_DEDANS, BS_DEHORS };

/* Une piste de grille : minmax(min, max) ; fr en 1 000es. */
struct Piste { struct Lg min, max; int fr; };
struct Pistes {
    const char *texte;                                   /* pour les partager */
    int corps;
    struct Pistes *suivante;
    int nb;                                              /* avant, répétées, après */
    int auto_debut, auto_nb, auto_ajuste;                /* repeat(auto-fill | auto-fit) : ses pistes ; -1 sans */
    struct { unsigned nom; short ligne; } noms[24];      /* [nom] */
    int nb_noms;
    struct Piste p[1];
};
struct Zones { struct Zones *suivante; const char *texte; int nb, colonnes, rangees; struct Zone { unsigned nom; short c0, c1, r0, r1; } z[24]; };
struct Place { short n, etendue; unsigned nom; };        /* n : ligne (0 : auto) ; etendue : span */

struct Var { struct Var *suivante; unsigned nom; const char *t; int n; unsigned char etat; };
struct Declaree { struct Declaree *suivante; unsigned nom, ordre; const char *t; int n, herite; };   /* @property : sa valeur de départ (NULL sans), et si elle s'hérite */
struct Vars { const struct Vars *parent; struct Var *liste; struct Var **alveoles; int nb; };

/* Une image de fond, ou un masque : son adresse, absolue ou relative à la page, ou un dégradé ; ses carreaux. */
struct FondStyle { const char *image; struct Lg x, y, l, h; unsigned char repete, taille; };
/* S171 : les autres couches d'un fond, de la deuxième à la dernière (la plus basse) ; textes : ce qui les a dites. */
struct Fonds { const struct Fonds *suivants; const char *textes[4]; int corps, nb; struct FondStyle f[1]; };

/* box-shadow : ses ombres, la première dessus ; longueurs en 64es de pixel. */
struct Ombre { int x, y, flou, etendue; unsigned c; unsigned char a, dedans; };
struct Ombres { const struct Ombres *suivantes; const char *texte; int corps, nb, pour_texte; unsigned couleur; struct Ombre o[1]; };

struct Style {
    /* Hérités */
    int corps, corps_fin;                                /* font-size, 64es et 1 024es de pixel */
    int interligne;                                      /* selon genre_interligne : facteur en millionièmes, ou 64es de pixel */
    int espacement, mots;                                /* letter-spacing, word-spacing */
    struct Lg retrait;
    unsigned couleur;
    int bords_x, bords_y;                                /* border-spacing */
    const struct Vars *vars;
    unsigned police;                                     /* l'empreinte de la première famille nommée (@font-face), 0 sans */
    unsigned char couleur_a, genre_interligne, famille, mono_seul, gras, italique, casse, blancs, aligne, marque, marque_dedans, cache,
        poids,                                           /* S171 : font-weight / 10 */
        fusion, coupe, taille_cle, deco, legende_bas, de_droite;   /* de_droite : direction: rtl */
    unsigned couleur_deco, remplit;                      /* remplit : fill, pour les <svg> */
    unsigned char corps_absolu;                          /* font-size en pixels, ici ou plus haut : « monospace » ne la réduit pas */
    unsigned char remplit_dit;                           /* 0 : pas dit ; 1 : une couleur ; 2 : none */
    unsigned char encre_dite, encre_a;                   /* S171 : -webkit-text-fill-color, à la place de color pour les lettres */
    unsigned encre;
    const struct Ombres *ombres_texte;                   /* text-shadow */
    /* Propres à l'élément */
    unsigned char affiche, affiche_dite, position, flotte, degage, bord_compris, deborde_x, deborde_y;
    struct Lg cote[4], l, h, l_min, h_min, l_max, h_max, marge[4], remb[4];   /* haut, droite, bas, gauche */
    int bord[4];
    unsigned bord_c[4];
    unsigned char bord_a[4], bord_s[4];
    short rayon[4];                                      /* pixels ; -50 : 50 % */
    unsigned fond;
    unsigned char fond_a, opacite;
    const struct Ombres *ombres;
    struct Lg cadrage[2];                                /* object-position */
    struct FondStyle f[2];                               /* le fond ; le masque */
    const char *suite[4];                                /* les listes entières, s'il y a plusieurs couches : images (séparées par \1), tailles, places, répétitions */
    const struct Fonds *fonds;                           /* ces couches ; NULL : une seule */
    unsigned char fond_lettres;                          /* background-clip: text */
    unsigned char fond_fixe;                             /* background-attachment: fixed (S182) */
    const struct Ombres *filtre;                         /* filter: drop-shadow() */
    unsigned char sens, repli, justifie, aligne_items, aligne_contenu, aligne_soi, justifie_items, justifie_soi;
    int grandit, retrecit;                               /* × 1 000 */
    struct Lg base, ecart_r, ecart_c;
    short ordre, z;
    unsigned char z_auto, valign, ajuste, points, tableau_fixe, rogne, nul, flux_colonne, flux_dense, colonnes_nb;
    unsigned char sans_apparence;                        /* appearance: none */
    unsigned char marge_molle;                           /* 1 en haut, 2 en bas : une marge de la feuille du navigateur, qu'une case ou <body> en « quirks » ignore */
    /* nul : réduit à rien, 1 par transform, 2 par scale */
    unsigned char transforme, lignes_max, entier;        /* entier : break-inside: avoid, dans des colonnes */
    struct Lg valign_lg, tx, ty;
    int ratio_l, ratio_h, colonnes_l;
    unsigned char anime_garde;                           /* animation-fill-mode: forwards ou both : l'élément garde le dernier état de son animation */
    unsigned anime;                                      /* animation-name : son empreinte, 0 sans */
    unsigned char conteneur;                             /* container-type : 1 inline-size, 2 size */
    unsigned char ratio_auto;                            /* « auto » : les proportions naturelles d'une image, une fois connues, l'emportent */
    const struct Pistes *colonnes, *rangees, *colonnes_auto, *rangees_auto;
    const struct Zones *zones;
    struct Place place[4];                               /* colonne début et fin, rangée début et fin */
    unsigned conteneur_noms[2];                          /* container-name : deux empreintes au plus */
    const char *contenu;                                 /* ::before et ::after : le texte, NULL sans */
    const struct Comptes *remet, *compte;                /* counter-reset, counter-increment */
    const struct Style *avant, *apres;
    /* Retenu d'une mise en page (boites.c), sans faire partie du style : ses lettres et sa hauteur de ligne. retenu : laquelle ; 0 : jamais. */
    unsigned short retenu, sorte;
    int ligne, ligne_montee, ligne_descente;
};
#define STYLE_OCTETS offsetof(struct Style, retenu)

struct Comptes { struct Comptes *suivant; const char *texte; int nb; struct { unsigned nom; int v; } t[1]; };

struct PoliceWeb { unsigned famille; const char *src; unsigned char gras, italique, poids, poids_max, icones; };   /* poids : de font-weight, / 10 ; icones : sans les lettres ordinaires, seulement des signes à usage privé (unicode-range) */

/* Des @font-face de suite pour une même famille : lus quand la page la demande. Un hébergeur en déclare quinze mille pour en employer trois (S177). */
struct FacesVues { struct FacesVues *suivantes; const char *t, *adresse; int n; unsigned famille, ordre; };
struct Decl { unsigned char prop, genre, important; int a, b; const char *t; };
struct Bloc { int nb; struct Decl d[1]; };               /* nb déclarations */
struct Animation { struct Animation *suivant; unsigned nom, ordre; struct Bloc *fin; };   /* @keyframes : son dernier état */
struct Entree;
struct Partage;
struct Engage;
/* S184 : les conteneurs CSS. Leur taille n'est connue qu'une fois la page disposée : le moteur la note alors, et refait les styles qui l'ont
   demandée (cq*, @container) si elle a changé. */
struct Conteneur {
    struct Conteneur *suivant;                           /* même alvéole */
    const struct Conteneur *parent;
    const struct Noeud *n;
    int l, h;                                            /* son contenu, 64es ; -1 : pas encore disposé */
    unsigned noms[2], cle;                               /* cle : elle, ses noms et ses tailles, et ceux de ses parents */
    unsigned char genre;                                 /* Style.conteneur */
};
struct Condition { const char *t; int n; unsigned nom; unsigned char dans; };   /* @container ; dans : celle qui la contient, 0 sans */
#define CASCADE_CONDITIONS 256
#define CASCADE_MOTS 64
struct MotAttribut { unsigned nom; int partout; const char *t; int n; };
#define CASCADE_ALVEOLES 512
#define CASCADE_ATTRIBUTS 128
#define CASCADE_COUCHES 64
#define CASCADE_MEDIAS 128           /* @media différents retenus ; au-delà, une autre largeur relit les feuilles */
#define CASCADE_FACES 64
#define CASCADE_POLICES 256

struct Cascade {
    struct Arbre *arbre;
    struct Reserve *reserve;
    int vue_l, vue_h;                                    /* la fenêtre, en pixels */
    int racine;                                          /* font-size de <html>, 64es */
    struct Entree *par_id[CASCADE_ALVEOLES], *par_classe[CASCADE_ALVEOLES], *par_balise[CASCADE_ALVEOLES], *par_attribut[CASCADE_ATTRIBUTS], *toutes;
    unsigned ordre;
    int origine;                                         /* 0 : la feuille du navigateur ; 1 : la page */
    const char *lue, *lue_fin;                           /* le texte de la feuille en lecture (tenir) ; NULL : il reste */
    int faces_lues;                                      /* elle a des @font-face */
    int cadre;                                           /* celui dont la feuille se lit (arbre.h, AT_CADRE), 0 : la page */
    unsigned noms[64];                                   /* un bit par classe et par attribut qu'un sélecteur nomme (cascade_nomme) */
    unsigned autres[2][64];                              /* et par ceux dont dépend un autre élément (cascade_engage) : un frère (« .a + .b ») ; n'importe lequel (:has) */
    struct MotAttribut mots[CASCADE_MOTS];               /* « [x*=mot] », de même */
    int nb_mots;
    const struct Engage *engages;
    struct { const char *t; int n; unsigned char va, cadre; } medias[CASCADE_MEDIAS];
    int nb_medias;
    int molles;                                          /* les marges qui se lisent sont « qem » (Style.marge_molle) */
    unsigned couches[CASCADE_COUCHES];                   /* @layer : leurs noms, dans l'ordre */
    int nb_couches;
    struct PoliceWeb polices[CASCADE_POLICES];
    int nb_polices;
    struct FacesVues *faces[CASCADE_FACES], *dernieres_faces[CASCADE_FACES], *derniere_face;   /* par famille, dans l'ordre */
    unsigned familles_lues[CASCADE_FACES];               /* celles dont les polices sont dans polices */
    int nb_familles_lues;
    struct Animation *animations;                        /* la dernière lue d'abord */
    struct Declaree *declarees[64];
    const struct Vars *heritees;                         /* la portée que l'élément en cours tient de son parent, faute d'en avoir une */
    unsigned nb_regles;
    struct Partage *styles[1024], *assortis[1024];       /* styles partagés ; mêmes règles, même parent */
    struct Partage *attributs[256];                      /* style="…" déjà lus */
    const struct Ombres *ombres;
    const struct Fonds *fonds;
    struct Pistes *pistes;
    struct Zones *zones;
    struct Comptes *comptes;
    unsigned char filtre[1025];                          /* les ancêtres de l'élément en cours ; la dernière place, toujours 1 : une règle sans ancêtre */
    unsigned long nb_styles, nb_calculs;
    int plein;
    int passage;                                         /* le texte des feuilles ne reste pas, même quand cascade_tient le voudrait */
    int (*zero)(void *ctx, const struct Style *s);       /* la largeur du 0 dans la police de page de ce style, en dix-millièmes de cadratin ; 0 : pas encore là. NULL sans */
    void *zero_ctx;
    struct Condition *conditions;                        /* de 1 à nb_conditions ; NULL sans @container */
    int nb_conditions;
    struct Conteneur *conteneurs[32];
    const struct Conteneur *ici;                         /* le conteneur de l'élément en cours */
    int conteneurs_lus;                                  /* un style a demandé la taille d'un conteneur */
    int zero_vu;                                         /* une longueur en « ch » dans une police de page : à refaire quand elle arrive */
};

void cascade_ouvrir(struct Cascade *c, struct Arbre *a, int vue_l, int vue_h);
/* Une feuille entière ; adresse : la sienne (ses url() y sont relatives), NULL pour <style>. import : appelée pour chaque @import.
   Une fois lue, son texte ne sert plus : les règles en ont recopié ce qu'il leur faut. Sauf si cascade_tient : trop de polices, lues à la demande. */
int cascade_tient(const char *texte, unsigned long n);
/* Une feuille peut se lire par morceaux, en autant de cascade_feuille : de ces n octets, combien sont des règles entières ; la suite est à redonner avec ce qui vient. */
unsigned long cascade_coupe(const char *texte, unsigned long n);
void cascade_feuille(struct Cascade *c, const char *texte, unsigned long n, const char *adresse, const char *media);
/* Les @import d'une feuille, dans l'ordre, à charger avant elle. */
void cascade_imports(const char *texte, unsigned long n, void (*import)(void *ctx, const char *adresse, int n, const char *media, int nm), void *ctx);
/* Calcule le style de tout l'arbre. */
void cascade_styler(struct Cascade *c);
/* À appeler quand des feuilles ont été lues depuis le dernier calcul. */
void cascade_oublier(struct Cascade *c);
/* Un sélecteur parle peut-être de « .classe » ou de « [attribut » ; 0 : aucun, à coup sûr. */
int cascade_nomme(const unsigned noms[64], const char *t);
/* Un frère, ou partout n'importe quel élément, dépend-il peut-être de « .classe », de « #identifiant » ou de « [attribut=valeur » ? */
int cascade_engage(const struct Cascade *c, const char *t, int partout);
/* La même question, l'élément qui change connu : e[0], avec ses classes d'avant et d'après ; puis ses nb - 1 ancêtres, du plus proche au plus lointain.
   qui[k] : le style de e[k] peut en changer ; qui[0] : celui des frères de e[0]. Rend -1 si celui d'autres encore. */
int cascade_portent(const struct Cascade *c, const char *t, const struct Passant *e, int nb, unsigned char *qui);
/* Les règles lues après la règle numéro ordre : cle, ce que porte l'élément qu'elles visent (son nom × 4 + 2, son identifiant × 4, une classe × 4 + 1, un attribut × 4 + 3, ou CASCADE_TOUT) ; f, ce que portent des ancêtres. Rend leur nombre, -1 si
   l'une vise tous les éléments, ou s'il y en a plus que places. */
#define CASCADE_TOUT 0xFFFFFFFFU
struct RegleNeuve { unsigned cle; unsigned short f[4]; short nb, suivante; };
int cascade_neuves(const struct Cascade *c, unsigned ordre, struct RegleNeuve *t, int places);
/* Les règles lues feuille par feuille : celles de numéro de + 1 à a prennent les numéros vers + 1 et suivants, ou s'en vont (CASCADE_OTER). p : par de croissant. */
#define CASCADE_OTER 0xFFFFFFFFU
struct RangRegles { unsigned de, a, vers; };
void cascade_ranger(struct Cascade *c, const struct RangRegles *p, int nb);
/* Ce qu'une feuille a dont l'effet ne tient pas qu'au rang de ses règles : 1, @font-face ; 2, @layer. */
int cascade_traits(const char *t, unsigned long n);
int cascade_medias_tiennent(const struct Cascade *c, int vue_l);   /* les @media lus répondraient la même chose à cette largeur */
/* Un attribut media vaut-il dans une fenêtre de vue_l pixels ? */
int cascade_media(const char *t, int vue_l);
/* Le style d'une boîte sans élément, enfant de parent (boîtes anonymes) : ce qui s'hérite, affiche donné. */
const struct Style *cascade_anonyme(struct Cascade *c, const struct Style *parent, int affiche);
const struct PoliceWeb *cascade_police(struct Cascade *c, unsigned famille, int poids, int italique);   /* S171 : la plus proche de ce poids, comme le dit CSS */
/* Le var(…) écrit en t, valeur prise dans ce style, dans b ; *lus : sa longueur dans t. Rend celle de la valeur, -1 sans. */
int cascade_var(struct Cascade *c, const struct Style *s, const char *t, int n, int *lus, char *b, int taille);
/* Une couleur seule ; rend 0 si elle n'en est pas une. */
int cascade_couleur(const char *t, int n, unsigned *rvb, int *alpha);
#endif
