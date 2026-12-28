/* arbre.h : l'arbre d'un document HTML (sonde S160), pour le moteur de Rivage Horizon.
 *
 * Le lecteur reçoit la page par morceaux de n'importe quelle taille et construit l'arbre comme Chrome : fermetures sous-entendues
 * (</p>, </li>, </td>…), <tbody> et <tr> ajoutés, balises de style mal emboîtées, contenu égaré d'un tableau posé avant lui. Le texte
 * est gardé dans les codes des lettres lissées (Latin-1, et les signes de lisse.h). Le contenu de <script> est jeté, celui de <style>
 * va à l'appelant, <svg> est gardé tel qu'écrit. Toute la mémoire vient de la réserve donnée ; elle est rendue avec elle. */
#ifndef ARBRE_H
#define ARBRE_H
#include "caracteres.h"
#include "html.h"
#include "reserve.h"

/* AT_CADRE : data-cadre="numéro largeur hauteur" sur un <iframe> dont le programme des scripts a écrit la page à l'intérieur (S176) : ses balises <x-html> et
   <x-body> y tiennent lieu de <html> et <body>, et les feuilles qu'elle contient ne valent que pour elle.
   AT_CVL : data-cvl, le numéro que le programme des scripts donne aux éléments qu'il veut mesurer ou voir cliqués (S173).
   AT_BOITE : data-cvl-boite, dans le morceau de page qu'il mesure seul : « c640 », un ancêtre du morceau, qui n'est plus qu'un bloc de cette largeur (en 64es) ;
   « g,480,0,16… », un élément qui n'a pas changé, vidé de ce qu'il contient, et de quoi le disposer comme avant (disposer.h, SOLIDE_*) ; « t640,480… », un tableau,
   et sa largeur ; « n » : il était caché, et le reste si les règles n'en disent pas autre chose (S184). */
/* Les attributs que le moteur lit ; les autres (AT_AUTRE) ne servent qu'aux sélecteurs, par l'empreinte de leur nom. */
enum Attribut {
    AT_AUTRE, AT_ACTION, AT_ALIGN, AT_ALT, AT_ARIA_LABEL, AT_BACKGROUND, AT_BGCOLOR, AT_BORDER, AT_BORDERCOLOR, AT_CELLPADDING, AT_CELLSPACING, AT_CHARSET,
    AT_CHECKED, AT_CLASS, AT_CLEAR, AT_COLOR, AT_COLS, AT_COLSPAN, AT_CONTENT, AT_CADRE, AT_CVL, AT_BOITE, AT_DISABLED, AT_FACE, AT_FOR, AT_FORM, AT_HEIGHT, AT_HIDDEN, AT_HREF,
    AT_HSPACE, AT_HTTP_EQUIV, AT_ID, AT_LANG, AT_LEFTMARGIN, AT_LINK, AT_LOADING, AT_MARGINHEIGHT, AT_MARGINWIDTH, AT_MAXLENGTH, AT_MEDIA, AT_METHOD,
    AT_NAME, AT_NOSHADE, AT_NOWRAP, AT_OPEN, AT_PLACEHOLDER, AT_READONLY, AT_REL, AT_ROLE, AT_ROWS, AT_ROWSPAN, AT_SELECTED, AT_SIZE, AT_SPAN, AT_SRC, AT_START,
    AT_STYLE, AT_TEXT, AT_TOPMARGIN, AT_TYPE, AT_VALIGN, AT_VALUE, AT_VSPACE, AT_WIDTH,
    AT_NOMBRE
};
struct Attr {
    struct Attr *suivant;
    const char *valeur;              /* terminée par zéro ; Latin-1 et signes, ou les octets de la page pour une adresse */
    unsigned nom;                    /* l'empreinte du nom, en minuscules */
    int n;
    unsigned char id;                /* enum Attribut */
};

/* Des balises que html.h ne nomme pas. */
enum { X_AREA = 128, X_BASE, X_COL, X_COLGROUP, X_DIALOG, X_DIR, X_EMBED, X_FRAME, X_FRAMESET, X_HGROUP, X_MENU, X_NOBR, X_OPTGROUP, X_PARAM,
       X_SEARCH, X_TRACK, X_FIN };

