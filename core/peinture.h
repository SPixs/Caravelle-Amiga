/* peinture.h : une page peinte dans une surface RVB24 (G5, L3, sonde S77), pour Rivage Horizon et pour les essais
 * sur le PC. Même règle que le dessin par graphics.library de src/vue.c (dessiner_ligne) : mêmes polices, mêmes
 * styles (gras décalé, italique penché, souligné), même ordre ; les couleurs arrivent déjà résolues.
 *
 * La surface (convention de Rivage UI 0.99) : trois octets R, V, B par pixel, pixels
 * physiques, origine en haut à gauche, pas de ligne explicite en octets (au moins largeur × 3). Elle appartient à
 * Rivage UI et peut changer après un redimensionnement : un Peintre n'est valable que pour un dessin. Rien n'est
 * écrit hors du rectangle de découpe ni hors de la zone de la page. */
#ifndef PEINTURE_H
#define PEINTURE_H
#include "page.h"
#include "chercher.h"

struct Surface {
    unsigned char *pixels;
    int largeur, hauteur;
    long pas;                    /* octets d'une rangée à la suivante */
};

/* Les dessins d'une police bitmap, comme une TextFont d'AmigaOS (graphics/text.h), dans l'ordre des octets de la
   machine : sur l'Amiga, ceux d'une TextFont ouverte ; sur le PC, ceux d'un fichier lu par outils/police_fichier. */
struct PoliceDessin {
    int hauteur, base;           /* tf_YSize, tf_Baseline */
    int premier, dernier;        /* tf_LoChar, tf_HiChar ; le dessin suivant le dernier sert aux autres codes */
    int largeur_fixe, gras;      /* tf_XSize (police fixe), tf_BoldSmear */
    int modulo;                  /* tf_Modulo : octets d'une rangée de la bande */
    const unsigned char *bande;  /* tf_CharData */
    const unsigned short *position;   /* tf_CharLoc : début et largeur en bits de chaque dessin */
    const short *chasse, *approche;   /* tf_CharSpace et tf_CharKern, NULL pour une police fixe */
    /* RF40 : la partie suivante d'une police en plusieurs fichiers (une police Amiga tient en 64 Kio), ou NULL : un
       caractère hors de [premier, dernier] est cherché dans la suite ; sans partie qui l'a, le dessin « inconnu » de
       la dernière. Les parties ont la même hauteur et la même ligne de base. */
    const struct PoliceDessin *suite;
};

struct Rvb {
    unsigned char r, v, b;
};

enum { PEINTURE_IMAGE_ABSENTE, PEINTURE_IMAGE_PRETE, PEINTURE_IMAGE_ECHEC };

struct Peintre {
    struct Surface s;
    int decoupe_x, decoupe_y, decoupe_l, decoupe_h;  /* le rectangle de dessin, dans la surface */
    int gauche, haut, largeur, hauteur;  /* la zone de la page (sans les barres), dans la surface */
    int page_hauteur;            /* hauteur peinte du fond de la zone (jusqu'aux barres) */
    long defilement;             /* ordonnée de page en haut de la zone */
    int decalage, marge;         /* défilement sur le côté ; marge gauche du texte */
    int base, hligne;            /* ligne de base et hauteur de ligne du texte courant (celles de la vue) */
    const struct Gabarit *g;
    const struct PoliceDessin *gras[7];   /* RF62 : le vrai gras du texte [0], de la taille t [t] ; NULL : décalé */
    const struct PoliceDessin *texte, *pre, *grandes[6];   /* tailles 1 à 6 (RF39 : le titre ; RF40 : le géant ;
                                                              RF61 : l'intertitre) */
    struct Rvb fond, encre, lien, titre, trait, choix_fond, choix_texte, champ_fond;
    int couleurs_page;           /* les couleurs de la page (S27) plutôt que celles de Rivage */
    unsigned lien_choisi;        /* le lien choisi au clavier (I4), 0 sans */
    const struct Part *marques;  /* le mot trouvé dans la page, ou le texte choisi à la souris */
    int nb_marques;
    unsigned saisie_lien;        /* S160 : le champ en cours de saisie, 0 sans : son texte, et ce qui y est choisi, de debut à curseur */
    const char *saisie;
    int saisie_debut, saisie_curseur;
    /* La couleur d'un indice de la page (1 à PAGE_COULEURS - 1) : 1 et *rvb rempli, 0 pour garder le défaut. */
    int (*couleur)(void *ctx, int indice, struct Rvb *rvb);
    /* Les pixels d'une image à sa taille affichée (rangée = octets d'une ligne), ou NULL ; rend son état. Avec *table
       non nul, un octet par pixel, indice dans table (les stylos d'un écran de 256 couleurs) ; sinon RVB24, suivi des
       IMAGE_CLE octets d'image.h. */
    int (*image)(void *ctx, unsigned numero, const unsigned char **pixels, long *rangee, const struct Rvb **table);
    void *ctx;
};

/* RF81 : la couleur moyenne d'une image RVB24 de l × h pixels, dans m : celle sous les pixels transparents d'une image posée
   sur elle. */
void peinture_moyenne(const unsigned char *rvb, long rangee, int l, int h, unsigned char *m);
/* RF85 : n caractères en lettres lissées de cette sorte (MEP_POLICE_DE), depuis (x, ligne de base y) ; rend l'avance en pixels. */
int peindre_lisse(const struct Peintre *pt, int sorte, int x, int y, const char *t, int n, int styles, struct Rvb c);
/* Le fond de la zone (jusqu'à page_hauteur), puis les lignes visibles. */
/* RF90 : au pixel, la page entre les ordonnées y0 et y1 : fonds, vides et lignes. */
void peindre_zone(const struct Peintre *pt, const struct Page *p, long y0, long y1);
void peindre_page(const struct Peintre *pt, const struct Page *p);
/* Une ligne, découpée par la zone et le rectangle de dessin. */
void peindre_ligne(const struct Peintre *pt, const struct Page *p, const struct Ligne *l);
/* Le texte de n octets en (x, ligne de base y), comme Text() de graphics.library avec ces styles (STYLE_GRAS,
   STYLE_ITALIQUE, STYLE_SOULIGNE) ; rend la largeur avancée. Pour les essais et pour le cadre. */
int peindre_texte(const struct Peintre *pt, const struct PoliceDessin *f, int x, int y, const char *t, int n,
                  int styles, struct Rvb c);
#endif
