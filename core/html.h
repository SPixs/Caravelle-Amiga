/* html.h : la lecture d'une page HTML en flux (choix A2 et A3).
 *
 * Le lecteur reçoit les octets par morceaux de n'importe quelle taille et rend des jetons au fur et à mesure :
 * texte (déjà en Latin-1, entités décodées), balise ouvrante, balise fermante. Il ne construit aucun arbre et ne
 * garde que l'état de la balise en cours : sa mémoire est fixe, quelle que soit la taille de la page.
 * Le contenu de <script> et <style> est sauté. Une balise ouvrante dit si la page la cache : attribut hidden,
 * role navigation, banner, contentinfo ou search, style contenant display:none (sonde S14). Le jeu de caractères vient de <meta charset> ou de
 * <meta http-equiv="Content-Type">, UTF-8 sinon. */
#ifndef HTML_H
#define HTML_H
#include "caracteres.h"
#include "css.h"

enum Balise {
    B_AUTRE = 0,
    B_A, B_ABBR, B_ADDRESS, B_ARTICLE, B_ASIDE, B_AUDIO, B_B, B_BIG, B_BLOCKQUOTE, B_BODY, B_BR, B_BUTTON, B_CANVAS,
    B_CAPTION, B_CENTER, B_CITE, B_CODE, B_DD, B_DEL, B_DETAILS, B_DFN, B_DIV, B_DL, B_DT, B_EM, B_FIELDSET,
    B_FIGCAPTION, B_FIGURE, B_FONT, B_FOOTER, B_FORM, B_H1, B_H2, B_H3, B_H4, B_H5, B_H6, B_HEAD, B_HEADER, B_HR,
    B_HTML, B_I, B_IFRAME, B_IMG, B_INPUT, B_INS, B_KBD, B_LABEL, B_LEGEND, B_LI, B_LINK, B_MAIN, B_MARK, B_MATH,
    B_META, B_NAV, B_NOSCRIPT, B_OBJECT, B_OL, B_OPTION, B_P, B_PICTURE, B_PRE, B_Q, B_S, B_SAMP, B_SCRIPT,
    B_SECTION, B_SELECT, B_SMALL, B_SOURCE, B_SPAN, B_STRIKE, B_STRONG, B_STYLE, B_SUB, B_SUMMARY, B_SUP, B_SVG,
    B_TABLE, B_TBODY, B_TD, B_TEMPLATE, B_TEXTAREA, B_TFOOT, B_TH, B_THEAD, B_TITLE, B_TR, B_TT, B_U, B_UL, B_VAR,
    B_VIDEO, B_WBR,
    B_ICONE,                    /* RF87 : jamais dans une page : le contenu d'un ::before ou d'un ::after (voir html_pseudo) */
    B_NOMBRE
};

enum TypeJeton { JETON_TEXTE, JETON_OUVRANTE, JETON_FERMANTE };

#define HTML_TEXTE_MAX 256      /* un jeton de texte fait au plus ce nombre d'octets ; un texte plus long est coupé */
#define HTML_CLASSES_MAX 1024  /* RF75 : celle de class (les classes « utilitaires » de canalplus.com : 700 octets) */
#define HTML_VALEUR_MAX 512     /* valeur d'attribut gardée, en octets ; au-delà elle est tronquée */

