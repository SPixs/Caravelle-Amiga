/* css.h : le CSS de Caravelle (étapes « Rendus corrects », RC5, et « Rendu fidèle », RF1).
 *
 * Les feuilles (<style>, feuilles externes et @import, lues en flux, au fil des octets) et les déclarations des
 * attributs style=. Les sélecteurs pris : de type (balises connues, et les autres par leur nom), *, .classe,
 * #identifiant (échappements simples compris : « .md\:hidden »), leurs combinaisons (p.a.b#c), les attributs ([x],
 * [x=v], ~=, ^=, $=, *=, |=, et le drapeau i), :first-child, :nth-child(an+b), :not() d'un simple sélecteur (et
 * :not(:focus) et ses voisins, toujours vrais au chargement), :link, :root ; les combinateurs descendant (espace),
 * enfant (>), frère suivant (+) et frères suivants (~, par un résumé des frères d'avant : un faux positif reste
 * possible) ; les listes par virgules. Une règle dont un sélecteur dépend de ce que Caravelle ne connaît pas (:hover,
 * ::before, :last-child, :is()…) est écartée : elle ne s'applique jamais, ce qui vaut mieux que cacher à tort. La
 * cascade : !important, puis la spécificité, puis l'ordre ; style= passe avant les règles, sauf leurs !important.
 * @media est évaluée sur la largeur de la fenêtre (en pixels ; em et rem valent 16 pixels) ; @supports et @layer
 * laissent passer leurs règles ; les autres blocs @ (@font-face, @keyframes…) sont sautés. Un @import arrête la
 * lecture (css_lire rend la main) jusqu'à ce que la feuille importée ait été lue.
 *
 * Les propriétés retenues : display (none ou non), visibility, white-space, color, background-color (et la couleur
 * de background), font-weight, font-style, text-decoration, le raccourci font, list-style-type et list-style (la
 * marque des listes, ou none), et ce qui met du texte hors de l'écran ou le rogne à rien (text-indent très négatif,
 * position absolue loin à gauche ou en haut, clip et clip-path vides, une boîte de 0 ou 1 pixel qui rogne : les
 * textes pour lecteurs d'écran ; css_hors_ecran). Les valeurs inherit, initial et unset sont ignorées ; var() prend
 * la propriété personnalisée définie par une règle :root ou html (RF9), sinon son repli. Les
 * règles sans aucune de ces propriétés ne sont pas gardées ; chacune ne garde que les siennes. La mémoire vient de la
 * réserve donnée à css_ouvrir ; CSS_REGLES_MAX règles au plus. */
#ifndef CSS_H
#define CSS_H
#include "reserve.h"

#define CSS_CLASSES 6                /* classes d'un sélecteur composé retenues */
#define CSS_DEP 12                   /* règles à réessayer par style, au plus */
#define CSS_CITES 8192
#define CSS_MEMO 128                 /* S200 : styles déjà calculés, gardés au plus (css_resoudre_element) */
#define CSS_CLASSES_ELEMENT 24       /* RF65 : classes d'un élément retenues (les pages « utilitaires » en ont 10 à 25) */
#define CSS_ALVEOLES 256
#define CSS_REGLES_MAX 4096
#define CSS_SELECTEUR_MAX 2048       /* le texte d'une liste de sélecteurs, au plus ; au-delà, la règle est écartée */
#define CSS_DECLARATION_MAX 512      /* une déclaration (« propriété : valeur »), au plus */
#define CSS_ADRESSE_MAX 512          /* l'adresse d'un @import (RF1) */
#define CSS_VARS_ALVEOLES 256
#define CSS_VARS_MAX 4096            /* propriétés personnalisées de :root et html gardées, au plus (RF9) */
#define CSS_VAR_VALEUR_MAX 255       /* la valeur de l'une d'elles, au plus ; au-delà, elle est ignorée */
#define CSS_COULEUR_HERITEE (-2L)    /* color: inherit ou currentColor : la couleur du parent (RF10) */
#define CSS_RACINE_CLASSES 64        /* les classes de <html> gardées pour ses propriétés personnalisées (RF11) */
#define CSS_RACINE_ATTRS 8           /* RF64 : ses attributs aussi ([data-theme="dark"]) */
#define CSS_LOCALES 96               /* RF67 : propriétés personnalisées d'une règle qui n'est pas de la racine, au plus */
#define CSS_PORTEES 256              /* RF67 : celles qui valent pour l'élément en cours, de lui et de ses ancêtres */
#define CSS_PORTEES_TEXTE 2048       /* le texte de celles des attributs style= */
#define CSS_DIFFEREES 16             /* RF64 : déclarations à var() d'une règle gardées pour une définition à venir */

