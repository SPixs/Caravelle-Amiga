/* vue.h : la fenêtre de Caravelle et le dessin des lignes d'une page.
 *
 * Caravelle ouvre une fenêtre sur l'écran du bureau, avec ses stylos et sa police ; pour lui donner un écran à elle, la vue
 * serait la seule partie à changer. La vue mesure la police de la fenêtre et en fait le gabarit de la mise en page. */
#ifndef VUE_H
#define VUE_H
#include <intuition/intuition.h>
#include "chercher.h"
#include "ecran.h"
#include "page.h"
#include "trame.h"

#define VUE_ADRESSE_MAX 660        /* caractères de la barre d'adresse */
#define VUE_ID_ADRESSE 1
#define VUE_TRACES 96              /* lignes à l'écran dont on sait ce qui y est dessiné (S200) */
#define VUE_ID_CHAMP 2             /* le gadget de saisie posé sur un champ de la page (S38) */
#define VUE_ID_BARRE_V 3           /* les axes des barres de défilement, vertical et horizontal (S58, S69) */
#define VUE_ID_BARRE_H 4

/* Le cadre au style de Rivage (Rivage UI, 18/12) : les outils de la barre du haut, et le champ d'adresse. */
enum { VUE_ONGLETS = 8, VUE_ONGLET_TITRE = 64 };   /* huit onglets au plus */
enum { VUE_OUTIL_PRECEDENT = 1, VUE_OUTIL_SUIVANT, VUE_OUTIL_RECHARGER, VUE_OUTIL_ACCUEIL, VUE_OUTIL_MENU, VUE_OUTIL_CHAMP };
/* Ce qu'une touche a fait au champ d'adresse : rien (pas pour lui), gardée, Entrée (aller), sortie (Échap, Tab). */
enum { VUE_SAISIE_NON, VUE_SAISIE_GARDEE, VUE_SAISIE_ALLER, VUE_SAISIE_FINIE };

/* Une image de la page, prête à dessiner (S21) : img_largeur × img_hauteur stylos, ou NULL avant chargement. */
struct ImageVue {
    UBYTE *pixels;                  /* ceux du cache (S23), ou à rendre avec la page si a_rendre */
    UBYTE etat;                     /* IMAGE_RIEN, IMAGE_DEMANDEE, IMAGE_EN_COURS, IMAGE_PRETE, IMAGE_ECHEC */
    UBYTE a_rendre;                 /* une image abîmée : gardée hors du cache, rendue en quittant la page */
    UBYTE visible;                  /* RC7 : à l'écran (vue_images_visibles) */
    UBYTE manque;                   /* combien de fois la mémoire a manqué pour elle */
    WORD pretes;                    /* S200 : en cours (IMAGE_EN_COURS), avec des pixels : ceux de ses premières rangées, déjà finies */
};
enum { IMAGE_RIEN, IMAGE_DEMANDEE, IMAGE_EN_COURS, IMAGE_PRETE, IMAGE_ECHEC };