/* RF4 : les longueurs de la boîte d'un jeton (css_boite). */
enum {
    JB_MARGE_G, JB_MARGE_D, JB_REMB_G, JB_REMB_D, JB_LARGEUR, JB_LARGEUR_MAX,
    JB_BORD_COMPRIS, JB_PISTES1, JB_PISTES2, JB_ECART, JB_ZONES1, JB_ZONES2, JB_ZONES3, JB_ZONES4, JB_PLACE, JB_SENS,
    JB_TAILLE_POLICE, JB_MARGE_H, JB_MARGE_B, JB_ALIGNE, JB_INTERLIGNE, JB_JUSTIFIE, JB_BORD_BAS, JB_HAUTEUR,
    JB_REMB_H, JB_REMB_B,                             /* RF51 : padding-top et padding-bottom */
    JB_CADRE, JB_ORDRE, JB_LARGEUR_MIN,
    JB_FOND_POSITION, JB_FOND_TAILLE,              /* RF60 : la bordure complète ; RF72 : order ; RF77 */
    JB_HAUTEUR_MAX,                                /* S200 : au-delà, son contenu ne se voit pas ; négative : il y défile */
    JB_NB
};
struct Jeton {
    enum TypeJeton type;
    enum Balise balise;         /* balises seulement */
    int auto_fermante;          /* <br/> */
    const char *texte;          /* texte seulement : Latin-1, pas terminé par zéro */
    int longueur;
    const char *href;           /* <a href>, terminé par zéro, ou NULL */
    const char *alt;            /* <img alt>, terminé par zéro, ou NULL */
    int href_tronque;           /* la valeur dépassait HTML_VALEUR_MAX */
    int masque;                 /* balises ouvrantes : hidden, display:none ou visibility:hidden (CSS), ou dans un
                                   <details> fermé, hors <summary> (RC5) */
    int colspan;                /* <td colspan>, 1 par défaut, 255 au plus, et rowspan (bits 8-15, 0 sans ; S200) ; <table> : cellpadding (bits 8-15) et cellspacing (16-23), plus un */
    const char *langue;         /* lang, sa première partie en minuscules (« en » pour « en-GB »), ou NULL */
    const char *hreflang;       /* <a hreflang>, de même, ou NULL */
    const char *src;            /* <img src>, terminé par zéro, ou NULL */
    int largeur, hauteur;       /* <img width height> en pixels, 0 si absents ou illisibles, -1 si « 0 » (S47) */
    /* Couleurs (S26), 0xRRGGBB, ou -1 si absentes ou illisibles : bgcolor ; color (font) ou text (body) ;
       link (body). */
    long fond, couleur, couleur_lien;
    /* <input> et <form> (S38) : type (TYPE_*, TYPE_ABSENT si absent), name et value (terminés par zéro, ou NULL),
       size et maxlength (0 si absents) ; action (NULL si absente) et method="post". */
    int type_champ;
    const char *nom, *valeur;
    const char *indication;     /* RF46 : placeholder (terminé par zéro, ou NULL) */
    int taille, longueur_max;
    const char *action;
    int post;
    int sans_coupure;           /* <td nowrap>, <th nowrap> (S39) */
    int alignement;             /* <td align>, <th align> : ALIGNE_* (S41) */
    int taille_police;          /* <font size>, ramenée de 1 à 7 (relative : autour de 3) ; 0 si absente (S44) */
    int valign;                 /* <td valign>, <th valign>, <tr valign> : VALIGNE_* (S54) */
    int largeur_pc;             /* <table width="80%"> : 80 ; 0 sans (S56) */
    /* Le CSS de l'élément (RC5, css.h) : css_texte, ses styles de texte (CSS_T_*), 0 s'il n'en donne aucun ;
       css_couleur et css_fond, 0xRRGGBB, -1 sans. display:none et visibility:hidden passent par masque. */
    int css_texte;
    long css_couleur, css_fond;
    /* RF4 : la boîte de l'élément (css.h) : css_display (CSS_D_*, 0 si le CSS n'en dit rien), css_flotte (CSS_F_*),
       et ses longueurs (JB_* ; pixels, CSS_AUTO ou CSS_PC), chacune donnée si son bit est dans css_boite_pose. */
    int css_display, css_flotte, css_boite_pose;
    long css_boite[JB_NB];
    /* Les champs que l'auteur du jeton a pu poser (bits JC_*), au moins tous ceux qui diffèrent du défaut (S66) ;
       JETON_TOUS si l'auteur ne le sait pas. Le journal s'en sert pour ne pas tous les regarder. */
    unsigned long champs;
};