#define CSS_ATTRS 4                  /* attributs d'un élément gardés pour les sélecteurs [attr] (RF1) */
#define CSS_VALEUR_ATTR 40           /* la valeur que cherche un sélecteur, au plus (au-delà, coupée) */
#define CSS_VALEUR_ELEMENT 160       /* celle que porte l'élément : [class*=-middle] regarde toute la liste des classes */
#define CSS_NOMS_ATTRS 32            /* noms d'attributs que les sélecteurs regardent, au plus */

enum {
    CSS_DISPLAY, CSS_VISIBILITE, CSS_BLANCS, CSS_COULEUR, CSS_FOND, CSS_GRAS, CSS_ITALIQUE, CSS_SOULIGNE, CSS_MARQUE,
    /* RF1 : de quoi reconnaître le texte qu'une page met hors de l'écran ou rogne à rien (textes pour lecteurs
       d'écran, logos à texte poussé) : text-indent, position, left, top, clip et clip-path, width, height,
       max-height, overflow. */
    CSS_RETRAIT, CSS_POSITION, CSS_GAUCHE, CSS_HAUT, CSS_ROGNE, CSS_LARGEUR, CSS_HAUTEUR, CSS_HAUTEUR_MAX, CSS_DEBORDE,
    /* RF4 : la boîte d'un bloc : margin-left et margin-right, padding-left et padding-right, max-width ; float. */
    CSS_MARGE_G, CSS_MARGE_D, CSS_REMB_G, CSS_REMB_D, CSS_LARGEUR_MAX, CSS_FLOTTE,
    /* RF4 : box-sizing (1 pour border-box) ; une grille : ses pistes (grid-template-columns, CSS_PISTE), son écart
       entre colonnes (column-gap, pixels), ses zones nommées (grid-template-areas, CSS_ZONE) ; la place d'un de ses
       enfants (grid-area, grid-column, CSS_PLACE). */
    CSS_BORD_COMPRIS, CSS_PISTES1, CSS_PISTES2, CSS_ECART, CSS_ZONES1, CSS_ZONES2, CSS_ZONES3, CSS_ZONES4, CSS_PLACE,
    /* RF4 : le sens d'une boîte flex (flex-direction, flex-flow) : 0 en rangée, 1 en colonne. */
    CSS_SENS,
    /* RF5 : font-size (dixièmes de pixel, ou CSS_PC : pour-cent de la taille du parent) ; margin-top et
       margin-bottom (longueurs de la boîte). */
    CSS_TAILLE_POLICE, CSS_MARGE_H, CSS_MARGE_B,
    /* RF5 : text-align : 1 à gauche, 2 au centre, 3 à droite (ALIGNE_* de html.h). */
    CSS_ALIGNE,
    /* RF11 : line-height : CSS_IL_NORMAL, CSS_IL_FACTEUR (un nombre), ou une longueur comme font-size (dixièmes de
       pixel, CSS_PC pour em et %, CSS_REM). */
    CSS_INTERLIGNE,
    /* RF14 : justify-content : 1 pour center (la rangée flex centre ses enfants), 0 sinon. */
    CSS_JUSTIFIE,
    /* RF15 : la bordure du bas : 1 si elle se voit (un style visible, une largeur non nulle), 0 sinon. */
    CSS_BORD_BAS,
    /* RF29 : text-transform : 0 none, 1 uppercase, 2 lowercase, 3 capitalize. */
    CSS_CASSE,
    /* RF31 : right (une longueur, CSS_AUTO pour auto), pour une position absolue accrochée à droite. */
    CSS_DROITE,
    /* RF51 : padding-top et padding-bottom (longueurs de la boîte). */
    CSS_REMB_H, CSS_REMB_B,
    /* RF60 : la bordure complète (border, border-style, border-width), comme CSS_BORD_BAS. */
    CSS_CADRE,
    /* RF70 : opacity: 0 (1), qui cache un élément hors du flux ; RF72 : order. */
    CSS_INVISIBLE, CSS_ORDRE,
    /* RF77 : min-width, qui l'emporte sur max-width et width. */
    CSS_LARGEUR_MIN,
    /* RF78 : justify-items (une grille) et align-items (une colonne flex) : 1 pour center. */
    CSS_ENFANTS_J, CSS_ENFANTS_A,
    /* RF81 : l'image de fond : son numéro dans Css.fonds (1 pour la première, 0 aucune), sa répétition (1 en largeur, 2 en
       hauteur), sa position (CSS_FOND_XY), sa taille (CSS_FOND_*). */
    CSS_FOND_IMAGE, CSS_FOND_REPETE, CSS_FOND_POSITION, CSS_FOND_TAILLE,
    /* RF85 : font-family (LISSE_* plus un ; 0 : aucune famille connue) ; letter-spacing : 64es de pixel, ou CSS_ESPACE_EM |
       millièmes de cadratin plus 1 000. RF89 : border-radius en pixels (31 au plus ; 50 % : 31). */
    CSS_FAMILLE, CSS_ESPACEMENT, CSS_RAYON,
    /* RF87 : bottom, pour un pseudo-élément ; content (CSS_CONTENU_*). */
    CSS_BAS, CSS_CONTENU,
    CSS_DEGAGE,                      /* RF90 : clear : 1 pour both, 2 pour left ou right ; d'un ::after : son élément contient ses flottants */
    CSS_HAUTEUR_MIN,                 /* RF90 : min-height ; sa boîte, comme height, est au moins haute comme elle */
    CSS_CROIT,                       /* S200 : l'enfant d'une rangée flex : 1 s'il prend la place libre (flex-grow), plus sa base si elle est une largeur (CSS_BASE_*) */
    CSS_DEGRADE,                     /* S200 : la couleur moyenne des dégradés du fond, par-dessus CSS_FOND ; -1 sans */
    CSS_NB
};
/* S200 : la couleur des bordures (border, border-color, et celles d'un côté) : par-dessus celle de CSS_CADRE et de CSS_BORD_BAS, sauf BORDURE_PROPRE. Elle a la place de bottom, qui ne
   sert qu'aux pseudo-éléments : CSS_EST_TEINTE les distingue. CSS_TEINTE(0xRRGGBB), ou celle du texte, ou aucune. */