struct Vue {
    struct Window *fenetre;
    struct Gadget *gadgets;         /* GadTools : la barre d'adresse (NULL sans gadtools.library) */
    struct Gadget *adresse;
    void *visuel;
    const struct Gabarit *g;
    unsigned lien_choisi;           /* lien mis en évidence par Tab, 0 sans lien */
    struct Trouvaille trouve;       /* le mot trouvé dans la page (Ctrl-F) */
    int choisi;                     /* du texte choisi à la souris, de choisi_a à choisi_b ; ses parts autour de la vue */
    struct Ancre choisi_a, choisi_b;
    struct Part *choisies;
    int nb_choisies;
    LONG choisies_a;                /* le défilement pour lequel elles ont été cherchées ; -1 : à refaire */
    UBYTE choix_fond, choix_texte;
    struct RastPort *rp;
    WORD gauche, haut;              /* coin de la zone de la page, dans la fenêtre */
    WORD largeur, hauteur;          /* taille de la zone de la page (lignes entières) */
    WORD cadre_largeur;             /* la largeur intérieure de la fenêtre : la page et la barre verticale */
    WORD marge;                     /* blanc à gauche et à droite du texte */
    LONG peint_bas;                 /* RF90 : au fil du chargement, ce qui est peint de la page ; page_inserees d'alors */
    int inserees;
    WORD hligne, base;              /* hauteur d'une ligne et position de la ligne de base */
    WORD etat_haut, etat_hauteur;   /* la barre d'état, sous la zone de la page */
    LONG defilement;                /* ordonnée de la page en haut de la zone, multiple de hligne */
    UBYTE texte, fond, lien, trait;
    UBYTE champ_fond;               /* le fond des champs de la page (S38) */
    struct Gadget *champ_liste, *champ_gadget;   /* le gadget de saisie d'un champ, ou NULL (S38) */
    BOOL champ_cache;                  /* un mot de passe : le gadget ne montre que des étoiles */
    unsigned champ_lien;
    UBYTE titre_stylo;              /* la couleur des titres (S17) */
    LONG titre_obtenu;              /* le stylo obtenu par ObtainBestPen, à rendre ; -1 sans */
    struct ColorMap *couleurs;      /* celle de l'écran, pour rendre ce stylo */
    struct ImageVue *images;        /* les images de la page (S21), données par main.c, ou NULL */
    unsigned nb_images;
    LONG stylos_images[8];          /* stylos libres obtenus pour la palette des images, à rendre */
    int nb_stylos_images;
    int images_servies;             /* les images ont pris leurs stylos libres (au premier chargement, S35) */
    int rafraichissement;           /* entre BeginRefresh et EndRefresh : pas de région de découpe (S48) */
    LONG decalage;                  /* défilement horizontal, en pixels, quand la page est plus large (S57) */
    /* Les barres de défilement de Rivage UI 0.98.3 (S69), dessinées dans la zone cliente : leurs stylos (NULL : ceux
       de Rivage ; sinon les dri_Pens de l'écran), et la hauteur de la zone de la page qu'elles laissent, au-delà des
       lignes entières (peinte au fond de la page). */
    const UWORD *barres_stylos;
    WORD page_hauteur;
    /* Le compte des morceaux dessinés, pour les essais. */
    ULONG dessines;
    LONG stylos_page[8];            /* stylos libres obtenus aux couleurs exactes de la page (S35), rendus avec elle */
    UBYTE stylos_page_rvb[8][3];
    int nb_stylos_page;
    /* S200 : quatre stylos qui se suivent (proche à proche + 3), à nous seuls quand l'écran en a de libres (-1 sinon) : deux plans de bits les séparent. Le fond de la page et ses trois
       couleurs les plus présentes, une fois la page lue (nb_proches) ; sans_couleur : ceux de l'écran qu'ils remplacent, pour ce à quoi la page n'en donne pas. */
    LONG proche;
    long proches_rvb[4];
    int nb_proches, proches_choisis;
    WORD sans_couleur[4];
    struct RastPort ligne_rp;       /* la bande d'une ligne que demande WritePixelArray8 */
    struct BitMap ligne_bm;
    int ligne_prete;
    UWORD ligne_largeur;            /* la largeur allouée pour ses plans */
    UBYTE *brouillon;               /* une tranche recopiée : WritePixelArray8 détruit le tableau qu'il lit */
    ULONG brouillon_taille;
    /* S200 : sur un écran à plans de bits (a_plans), n'écrire que ceux qui changent. rangs : pour chaque rangée de la zone de la page, ce qu'elle a de différent de son fond
       (stylo_fond) ; rangs_surs, 0 : on ne sait pas. plans, trace_g, trace_d : cela, pour ce qui se dessine. */
    int a_plans, rangs_surs;
    UBYTE plans, stylo_fond, profondeur;
    LONG trace_g, trace_d;
    struct RasterRang *rangs;
    ULONG styles;                   /* styles que la police peut produire (AskSoftStyle) */
    struct TextFont *texte_police;  /* la police du texte de la page : police, ou celle de l'écran */
    struct TextFont *pre_police;    /* celle du texte préformaté : la police de l'écran (S31) */
    ULONG pre_styles;               /* les styles qu'elle peut produire */
    char titre[PAGE_TITRE + 16], titre_page[PAGE_TITRE + 1];
    int onglet, nb_onglets;         /* le premier est le 1 ; le titre les dit s'il y en a plusieurs */
    char onglets[VUE_ONGLETS][VUE_ONGLET_TITRE];   /* leurs titres, dans la rangée sous l'adresse */
    WORD onglets_haut;              /* la hauteur de cette rangée ; 0 avec un seul onglet */
    /* Les couleurs de la page (S26) : affichées ou non ; la palette où chercher le stylo le plus proche de
       chacune (celle des images) ; les stylos déjà trouvés pour la page affichée (-1 : à chercher). */
    struct TextFont *police;        /* la police ouverte pour la page (S29), à fermer ; NULL : celle de l'écran */
    struct TextFont *grandes[6];    /* RF61 : [5], l'intertitre (sans sa police : la très grande, même pointeur) */    /* ses tailles « grand », « très grand » (S43), « petit » (RF7) et « titre »
                                       (RF39), à fermer ; NULL sans (la petite : la police de la page) ; le titre
                                       sans police : la très grande (le même pointeur, fermé une fois) */
    ULONG grandes_styles[6];
    /* RF40 : grandes[4], le géant : geantes[0] et ses trois autres parties (une police Amiga tient en 64 Kio), sous
       Horizon seulement (le cœur les peint ensemble) ; sinon le titre (grandes[3]). geantes, à fermer. */
    struct TextFont *geantes[4];
    /* RF62 : le vrai gras (CaravelleD ; S200 : CaravelleB, sur un écran à palette) du texte courant [0] et de la taille t [t] ; NULL sans :
       le gras décalé de graphics.library (le texte courant d'un écran à palette, le géant d'Horizon). À fermer. */
    struct TextFont *gras[7];
    int couleurs_page;
    int rvb;                        /* la page peinte en RVB par le cœur, en vraies couleurs : sous Horizon, ou par rvb.h (S165) */
    int horizon;                    /* la fenêtre de Rivage Horizon (G5, S78) plutôt qu'une fenêtre d'Intuition */
    ULONG h_teintes[8];             /* en Horizon : fond, texte, lien, titre, trait, choix, texte choisi, champ (0xRRVVBB) */
    char etat_texte[160];           /* le dernier texte d'état, pour repeindre la bande d'Horizon */
    struct Palette *palette;
    WORD stylo_couleur[PAGE_COULEURS];
    /* Le cadre au style de Rivage (Rivage UI, 18/12), sur un écran Rivage conforme avec Rivage.font : la barre
       d'outils, le champ d'adresse édité par Caravelle, la bande d'état. Sinon (rivage à 0), les gadgets d'Intuition
       d'avant. */
    int rivage;
    const UWORD *boutons;           /* S166 : ni l'un ni l'autre : les outils à gauche du gadget d'adresse, à ces stylos (dri_Pens) ; NULL sans */
    struct TextFont *ui_police;     /* Rivage.font, 8 × 8·échelle, à fermer */
    struct RastPort ui_rp;          /* une copie du RastPort de la fenêtre, à cette police */
    WORD ui_x, ui_outils;           /* le bord gauche, et le haut des outils, en unités logiques */
    char saisie[VUE_ADRESSE_MAX + 1];      /* le texte du champ */
    char adresse_page[VUE_ADRESSE_MAX + 1];   /* l'adresse de la page, rendue au champ par Échap */
    int saisie_active;              /* le champ a le clavier */
    int outil_presse;               /* l'outil enfoncé, 0 sans */
    int peut_reculer, peut_avancer, en_cours;   /* l'état des outils */
    int https;                      /* le cadenas de la bande d'état */
    int bande;                      /* l'icône de la bande dessinée (https), -1 : la bande est à repeindre (S68) */
    LONG progres, progres_total;    /* la jauge de la bande d'état ; progres_total 0 : pas de jauge */
    int activite;                   /* sans total (S68) : la place du segment de ui_activity, -1 à redessiner */
};