/* Les champs d'un jeton, un bit chacun (S66), dans l'ordre où le journal les écrit. */
enum {
    JC_AUTO, JC_TEXTE, JC_HREF, JC_ALT, JC_HREF_TRONQUE, JC_MASQUE, JC_COLSPAN, JC_LANGUE, JC_HREFLANG, JC_SRC,
    JC_LARGEUR, JC_HAUTEUR, JC_FOND, JC_COULEUR, JC_COULEUR_LIEN, JC_TYPE_CHAMP, JC_NOM, JC_VALEUR, JC_TAILLE,
    JC_LONGUEUR_MAX, JC_ACTION, JC_POST, JC_SANS_COUPURE, JC_ALIGNEMENT, JC_TAILLE_POLICE, JC_VALIGN, JC_LARGEUR_PC,
    JC_CSS_TEXTE, JC_CSS_COULEUR, JC_CSS_FOND, JC_CSS_BOITE, JC_INDICATION
};

/* css_texte : deux bits par style, 0 si le CSS n'en dit rien, CSS_T_NON ou CSS_T_OUI ; pour les blancs, CSS_T_OUI
   veut dire préformaté (pre, pre-wrap, pre-line), CSS_T_NON normal. */
enum { CSS_T_NON = 1, CSS_T_OUI = 2, CSS_T_HERITE = 3 };   /* HERITE (RF5) : comme le parent (gras, italique) */
#define CSS_T_GRAS(t) ((t) & 3)
#define CSS_T_ITALIQUE(t) (((t) >> 2) & 3)
#define CSS_T_SOULIGNE(t) (((t) >> 4) & 3)
#define CSS_T_PRE(t) (((t) >> 6) & 3)
#define CSS_T_MARQUE(t) (((t) >> 8) & 3)    /* la marque des listes : CSS_T_NON pour list-style-type: none */
#define CSS_T_CASSE(t) (((t) >> 10) & 7)    /* RF29 : text-transform plus un (1 none… 4 capitalize), 0 sans */
#define CSS_T_ABS_DROITE(t) (((t) >> 13) & 1)   /* RF31 : position absolue accrochée à droite, sans left ni width */
#define CSS_T_CONTIENT(t) (((t) >> 14) & 1)     /* RF32 : overflow hidden, auto ou scroll : il contient ses flottants */
#define CSS_T_HORS_ECRAN(t) (((t) >> 16) & 1)   /* RF50 : texte poussé hors de l'écran par text-indent, seul */
#define CSS_T_CENTRE_ENFANTS(t) (((t) >> 18) & 1)   /* RF78 : ses blocs à largeur sont au milieu */
#define CSS_T_FAMILLE(t) (((t) >> 22) & 3)      /* RF85 : la famille de police (LISSE_* plus un), 0 sans */
/* RF85, RF89 : la case JB_BORD_COMPRIS : border-box (bit 0), border-radius (bits 1 à 5), et avec le bit 24 letter-spacing (bits 6
   à 23 : CSS_ESPACEMENT plus 2 048 ; em compris). */