#define CSS_BORD_COULEUR CSS_BAS
#define CSS_TEINTE(c) (0x50000000L | (c))
#define CSS_EST_TEINTE(v) ((v) >> 28 == 5)
#define CSS_TEINTE_TEXTE CSS_TEINTE(0x1000000L)
#define CSS_TEINTE_NULLE CSS_TEINTE(0x2000000L)
#define BORDURE_PROPRE 0x80000000L          /* border-bottom: … couleur */
/* S200 : flex-basis, dans CSS_CROIT : des pixels, ou des centièmes de pour cent ; 0 sans. */
#define CSS_BASE_DE(v) ((v) >> 1 & 0x7FFF)
#define CSS_BASE_PC(v) ((v) >> 16 & 1)
#define CSS_BASE_METTRE(n, pc) ((long)(n) << 1 | (long)(pc) << 16)
/* RF87 : CSS_FAMILLE porte aussi, au-dessus de 8 bits, l'empreinte de la première famille nommée (24 bits), pour @font-face.
   RF89 : CSS_RAYON : le plus grand rayon, CSS_COINS_HAUT et _BAS si les deux coins du haut, ou du bas, sont carrés. */
#define CSS_FAMILLE_NOM(v) ((unsigned long)(v) >> 8 & 0xFFFFFFUL)
#define CSS_COINS_HAUT 32
#define CSS_COINS_BAS 64
/* RF87 : content : aucun ; vide ; un seul caractère (son point de code) ; un texte (son numéro dans Css.contenus). */
#define CSS_CONTENU_VIDE 1L
#define CSS_CONTENU_POINT 0x1000000L
#define CSS_CONTENU_TEXTE 0x2000000L
#define CSS_CONTENUS 128
#define CSS_CONTENU_MAX 24           /* ses caractères, au plus */
#define CSS_POLICES 24               /* les @font-face gardées */
#define CSS_PSEUDOS_MAX 4096         /* règles de ::before et ::after, au plus */
#define CSS_ESPACE_EM 0x10000L
/* RF81 : la position d'une image de fond : deux fois 14 bits, l'abscisse en haut ; chacune des pixels (13 bits signés) ou,
   avec CSS_FOND_PC, des dixièmes de pour-cent de la place qui reste. Sa taille : CSS_FOND_AUTO, _COUVRE, _CONTIENT, ou
   CSS_FOND_DONNEE | largeur << 2 | hauteur << 14, chacune sur 12 bits (0 : auto ; des pixels, ou avec le bit 11 des
   dixièmes de pour-cent de la boîte). */