/* La palette des images (S21) : les couleurs présentes sur l'écran. Les stylos libres vont d'abord aux couleurs de
   la page (S35) ; vue_palette_images, au premier chargement d'image, demande ceux qui restent aux couleurs les plus
   mal servies (rendus à la fermeture). */
void vue_palette(struct Vue *v, struct Palette *p);
void vue_palette_images(struct Vue *v, struct Palette *p);
/* Les stylos de toutes les couleurs de la page, avant ceux des images (S35). */
/* S200 : la page est lue : ses couleurs les plus présentes prennent les stylos voisins ; 1 s'il faut la redessiner. */
int vue_couleurs_rapprocher(struct Vue *v, const struct Page *p);
void vue_couleurs_reserver(struct Vue *v, const struct Page *p);
/* La couleur du fond de la page, en RVB (sous les pixels transparents des images). */
void vue_fond_rvb(const struct Vue *v, unsigned char *rvb);
/* Celle qui va sous les pixels transparents d'une image de la page p : vue_fond_rvb, ou sur Horizon la couleur que le
   peintre met au fond de la page (S81), exacte. */
void vue_fond_image(const struct Vue *v, const struct Page *p, unsigned numero, unsigned char *rvb);
/* Pour les essais (SORTIE=fichier) : fichier.vue, la zone de la page, ses polices, le RVB de ses stylos et l'état de
   ses images, de quoi la peindre sur le PC comme ici (core/peinture.h, sonde S77). */