enum { N_ELEMENT, N_TEXTE };
struct Style;
struct Boite;
struct Noeud {
    struct Noeud *parent, *premier, *dernier, *suivant, *precedent;
    const struct Style *style;       /* cascade.h ; NULL : pas encore */
    struct Boite *boite;             /* disposer.h : la boîte d'un conteneur CSS, NULL sans */
    unsigned char genre, balise;     /* enum Balise ; B_AUTRE : son nom seul le dit */
    unsigned char nb_classes, etat;  /* etat : pour cascade.c */
    unsigned short rang;             /* parmi les éléments de son parent, 1 pour le premier (cascade_styler) */
    unsigned char cadre;             /* le <iframe> dont il est la page (AT_CADRE), 0 : la page elle-même */
    union {
        struct {
            struct Attr *attrs;
            const unsigned *classes; /* empreintes */
            unsigned nom, id;        /* empreintes ; id 0 sans */
        } e;
        struct {
            const char *t;
            int n;
        } t;
    } u;
};

#define ARBRE_PILE 256               /* éléments ouverts, au plus ; au-delà, leur contenu va au dernier */
#define ARBRE_CADRES 9               /* numéros 1 à 8 */
#define ARBRE_INTERNES 512           /* alvéoles des chaînes partagées */
struct Interne { struct Interne *suivant; unsigned empreinte; int n; char t[1]; };

struct Arbre {
    struct Reserve *reserve;
    struct Noeud *racine, *corps, *tete;   /* <html>, <body>, <head> */
    struct Noeud *pile[ARBRE_PILE];
    int n_pile, profond;             /* combien d'éléments ouverts ; au plus, depuis le début */
    int tete_lue, muet;              /* </head> est passé ; dans un <noscript> de l'en-tête : seules ses feuilles comptent (S197) */
    struct Noeud *rouvrir[8];        /* des balises de style fermées par un bloc : à rouvrir au prochain contenu */
    int n_rouvrir;
    /* La lecture */
    unsigned char *tampon;           /* ce qui n'a pas pu être lu, puis le morceau suivant */
    unsigned long n_tampon, place;
    int brut;                        /* la balise dont le contenu est brut (B_SCRIPT, B_STYLE, B_TITLE, B_TEXTAREA…), 0 sans */
    int codage, codage_fixe;
    int standard, presque;           /* pas le mode « quirks » ; presque : « limited quirks », la hauteur d'une ligne comme en « quirks » */
    int inconnu;                     /* le dernier caractère écrit est un « ? » de remplacement */
    int plein;                       /* plus de mémoire */
    unsigned long nb_noeuds;
    struct Interne *internes[ARBRE_INTERNES];
    char titre[96];
    int n_titre;
    /* L'appelant : une feuille de styles dans le document (texte d'un <style>, ou adresse d'un <link>, media compris s'il y en a un). */
    /* Le code d'un caractère que lisse.h ne connaît pas d'avance, 0 sans : pour le texte seulement (attributs et titre : le Latin-1). */
    int (*signe)(void *ctx, unsigned long point);
    /* Un site où il faudra aller, d'après <link rel=preconnect> ou une image ; NULL sans. */
    void (*site)(void *ctx, const char *adresse);
    void (*feuille)(void *ctx, const char *adresse, const char *texte, unsigned long n, const char *media);
    /* S194 : un long <style> est donné par morceaux, coupés là où coupe le dit (cascade_coupe) ; suite : celui-ci n'est pas le premier. NULL : toujours entier. */
    unsigned long (*coupe)(const char *texte, unsigned long n);
    int suite;
    void *ctx;
    const char *refresh;             /* le content du premier <meta http-equiv="refresh"> */
    const char *base;                /* <base href> */
    struct { int l, h; } cadres[ARBRE_CADRES];   /* la taille de chacun, par numéro */
    int cadre;                       /* celui de la feuille donnée à feuille() */
    int partage;                     /* une page à mesurer seulement : les textes blancs, des milliers et presque tous pareils, partagent leurs lettres */
};

void arbre_ouvrir(struct Arbre *a, struct Reserve *reserve);
/* Le codage annoncé par le serveur (caracteres.h) ; il passe avant <meta>. */
void arbre_codage(struct Arbre *a, int codage);
void arbre_lire(struct Arbre *a, const unsigned char *octets, unsigned long n);
void arbre_terminer(struct Arbre *a);
/* Rend le tampon de lecture (le reste est à la réserve). */
void arbre_fermer(struct Arbre *a);

const struct Attr *noeud_attr(const struct Noeud *n, int id);
const char *noeud_valeur(const struct Noeud *n, int id);     /* NULL sans */
/* Une chaîne partagée : la même adresse pour les mêmes octets. */
const char *arbre_interner(struct Arbre *a, const char *t, int n);
#endif