#define CSS_FOND_PC 0x2000
#define CSS_FOND_XY(x, y) (((long)(x) & 0x3FFF) << 14 | ((long)(y) & 0x3FFF))
enum { CSS_FOND_AUTO, CSS_FOND_COUVRE, CSS_FOND_CONTIENT, CSS_FOND_DONNEE };
#define CSS_FONDS 256                /* adresses d'images de fond gardées */
#define CSS_BASES 4                  /* feuilles imbriquées dont le dossier est connu */
#define CSS_BASE_MAX 200
/* RF4 : une piste de grille en 16 bits : 0 aucune ; CSS_PISTE_FR | centièmes de fr ; CSS_PISTE_CONTENU (auto,
   min-content…) ; sinon des pixels plus un. CSS_PISTES1 : les deux premières (la première en haut), CSS_PISTES2 : les
   deux suivantes. Une zone : empreinte du nom sur 16 bits (jamais 0), puis ses colonnes de début et de fin (1 pour la
   première, fin comprise) sur 8 bits chacune. Une place : par un nom, son empreinte (16 bits bas) ; par des numéros,
   CSS_PLACE_NUMEROS | ligne de début (bits 0 à 7, 0 : auto) | ligne de fin (8 à 15 ; 0 : aucune, 255 : la
   dernière) | étendue (16 à 23, span ; 0 : aucune). */
#define CSS_PISTE_FR 0x8000
#define CSS_PISTE_CONTENU 0x4000
/* S200 : la première des quatre dit aussi des pistes égales : CSS_PISTE_EGALES | leur nombre (« repeat(12, 1fr) ») ; avec CSS_PISTE_REMPLIR, leur largeur la plus petite, en pixels
   (« repeat(auto-fill, minmax(200px, 1fr)) »). */
#define CSS_PISTE_EGALES 0xC000
#define CSS_PISTE_REMPLIR 0x2000
#define CSS_PLACE_NUMEROS 0x40000000L
/* RF4 : display (0 pour none ; 1 pour un bloc et tout ce qui n'est pas nommé ici) et float. */
enum {
    CSS_D_AUCUN, CSS_D_BLOC, CSS_D_EN_LIGNE, CSS_D_BLOC_EN_LIGNE, CSS_D_FLEX, CSS_D_FLEX_EN_LIGNE, CSS_D_GRILLE,
    CSS_D_GRILLE_EN_LIGNE, CSS_D_TABLEAU, CSS_D_RANGEE, CSS_D_CASE, CSS_D_CONTENU, CSS_D_ELEMENT_LISTE
};
enum { CSS_F_AUCUN, CSS_F_GAUCHE, CSS_F_DROITE };
/* RF4 : une longueur de la boîte : des pixels (1 em = 16 pixels), CSS_AUTO pour auto, ou un pourcentage de la largeur
   du parent, en centièmes de pour cent (CSS_PC). css_px la ramène en pixels pour un parent de base pixels (CSS_AUTO
   reste CSS_AUTO). */