#define BOITE_COMPRIS(v) ((v) & 1)
#define BOITE_RAYON(v) ((int)((v) >> 1) & 31)
#define BOITE_ESPACEMENT(v) (((v) >> 6 & 0x3FFFFL) - 2048)
#define BOITE_ESPACE 0x1000000L
#define BOITE_COINS(v) ((int)((v) >> 25) & 3)      /* 1 : les deux coins du haut sont carrés ; 2 : ceux du bas */
#define CSS_T_MILIEU(t) (((t) >> 21) & 1)       /* RF80 : align-items: center sur une grille */
#define CSS_T_BOUTON_MENU(t) (((t) >> 19) & 1)  /* RF83 : son nom dit qu'il ouvre un menu */
#define CSS_T_NAVIGATION(t) (((t) >> 20) & 1)   /* RF83 : <nav>, role="navigation" */
#define CSS_T_FIXE(t) (((t) >> 24) & 1)         /* RF92 : position fixe, posée au haut de la fenêtre (JB_MARGE_H) ; à droite, JB_MARGE_D */
#define CSS_T_STANDARD(t) (((t) >> 27) & 1)     /* RF90 : sur <html> et <body> : la page n'est pas dans le mode « quirks » */
#define CSS_T_DEGAGE(t) (((t) >> 26) & 1)       /* RF90 : clear : sous les flottants d'avant */
#define CSS_T_HORS_FLUX(t) (((t) >> 25) & 1)    /* RF87 : un pseudo-élément en position absolue */
#define CSS_T_CROIT(t) (((t) >> 28) & 1)        /* S200 : flex-grow */
#define CSS_T_NOWRAP(t) (((t) >> 17) & 1)       /* RF69 : white-space: nowrap */
#define CSS_T_GUILLEMETS(t) (((t) >> 29) & 1)   /* S200 : sur un <q> : ses guillemets sont ceux du CSS */
#define CSS_T_ABSOLU(t) (((t) >> 15) & 1)       /* RF41 : position absolue (ou fixe), ni flottante ni accrochée à droite */
/* RF81 : l'image de fond d'un élément (son adresse dans src) : JB_FOND_POSITION, sa position (CSS_FOND_XY) et sa répétition
   dans les bits 28 et 29 ; JB_FOND_TAILLE, sa taille (CSS_FOND_*), et FOND_DE_STYLE si elle vient de style= (RF35). */
#define FOND_REPETE(v) (((v) >> 28) & 3)
#define FOND_DE_STYLE (1L << 30)
#define JETON_TOUS 0xFFFFFFFFUL

/* Un jeton à ses valeurs par défaut (tout sauf type et balise) ; ses champs du masque remis à leur défaut ; le
   masque de ses champs qui diffèrent du défaut, calculé champ par champ. */
void jeton_par_defaut(struct Jeton *j);
void jeton_remettre(struct Jeton *j, unsigned long champs);
unsigned long jeton_champs_hors_defaut(const struct Jeton *j);

/* L'alignement vertical d'une case (S54) : absent, en haut (top, baseline), au milieu, en bas. */
enum { VALIGNE_ABSENT, VALIGNE_HAUT, VALIGNE_MILIEU, VALIGNE_BAS };
/* L'alignement d'une case (S41). */
enum { ALIGNE_ABSENT, ALIGNE_GAUCHE, ALIGNE_CENTRE, ALIGNE_DROITE };

/* Les genres de <input type> (S38). */
enum { TYPE_ABSENT, TYPE_TEXTE, TYPE_MOTDEPASSE, TYPE_CACHE, TYPE_AUTRE, TYPE_BOUTON,   /* RF46 : submit */
       TYPE_INERTE,                                                     /* button, reset : montrés seulement */
       TYPE_CHOIX };                                                    /* RF47 : un menu déroulant, fait par la page */

typedef void (*RecepteurJeton)(void *ctx, const struct Jeton *jeton);

#define HTML_PILE_CSS 48        /* éléments ouverts que voient les sélecteurs (RC5) ; au-delà, ignorés */
#define HTML_ATTRS_TEXTE 8192   /* les valeurs de leurs attributs que des sélecteurs regardent */
#define HTML_ATTRS_CONNUS 40    /* au moins A_NB (html.c) */
#define HTML_SORTES 6           /* S200 : les balises dont un élément compte ses enfants (:first-of-type, :nth-of-type) ; les suivantes n'ont pas de rang */

/* RF1 : les enfants déjà vus d'un élément (pour :nth-child, « + » et « ~ ») : leur nombre, le dernier, un résumé. */
struct CssFratrie {
    unsigned short nb;
    unsigned char a, nb_classes;
    unsigned long balise, id, classes[CSS_CLASSES_ELEMENT];
    unsigned long resume;
    unsigned long types[HTML_SORTES];   /* S200 : les premières balises vues, et combien de chacune */
    unsigned short nb_types[HTML_SORTES], sortes;
};