void vue_decrire(const struct Vue *v, const struct Page *p, void (*ecrire)(void *, const char *, int), void *ctx);
/* Les messages de la fenêtre (G5) : en Horizon, chacun passe d'abord par Rivage UI ; suite dit quoi en faire. */
enum { VUE_MESSAGE_PASSE, VUE_MESSAGE_PRIS, VUE_MESSAGE_REDESSINER, VUE_MESSAGE_FERMER };
struct IntuiMessage *vue_message(struct Vue *v, int *suite);
void vue_rendre(struct Vue *v, struct IntuiMessage *m);
/* En Horizon, après la vidange des messages : la surface renouvelée ; 1 si tout est à repeindre (taille changée). */
int vue_surface_changee(struct Vue *v);
/* Toute la fenêtre donnée de nouveau à la carte (S168 : le temps que cela prend) ; en vraies couleurs seulement. */
void vue_copier(void *v);
/* IDCMP_REFRESHWINDOW en Horizon : les pixels gardés, présentés entre BeginRefresh et EndRefresh. */
void vue_presenter(struct Vue *v);
/* Les couleurs de la page (S26) : affichées (page non nul) ou celles de Rivage ; palette : celle des images, où
   chercher le stylo de chaque couleur (NULL : couleurs de Rivage). Les stylos trouvés sont oubliés. */
void vue_couleurs(struct Vue *v, int page, struct Palette *palette);
/* Une autre page s'affiche : les stylos de ses couleurs sont à chercher. */
void vue_couleurs_oublier(struct Vue *v);
/* Les champs (S38) : un gadget de saisie d'Intuition posé sur le champ de ce lien, s'il est visible, avec sa valeur
   (FALSE sinon) ; son texte (NULL sans gadget) ; le gadget retiré (la ligne est à redessiner). */
BOOL vue_champ_ouvrir(struct Vue *v, const struct Page *p, unsigned lien, const char *valeur, int max);
/* S160 : sur Horizon, la page dessine elle-même le champ en saisie ; une touche (IDCMP_RAWKEY ou IDCMP_VANILLAKEY) : VUE_SAISIE_*. */
int vue_champ_touche(struct Vue *v, const struct Page *p, ULONG classe, UWORD code, UWORD qualif);
const char *vue_champ_texte(const struct Vue *v);
void vue_champ_fermer(struct Vue *v);

/* Ouvre la fenêtre et remplit le gabarit ; FALSE si la fenêtre n'a pas pu s'ouvrir. */
/* police : « nom/hauteur » (S29), cherchée dans PROGDIR:Fonts puis dans FONTS: ; NULL, ou introuvable : celle de
   l'écran. grandes : les noms des tailles « grand », « très grand » (S43), « petit » (RF7) et « titre » (RF39) de
   cette police, puis « géant » (RF40 : « NomG/hauteur », ouverte en NomG1 à NomG4, sous Horizon), ou NULL ; une
   taille introuvable prend la police de la page, le titre la très grande, le géant le titre. */
/* Un écran en couleurs vraies (plus de 8 plans) : Rivage Horizon et les écrans RTG de 16 ou 32 bits (G3, S76). */
int vue_couleurs_vraies(const struct Screen *s);
BOOL vue_ouvrir(struct Vue *v, const struct Ecran *e, struct Gabarit *g, ULONG idcmp, const char *police,
                const char *const *grandes);
/* RF85 : entre deux pages : les lettres lissées gardées en trop grand nombre sont oubliées. */
void vue_lettres_oublier(struct Vue *v);
void vue_fermer(struct Vue *v);
void vue_dessiner(struct Vue *v, const struct Page *p);
/* Dessine les lignes de numéro de à a - 1 qui sont visibles (les lignes arrivées depuis le dernier dessin). */
void vue_dessiner_lignes(struct Vue *v, const struct Page *p, unsigned long de, unsigned long a);
/* Redessine les tranches visibles de l'image numero (S21 : à son arrivée, sans redessiner toute la page) ; de
   toutes les images si numero vaut 0. */