#define CSS_PC(c) (0x20000000L + (c))
#define CSS_EST_PC(v) ((v) >= 0x20000000L && (v) < 0x30000000L)
/* RF68 : un pourcentage et des pixels (calc(20% - 8px)) : les centièmes de pour cent (0 à 20 000), les pixels
   (-4096 à 4095). */
#define CSS_MIXTE(c, px) (0x60000000L + ((long)(c) << 13) + ((px) + 4096))
#define CSS_EST_MIXTE(v) ((v) >= 0x60000000L && (v) < 0x70000000L)
/* RF7 : font-size en rem (centièmes), gardée telle quelle par le CSS : le lecteur HTML la rapporte à la taille de la
   racine (celle de <html>), puis la donne en dixièmes de pixel comme les autres. RF26 : de même une longueur de la
   boîte en rem (positive, d'au moins 2 pixels), que le lecteur HTML donne en pixels. */
#define CSS_REM(c) (0x30000000L + (c))
#define CSS_EST_REM(v) ((v) >= 0x30000000L && (v) < 0x38000000L)
/* RF11 : line-height en nombre (centièmes : 1,6 vaut 160), hérité comme facteur ; normal. */
#define CSS_IL_FACTEUR(c) (0x38000000L + (c))
#define CSS_EST_IL_FACTEUR(v) ((v) >= 0x38000000L && (v) < 0x3F000000L)
#define CSS_IL_NORMAL 0x3F000000L
/* RF87 : avec Css.pseudo, une longueur en em, en centièmes : de la taille de l'élément, que le lecteur HTML connaît. */
#define CSS_EM(c) (0x18000000L + (c))
#define CSS_EST_EM(v) ((v) >= 0x10000000L && (v) < 0x20000000L)
long css_px(long v, int base);
/* Valeurs : display 0 (none) ou CSS_D_* ; visibilité 1 si cachée ; blancs CSS_BL_* ; couleur et fond 0xRRGGBB ; gras,
   italique, souligné 0 ou 1 ; marque (list-style-type) 0 pour none, 1 sinon ; retrait, gauche, haut, largeur,
   hauteur, hauteur max en pixels (1 em = 16 pixels ; CSS_AUTO pour une valeur qui n'en est pas) ; position 1 pour
   absolute ou fixed ; rogne 1 pour un clip ou un clip-path qui ne laisse rien ; deborde 1 pour overflow hidden. */
enum { CSS_BL_NORMAL, CSS_BL_PRE, CSS_BL_NOWRAP };
#define CSS_AUTO 0x7FFFFFFL

/* RF4 : plus de 32 propriétés : un masque de 64 bits. */
typedef unsigned long long CssMasque;
#define CSS_BIT(p) ((CssMasque)1 << (p))

struct CssStyle {
    CssMasque pose;                  /* bit p : la propriété p est donnée */
    CssMasque important;             /* bit p : avec !important */
    long valeur[CSS_NB];
};

/* RF1 : le texte que ce style pousse hors de l'écran ou rogne à rien. */
int css_hors_ecran(const struct CssStyle *s);
/* S200 : son texte est sous une boîte qui cache ce qui dépasse : une ligne trois fois plus haute qu'elle, au moins (les noms des icônes de pouët.net). */
int css_sous_sa_boite(const struct CssStyle *s);