struct LecteurHtml {
    RecepteurJeton recepteur;
    void *ctx;
    struct Decodeur decodeur;
    int codage_fixe;            /* un <meta> a déjà choisi le codage */
    int etat, retour;           /* état courant ; état où revenir après une entité */
    char texte[HTML_TEXTE_MAX];
    int n_texte;
    char nom[16];               /* nom de balise, en minuscules, tronqué */
    int n_nom;
    int fermante, auto_fermante;
    char attr[32];              /* nom d'attribut en cours, en minuscules */
    int n_attr;
    char valeur[HTML_CLASSES_MAX];
    int valeur_max;             /* RF75 : ce qu'en garde l'attribut en cours */
    int n_valeur, valeur_tronquee;
    unsigned char guillemet;
    int garder;                 /* la valeur de l'attribut en cours sert (href, alt, charset…) */
    char href[HTML_VALEUR_MAX], alt[HTML_VALEUR_MAX];
    int a_href, a_alt, href_tronque;
    int masque;                 /* voir struct Jeton */
    int signes;                 /* RF86 : les signes de lisse.h (tirets, guillemets, « € ») gardés dans le texte */
    int inconnu, inconnu_valeur; /* le dernier caractère écrit était un « ? » de remplacement (S16) */
    char langue[12], hreflang[12];
    int a_langue, a_hreflang;
    char src[HTML_VALEUR_MAX];
    int a_src, largeur, hauteur;
    int menu, navigation;       /* RF83 : un bouton de menu ; <nav> ou role="navigation" */
    int fond_html;              /* RF81 : src vient de l'attribut background (<body>, <table>) */
    long fond, couleur, couleur_lien;
    int colspan, espace_cases;
    char charset[32], content[HTML_VALEUR_MAX], http_equiv[32];   /* <meta> ; content assez long pour un refresh */
    char refresh[HTML_VALEUR_MAX];   /* le content du premier <meta http-equiv="refresh"> (RC1) */
    int a_refresh;
    int type_champ, taille, longueur_max, post;   /* <input>, <form> (S38) */
    char nom_champ[64], valeur_champ[HTML_VALEUR_MAX], action[HTML_VALEUR_MAX];
    int a_nom, a_valeur, a_action;
    char indication_champ[64];   /* RF46 : placeholder */
    int a_indication;
    int sans_coupure, alignement, taille_police, valign, largeur_pc;
    int n_charset, n_content, n_http_equiv;
    char entite[12];
    int n_entite;
    enum Balise brut;           /* B_SCRIPT ou B_STYLE pendant leur contenu sauté */
    int brut_suivi;             /* caractères de « </script » reconnus */
    char doctype[160];          /* RF90 : <!DOCTYPE …> ; standard : la page n'est pas dans le mode « quirks » de Chrome */
    int n_doctype, standard;
    int tirets;                 /* commentaire : tirets consécutifs vus */
    /* Reconnus une fois (S62) : la balise à la fin de son nom, l'attribut en cours au premier besoin (-1 : pas
       encore), au lieu de comparer leurs noms à chaque attribut. */
    int id_balise, id_attr;
    int rang_attr;              /* S200 : son rang parmi ceux que les règles regardent, -1 sinon, -2 pas encore cherché */
    int rangs_noms;             /* combien elles en regardaient quand rangs_connus a été rempli : ceux des attributs connus */
    signed char rangs_connus[HTML_ATTRS_CONNUS];
    /* Les champs du jeton posés par la balise en cours (bits JC_*, S66) : seuls ceux-là sont remis à zéro à la balise
       suivante, et écrits dans jeton, gardé à ses valeurs par défaut entre deux balises. */
    unsigned long poses;
    struct Jeton jeton;
    /* Le CSS (RC5) : les règles des <style> (css : celles du lecteur, css_propre, ou celles de l'appelant, RF1), les
       éléments ouverts tels que les voient les sélecteurs, et l'id, les classes et le style= de la balise en cours. */
    struct Css css_propre, *css;
    int css_relu;               /* RF1 : une relecture ; les règles sont déjà là, <style> et <link> sont passés */
    struct CssElement pile_css[HTML_PILE_CSS + 1];   /* + la balise en cours */
    int n_pile_css, pile_css_trop;
    unsigned char html_police_vue;  /* RF7 : la taille de police de <html> connue à son ouverture */
    long racine;                    /* RF7 : celle de la racine en dixièmes de pixel (160), pour les rem */
    unsigned long id_css, classes_css[CSS_CLASSES_ELEMENT];
    int nb_classes_css;
    char style_attr[HTML_VALEUR_MAX];
    int n_style_attr;
    struct CssFratrie fratrie[HTML_PILE_CSS + 2];   /* RF1 : fratrie[d], les enfants de pile_css[d - 1] */
    int nb_attrs_css;                                 /* RF1 : les attributs regardés de la balise en cours */
    unsigned char attr_rang_css[CSS_ATTRS], attr_n_css[CSS_ATTRS];
    const char *attr_valeur_css[CSS_ATTRS];
    int attrs_css_fin;
    char attrs_texte[HTML_ATTRS_TEXTE];               /* S200 : leurs valeurs, pour les éléments ouverts et elle, les unes après les autres */
    /* RF87 : le jeton des pseudo-éléments, et les ::after des éléments ouverts, posés à leur fermante. */
    struct Jeton jeton_pseudo;
    struct { struct CssStyle style; unsigned long police; short niveau, taille; unsigned char gras; } apres[8];
    int nb_apres, apres_ici, avant_ici;
    int media_style;            /* <style media> : 1 si sa requête vaut, 0 sinon, -1 sans media */
    int style_lu;               /* le contenu du <style> en cours va aux règles */
    int details_ouvert;         /* <details open> */
    unsigned char tait_ici;     /* S200 : la balise en cours est dans un élément caché, ou l'y ferme : elle ne se dit pas */
    /* RF1 : <link rel="stylesheet" href> dont le media vaut arrête la lecture (html_lire rend la main), comme un
       @import dans un <style> ; feuille, son adresse telle qu'écrite. */
    int rel_feuille, arret;
    char feuille[HTML_VALEUR_MAX];
};