void vue_dessiner_image(struct Vue *v, const struct Page *p, unsigned numero);
/* S200 : de l'image numero, dans une ligne de la page, les rangées de à a - 1 seules : ce qui s'ajoute à une image qui se prépare. */
void vue_dessiner_rangees(struct Vue *v, const struct Page *p, unsigned numero, LONG de, LONG a);
/* S200 : combien de plans de bits aura l'image numero une fois rangée comme l'écran les veut (image.h, struct ImagePlans), et la place de son premier pixel dans un mot long de
   l'écran (numero 0 : une image dont la place n'est pas encore connue) ; 0 : un octet par pixel. */
int vue_image_plans(const struct Vue *v, const struct Page *p, unsigned numero, UBYTE *decalage);
/* S160, le moteur d'Horizon : vue_dessiner_image note seulement où ces images se voient ; vue_peindre_images les peint ensemble. */
int vue_a_peindre(const struct Vue *v);
/* Le haut de la vue à l'ordonnée y de la page, autant que sa hauteur le permet. */
void vue_aller(struct Vue *v, const struct Page *p, LONG y);
/* Une police de plus chargée d'avance, parmi celles que toute page demande ; 0 : plus rien à faire. */
int vue_police_avancer(struct Vue *v);
void vue_peindre_images(struct Vue *v, const struct Page *p);
/* RC7 : le champ visible des images de la page, mis pour celles qui ont une tranche dans la zone affichée. */
void vue_images_visibles(struct Vue *v, const struct Page *p);
/* Fait défiler de delta pixels (arrondi à des lignes entières, borné par la page). */
void vue_defiler(struct Vue *v, const struct Page *p, LONG delta);
/* Après une relecture de la page (S47) : le défilement ramené dans la page et calé sur le haut d'une ligne. */
void vue_recaler(struct Vue *v, const struct Page *p);
/* Défile sur le côté de delta pixels dans une page plus large que la vue, et redessine (S57) ; rend 1 si la vue a
   bougé. */
int vue_decaler(struct Vue *v, const struct Page *p, LONG delta);
/* Les morceaux des lignes visibles, hors bandes de fond : ce que dessine un dessin complet (essais, S59). */
ULONG vue_morceaux_visibles(const struct Vue *v, const struct Page *p);
/* Les barres de défilement (rivage_scroll.h, S69). vue_barres : les barres redonnées à la vue et à la page (après un
   défilement, ou une page qui grandit) ; si une barre est tenue, la page va à la place que la barre lui donne.
   vue_barres_suivre : après les messages pris par les barres, la page amenée là où les barres l'ont mise. */
void vue_barres(struct Vue *v, const struct Page *p);
void vue_barres_suivre(struct Vue *v, const struct Page *p);
/* Un message de la fenêtre pour les barres, avant tout autre usage de la souris : rend l'axe de la barre qui l'a
   pris (VUE_ID_BARRE_V ou _H), 0 sinon. Seul le modèle des barres change ; vue_barres_suivre y amène la page. Les
   INTUITICKS pris par une flèche tenue servent aussi au reste de Caravelle. */
int vue_barres_message(struct Vue *v, ULONG classe, UWORD code, WORD x, WORD y);
/* L'axe de la barre tenue à la souris (bouton, flèche), 0 si aucune ne l'est. */
int vue_barre_tenue(const struct Vue *v);
/* Les rails des deux barres, dans la fenêtre : x, y, largeur, hauteur du vertical puis de l'horizontal (essais, S80 :
   le banc d'Horizon vise avec). */
void vue_barres_boites(const struct Vue *v, WORD boites[8]);
/* La position de l'axe d'une barre, et sa position maximale (essais, S61). */
LONG vue_position(const struct Vue *v, int id);
LONG vue_position_max(const struct Vue *v, const struct Page *p, int id);
/* Amène sur le côté le lien numero dans la vue, s'il est sur une ligne visible (S57) ; rend 1 si la vue a bougé. */
int vue_montrer_lien(struct Vue *v, const struct Page *p, unsigned numero);
void vue_etat(struct Vue *v, const char *texte);
void vue_titre(struct Vue *v, const char *titre);
/* La rangée d'onglets : le titre d'un onglet (le premier est le 0), puis celui qui est montré (le premier est le 1) et leur nombre. vue_onglets rend 1 si la
   rangée vient de paraître ou de disparaître : la page a changé de hauteur, tout est à redessiner. */