/* Ce que les sélecteurs voient d'un élément ouvert. */
struct CssElement {
    unsigned long balise;            /* enum Balise, ou 0x80000000 | empreinte du nom d'une balise inconnue */
    unsigned long id;                /* empreinte de id, 0 sans */
    unsigned long classes[CSS_CLASSES_ELEMENT];
    unsigned char nb_classes;
    unsigned char lien;              /* un <a href> (pour :link) */
    unsigned char pre;               /* son texte est préformaté (<pre>, white-space), pour le lecteur */
    unsigned char ferme;             /* un <details> fermé : il ne montre que son <summary> (lecteur) */
    unsigned char gras;              /* RF87 : sa graisse, sa taille (dixièmes de pixel) et sa première famille de police (lecteur) */
    short taille;
    unsigned long police;
    /* RF1 : son rang parmi les éléments de son parent (1 pour le premier) ; le frère d'avant (pour « + ») et un
       résumé de tous ceux d'avant (pour « ~ ») ; ses attributs regardés (leur rang dans noms_attrs, leur valeur). */
    unsigned short rang, rang_type;  /* S200 : et parmi ceux de sa balise, 0 si elle n'est pas des premières vues là (HTML_SORTES) */
    unsigned long precedent_balise, precedent_id, precedent_classes[CSS_CLASSES_ELEMENT];
    unsigned char precedent_nb_classes, a_precedent;
    unsigned long freres;            /* bits de css_freres pour chaque frère d'avant */
    unsigned char nb_attrs, attr_rang[CSS_ATTRS], attr_n[CSS_ATTRS];
    const char *attr_valeur[CSS_ATTRS];                  /* finie par un zéro, dans la mémoire du lecteur */
    unsigned short attrs_fin;                            /* où finissent les siennes (lecteur) */
    unsigned char paires_vues;                           /* S200 : un bit par attribut dont attr_paires dit les paires de lettres (paires, css.c) */
    unsigned long attr_paires[CSS_ATTRS][2];
    unsigned long no;                /* S200 : le même pour deux éléments pareils, eux et tous leurs ancêtres (css_resoudre_element) */
    unsigned long resume[8];         /* 256 bits : ses balise, id et classes et ceux de ses ancêtres, si resume_fait */
    unsigned char resume_fait;
    unsigned char tait;              /* S200 : caché (lecteur) : 1, son contenu ne se dit pas ; 2, lui non plus */
    unsigned char rangee;            /* S200 : une boîte flex en rangée (lecteur) */
};

struct CssRegle;
struct CssVar;
struct CssDifferee;

/* RF87 : une police d'icônes d'un @font-face : la première source TrueType ou WOFF 1. */
struct CssPolice {
    unsigned long famille;           /* CSS_FAMILLE_NOM */
    const char *src;
    unsigned char grasse, icones;    /* 600 et plus ; son nom dit que c'est une police d'icônes */
};