void html_ouvrir(struct LecteurHtml *l, RecepteurJeton recepteur, void *ctx);
/* Rend le nombre d'octets lus : moins que n quand une feuille externe est attendue (html_feuille). */
unsigned long html_lire(struct LecteurHtml *l, const unsigned char *octets, unsigned long n);
void html_terminer(struct LecteurHtml *l);   /* rend le texte en attente */
/* Le jeu de caractères annoncé par l'en-tête HTTP Content-Type : il passe avant <meta>. À appeler avant les
   premiers octets ; codage vient de codage_nomme (caracteres.h). */
void html_codage(struct LecteurHtml *l, int codage);
/* Les règles des <style> (RC5) : leur mémoire dans la réserve de la page, @media évaluée sur largeur pixels. Sans cet
   appel (après html_ouvrir), seuls les attributs style= comptent. */
void html_css(struct LecteurHtml *l, struct Reserve *reserve, int largeur);
/* RF1 : les règles d'un jeu de l'appelant (ouvert par css_ouvrir) au lieu de celles du lecteur ; relu : 1 pour une
   relecture où elles sont déjà toutes là (les <style> et les <link> ne sont pas relus). */
void html_css_externe(struct LecteurHtml *l, struct Css *c, int relu);
/* RF1 : l'adresse (telle qu'écrite) de la feuille attendue : un <link rel="stylesheet">, ou un @import d'un <style>
   ou d'une feuille ; NULL sans. */
const char *html_feuille(const struct LecteurHtml *l);
/* RF1 : la feuille attendue a été lue (ou ne viendra pas) : la lecture peut reprendre. */
void html_reprendre(struct LecteurHtml *l);
enum Balise balise_nommee(const char *nom, int n);
#endif