void vue_onglet_titre(struct Vue *v, int rang, const char *titre);
int vue_onglets(struct Vue *v, int onglet, int nb);
/* L'onglet sous ce point de la fenêtre, -1 sans ; *ferme : le point est sur sa croix. */
int vue_onglet_a(const struct Vue *v, WORD x, WORD y, int *ferme);
/* Le numéro du lien sous le point (x, y) de la fenêtre, 0 s'il n'y en a pas. */
unsigned vue_lien_a(const struct Vue *v, const struct Page *p, WORD x, WORD y);
/* La barre d'adresse : montrer une adresse, la vider et y placer le curseur, lire ce qui a été tapé. */
void vue_adresse(struct Vue *v, const char *texte);
void vue_activer_adresse(struct Vue *v);
const char *vue_texte_adresse(const struct Vue *v);
/* Le cadre au style de Rivage (sans effet si v->rivage vaut 0). L'outil (ou le champ) sous le point (x, y) de la
   fenêtre, 0 s'il n'y en a pas ; l'outil enfoncé (0 : aucun) ; l'état des outils, redessinés s'il change ; un clic
   dans le champ, qui prend le clavier ; une touche pour le champ, s'il a le clavier (classe IDCMP_RAWKEY ou
   IDCMP_VANILLAKEY) ; le champ rendu (l'adresse de la page y revient) ; le cadenas ; la jauge (total 0 : sans). */
int vue_outil_a(const struct Vue *v, WORD x, WORD y);
int vue_outil_x(const struct Vue *v, int id);              /* son bord gauche dans la fenêtre ; sans outils, celui de la page */
void vue_outil_presser(struct Vue *v, int id);
void vue_outils(struct Vue *v, int peut_reculer, int peut_avancer, int en_cours);
void vue_adresse_clic(struct Vue *v, WORD x);
int vue_adresse_touche(struct Vue *v, ULONG classe, UWORD code, UWORD qualif);
void vue_adresse_quitter(struct Vue *v);
void vue_securite(struct Vue *v, int https);
void vue_cadre(struct Vue *v);                       /* la bande du haut redessinée (rafraîchissement) */
/* La jauge : fait / total si total > 0 ; sans jauge si total vaut 0 ; VUE_TOTAL_INCONNU (S68) : un segment qui va
   et vient, fait étant sa phase (l'avancer au plus trois fois par seconde). */
#define VUE_TOTAL_INCONNU (-1L)
void vue_progres(struct Vue *v, LONG fait, LONG total);
/* Fait défiler pour que la ligne i soit visible ; rend 1 si la zone a été redessinée. */
int vue_amener(struct Vue *v, const struct Page *p, unsigned long i);
/* Montre le mot de v->trouve, à l'écran s'il n'y est pas ; redessine la page dans tous les cas. */
void vue_amener_trouve(struct Vue *v, const struct Page *p);
/* La place du texte de la page sous ce point de la fenêtre ; 0 hors de la page ou sans texte. */
int vue_ancre(const struct Vue *v, const struct Page *p, WORD x, WORD y, struct Ancre *a);
/* Choisit le texte d'une place à l'autre et le montre ; a NULL : plus rien de choisi. */
void vue_choisir(struct Vue *v, const struct Page *p, const struct Ancre *a, const struct Ancre *b);
/* Le champ où l'on tape, dans la barre ou dans la page. Ce qui y est choisi, sinon tout son texte : sa longueur, 0 sans
   champ ou pour un mot de passe ; et ce texte à la place de ce qui est choisi, 0 sans champ. */
int vue_saisie_copier(const struct Vue *v, const struct Page *p, char *sortie, int taille);
int vue_saisie_coller(struct Vue *v, const struct Page *p, const char *t);
int vue_saisie_choisie(const struct Vue *v);
int vue_saisie_ouverte(const struct Vue *v);
/* S160 : le même pour un lien d'une page du moteur d'Horizon. */
int vue_amener_lien(struct Vue *v, const struct Page *p, unsigned lien);
#endif