struct Css {
    struct Reserve *reserve;
    int largeur;                     /* la fenêtre, en pixels, pour @media */
    struct CssRegle *alveoles[CSS_ALVEOLES];
    struct CssRegle *universelles;
    unsigned long ordre;
    unsigned nb_regles;
    int pleine;                      /* CSS_REGLES_MAX atteint, ou la réserve épuisée */
    /* La lecture en flux d'une feuille. */
    int etat, commentaire, guillemet, echappe, tete;   /* tete : combien d'octets de la marque « UTF-8 » en tête de la feuille, 3 une fois passée */
    int profondeur;                  /* accolades ouvertes : blocs @media/@supports actifs, puis le bloc sauté */
    int saut;                        /* profondeur où un bloc est sauté (0 : rien n'est sauté) */
    char prelude[CSS_SELECTEUR_MAX];
    int n_prelude, prelude_trop;
    char decl[CSS_DECLARATION_MAX];
    int n_decl;
    struct CssStyle style;           /* les déclarations de la règle en cours */
    /* RF1 : un @import dont la requête vaut arrête la lecture (css_lire rend la main) ; import, son adresse telle
       qu'écrite. La lecture reprend après css_reprendre, une fois la feuille importée lue. */
    int arret;
    char import[CSS_ADRESSE_MAX];
    /* RF1 : les noms d'attributs que les règles regardent (empreintes) : seuls ceux-là sont gardés par le lecteur. */
    unsigned long noms_attrs[CSS_NOMS_ATTRS];
    int nb_noms_attrs;
    /* RF9 : les propriétés personnalisées (--nom) des règles :root et html, rangées par l'empreinte de leur nom ; la
       dernière définie d'abord. racine : la règle en cours s'applique à la racine. */
    struct CssVar *vars[CSS_VARS_ALVEOLES];
    int nb_vars, racine;
    /* RF11 : l'élément <html> (empreintes de ses classes et de son id, posées par le lecteur HTML) : une règle d'un
       sélecteur simple qu'il vérifie (html.classe, .classe) définit aussi des propriétés de la racine. */
    unsigned long racine_classes[CSS_RACINE_CLASSES], racine_id;
    int nb_racine_classes;
    unsigned long racine_attr_nom[CSS_RACINE_ATTRS];
    char racine_attr_valeur[CSS_RACINE_ATTRS][CSS_VALEUR_ELEMENT];
    int nb_racine_attrs;
    /* RF64 : les déclarations à var() de la règle en cours : gardées avec elle, relues quand une variable a été définie
       depuis (les thèmes emploient leurs couleurs dans une feuille et les définissent dans la suivante). */
    struct CssDifferee *differees[CSS_DIFFEREES];
    int nb_differees;
    /* RF67 : les propriétés personnalisées d'une règle quelconque ou d'un attribut style= valent pour son élément et
       ses descendants. locales : celles de la règle en cours ; portees : celles de l'élément résolu en dernier et de ses
       ancêtres (profondeur : la place dans la pile de celui qui les définit), la dernière l'emporte. */
    struct CssDifferee *locales, *locales_fin;
    int nb_locales;
    struct CssPortee {
        unsigned long empreinte;
        const char *nom, *valeur;
        short n_nom, n_valeur, profondeur, texte;    /* texte : la place prise dans portees_texte avant elle */
    } portees[CSS_PORTEES];
    int nb_portees, n_portees_texte;
    unsigned long portees_noms;      /* un bit par nom porté (empreinte modulo 32) */
    char portees_texte[CSS_PORTEES_TEXTE];
    const char *attribut;            /* le style= de l'élément à résoudre, pour ses variables */
    int n_attribut;
    /* RF81 : les adresses des images de fond, telles qu'à résoudre sur l'adresse de la page ; le dossier de la feuille lue
       et de celles qui l'importent (celles d'une feuille y sont relatives ; vide pour <style> et style=). */
    char *fonds[CSS_FONDS];
    int nb_fonds;
    char bases[CSS_BASES][CSS_BASE_MAX];
    int nb_bases;
    /* RF87 : avec pseudo (posé par l'appelant, après css_ouvrir), les règles de ::before et de ::after sont gardées à part ;
       css_resoudre écrit leurs styles pour l'élément dans avant et apres (pose nul : sans). */
    int pseudo;
    unsigned nb_pseudos;
    int a_types;                     /* S200 : une règle regarde le rang d'un élément parmi ceux de sa balise */
    struct CssRegle *pseudos[CSS_ALVEOLES], *pseudos_universels;
    struct CssStyle avant, apres;
    struct CssPolice polices[CSS_POLICES], face;
    int nb_polices, dans_face;
    unsigned short *contenus[CSS_CONTENUS];          /* leur longueur, puis leurs points de code */
    int nb_contenus;
    /* S200 : les styles déjà calculés (css_resoudre_element) */
    struct CssMemo *memo[CSS_MEMO];
    struct CssValeurs *valeurs_vues;                 /* les règles qu'une valeur d'attribut vérifie, pour les dernières vues */
    const char *textes_vus[8];                       /* les derniers textes que cherchent des tests : une feuille redit souvent les mêmes, gardés une fois */
    int n_textes_vus;
    unsigned long memo_no, memo_gen;                 /* le dernier numéro donné ; la génération des règles et des variables */
    unsigned long cites[CSS_CITES / 32];             /* deux bits par id ou classe qu'une règle cite */
    struct CssRegle *attributs[CSS_NOMS_ATTRS];      /* les règles sans id, classe ni balise à droite, qui y veulent un attribut : sous son rang dans noms_attrs */
    unsigned short valeurs[CSS_NOMS_ATTRS];          /* les essais de règles qui regardent sa valeur */
    unsigned memo_regles, memo_pseudos;
    int memo_vars, memo_ici, memo_var;               /* le dernier calcul ne peut pas être repris ; il dépend de variables */
    const struct CssRegle *dep[CSS_DEP];             /* ses règles qui pourraient distinguer deux éléments pareils, et si elles allaient (un bit) */
    unsigned dep_oui;
    int nb_dep;
};

/* RF81 : une feuille d'adresse t (telle qu'écrite) commence ; son dossier vaut jusqu'à css_finir. premiere : elle n'est pas
   importée par une autre. */
void css_base(struct Css *c, const char *t, int premiere);

/* Ouvre un jeu de règles vide. reserve : celle de la page ; largeur : la fenêtre en pixels. */
void css_ouvrir(struct Css *c, struct Reserve *reserve, int largeur);
/* Une partie du texte d'une feuille (le contenu d'un <style>), dans l'ordre ; rend le nombre d'octets lus : moins que
   n quand un @import arrête la lecture (arret posé, adresse dans import). */
unsigned long css_lire(struct Css *c, const char *texte, unsigned long n);
/* Après un @import : la feuille importée a été lue (ou ne viendra pas) ; la lecture peut reprendre. */
void css_reprendre(struct Css *c);
/* La fin d'une feuille : la lecture repart de zéro pour la suivante. */
void css_finir(struct Css *c);
/* Le style de l'élément pile[profondeur - 1], ses ancêtres avant lui : les règles qui s'y appliquent, résolues. */
void css_resoudre(struct Css *c, const struct CssElement *pile, int profondeur, struct CssStyle *s);
/* Le même style, repris s'il a déjà été calculé pour un élément pareil (S200). pile : tous les éléments ouverts sont passés par ici, dans l'ordre. */
/* S200 : le même, sans le résoudre : ce que ses descendants liront de lui. */
void css_passer_element(struct Css *c, struct CssElement *pile, int profondeur);
void css_resoudre_element(struct Css *c, struct CssElement *pile, int profondeur, struct CssStyle *s);
/* Les déclarations d'un attribut style=, par-dessus s (elles passent avant les règles, sauf leurs !important) ; leurs
   var() prennent les propriétés personnalisées de c (RF9 ; c peut être nul). */
void css_attribut(const struct Css *c, const char *texte, int n, struct CssStyle *s);
long css_dessus(long a, long b);                       /* S200 : une couleur sur une autre, opacités comprises (bits 24 à 30) ; b à -1 : sur rien */
int css_fond_plein(long taille);                      /* S200 : CSS_FOND_TAILLE couvre-t-elle toute la boîte ? */
long css_couleur(const char *t, int n);                 /* une couleur seule (RF88) : 0xRRVVBB, -1 sinon */
/* RF87 : la police @font-face de cette famille, de la graisse la plus proche ; NULL sans. */
const struct CssPolice *css_police(const struct Css *c, unsigned long famille, int grasse);
/* Une requête @media (sans « @media ») vaut-elle pour une fenêtre de largeur pixels ? */
int css_media(const char *texte, int n, int largeur);
int css_condition(const char *texte, int n, int largeur);   /* une seule, sans ses parenthèses : « min-width: 400px », « 300px <= width < 500px » */
/* L'empreinte d'un identifiant ou d'une classe (jamais 0). */
unsigned long css_empreinte(const char *t, int n);
/* RF1 : le rang d'un attribut (empreinte du nom en minuscules) parmi ceux que les règles regardent, -1 sinon. */
int css_rang_attribut(const struct Css *c, unsigned long nom);
/* RF1 : les bits de « ~ » d'un élément (une empreinte de 32 bits de sa balise, son id, ses classes). */
unsigned long css_freres(const struct CssElement *e);
/* La balise d'un nom (en minuscules ou non) : enum Balise, ou 0x80000000 | empreinte pour un nom inconnu. */
unsigned long css_balise(const char *nom, int n);
#endif
