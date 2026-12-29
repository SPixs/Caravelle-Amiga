/* main.c : Caravelle, la boucle des événements, la navigation et l'ordre des chargements.
 *
 *   Caravelle [URL] [SORTIE=fichier] [SECONDES=n] [ANCRES=fichier] [RIVAGE] [POLICE=nom/hauteur] [IMAGES]
 *
 * La page arrive par le processus chargeur (chargeur.c), par paquets de 4 Kio. Chaque paquet passe aussitôt par
 * le cœur (page.c) et les lignes terminées qui sont visibles sont dessinées tout de suite (choix A2) : on lit le
 * début d'une page pendant que la suite arrive. Sans URL, ou lancé depuis le Workbench, Caravelle affiche sa page
 * d'accueil.
 * SORTIE écrit la description de la mise en page (description.h) après chaque chargement, pour les essais ;
 * SECONDES ferme Caravelle après ce nombre de secondes, pour les essais sans clavier ni souris ; ANCRES donne un
 * autre fichier d'autorités de confiance que Caravelle.ancres. Caravelle affiche les couleurs données par la page
 * (S26, par défaut depuis S27) ; RIVAGE, ou la touche C, donne celles de Rivage. La page est écrite avec la police
 * CaravelleA/12 (S29, S30) ; POLICE=nom/hauteur en prend une autre, cherchée dans PROGDIR:Fonts puis dans FONTS: ;
 * POLICE=ECRAN, ou une police introuvable : celle de l'écran. IMAGES charge toutes les images de chaque page dès
 * qu'elle est prête, comme Chrome, sans attendre la touche I (RC2).
 *
 * Ce que l'ébauche ne fait pas encore : styles, images, formulaires, écran propre (A7). */
#include <exec/memory.h>
#include <devices/timer.h>
#include <workbench/startup.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/asl.h>
#include <workbench/startup.h>
#include "alea.h"
#include "ancres.h"
#include "application.h"
#include "cache.h"
#include "image.h"
#include "chargeur.h"
#include "cookies.h"
#include "carnet.h"
#include "telecharge_disque.h"
#include "presse.h"
#include "listes.h"
#include "description.h"
#include "ecran.h"
#include "page.h"
#include "moteur.h"
#include "ressources.h"
#include "scripts.h"
#include "scripts_page.h"
#include "http_kit.h"
#include "url.h"
#include "machine.h"
#include "mesure.h"
#include "rvb.h"
#include "piege.h"
#include "vue.h"
#include "panneau.h"

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *GadToolsBase;          /* la barre d'adresse ; sans elle Caravelle marche quand même */
struct Library *DiskfontBase;          /* l'option POLICE (S29) ; sans elle, la police de l'écran */
struct Library *AslBase;               /* Ctrl-O (S167), ouverte au premier besoin */
struct Library *LayersBase;            /* la ligne coupée au bas de la vue (S48) ; sans elle, pas dessinée */
extern struct WBStartup *_WBenchMsg;   /* libnix : le message du Workbench, ou NULL depuis le Shell */

/* La pile (S112). Lancé d'un Shell, Caravelle reçoit la pile du Shell (4 096 octets par défaut) ; il en prend
   jusqu'à 6 332 (mesuré sur 13 pages), et la pile débordait sur la mémoire du système. libnix en prend une de
   __stack octets au démarrage si celle reçue est plus petite (__stkinit, dans la liste des constructeurs) ; il faut
   citer __stkinit pour que libnix la lie. 98 304 : une adresse peut faire 4 Kio (url.h), et suivre un lien en tient plusieurs. */
unsigned long __stack = 98304;
extern void __stkinit(void);
void (*const caravelle_pile)(void) = __stkinit;

#define BUDGET_PAGE (1024UL * 1024UL)  /* le budget du document, docs/CODE.md */
#define HISTOIRE 8
#define LISTE_OCTETS 32768              /* les signets, l'historique : chacun, écrit */
#define LISTE_ENTREES 200
#define ADRESSE (URL_HOTE + 2048 + 16)   /* celle d'une page : une plus longue s'ouvre, mais ne va ni dans l'histoire ni dans les souvenirs */
#define REFRESH_DELAI 30                /* un refresh plus lent n'est pas suivi (RC1) */
#define REFRESH_SUITE 5                 /* refresh suivis de suite au plus, depuis la dernière adresse demandée */

/* La page lue, gardée pour la relire quand la taille de ses images sans taille est connue (S47). */
#define SOURCE_BLOC 32768UL
#define SOURCE_MAX (512UL * 1024UL)
#define BUDGET_CSS (768UL * 1024UL)     /* RF1 : les règles CSS de la page (core/css.h) */
#define FEUILLE_MAX (512UL * 1024UL)    /* RF1 : une feuille de styles plus longue est coupée là */
#define FEUILLES_MAX 64                 /* RF1 : feuilles demandées par page, au plus */
#define FEUILLES_PILE 6                 /* RF1 : @import imbriqués, au plus */
struct BlocSource {
    struct BlocSource *suivant;
    ULONG n;
    UBYTE octets[SOURCE_BLOC];
};
#define SRC_TAILLE 300                  /* une adresse d'image sans taille plus longue n'est pas apprise */
#define RELECTURE_PAS 4096UL            /* octets relus par tour de boucle (S49) */
#define SOUVENIRS 8                     /* les dernières adresses mises en forme, et leurs mesures (S60) */
#define SOUVENIR_TAILLES 16             /* les tailles d'images sans taille apprises, gardées par adresse */
struct TailleApprise {               /* une image sans taille (S47) */
    char src[SRC_TAILLE];
    ULONG empreinte;
    LONG y;                         /* RC7 : son ordonnée dans la première mise en forme, au plus haut */
    WORD largeur, hauteur;          /* à pleine échelle ; largeur 0 : pas encore demandée, -1 : échec */
    WORD attr_largeur, attr_hauteur;   /* ce que la page en donne, 0 sinon */
};
/* Les pages d'où l'on vient, ou celles où l'on peut retourner : la plus proche à la fin, avec la place de la vue. */
struct Pile {
    char adresse[HISTOIRE][ADRESSE];
    LONG y[HISTOIRE];
    int nb;
};

/* Un onglet qui n'est pas montré : sa page est relue quand on y revient. */
#define ONGLETS VUE_ONGLETS
struct Onglet {
    LONG y[2 * HISTOIRE + 1];
    int nb_histoire, nb_suivantes;
    char titre[64];
    char adresses[1];            /* la sienne, puis les précédentes et les suivantes, chacune finie par un zéro */
};

struct Souvenir {
    char adresse[ADRESSE];
    struct MesureTableau mesures[TABLEAU_CONNUS];
    int nb, largeur;
    struct {
        char src[SRC_TAILLE];
        WORD largeur, hauteur;
    } tailles[SOUVENIR_TAILLES];
    int nb_tailles;
    ULONG age;
};

struct Navigateur {
    struct Vue vue;
    struct Gabarit gabarit;
    struct Page *page;
    struct Chargement *chargement;
    struct Telechargement tele;     /* un fichier qui arrive, pendant que la page vit sa vie */
    int genre;                      /* ce qu'est la réponse montrée (telecharge.h) */
    int revenir;                    /* la page demandée était un fichier : la page d'avant à remettre */
    struct Envoi *envoi_voulu;      /* le corps de la prochaine demande de page (un formulaire en POST), NULL pour un GET */
    int panneau_champ;              /* le menu déroulant dont les options sont montrées, + 1 */
    int choix;                   /* le texte de la page choisi à la souris : 1 bouton enfoncé, 2 le choix s'étend, 0 relâché */
    struct Ancre choix_de;
    WORD choix_x, choix_y;
    ULONG clic_s, clic_u;        /* le clic d'avant dans la page, pour le double-clic */
    int cherche;                 /* la barre d'adresse porte le mot à chercher dans la page (Ctrl-F) */
    char mot[MOT_MAX], adresse_page[ADRESSE];
    void (*panneau_prise)(struct Navigateur *n, int rang);   /* ce que fait la ligne prise dans le panneau */
    struct Liste signets, historique;   /* gardés sur le disque (carnet.h) */
    char *listes;                   /* leurs deux tampons */
    int historique_disque;          /* ENV:CaravelleHistorique n'est pas à 0 */
    ULONG historique_ecrit;         /* son dernier passage sur le disque */
    struct MsgPort *port;
    int en_cours;
    int titre_montre;               /* le titre de la page est déjà dans la barre de la fenêtre */
    int redirections;               /* redirections suivies depuis la dernière adresse demandée */
    unsigned long examinees;        /* lignes déjà proposées au dessin pendant le chargement */
    int fond_vu;                    /* le fond de la page déjà dessiné (S27) */
    struct Url url;                 /* l'adresse de la page affichée, si a_url */
    int a_url;
    struct Pile histoire;        /* les pages précédentes */
    struct Pile suivantes;       /* les pages suivantes */
    LONG y_voulu;                /* où montrer la page qui arrive ; 0 : en haut */
    struct Onglet *onglets[ONGLETS];   /* gardés par ceux qui ne sont pas montrés ; NULL pour celui qui l'est */
    int nb_onglets, onglet;
    int rangee_changee;                 /* la rangée d'onglets a paru ou disparu : la page à remettre en place */
    unsigned long sel_ligne;            /* ligne du lien choisi au clavier */
    int champ_edite;                    /* le champ en saisie + 1 (S38), 0 sans */
    int outil;                          /* l'outil enfoncé du cadre de Rivage (18/12), 0 sans */
    ULONG tics, tics_etat;              /* dixièmes de seconde (IDCMP_INTUITICKS), dernière barre d'état */
    unsigned phase;                     /* la jauge d'une page sans taille annoncée (S68) */
    const char *sortie;
    int sortie_faite, nb_sorties;
    char etat[200];
    unsigned etat_sans_touche;     /* longueur de etat avant « touche I pour charger les images », 0 sans */
    char html[5120];                /* les pages internes */
    struct Ancres ancres;           /* chargées au premier lien HTTPS */
    const char *fichier_ancres;
    /* Les images de la page (S21) : une à la fois, quand la page est arrivée. */
    struct Chargement *image_ch;
    unsigned image_en_cours;        /* numéro de l'image en cours de chargement, 0 sans */
    LONG image_instant;             /* S200 : quand ses dernières rangées ont été montrées, en cinquantièmes de seconde depuis minuit */
    struct Palette *palette;        /* la palette des images, préparée à la première image */
    struct ImageVue *images;
    unsigned nb_images;
    struct Cache cache;             /* les images décodées, d'une page à l'autre (S23) */
    /* Les images sans taille (S47) : la page lue, gardée (perdue : trop grande ou mémoire refusée) ; la taille de
       chacune. RC7, l'écran d'abord : tailles_reste tant que seules celles à l'écran (au-dessus de tailles_bas) ont
       été demandées ; apprises : des tailles que la mise en forme affichée n'a pas encore. */
    struct BlocSource *source, *source_fin;
    ULONG source_octets;
    int source_perdue;
    struct TailleApprise *tailles;
    unsigned nb_tailles, places_tailles;
    LONG tailles_bas;
    int tailles_reste, apprises, muette;
    int touche_images;              /* la touche I, pour cette page (elle survit à une relecture) */
    /* S200 : les grandes images à l'écran viennent seules, celles d'ailleurs quand on y va ; images_vues, le défilement où elles ont été cherchées, plus un (0 : pas encore).
       images_sur_touche (ENV:CaravelleImages à 0) : seulement par la touche I. */
    LONG images_vues;
    int images_sur_touche;
    /* RC7 : les valeurs des champs pendant une relecture (max + 1 octets chacune), et le champ en saisie + 1. */
    char *valeurs;
    ULONG valeurs_taille;
    int champ_repris;
    long choisi_voulu;               /* l'élément à script choisi au clavier, à retrouver dans la page refaite dès qu'elle a sa forme */
    int tailles_en_cours;           /* leurs demandes passent avant les autres images */
    /* Comme Chrome (S56) : la mesure complète des tableaux qui en ont besoin, et la largeur de la page. */
    struct MesureTableau mesures[TABLEAU_CONNUS];
    int nb_mesures, largeur_page;
    int a_relire;                   /* la page doit être relue pour ses tableaux (S60) */
    struct Souvenir souvenirs[SOUVENIRS];
    ULONG ages;
    ULONG relus;                    /* octets déjà relus, pour le pourcentage de la barre d'état (S60) */
    int relue;                      /* la page a été relue avec leurs tailles (une fois) */
    int menus;                      /* RF83 : ses menus cachés sont montrés (bouton ☰) */
    int menus_voulus;               /* un clic sur ce bouton attend la fin de l'image en cours */
    /* La relecture en flux (S49) : le bloc et la position du prochain morceau, NULL sans relecture en cours. */
    const struct BlocSource *relecture;
    ULONG relecture_pos, relecture_pas;
    struct DateStamp relecture_depuis;   /* essais : son début */
    /* Le journal des jetons de la première lecture (S64) : rejoué à la relecture à la place de la copie des octets,
       qui est rendue dès la fin du chargement. journal_pret : complet (page entière, ni perdu ni tronqué) ; rejeu :
       une relecture du journal en cours ; codage_lu et octets_lus : ce que la page relue doit en garder. */
    struct Journal journal;
    struct LectureJournal lecture_journal;
    int journal_pret, rejeu, codage_lu;
    ULONG octets_lus;
    /* Les cookies (RC1) ; ceux qui durent sont écrits sur le disque, sauf avec ENV:CaravelleCookies à 0. */
    struct Cookies cookies;
    int cookies_disque;
    ULONG cookies_ecrits;                                /* heure Unix de la dernière écriture */
    /* Le refresh prévu (RC1) : l'adresse à suivre quand la minuterie (timer.device) sonne ; refreshs : ceux suivis
       de suite depuis la dernière adresse demandée. La minuterie, pas les INTUITICKS : ils ne viennent qu'à la
       fenêtre active. */
    struct MsgPort *port_minuterie;
    struct timerequest *minuterie;
    int minuterie_ouverte, minuterie_en_cours;
    int refresh_prevu, refreshs, refresh_delai;
    struct Url refresh_url;
    struct DateStamp refresh_depuis;   /* pour les essais : le délai mesuré entre la fin de la page et la suite */
    /* Pour les essais (RC2) : le lot d'images en cours, depuis la première demande jusqu'à ce qu'il n'y ait plus rien
       à charger : nombre de demandes, début, connexions déjà ouvertes par le chargeur d'images au début. */
    unsigned lot_images;
    struct DateStamp lot_depuis;
    ULONG lot_ouvertures;
    int toutes_images;              /* IMAGES : toutes les images sans la touche I (RC2) */
    /* RF1 : les feuilles de styles externes. La page s'arrête à un <link rel="stylesheet"> (ou à un @import) ; ses
       paquets sont gardés (attente, sans réponse : le chargeur de la page attend) le temps que la feuille arrive par
       feuille_ch (gardé : une connexion par site), soit lue, avec ses @import (pile) ; puis la page reprend. Les règles
       (css) survivent à la page, pour sa relecture. */
    struct Css css;
    struct Reserve reserve_css;
    struct Chargement *feuille_ch;
    int feuille_en_cours;           /* une feuille demandée, pas encore arrivée */
    UBYTE *feuille;                 /* le texte de la feuille en cours de lecture (AllocVec), NULL sans */
    ULONG feuille_n, feuille_pos, feuille_max;
    struct Url feuille_url;
    struct {
        UBYTE *texte;
        ULONG n, pos, max;
        struct Url url;
    } feuilles_pile[FEUILLES_PILE];
    int nb_feuilles_pile;
    unsigned nb_feuilles;           /* demandées pour cette page */
    struct Paquet *attente[4];
    int nb_attente;
    ULONG attente_pos;              /* octets déjà lus du premier paquet gardé */
    int html_arrete;                /* la page attend une feuille */
    int fin_attendue;               /* la page est arrivée pendant l'attente */
    int type_pose;                  /* le Content-Type de la page donné à la page */
    ULONG feuilles_ouvertures;      /* connexions du chargeur des feuilles au début de la page (essais) */
    struct DateStamp page_depuis;   /* essais : la demande de la page, pour la ligne « page » des notes */
    /* S160 : sur Rivage Horizon, le moteur à arbre (moteur.h) et ce qu'il va chercher (ressources.h), à la place de la relecture, des
       feuilles une à une et des images une à une. a_disposer : du nouveau depuis la dernière mise en page (disposee, duree : quand, et
       combien de 1/50 s). finie : la page a tout ; sa sortie d'essai est écrite. */
    struct Moteur *moteur;
    struct Ressources *res;
    struct ScriptsPage *scripts;     /* S173 : les scripts de la page ; NULL s'il n'y en aura pas sur cette machine */
    ULONG lettres, texte;            /* celles que la page montrait sans eux ; celles qu'elle contenait */
    int refaite;                     /* la page affichée est en train d'être remplacée par celle de ses scripts */
    LONG defile_h, defile_y;                             /* S184 : la page et l'endroit dits aux scripts la dernière fois */
    int a_disposer, tailles_neuves, h_finie, h_sortie;   /* tailles_neuves : seulement des tailles d'images */
    int taille_attend;               /* la fenêtre a changé pendant que la page était figée */
    ULONG prix;                      /* ce que prenaient alors ses styles, ses boîtes et sa liste */
    UBYTE *pile;                     /* S194 : celle des mises en page (pile_prendre) ; gardée tant que la page a ses scripts : au bout d'eux, la mémoire est en miettes */
    ULONG pile_n;
    UBYTE pile_creuse;               /* elle aussi dans un trou */
    struct { UBYTE ratee, repere; int repris; LONG x, y; struct Repere lu; } refaire;   /* S194 : où était le lecteur ; ratee : la mémoire a manqué, elle est à relire */
    ULONG besoin;                    /* S194 : ce que la même page a demandé à ses scripts pour se disposer (OrdreJs.page) */
    int redisposer;                  /* S194 : une fois que ses scripts auront rendu leur mémoire : elle n'y tenait pas avec eux */
    int a_lister;                    /* la liste d'affichage seule est à refaire : 1 pour l'écran, 2 pour plus loin */
    int tailles_ecran;               /* à la dernière mise en page, l'écran attendait des tailles */
    ULONG duree, duree_liste, duree_peinte, dispositions;
    ULONG menagee;                   /* S194 : systeme_menager a fait ce qu'il pouvait, à cette disposition-là */
    int res_actifs;                 /* demandes en cours, au dernier res_avancer */
    struct DateStamp disposee, listee, peinte;
};

#define PETITE 100                  /* une image de moins de 100 pixels de haut se charge d'office, quelle que soit sa
                                       largeur : les logos et les bandeaux (S37 ; avant : 100 × 100) */
#define BUDGET_IMAGES (768UL * 1024UL)   /* les images décodées, docs/CODE.md (S23) */
#define CLE_IMAGE 600               /* l'adresse absolue d'une image, clé du cache */

/* Les octets d'une image décodée : un stylo par pixel en rangées de WritePixelArray8, ou trois sur Horizon (S81). */
static ULONG octets_image(const struct Navigateur *n, int largeur, int hauteur)
{
    return (n->vue.rvb ? (ULONG)IMAGE_RANGEE_RVB(largeur) : (ULONG)IMAGE_RANGEE(largeur)) * (ULONG)hauteur;
}

static void *cache_allouer(void *ctx, unsigned long n)
{
    (void)ctx;
    return AllocVec(n, MEMF_ANY);
}

static void cache_liberer(void *ctx, void *p, unsigned long n)
{
    (void)ctx;
    (void)n;
    image_rendre((UBYTE *)p);                            /* ou l'entrée elle-même */
}

static void *allouer(unsigned long taille, void *ctx)
{
    (void)ctx;
    return AllocMem(taille, MEMF_ANY);
}

static void liberer(void *bloc, unsigned long taille, void *ctx)
{
    (void)ctx;
    FreeMem(bloc, taille);
}

/* --- petits outils de texte, sans libc --- */

static int longueur(const char *t)
{
    int n = 0;
    while (t[n]) n++;
    return n;
}

static void ajouter(char *d, int taille, const char *t)
{
    int n = longueur(d);
    while (*t && n < taille - 1) d[n++] = *t++;
    d[n] = 0;
}

static void ajouter_nombre(char *d, int taille, ULONG v)
{
    char c[12];
    int n = 0;
    do { c[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    char t[12];
    int i;
    for (i = 0; i < n; i++) t[i] = c[n - 1 - i];
    t[n] = 0;
    ajouter(d, taille, t);
}

/* Ajoute du texte à une page interne, avec &, < et > échappés. */
static void ajouter_echappe(char *d, int taille, const char *t)
{
    char un[2] = {0, 0};
    for (; *t; t++) {
        if (*t == '&') ajouter(d, taille, "&amp;");
        else if (*t == '<') ajouter(d, taille, "&lt;");
        else if (*t == '>') ajouter(d, taille, "&gt;");
        else if (*t == '"') ajouter(d, taille, "&quot;");
        else { un[0] = *t; ajouter(d, taille, un); }
    }
}

static void etat(struct Navigateur *n, const char *texte)
{
    n->etat[0] = 0;
    ajouter(n->etat, sizeof(n->etat), texte);
    vue_etat(&n->vue, n->etat);
}

/* L'adresse de la page, dans la barre d'adresse ; elle prend la place du mot qu'on cherchait. */
static void adresse_montrer(struct Navigateur *n, const char *adresse)
{
    if (n->cherche) vue_adresse_quitter(&n->vue);
    n->cherche = 0;
    if (adresse != n->adresse_page) {
        n->adresse_page[0] = 0;
        ajouter(n->adresse_page, ADRESSE, adresse);
    }
    vue_adresse(&n->vue, adresse);
}

/* --- les images de la page (S21) --- */

/* Pour les essais (SORTIE=fichier) : la palette des images dans fichier.palette, une ligne « stylo r v b » par
   couleur, dans l'ordre de la palette (sonde S21 : le PC refait le même tramage). */
static void ecrire_palette(struct Navigateur *n)
{
    char nom[200], ligne[32];
    int i;
    nom[0] = 0;
    ajouter(nom, sizeof(nom), n->sortie);
    ajouter(nom, sizeof(nom), ".palette");
    BPTR f = Open((CONST_STRPTR)nom, MODE_NEWFILE);
    if (!f) return;
    for (i = 0; i < n->palette->nb; i++) {
        ligne[0] = 0;
        ajouter_nombre(ligne, sizeof(ligne), n->palette->stylo[i]);
        ajouter(ligne, sizeof(ligne), " ");
        ajouter_nombre(ligne, sizeof(ligne), n->palette->rvb[i][0]);
        ajouter(ligne, sizeof(ligne), " ");
        ajouter_nombre(ligne, sizeof(ligne), n->palette->rvb[i][1]);
        ajouter(ligne, sizeof(ligne), " ");
        ajouter_nombre(ligne, sizeof(ligne), n->palette->rvb[i][2]);
        ajouter(ligne, sizeof(ligne), "\n");
        Write(f, ligne, longueur(ligne));
    }
    {                                                    /* la couleur de la page, sous les pixels transparents */
        unsigned char c[3];
        int k;
        vue_fond_rvb(&n->vue, c);
        ligne[0] = 0;
        ajouter(ligne, sizeof(ligne), "fond");
        for (k = 0; k < 3; k++) {
            ajouter(ligne, sizeof(ligne), " ");
            ajouter_nombre(ligne, sizeof(ligne), c[k]);
        }
        ajouter(ligne, sizeof(ligne), "\n");
        Write(f, ligne, longueur(ligne));
    }
    Close(f);
}

/* Arrête le chargement d'image en cours et rend la mémoire des images de la page. garder (RC7) : la même page va être
   remise en forme, ses images restent toutes au cache. */
static void images_liberer(struct Navigateur *n, int garder)
{
    unsigned i;
    if (n->image_en_cours) {
        chargeur_annuler(n->image_ch);
        while (n->image_en_cours) {
            struct Message *m;
            WaitPort(n->port);
            while ((m = GetMsg(n->port))) {
                if (m == &n->image_ch->msg) n->image_en_cours = 0;
                else if (m != &n->chargement->msg) ReplyMsg(m);
                else n->en_cours = 0;
            }
        }
        image_rendre(n->image_ch->pixels);
        n->image_ch->pixels = NULL;
    }
    for (i = 0; i < n->nb_images; i++)                    /* les autres pixels sont au cache */
        if (n->images[i].a_rendre) image_rendre(n->images[i].pixels);
    if (n->images) FreeVec(n->images);
    n->images = NULL;
    n->nb_images = 0;
    n->vue.images = NULL;
    n->vue.nb_images = 0;
    if (!garder) cache_nouvelle_page(&n->cache);          /* ses images ne sont plus protégées */
}

/* L'adresse absolue d'une image, clé du cache ; 0 si elle ne se résout pas. */
static int cle_image(struct Navigateur *n, const struct ImagePage *im, char *cle, int taille)
{
    struct Url u;
    struct Icone ic;
    int k;
    if (!im || !n->a_url || url_resoudre(&n->url, im->src, &u) != URL_OK) return 0;
    if ((k = url_ecrire(&u, cle, taille)) <= 0) return 0;
    if (icone_lue(im->src, &ic)) {                       /* RF87 : la même police, une autre icône ou une autre couleur */
        const char *s = im->src;
        while (*s && *s != '#') s++;
        if (k + (int)longueur(s) >= taille) return 0;
        ajouter(cle, taille, s);
    }
    return 1;
}

/* Ces pixels vont-ils à l'image numero ? Sur Horizon, des bords à demi transparents ont été fondus sur la couleur qui était
   derrière la première fois : sur une autre, ils feraient un liseré. */
static int sur_ce_fond(const struct Navigateur *n, unsigned numero, const UBYTE *pixels)
{
    const struct ImagePage *im = page_image(n->page, numero);
    const UBYTE *cle;
    UBYTE f[3];
    if (!n->vue.rvb || !im || !pixels || im->sur) return 1;
    cle = pixels + octets_image(n, im->largeur, im->hauteur);
    if (cle[0] != 2) return 1;
    vue_fond_image(&n->vue, n->page, numero, f);
    return cle[1] == f[0] && cle[2] == f[1] && cle[3] == (f[2] ^ 1);
}

/* La même image fondue sur une autre couleur : une autre entrée du cache, « adresse@rrvvbb ». */
static int cle_sur_fond(const struct Navigateur *n, unsigned numero, char *cle, int taille)
{
    static const char hexa[] = "0123456789abcdef";
    UBYTE f[3];
    char t[8];
    int k;
    if ((int)longueur(cle) + 8 > taille) return 0;
    vue_fond_image(&n->vue, n->page, numero, f);
    t[0] = '@';
    for (k = 0; k < 3; k++) t[1 + 2 * k] = hexa[f[k] >> 4], t[2 + 2 * k] = hexa[f[k] & 15];
    t[7] = 0;
    ajouter(cle, taille, t);
    return 1;
}

static int memes(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

/* Les répétitions de l'image numero sur la page (même adresse, même taille) prennent son résultat : une image
   répétée n'est demandée qu'une fois, et un échec vaut pour toutes (S23). Seules leurs lignes sont redessinées :
   redessiner toutes les images visibles faisait scintiller celles qui n'avaient pas changé (S24). */
static void repetitions(struct Navigateur *n, unsigned numero)
{
    const struct ImagePage *im = page_image(n->page, numero);
    const struct ImageVue *iv = &n->images[numero - 1];
    unsigned j;
    if (!im) return;
    for (j = 0; j < n->nb_images; j++) {
        struct ImageVue *jv = &n->images[j];
        const struct ImagePage *autre;
        if (j == numero - 1 || (jv->etat != IMAGE_RIEN && jv->etat != IMAGE_DEMANDEE)) continue;
        autre = page_image(n->page, j + 1);
        if (!autre || autre->largeur != im->largeur || autre->hauteur != im->hauteur || !memes(autre->src, im->src) ||
            !sur_ce_fond(n, j + 1, iv->pixels))
            continue;
        jv->pixels = iv->pixels;
        jv->etat = iv->etat;
        vue_dessiner_image(&n->vue, n->page, j + 1);
    }
}

static void images_etat(struct Navigateur *n, unsigned numero, unsigned total)
{
    char t[80];
    t[0] = 0;
    ajouter(t, sizeof(t), TEXTE(IMAGES));
    ajouter(t, sizeof(t), " ");
    ajouter_nombre(t, sizeof(t), numero);
    ajouter(t, sizeof(t), " / ");
    ajouter_nombre(t, sizeof(t), total);
    ajouter(t, sizeof(t), "...");
    vue_progres(&n->vue, (LONG)numero, (LONG)total);
    vue_etat(&n->vue, t);
}

/* La palette des images et des couleurs de la page (S21, S26), faite au premier besoin. */
static int palette_prete(struct Navigateur *n)
{
    if (!n->palette) {
        n->palette = (struct Palette *)AllocMem(sizeof(struct Palette), MEMF_ANY | MEMF_CLEAR);
        if (!n->palette) return 0;
        vue_palette(&n->vue, n->palette);
        if (n->sortie) ecrire_palette(n);
        if (n->vue.couleurs_page) vue_couleurs(&n->vue, 1, n->palette);
    }
    return 1;
}

/* La palette, quand la page affichée lit sa première couleur : une page sans couleur ne la paie pas (S27). */
static void couleurs_au_besoin(struct Navigateur *n)
{
    if (n->vue.couleurs_page && !n->vue.palette && page_nb_couleurs(n->page)) palette_prete(n);
}

/* Les couleurs de la page ou celles de Rivage (S26). */
static void couleurs(struct Navigateur *n, int page)
{
    vue_couleurs(&n->vue, page, page ? n->palette : NULL);
    couleurs_au_besoin(n);
    vue_couleurs_reserver(&n->vue, n->page);             /* les stylos libres aux mêmes couleurs, d'où qu'on la regarde (S200) */
}

/* Avant de dessiner ce qui vient d'arriver (S27) : la palette au besoin ; et si le fond de la page vient d'être
   lu, toute la zone de la page à ce fond (une page plus courte que l'écran n'y garde pas le fond de Rivage). */
static void couleurs_suivre(struct Navigateur *n)
{
    couleurs_au_besoin(n);
    if (page_fond(n->page) != n->fond_vu) {
        n->fond_vu = page_fond(n->page);
        if (n->vue.couleurs_page) vue_dessiner(&n->vue, n->page);
    }
}

/* Prépare le chargeur d'images pour u : HTTPS (ancres, heure, graine), palette, fond. Rend 1 s'il peut être lancé,
   0 si cette image échoue, -1 si la palette manque (aucune image ne peut l'être). */
static int chargeur_image_pret(struct Navigateur *n, const struct Url *u)
{
    if (u->schema == SCHEMA_HTTPS) {
        if (!n->ancres.tableau && ancres_charger(&n->ancres, n->fichier_ancres) != ANCRES_OK) return 0;
        n->image_ch->utc = heure_unix();
        n->image_ch->ancres = n->ancres.tableau;
        n->image_ch->nb_ancres = n->ancres.nombre;
        alea_graine(n->image_ch->graine);
    }
    if (!palette_prete(n)) return -1;
    if (!n->vue.images_servies) {                   /* une fois : la page d'abord, puis les stylos qui restent (S35) */
        vue_couleurs_reserver(&n->vue, n->page);
        vue_palette_images(&n->vue, n->palette);
    }
    n->image_ch->palette = n->palette;
    n->image_ch->img_rvb = (UBYTE)(n->vue.rvb != 0);   /* Horizon : couleurs vraies, sans trame (S81) */
    n->image_ch->img_plans = n->image_ch->img_decalage = 0;
    if (!n->a_url || !url_referent(&n->url, u, n->image_ch->referent, sizeof(n->image_ch->referent)))
        n->image_ch->referent[0] = 0;                    /* RC2 : le Referer, comme les navigateurs */
    vue_fond_image(&n->vue, n->page, 0, n->image_ch->img_fond);
    return 1;
}

static void noter(struct Navigateur *n, const char *ligne);

/* Pour les essais (RC2) : une demande de plus dans le lot d'images. */
static void lot_compter(struct Navigateur *n)
{
    if (!n->lot_images++) {
        DateStamp(&n->lot_depuis);
        n->lot_ouvertures = n->image_ch->ouvertures;
    }
}

/* Pour les essais (RC2) : plus rien à charger ; « images demandes ticks connexions » dans les notes. */
static void taille_demander(struct Navigateur *n);

static void lot_finir(struct Navigateur *n)
{
    struct DateStamp d;
    char ligne[80];
    LONG t;
    if (!n->lot_images) return;
    if (n->sortie) {
        DateStamp(&d);
        t = (d.ds_Days - n->lot_depuis.ds_Days) * 24L * 60L * 60L * 50L +
            (d.ds_Minute - n->lot_depuis.ds_Minute) * 60L * 50L + (d.ds_Tick - n->lot_depuis.ds_Tick);
        ligne[0] = 0;
        ajouter(ligne, sizeof(ligne), "images ");
        ajouter_nombre(ligne, sizeof(ligne), n->lot_images);
        ajouter(ligne, sizeof(ligne), " ");
        ajouter_nombre(ligne, sizeof(ligne), (ULONG)(t < 0 ? 0 : t));
        ajouter(ligne, sizeof(ligne), " ");
        ajouter_nombre(ligne, sizeof(ligne), n->image_ch->ouvertures - n->lot_ouvertures);
        ajouter(ligne, sizeof(ligne), "\n");
        noter(n, ligne);
    }
    n->lot_images = 0;
}

static int relecture_en_cours(const struct Navigateur *n);
static void menus_basculer(struct Navigateur *n);

static int minuscule_egale(char a, char b)
{
    return (a >= 'A' && a <= 'Z' ? a + 32 : a) == (b >= 'A' && b <= 'Z' ? b + 32 : b);
}

/* L'image d'adresse src (telle qu'écrite dans la page) va-t-elle à l'origine de la dernière demande d'image, dont la
   connexion est peut-être gardée (RC2) ? Sans résoudre l'adresse : une adresse relative va au site de la page ; une
   adresse avec un port écrit n'est pas reconnue (elle passera à son tour). */
static int meme_site(struct Navigateur *n, const char *src)
{
    const struct Chargement *c = n->image_ch;
    const char *h;
    int schema, i;
    if (!c->hote[0]) return 0;
    if (minuscule_egale(src[0], 'h') && minuscule_egale(src[1], 't') && minuscule_egale(src[2], 't') &&
        minuscule_egale(src[3], 'p')) {
        schema = minuscule_egale(src[4], 's') ? SCHEMA_HTTPS : SCHEMA_HTTP;
        h = src + (schema == SCHEMA_HTTPS ? 5 : 4);
        if (h[0] != ':' || h[1] != '/' || h[2] != '/') return 0;
        h += 3;
    } else if (src[0] == '/' && src[1] == '/') {
        schema = n->url.schema;
        h = src + 2;
    } else {
        for (i = 0; n->url.hote[i] && n->url.hote[i] == c->hote[i]; i++) {}
        return n->url.hote[i] == c->hote[i] && n->url.port == c->port && n->url.schema == c->schema;
    }
    if (schema != c->schema || c->port) return 0;
    for (i = 0; c->hote[i] && minuscule_egale(h[i], c->hote[i]); i++) {}
    return !c->hote[i] && (!h[i] || h[i] == '/' || h[i] == '?' || h[i] == '#');
}

/* Lance la première image demandée, si rien d'autre n'est en cours : d'abord celles qui sont à l'écran (S200) ; parmi elles, une du même site que la précédente, dont la
   connexion est peut-être gardée (RC2), sinon la première dans l'ordre de la page. */
static void image_suivante(struct Navigateur *n)
{
    unsigned i;
    if (n->en_cours || n->image_en_cours || !n->image_ch) return;
    if (n->menus_voulus && !n->tailles_reste && !relecture_en_cours(n)) {   /* RF83 */
        menus_basculer(n);
        return;
    }
    for (;;) {
        unsigned k, fonds = 0, vues = 0;
        i = n->nb_images;
        for (k = 0; k < n->nb_images && n->page->nb_fonds && !fonds; k++) {
            const struct ImagePage *ik = page_image(n->page, k + 1);
            fonds = n->images[k].etat == IMAGE_DEMANDEE && ik && !ik->lignes;
        }
        for (k = 0; k < n->nb_images && n->images_vues && !vues; k++) vues = n->images[k].etat == IMAGE_DEMANDEE && n->images[k].visible;
        for (k = 0; k < n->nb_images; k++) {
            const struct ImagePage *ik;
            if (n->images[k].etat != IMAGE_DEMANDEE || (vues && !fonds && !n->images[k].visible)) continue;
            if (i == n->nb_images) i = k;
            if ((ik = page_image(n->page, k + 1)) && !ik->lignes) {   /* RF81 : les images de fond d'abord */
                i = k;
                break;
            }
            if (ik && meme_site(n, ik->src) && !fonds) {
                i = k;
                break;
            }
        }
        if (i == n->nb_images) break;
        const struct ImagePage *im = page_image(n->page, i + 1);
        struct Url u;
        int pret;
        if (!im || !n->a_url || url_resoudre(&n->url, im->src, &u) != URL_OK) {
            n->images[i].etat = IMAGE_ECHEC;
            continue;
        }
        if ((pret = chargeur_image_pret(n, &u)) < 0) return;
        if (!pret) {
            n->images[i].etat = IMAGE_ECHEC;
            continue;
        }
        icone_lue(im->src, &n->image_ch->icone);     /* RF87 */
        n->image_ch->img_largeur = im->largeur;
        n->image_ch->img_hauteur = im->hauteur;
        vue_fond_image(&n->vue, n->page, i + 1, n->image_ch->img_fond);   /* RF57 */
        n->image_ch->img_plans = (UBYTE)(im->lignes ? vue_image_plans(&n->vue, n->page, i + 1, &n->image_ch->img_decalage) : 0);   /* S200 ; celles des fonds se répètent */
        if (!chargeur_lancer(n->image_ch, n->port, &u)) {
            n->images[i].etat = IMAGE_ECHEC;
            continue;
        }
        n->images[i].etat = IMAGE_EN_COURS;
        n->image_en_cours = i + 1;
        lot_compter(n);
        images_etat(n, i + 1, n->nb_images);
        return;
    }
    lot_finir(n);
    if (n->tailles_reste && !relecture_en_cours(n)) {   /* RC7 : l'écran est servi, les tailles des autres images */
        n->tailles_reste = 0;
        n->tailles_en_cours = 1;
        taille_demander(n);
        return;
    }
    vue_progres(&n->vue, 0, 0);
    vue_etat(&n->vue, n->etat);                    /* plus rien à charger : l'état de la page */
}

/* Pour les essais (SORTIE=fichier) : une ligne par image revenue dans fichier.images, « numéro statut octets code ». */
static struct { char *t; LONG n; } notes;                /* S160 : celles du moteur d'Horizon, écrites d'un coup : un fichier ouvert à chaque note fausserait les instants */
#define NOTES_TAMPON 65536
static void noter_ecrire(struct Navigateur *n, const char *t, LONG k)
{
    char nom[200];
    nom[0] = 0;
    ajouter(nom, sizeof(nom), n->sortie);
    ajouter(nom, sizeof(nom), ".images");
    BPTR f = Open((CONST_STRPTR)nom, MODE_READWRITE);
    if (!f) return;
    Seek(f, 0, OFFSET_END);
    Write(f, (APTR)t, k);
    Close(f);
}

static void notes_vider(struct Navigateur *n)
{
    if (notes.n) noter_ecrire(n, notes.t, notes.n);
    notes.n = 0;
}

static void noter(struct Navigateur *n, const char *ligne)
{
    LONG k = longueur(ligne);
    if (n->page->moteur && !notes.t) notes.t = AllocVec(NOTES_TAMPON, MEMF_ANY);
    if (!n->page->moteur || !notes.t) {
        notes_vider(n);
        noter_ecrire(n, ligne, k);
        return;
    }
    if (notes.n + k > NOTES_TAMPON) notes_vider(n);
    CopyMem((APTR)ligne, notes.t + notes.n, k);
    notes.n += k;
}

static void noter_image(struct Navigateur *n, unsigned numero)
{
    char ligne[64];
    ligne[0] = 0;
    ajouter_nombre(ligne, sizeof(ligne), numero);
    ajouter(ligne, sizeof(ligne), " ");
    ajouter_nombre(ligne, sizeof(ligne), (ULONG)n->image_ch->statut);
    ajouter(ligne, sizeof(ligne), " ");
    ajouter_nombre(ligne, sizeof(ligne), n->image_ch->octets);
    ajouter(ligne, sizeof(ligne), " ");
    ajouter_nombre(ligne, sizeof(ligne), (ULONG)-n->image_ch->img_code);
    ajouter(ligne, sizeof(ligne), "\n");
    noter(n, ligne);
}

/* Pour les essais : « idcmp moment masque » (S61). */
static void noter_idcmp(struct Navigateur *n, const char *moment)
{
    char ligne[64];
    ligne[0] = 0;
    ajouter(ligne, sizeof(ligne), "idcmp ");
    ajouter(ligne, sizeof(ligne), moment);
    ajouter(ligne, sizeof(ligne), " ");
    ajouter_nombre(ligne, sizeof(ligne), n->vue.fenetre ? n->vue.fenetre->IDCMPFlags : 0);
    ajouter(ligne, sizeof(ligne), "\n");
    noter(n, ligne);
}

/* Pour les essais (S80) : « fenetre x y largeur hauteur » (sur l'écran) et « rails » (les boîtes des deux barres, dans
   la fenêtre), puis « clic x y » pour chaque bouton gauche enfoncé qui arrive à Caravelle. */
static void noter_nombres(struct Navigateur *n, const char *mot, const WORD *v, int nombre)
{
    char ligne[96];
    int k;
    ligne[0] = 0;
    ajouter(ligne, sizeof(ligne), mot);
    for (k = 0; k < nombre; k++) {
        ajouter(ligne, sizeof(ligne), " ");
        if (v[k] < 0) ajouter(ligne, sizeof(ligne), "-");
        ajouter_nombre(ligne, sizeof(ligne), (ULONG)(v[k] < 0 ? -v[k] : v[k]));
    }
    ajouter(ligne, sizeof(ligne), "\n");
    noter(n, ligne);
}

static void noter_fenetre(struct Navigateur *n)
{
    struct Window *f = n->vue.fenetre;
    WORD v[8] = {f->LeftEdge, f->TopEdge, f->Width, f->Height};
    noter_nombres(n, "fenetre", v, 4);
    vue_barres_boites(&n->vue, v);
    noter_nombres(n, "rails", v, 8);
}

/* Pour les essais (S61, S69) : un geste sur une barre, « prise axe position octets » quand il commence, « barre axe
   position max octets » quand il finit et que la page a suivi. */
static void noter_barre(struct Navigateur *n, const char *quoi, int axe)
{
    char ligne[80];
    ligne[0] = 0;
    ajouter(ligne, sizeof(ligne), quoi);
    ajouter(ligne, sizeof(ligne), axe == VUE_ID_BARRE_V ? " v " : " h ");
    ajouter_nombre(ligne, sizeof(ligne), (ULONG)vue_position(&n->vue, axe));
    ajouter(ligne, sizeof(ligne), " ");
    if (quoi[0] == 'b') {
        ajouter_nombre(ligne, sizeof(ligne), (ULONG)vue_position_max(&n->vue, n->page, axe));
        ajouter(ligne, sizeof(ligne), " ");
    }
    ajouter_nombre(ligne, sizeof(ligne), n->page->octets);
    ajouter(ligne, sizeof(ligne), "\n");
    noter(n, ligne);
}

/* Une image trouvée dans le cache (S23) : « numéro cache octets_gardés images_gardées ». */
static void noter_cache(struct Navigateur *n, unsigned numero)
{
    char ligne[64];
    ligne[0] = 0;
    ajouter_nombre(ligne, sizeof(ligne), numero);
    ajouter(ligne, sizeof(ligne), " cache ");
    ajouter_nombre(ligne, sizeof(ligne), n->cache.total);
    ajouter(ligne, sizeof(ligne), " ");
    ajouter_nombre(ligne, sizeof(ligne), n->cache.nombre);
    ajouter(ligne, sizeof(ligne), "\n");
    noter(n, ligne);
}

/* S200 : les images décodées de la page dépassent leur budget : les grandes qui ne sont plus à l'écran, les plus loin d'abord, seront redemandées si on y revient. */
static void images_reduire(struct Navigateur *n)
{
    int hp = n->gabarit.hauteur_pixel == 2 ? 2 : 1;
    if (n->page->moteur || n->toutes_images || n->touche_images || !n->images_vues) return;
    vue_images_visibles(&n->vue, n->page);
    while (n->cache.total > n->cache.budget) {
        const UBYTE *px = NULL;
        LONG loin = 0, ici = 0;
        unsigned i;
        for (i = 0; i < n->nb_images; i++) if (n->images[i].visible) ici = (LONG)i;   /* elles sont dans l'ordre de la page */
        for (i = 0; i < n->nb_images; i++) {
            const struct ImagePage *im = page_image(n->page, i + 1);
            LONG d = (LONG)i - ici;
            if (n->images[i].etat != IMAGE_PRETE || n->images[i].visible || n->images[i].a_rendre || !im || im->hauteur * hp < PETITE) continue;
            if (d < 0) d = -d;
            if (!px || d > loin) px = n->images[i].pixels, loin = d;
        }
        if (!px) return;
        for (i = 0; i < n->nb_images; i++)               /* la même, ailleurs à l'écran : elle reste */
            if (n->images[i].pixels == px && n->images[i].visible) return;
        cache_retirer(&n->cache, px);
        for (i = 0; i < n->nb_images; i++)
            if (n->images[i].pixels == px) n->images[i].pixels = NULL, n->images[i].etat = IMAGE_RIEN;
    }
}

/* S200 : l'image qui se prépare a des rangées de plus : les montrer, trois à cinq fois par seconde. */
static void image_avancer(struct Navigateur *n)
{
    const struct Chargement *c = n->image_ch;
    const unsigned i = n->image_en_cours;
    const struct ImagePage *im;
    struct ImageVue *iv;
    struct DateStamp ici;
    LONG t;
    WORD avant, pretes;
    if (!i || i > n->nb_images || n->tailles_en_cours || !c->img_partiel || (pretes = c->img_pretes) <= (iv = &n->images[i - 1])->pretes) return;
    if (iv->etat != IMAGE_EN_COURS || !(im = page_image(n->page, i)) || !im->lignes || im->largeur != c->img_largeur || im->hauteur != c->img_hauteur) return;
    DateStamp(&ici);
    t = ici.ds_Minute * 60 * TICKS_PER_SECOND + ici.ds_Tick;
    if (iv->pretes && t >= n->image_instant && t - n->image_instant < TICKS_PER_SECOND / 5) return;
    n->image_instant = t;
    avant = iv->pretes;
    iv->pixels = c->img_partiel;
    iv->pretes = pretes;
    vue_dessiner_rangees(&n->vue, n->page, i, avant, pretes);
}

/* Une image est revenue du chargeur. */
static void taille_fin(struct Navigateur *n);

static void image_fin(struct Navigateur *n)
{
    unsigned i = n->image_en_cours;
    if (n->tailles_en_cours) {                       /* la taille d'une image sans taille (S47) */
        taille_fin(n);
        return;
    }
    n->image_en_cours = 0;
    if (n->sortie) noter_image(n, i);
    if (i && i <= n->nb_images) {
        struct ImageVue *iv = &n->images[i - 1];
        const struct ImagePage *im = page_image(n->page, i);
        UBYTE *px = im ? image_tasser(n->image_ch->pixels, n->image_ch->img_hauteur) : n->image_ch->pixels;
        const LONG montrees = iv->pretes;                /* S200 : celles-là sont déjà à l'écran */
        char cle[CLE_IMAGE];
        iv->pixels = NULL;
        iv->pretes = 0;
        iv->etat = IMAGE_ECHEC;
        if (px && im && n->image_ch->img_code == 0 && cle_image(n, im, cle, sizeof(cle))) {   /* au cache */
            const struct CacheImage *e = cache_trouver(&n->cache, cle, im->largeur, im->hauteur);
            if (e && !sur_ce_fond(n, i, e->pixels)) cle_sur_fond(n, i, cle, sizeof(cle));
            e = cache_ajouter(&n->cache, cle, im->largeur, im->hauteur, px, IMAGE_EN_PLANS(px) ? image_octets(px, im->largeur, im->hauteur) : octets_image(n, im->largeur, im->hauteur));
            if (e) {
                iv->pixels = e->pixels;
                iv->etat = IMAGE_PRETE;
            }
        } else if (px) {                                  /* abîmée : montrée, mais pas gardée */
            iv->pixels = px;
            iv->etat = IMAGE_PRETE;
            iv->a_rendre = 1;
        }
        if (montrees && iv->etat == IMAGE_PRETE) vue_dessiner_rangees(&n->vue, n->page, i, montrees, im->hauteur);
        else vue_dessiner_image(&n->vue, n->page, i);
        repetitions(n, i);
        images_reduire(n);
    } else if (n->image_ch->pixels) {
        image_rendre(n->image_ch->pixels);
    }
    n->image_ch->pixels = NULL;
    image_suivante(n);
}

/* Toutes les images non chargées sont demandées (touche I), ou les petites seules (fin de la page). Tant que l'écran
   n'est pas servi (RC7), seulement celles qui s'y trouvent. */
static void images_demander(struct Navigateur *n, int toutes)
{
    unsigned i;
    int hp = n->gabarit.hauteur_pixel == 2 ? 2 : 1;
    if (n->tailles_reste) vue_images_visibles(&n->vue, n->page);
    for (i = 0; i < n->nb_images; i++) {
        const struct ImagePage *im = page_image(n->page, i + 1);
        if (n->images[i].etat != IMAGE_RIEN || !im || (n->tailles_reste && !n->images[i].visible)) continue;
        if (toutes || im->hauteur * hp < PETITE) n->images[i].etat = IMAGE_DEMANDEE;
    }
    image_suivante(n);
}

/* S200 : les grandes images qui sont à l'écran, sans la touche I ; celles qu'un défilement en a sorties avant leur tour ne sont plus demandées. */
static void images_voir(struct Navigateur *n)
{
    unsigned i;
    int hp = n->gabarit.hauteur_pixel == 2 ? 2 : 1;
    if (n->page->moteur || !n->images || n->toutes_images || n->touche_images || n->images_sur_touche) return;
    n->images_vues = n->vue.defilement + 1;
    vue_images_visibles(&n->vue, n->page);
    for (i = 0; i < n->nb_images; i++) {
        const struct ImagePage *im = page_image(n->page, i + 1);
        if (!im) continue;
        if (n->images[i].visible && n->images[i].etat == IMAGE_RIEN) n->images[i].etat = IMAGE_DEMANDEE;
        else if (!n->images[i].visible && n->images[i].etat == IMAGE_DEMANDEE && im->hauteur * hp >= PETITE) n->images[i].etat = IMAGE_RIEN;
    }
    image_suivante(n);
}

/* La page est mise en forme : une case par image, celles du cache prêtes (une fois par mise en forme). */
static void images_cases(struct Navigateur *n)
{
    unsigned i, nb = page_nb_images(n->page);
    if (!nb || n->images) return;
    n->images = (struct ImageVue *)AllocVec(nb * sizeof(struct ImageVue), MEMF_ANY | MEMF_CLEAR);
    if (!n->images) return;
    n->nb_images = nb;
    n->vue.images = n->images;
    n->vue.nb_images = nb;
    for (i = 0; i < nb; i++) {                            /* celles du cache, sans demande ni touche (S23) */
        const struct ImagePage *im = page_image(n->page, i + 1);
        const struct CacheImage *e;
        char cle[CLE_IMAGE];
        if (!cle_image(n, im, cle, sizeof(cle)) || !(e = cache_trouver(&n->cache, cle, im->largeur, im->hauteur)))
            continue;
        if (!sur_ce_fond(n, i + 1, e->pixels) && (!cle_sur_fond(n, i + 1, cle, sizeof(cle)) ||
                                                  !(e = cache_trouver(&n->cache, cle, im->largeur, im->hauteur))))
            continue;                                    /* à demander, pour ce fond */
        n->images[i].pixels = e->pixels;
        n->images[i].etat = IMAGE_PRETE;
        if (n->sortie) noter_cache(n, i + 1);
    }
}

/* Les petites images demandées ; rend 1 s'il reste des grandes à demander. */
static int images_preparer(struct Navigateur *n)
{
    unsigned i;
    int grandes = 0;
    if (!n->images) {
        images_cases(n);
        for (i = 0; i < n->nb_images && n->images[i].etat != IMAGE_PRETE; i++) {}
        if (i < n->nb_images) vue_dessiner_image(&n->vue, n->page, 0);
    }
    for (i = 0; i < n->nb_images; i++) {                 /* avant la demande : elle peut finir par une relecture */
        const struct ImagePage *im = page_image(n->page, i + 1);
        grandes |= n->images[i].etat == IMAGE_RIEN && im &&
                   im->hauteur * (n->gabarit.hauteur_pixel == 2 ? 2 : 1) >= PETITE;
    }
    if (!grandes || !(n->toutes_images || n->touche_images)) images_demander(n, 0);
    return grandes;
}

/* --- la page --- */

static void champ_quitter(struct Navigateur *n);

static void source_liberer(struct Navigateur *n);

static void champ_editer(struct Navigateur *n, int k);

static void valeurs_oublier(struct Navigateur *n);
static int champ_fermer(struct Navigateur *n);
static int envoi_preparer(struct Navigateur *n, const struct Url *u, const char *corps, ULONG l);

/* --- le souvenir des mesures des tableaux (S60) --- */

static int taille_connue(void *ctx, const char *src, int *largeur, int *hauteur);

static void adresse_page(struct Navigateur *n, char *a)
{
    a[0] = 0;
    if (n->a_url && url_ecrire(&n->url, a, ADRESSE) <= 0) a[0] = 0;
}

static struct Souvenir *souvenir_de(struct Navigateur *n, const char *a)
{
    int i;
    for (i = 0; i < SOUVENIRS; i++)
        if (n->souvenirs[i].adresse[0] && memes(n->souvenirs[i].adresse, a)) return &n->souvenirs[i];
    return NULL;
}

/* La page vient de prendre sa forme finale : ses mesures sont gardées pour son adresse (la plus ancienne cède). */
static void souvenir_garder(struct Navigateur *n)
{
    char a[ADRESSE];
    struct Souvenir *s;
    int k, nb = page_nb_mesures(n->page);
    adresse_page(n, a);
    if (!a[0] || (nb <= 0 && !n->nb_tailles)) return;
    if (!(s = souvenir_de(n, a))) {
        s = &n->souvenirs[0];
        for (k = 1; k < SOUVENIRS; k++) if (n->souvenirs[k].age < s->age) s = &n->souvenirs[k];
    }
    for (k = 0; k < ADRESSE; k++) s->adresse[k] = a[k];
    for (k = 0; k < nb; k++) s->mesures[k] = *page_mesure(n->page, k);
    s->nb = nb;
    s->largeur = page_largeur(n->page);
    s->nb_tailles = 0;                                   /* les tailles d'images apprises (S47), les premières */
    for (k = 0; k < (int)n->nb_tailles && s->nb_tailles < SOUVENIR_TAILLES; k++)
        if (n->tailles[k].largeur > 0) {
            int c;
            for (c = 0; c < SRC_TAILLE; c++) s->tailles[s->nb_tailles].src[c] = n->tailles[k].src[c];
            s->tailles[s->nb_tailles].largeur = n->tailles[k].largeur;
            s->tailles[s->nb_tailles].hauteur = n->tailles[k].hauteur;
            s->nb_tailles++;
        }
    s->age = ++n->ages;
}

/* De la place pour nb images sans taille ; celles qui y sont restent. 0 si la mémoire manque. */
static int tailles_reserver(struct Navigateur *n, unsigned nb)
{
    struct TailleApprise *t;
    if (nb <= n->places_tailles) return 1;
    t = (struct TailleApprise *)AllocVec(nb * sizeof(*t), MEMF_ANY | MEMF_CLEAR);
    if (!t) return 0;
    if (n->tailles) {
        CopyMem((APTR)n->tailles, (APTR)t, n->nb_tailles * sizeof(*t));
        FreeVec(n->tailles);
    }
    n->tailles = t;
    n->places_tailles = nb;
    return 1;
}

/* Une adresse déjà mise en forme : la page part avec ses mesures et sa largeur, sans relecture si rien n'a changé. */
static void souvenir_rappeler(struct Navigateur *n)
{
    char a[ADRESSE];
    struct Souvenir *s;
    int k;
    adresse_page(n, a);
    if (!a[0] || !(s = souvenir_de(n, a)) || !tailles_reserver(n, (unsigned)s->nb_tailles)) return;
    for (k = 0; k < s->nb; k++) n->mesures[k] = s->mesures[k];
    n->nb_mesures = s->nb;
    n->largeur_page = s->largeur;
    page_mesures_connues(n->page, n->mesures, n->nb_mesures, n->largeur_page, 0);   /* à vérifier (S62) */
    for (k = 0; k < s->nb_tailles; k++) {                /* les images sans taille, déjà apprises */
        int c;
        for (c = 0; c < SRC_TAILLE; c++) n->tailles[k].src[c] = s->tailles[k].src[c];
        n->tailles[k].largeur = s->tailles[k].largeur;
        n->tailles[k].hauteur = s->tailles[k].hauteur;
        n->tailles[k].empreinte = page_empreinte(n->tailles[k].src);
    }
    n->nb_tailles = (unsigned)s->nb_tailles;
    if (s->nb_tailles) page_tailles(n->page, taille_connue, n);
}

static struct DateStamp essai_etapes[4];              /* essais : la fin des styles, des boîtes, de la liste */
static void etape_vue(void *ctx, int e)
{
    (void)ctx;
    DateStamp(&essai_etapes[e]);
#ifdef CARAVELLE_MESURES
    {
        static ULONG avant;
        if (e) mesure_fin(M_STYLES + e - 1, avant);
        avant = mesure_debut();
    }
#endif
}

#define BUDGET_MOTEUR (24UL * 1024UL * 1024UL)   /* S160 : le document et ses styles, et autant pour ses boîtes */

#ifdef CARAVELLE_MESURES
extern char _stext[], _etext[];                          /* l'éditeur de liens : le code du programme */
static void noter_mesures(struct Navigateur *n);
static char profil_voulu(void)                           /* ENV:CaravelleProfil : 1 la première mise en page, 2 la mise en page, 3 la peinture, répétées */
{
    char quoi[8] = "";
    GetVar((CONST_STRPTR)"CaravelleProfil", (STRPTR)quoi, sizeof(quoi), 0);
    return quoi[0];
}
#endif

/* S194 : à l'étroit, les styles et les boîtes d'une page, qui ne vivent que le temps de la disposer, se font dans les trous du tas de ses scripts : ils dorment, et
   restent. Le reste (le document, la liste, les images) est pris au système. */
#define PRET_MARGE (1536UL * 1024UL)    /* ce qui reste au système pendant ce temps, pour les lettres, un document plus long */
static void *trou_pret(unsigned long mini, unsigned long *taille, void *ctx)   /* reserve.h, Trouer */
{
    const struct ScriptsPage *s = ((struct Navigateur *)ctx)->scripts;
    return s && s->prete ? s->js.trou(mini, taille) : NULL;
}
static void combler_pret(void *p, void *ctx) { ((struct Navigateur *)ctx)->scripts->js.trou_rendre(p); }
static void page_figer(struct Navigateur *n);
static void pile_rendre(struct Navigateur *n)
{
    if (n->pile && n->pile_creuse) n->scripts->js.trou_rendre(n->pile);
    else if (n->pile) FreeVec(n->pile);
    n->pile = NULL;
}
static void trous_rendre(void *ctx)                      /* avant qu'ils ne se réveillent (scripts_page.h) */
{
    struct Navigateur *n = (struct Navigateur *)ctx;
    if (n->pile_creuse) pile_rendre(n);
    n->res->sobre = 0;
    n->res->neuf = 1;
    if (!n->page->moteur) return;                        /* fermée : ils sont rendus */
    page_figer(n);
    if (!n->moteur->figee) {                             /* pas encore disposée : tout est à refaire */
        moteur_lacher(n->moteur);
        n->a_disposer = 1;
    }
}

/* Les scripts reprennent la page : là où la mémoire est comptée, ce qui l'habillait la leur laisse. Sans cela, une mesure échouait, et le script plaçait tout à zéro. */
static void scripts_avant(void *ctx)
{
    struct Navigateur *n = (struct Navigateur *)ctx;
    if (!n->res || !n->res->large_fichiers || !n->page->moteur) return;
    page_figer(n);
    n->res->scripts = 1;
    res_serrer(n->res, 2);
}

/* La page affichée passe par le moteur d'Horizon : ouvert avec elle. */
static void moteur_commencer(struct Navigateur *n)
{
    if (!n->res || !n->gabarit.lisse) return;
    moteur_ouvrir(n->moteur, n->page, n->gabarit.lisse, n->gabarit.largeur, n->vue.page_hauteur, allouer, liberer, NULL, BUDGET_MOTEUR);
    n->moteur->styles.trouer = n->moteur->boites.trouer = trou_pret;
    n->moteur->styles.combler = n->moteur->boites.combler = combler_pret;
    n->moteur->styles.ctx = n->moteur->boites.ctx = n;   /* allouer et liberer ne s'en servent pas */
    n->moteur->taille = res_taille;
    n->moteur->ctx = n->res;
    if (n->sortie) n->moteur->instant = etape_vue;
    page_moteur(n->page, n->moteur);
    if (n->refaite) res_page_refaite(n->res, n->moteur);
    else res_page(n->res, n->moteur, n->a_url ? &n->url : NULL);
    n->vue.images = NULL;
    n->vue.nb_images = 0;
    n->a_disposer = n->tailles_neuves = n->h_finie = n->h_sortie = 0;
    n->defile_h = n->defile_y = 0;
    n->a_lister = n->tailles_ecran = 0;
    if (!n->refaite) n->taille_attend = 0;
    n->duree = n->duree_liste = n->duree_peinte = n->dispositions = n->menagee = 0;
}

static void nouvelle_page(struct Navigateur *n)
{
    panneau_fermer();
    champ_fermer(n);
    if (n->scripts) scripts_oublier(n->scripts, n->res);
    n->refaire.ratee = 0;
    if (n->res) {
        ULONG budget = n->cache.budget;
        if (n->res->recharger) n->cache.budget = 0;      /* « recharger » : les images aussi */
        cache_nouvelle_page(&n->cache);
        n->cache.budget = budget;
    }
    else images_liberer(n, 0);
    source_liberer(n);
    valeurs_oublier(n);
    n->relecture = NULL;                             /* une relecture en cours s'arrête (S49) */
    n->rejeu = 0;
    journal_vider(&n->journal);                      /* le journal de la page d'avant (S64) */
    journal_ouvrir(&n->journal, allouer, liberer, NULL, SOURCE_MAX);
    n->journal_pret = 0;
    n->source_perdue = 0;
    n->nb_tailles = 0;
    n->tailles_en_cours = n->tailles_reste = n->apprises = 0;
    n->touche_images = 0;
    n->images_vues = 0;
    n->relue = 0;
    n->menus = n->menus_voulus = 0;                      /* RF83 */
    n->nb_mesures = 0;
    n->largeur_page = 0;
    n->a_relire = 0;
    n->etat_sans_touche = 0;
    page_fermer(n->page);
    vue_lettres_oublier(&n->vue);                        /* RF85 */
    page_ouvrir(n->page, &n->gabarit, allouer, liberer, NULL, BUDGET_PAGE);
    page_journal(n->page, &n->journal);
    reserve_vider(&n->reserve_css);                      /* RF1 : les règles de la page d'avant */
    css_ouvrir(&n->css, &n->reserve_css, n->gabarit.largeur);
    page_css(n->page, &n->css, 0);
    moteur_commencer(n);
    n->nb_feuilles = 0;
    n->type_pose = 0;
    n->genre = CONTENU_PAGE;
    if (n->feuille_ch) n->feuilles_ouvertures = n->feuille_ch->ouvertures;
    n->examinees = 0;
    n->titre_montre = 0;
    n->vue.lien_choisi = 0;
    n->vue.trouve.nb = 0;
    n->vue.choisi = n->choix = 0;
    n->sel_ligne = 0;
    n->vue.defilement = 0;
    n->y_voulu = 0;
    n->choisi_voulu = 0;
    n->vue.decalage = 0;                                 /* une nouvelle page repart à gauche (S57) */
    n->fond_vu = 0;
    vue_couleurs_oublier(&n->vue);
    vue_dessiner(&n->vue, n->page);
}

static ULONG ticks_depuis(const struct DateStamp *d);
static void horizon_avancer(struct Navigateur *n);
static void naviguer(struct Navigateur *n, const struct Url *u);
static void valeurs_garder(struct Navigateur *n);
static void valeurs_rendre(struct Navigateur *n);

/* S160 : la mise en page descend dans l'arbre : une pile à elle, à la mesure de sa profondeur (ARBRE_PILE au plus). Un étage en demande 1,3 Kio au plus. */
#define PILE_MOTEUR(profond) (40UL * 1024UL + ((ULONG)(profond) + 8UL) * 2048UL)
static struct StackSwapStruct pile_moteur;
static struct Moteur *moteur_en_pile;
static void noter_instant(struct Navigateur *n, const char *quoi, ULONG valeur);
static void page_retailler(struct Navigateur *n);
static void tout_redessiner(struct Navigateur *n);
static int liste_seule, disposee_entiere;
static __attribute__((noinline)) void disposer_en_pile(void)
{
    disposee_entiere = liste_seule ? moteur_lister(moteur_en_pile) : moteur_disposer(moteur_en_pile);
    if (moteur_en_pile->styles.epuisee || moteur_en_pile->boites.epuisee || moteur_en_pile->liste.epuisee) disposee_entiere = 0;
}
static __attribute__((noinline)) void changer_de_pile(void)
{
    StackSwap(&pile_moteur);
    disposer_en_pile();
    StackSwap(&pile_moteur);
}

/* Pour les essais : « quoi instant valeur », en 1/50 s depuis la demande de la page. */
static void noter_instant(struct Navigateur *n, const char *quoi, ULONG valeur)
{
    char ligne[64];
    if (!n->sortie) return;
    ligne[0] = 0;
    ajouter(ligne, sizeof(ligne), quoi);
    ajouter(ligne, sizeof(ligne), " ");
    ajouter_nombre(ligne, sizeof(ligne), ticks_depuis(&n->page_depuis));
    ajouter(ligne, sizeof(ligne), " ");
    ajouter_nombre(ligne, sizeof(ligne), valeur);
    ajouter(ligne, sizeof(ligne), "\n");
    noter(n, ligne);
}

/* Le temps de montrer la page, l'interface passe avant les chargeurs : ils ont de quoi attendre, pas la personne qui regarde. */
static BYTE priorite_avant;
static void montrer_d_abord(void) { priorite_avant = SetTaskPri(FindTask(NULL), RES_PRIORITE + 1); }
static void puis_comme_avant(void) { SetTaskPri(FindTask(NULL), priorite_avant); }


/* La page n'a pas la place de se disposer à côté de ses scripts : ils rendent leur mémoire ; un clic les fera revenir. */
static void scripts_ceder(struct Navigateur *n)
{
    n->redisposer = 1;
    n->scripts->conge = 1;
    scripts_refuser(n->scripts);                         /* trous_rendre, puis leur congé */
}

static void pile_prendre(struct Navigateur *n, int plus)   /* plus : des étages que la page n'a pas encore */
{
    const ULONG taille = PILE_MOTEUR(n->moteur->arbre.profond + plus);
    ULONG t = taille;
    if (n->pile && n->pile_n >= taille) return;
    pile_rendre(n);
    n->pile_n = taille;
    n->pile_creuse = 0;
    if ((n->pile = (UBYTE *)AllocVec(taille, MEMF_ANY)) || !n->scripts || !n->scripts->prete) return;
    n->pile = (UBYTE *)n->scripts->js.trou(taille, &t);
    n->pile_creuse = 1;
}

/* Styles, boîtes, puis tout ce qui est à l'écran ; ou la liste d'affichage seule : rien ne bouge, des images y prennent leur place. */
static void horizon_disposer(struct Navigateur *n, int liste)
{
    struct DateStamp d;
    const ULONG taille = PILE_MOTEUR(n->moteur->arbre.profond);
    UBYTE *pile;
    int deja;
    pile_prendre(n, 0);
    if (!(pile = n->pile)) {
        noter_instant(n, "sans pile", AvailMem(MEMF_FAST | MEMF_LARGEST) >> 10);
        if (n->scripts && n->scripts->prete) scripts_ceder(n);
        return;
    }
#ifdef CARAVELLE_MESURES
    if (n->a_url && !n->dispositions && !liste && profil_voulu() == '1' && profil_ouvrir((ULONG)_stext, (ULONG)_etext)) {
        Delay(3);
        profil_marcher(1);
    }
#endif
    DateStamp(&d);
    if (n->sortie) etape_vue(NULL, liste ? 2 : 0);
    pile_moteur.stk_Lower = pile;
    pile_moteur.stk_Upper = (ULONG)(pile + taille);
    pile_moteur.stk_Pointer = (APTR)(pile + taille - 16);
    if (n->sortie) {                                     /* pour les essais : ce qui en sert */
        ULONG *q = (ULONG *)pile;
        while (q < (ULONG *)(pile + taille - 64)) *q++ = 0xA5A5A5A5UL;
    }
    moteur_en_pile = n->moteur;
    liste_seule = liste;
    MESURER(M_DISPOSER, changer_de_pile());
    if (n->sortie) {
        const ULONG *q = (const ULONG *)pile;
        while (q < (const ULONG *)(pile + 1024) && *q != 0xA5A5A5A5UL) q++;   /* le système écrit tout au bout */
        while (q < (const ULONG *)(pile + taille) && *q == 0xA5A5A5A5UL) q++;
        noter_instant(n, "pile", (ULONG)(pile + taille - (const UBYTE *)q) * 1000UL / (ULONG)(n->moteur->arbre.profond + 1));
        noter_instant(n, " sur", taille);
    }
    if (!n->scripts || !(n->scripts->la || n->scripts->occupe)) pile_rendre(n);
    if (!disposee_entiere && n->scripts && n->scripts->prete) {   /* pas avec eux, alors : ils s'en vont, puis elle se refait */
        noter_instant(n, "etroite", AvailMem(MEMF_FAST) >> 10);
        scripts_ceder(n);
        return;
    }
    if (n->champ_edite) {                                /* une saisie continue : son champ a peut-être un autre lien */
        const struct Champ *c = page_champ_lu(n->page, n->champ_edite - 1);
        n->vue.champ_lien = c ? c->lien : 0;             /* 0 : elle ne montre plus ce champ */
    }
    deja = res_disposee(n->res);
    n->vue.images = n->res->vues;
    n->vue.nb_images = n->res->nb_vues;
    if (n->vue.trouve.nb) page_chercher(n->page, &n->gabarit, n->mot, n->vue.trouve.rang, 0, &n->vue.trouve);   /* ses morceaux de texte ont changé */
    n->vue.choisies_a = -1;
    n->a_lister = 0;
    DateStamp(&n->listee);
    if (liste) {
        n->duree_liste = ticks_depuis(&d);
        if (deja) MESURER(M_PEINDRE, vue_dessiner(&n->vue, n->page));
        noter_instant(n, "liste", n->duree_liste);
        return;
    }
    n->a_disposer = n->tailles_neuves = n->res->a_retoucher = 0;
    n->tailles_ecran = res_tailles_attendues(n->res, n->vue.defilement + n->vue.page_hauteur);
    if (!n->dispositions++) res_montree(n->res);
    vue_recaler(&n->vue, n->page);
    MESURER(M_PEINDRE, vue_dessiner(&n->vue, n->page));
    n->duree = ticks_depuis(&d);
    DateStamp(&n->disposee);
    noter_instant(n, "mise", n->duree);
#ifdef CARAVELLE_MESURES
    if (n->dispositions == 1) noter_mesures(n);
    if (n->a_url && n->dispositions == 1 && profil_voulu() == '1') {
        char nom[256] = "";
        ajouter(nom, sizeof(nom), n->sortie);
        ajouter(nom, sizeof(nom), ".profil");
        profil_ecrire(nom);
    }
#endif
    if (n->sortie) {
        int k;
        essai_etapes[0] = d;
        for (k = 1; k < 4; k++)
            noter_instant(n, k == 1 ? " styles" : k == 2 ? " boites" : " liste", (ULONG)((essai_etapes[k].ds_Minute - essai_etapes[k - 1].ds_Minute) * 3000L + essai_etapes[k].ds_Tick - essai_etapes[k - 1].ds_Tick));
    }
}

/* --- les scripts de la page (S173) --- */

#define SCRIPTS_CALCUL 60000UL          /* µs du calcul témoin (machine.h) : une machine plus lente n'exécute pas de scripts */
#define MIO (1024UL * 1024UL)
#define PLACE_FEUILLES (3UL * MIO)      /* les textes des feuilles, le temps de les relire, et une marge */
#define SCRIPTS_MANQUES 4                /* des scripts arrêtés autant de fois faute de mémoire laissent une page abîmée : mieux vaut celle sans eux */
#define SCRIPTS_MEMOIRE (96UL * MIO)    /* au plus ; et de quoi refaire la page ensuite, ou la moitié de ce qui est libre */

static void scripts_ouvrir(struct Navigateur *n)         /* une carte graphique, un processeur rapide, de la mémoire */
{
    char quoi[8] = "";
    ULONG t;
    int k;
    GetVar((CONST_STRPTR)"CaravelleScripts", (STRPTR)quoi, sizeof(quoi), 0);   /* ENV:CaravelleScripts à 0 : jamais */
    if (quoi[0] == '0' || !n->res || !n->minuterie_ouverte || AvailMem(MEMF_FAST) < 16UL * MIO) return;
    t = machine_calcul(n->minuterie->tr_node.io_Device);
    for (k = 0; k < 2 && t > SCRIPTS_CALCUL && t < 4 * SCRIPTS_CALCUL; k++) {   /* une autre tâche a pu passer pendant ce temps : le meilleur de trois (S197) */
        ULONG u;
        Delay(5);
        u = machine_calcul(n->minuterie->tr_node.io_Device);
        if (u && u < t) t = u;
    }
    noter_instant(n, "calcul", t);
    if (!t || (t > SCRIPTS_CALCUL && quoi[0] != '1')) return;   /* à 1 : même lentement */
    n->scripts = (struct ScriptsPage *)AllocMem(sizeof(struct ScriptsPage), MEMF_PUBLIC | MEMF_CLEAR);
    if (!n->scripts) return;
    n->scripts->rendre = trous_rendre;
    n->scripts->avant = scripts_avant;
    n->scripts->ctx = n;
}

/* La page est là, et l'écran complet : ses scripts, s'ils valent la peine. */
static void page_figer(struct Navigateur *n);
static void memoire_page(struct Navigateur *n, const char *quoi);
static void scripts_commencer(struct Navigateur *n)
{
    struct ScriptsPage *s = n->scripts;
    char a[LIAISON_ADRESSE];
    ULONG libre;
    if (s && s->reprise && !s->occupe && !n->en_cours) {   /* S190 : un clic sur une page montrée sans ses scripts */
        memoire_page(n, "reprise");
        page_figer(n);                                   /* la place a déjà manqué : tout ce qui peut se rendre, avant qu'ils la prennent */
        n->res->scripts = 1;
        res_serrer(n->res, 2);
        memoire_page(n, "serree");
        pile_prendre(n, 8);
        libre = AvailMem(MEMF_FAST) + res_serrable(n->res) + n->moteur->styles.pris + n->moteur->boites.pris;
        scripts_reprendre(s, n->gabarit.largeur, n->vue.page_hauteur, libre < SCRIPTS_MEMOIRE ? libre : SCRIPTS_MEMOIRE);
        noter_instant(n, "reprise", libre >> 10);
        etat(n, TEXTE(SCRIPTS_REPRIS));
        return;
    }
    if (!s || s->vus || n->en_cours || !n->a_url || n->chargement->annuler || s->absent || (s->occupe && !s->perime)) return;
    if (s->occupe) return;                               /* il finit la page d'avant : au prochain tour */
    s->vus = 1;
    if (n->chargement->statut != 200 || !s->source || !scripts_utiles((const char *)s->source, s->n) || url_ecrire(&n->url, a, sizeof(a)) <= 0) return;
    libre = AvailMem(MEMF_FAST) + res_serrable(n->res) + n->moteur->styles.pris + n->moteur->boites.pris + s->place;  /* ses caches, la page figée s'il le faut (BESOIN_MEMOIRE) ; et le texte de la page, une fois lu */
    if (libre < 16UL * MIO) return;
    memoire_page(n, "depart");
    pile_prendre(n, 8);                                  /* ses scripts ajouteront peut-être des étages */
    libre -= 4UL * MIO;                                  /* de quoi refaire la page ensuite : l'ancienne lui laisse déjà sa place */
    n->lettres = moteur_lettres(n->moteur);
    n->texte = scripts_texte((const char *)s->source, s->n);
    if (scripts_lancer(s, n->port, a, "Mozilla/5.0 (AmigaOS; Rivage) Caravelle/" CARAVELLE_VERSION, page_codage(n->page) == CODAGE_UTF8,
                       n->gabarit.largeur, n->vue.page_hauteur, libre < SCRIPTS_MEMOIRE ? libre : SCRIPTS_MEMOIRE)) noter_instant(n, "scripts", n->lettres);
}

/* Le numéro de l'élément qu'un script écoute derrière ce lien, 0 sans. */
static long script_de_lien(const struct Navigateur *n, unsigned lien)
{
    const char *h = lien ? page_lien(n->page, lien) : NULL;
    long v = 0;
    if (h && *h == PAGE_SCRIPT) for (h++; *h >= '0' && *h <= '9'; h++) v = v * 10 + *h - '0';
    return v;
}

/* S187 : la place manque : la page affichée ne garde que de quoi se lire (moteur_figer). */
static void page_figer(struct Navigateur *n)
{
    const ULONG prix = n->page->moteur ? n->moteur->styles.pris + n->moteur->boites.pris + n->moteur->liste.pris : 0;
    if (!n->page->moteur || !n->dispositions || n->moteur->figee || !moteur_figer(n->moteur)) return;
    n->vue.choisies_a = -1;                              /* des textes ont changé de place */
    if (n->vue.trouve.nb) page_chercher(n->page, &n->gabarit, n->mot, n->vue.trouve.rang, 0, &n->vue.trouve);
    n->prix = prix;
    noter_instant(n, "figee", n->moteur->liste.pris >> 10);
}

/* S194 : la page peut-elle se disposer sans que ses scripts s'en aillent ? D'elle-même, ou dans les trous de leur tas. rendu : ce qu'elle rendra d'abord ; texte : le
   sien, qu'elle rendra en le lisant ; 0 : c'est la même qui se refait, et son prix est connu. */
static int page_empruntera(struct Navigateur *n, ULONG rendu, ULONG texte)
{
    struct ScriptsPage *s = n->scripts;
    const ULONG document = texte > n->moteur->doc.pris ? texte : n->moteur->doc.pris;   /* sans mesure pour le dire : à peu près celui-ci */
    const ULONG libre = AvailMem(MEMF_FAST) + rendu, besoin = (!texte ? n->prix + document : n->besoin ? n->besoin : n->prix + n->prix / 4 + document) + PRET_MARGE;
    ULONG trous;
    if (s->prete || libre + texte >= besoin + PLACE_FEUILLES) return 1;
    trous = libre >= PRET_MARGE + PRET_MARGE / 3 ? scripts_trous(s) : 0;
    if (!trous || libre + texte + trous < besoin) return 0;
    noter_instant(n, "prete", trous >> 10);
    s->prete = n->res->sobre = 1;
    n->res->feuilles_refusees = 0;
    pile_prendre(n, 0);                                  /* tant qu'il y a de grands trous */
    return 1;
}

/* Le programme des scripts manque de place, pour la deuxième fois (js/amiga.c, serrer) : avant que scripts_message lui réponde. */
static void place_faire(struct Navigateur *n, const struct Message *m)
{
    const struct BesoinJs *b = &n->scripts->js.besoin;
    if (m == &b->msg && b->genre == BESOIN_MEMOIRE && b->adresse[0] && !n->scripts->perime) page_figer(n);
}

static void lien_rechoisir(struct Navigateur *n)         /* l'élément choisi au clavier le reste */
{
    unsigned l;
    if (!n->choisi_voulu || !n->dispositions) return;
    for (l = 1; l <= n->moteur->d.nb_liens; l++)
        if (script_de_lien(n, l) == n->choisi_voulu) {
            n->vue.lien_choisi = l;
            vue_montrer_lien(&n->vue, n->page, l);
            break;
        }
    n->choisi_voulu = 0;
}

static void page_vider(struct Navigateur *n)             /* une page neuve, à la place de celle qu'on lit */
{
    page_fermer(n->page);
    vue_lettres_oublier(&n->vue);
    page_ouvrir(n->page, &n->gabarit, allouer, liberer, NULL, BUDGET_PAGE);
    page_css(n->page, &n->css, 0);
    n->refaite = 1;
    moteur_commencer(n);
    n->refaite = 0;
    n->vue.lien_choisi = 0;
    n->sel_ligne = 0;
    page_type(n->page, "text/html; charset=utf-8");
}

/* La page telle que ses scripts la laissent, à la place de celle qu'on lit, au même endroit. Ses morceaux sont rendus dès qu'ils sont lus ; dans une mémoire empruntée, une
   fois tous lus. 0 : la mémoire a manqué, ils sont tous là, à relire quand ses scripts auront rendu la leur. */
static int page_refaire(struct Navigateur *n, struct MorceauJs **html)
{
    struct MorceauJs *m;
    int repere;
    if (!n->refaire.ratee) {
        n->refaire.y = n->vue.defilement;
        n->refaire.x = n->vue.decalage;
        n->refaire.repere = (UBYTE)(n->refaire.y > 0 && moteur_repere(n->moteur, (int)n->refaire.y, &n->refaire.lu));
        if (n->vue.lien_choisi) n->choisi_voulu = script_de_lien(n, n->vue.lien_choisi);
        valeurs_garder(n);
        n->refaire.repris = n->champ_repris;
    }
    n->refaire.ratee = 0;
    page_vider(n);
    if (n->scripts->prete) for (m = *html; m && !n->moteur->arbre.plein; m = m->suivant) page_lire(n->page, m->t, m->n);
    else while ((m = *html)) {
        page_lire(n->page, m->t, m->n);
        *html = m->suivant;
        scripts_morceau_rendre(n->scripts, m);
    }
    page_terminer(n->page);
    if (n->scripts->prete && (n->moteur->arbre.plein || n->moteur->doc.epuisee)) {
        noter_instant(n, "ratee", AvailMem(MEMF_FAST | MEMF_LARGEST) >> 10);
        page_vider(n);
        n->refaire.ratee = 1;
        return 0;
    }
    while ((m = *html)) {
        *html = m->suivant;
        scripts_morceau_rendre(n->scripts, m);
    }
    if (n->scripts->prete) pile_prendre(n, 0);           /* avant que ses feuilles ne prennent les grands trous ; déjà là, d'ordinaire */
    n->vue.defilement = n->refaire.y;
    n->vue.decalage = n->refaire.x;
    n->a_disposer = 1;
    horizon_avancer(n);
    if (n->refaire.repere && n->dispositions && (repere = moteur_retrouver(n->moteur, &n->refaire.lu)) >= 0 && repere != n->vue.defilement) vue_aller(&n->vue, n->page, repere);
    valeurs_rendre(n);
    if (n->valeurs && n->refaire.repris && n->refaire.repris <= page_nb_champs(n->page)) champ_editer(n, n->refaire.repris - 1);
    valeurs_oublier(n);
    lien_rechoisir(n);
    if (page_titre(n->page)[0]) vue_titre(&n->vue, page_titre(n->page));
    return 1;
}

/* Pour les essais : des Kio, puis la mémoire Fast libre et le plus grand bloc. */
static void noter_memoire(struct Navigateur *n, const char *quoi, ULONG a, ULONG b, ULONG c, ULONG d, ULONG e, ULONG f, ULONG g)
{
    ULONG v[9] = {a, b, c, d, e, f, g, AvailMem(MEMF_FAST), AvailMem(MEMF_FAST | MEMF_LARGEST)};
    char ligne[160];
    int k;
    ligne[0] = 0;
    ajouter(ligne, sizeof(ligne), "memoire ");
    ajouter(ligne, sizeof(ligne), quoi);
    for (k = 0; k < 9; k++) ajouter(ligne, sizeof(ligne), " "), ajouter_nombre(ligne, sizeof(ligne), v[k] >> 10);
    ajouter(ligne, sizeof(ligne), "\n");
    noter(n, ligne);
}
static void memoire_page(struct Navigateur *n, const char *quoi)   /* document, styles, boîtes, liste, fichiers, images, page */
{
    if (n->sortie && n->res) noter_instant(n, "reseau", n->res->demandes - n->res->du_depot), noter_instant(n, "disque", n->res->du_depot), noter_instant(n, "debit", n->res->depot.debit), noter_instant(n, "depot", n->res->depot.total), noter_instant(n, "manques", n->res->manques);
    if (n->sortie && n->res) noter_memoire(n, quoi, n->moteur->doc.pris, n->moteur->styles.pris, n->moteur->boites.pris, n->moteur->liste.pris, n->res->octets, n->cache.total, n->page->reserve.pris);
}

static void etat_page(struct Navigateur *n);
static void geste_perdu(struct ScriptsPage *s)           /* le dernier : la page est restée comme avant lui */
{
    int k = longueur(s->gestes);
    for (k -= k > 0; k && s->gestes[k - 1] != '\n'; k--) {}
    s->gestes[k] = 0;
    s->perdu = 1;
}

/* Un ordre du programme des scripts est fini. */
static void scripts_finis(struct Navigateur *n)
{
    struct ScriptsPage *s = n->scripts;
    struct OrdreJs *o = &s->js.ordre;
    if (n->sortie) {                                     /* essais : « ordre genre rendu lettres ms mesures ms_mesures erreurs memoire » */
        char ligne[160];
        ligne[0] = 0;
        ajouter(ligne, sizeof(ligne), o->rendu < 0 ? "ordre - " : "ordre ");
        ajouter_nombre(ligne, sizeof(ligne), o->genre);
        ajouter(ligne, sizeof(ligne), " ");
        ajouter_nombre(ligne, sizeof(ligne), o->lettres);
        ajouter(ligne, sizeof(ligne), " lettres, ");
        ajouter_nombre(ligne, sizeof(ligne), o->ms);
        ajouter(ligne, sizeof(ligne), " ms, ");
        ajouter_nombre(ligne, sizeof(ligne), (ULONG)o->nb_mesures);
        ajouter(ligne, sizeof(ligne), " mesures en ");
        ajouter_nombre(ligne, sizeof(ligne), o->ms_mesures);
        ajouter(ligne, sizeof(ligne), " ms, ");
        ajouter_nombre(ligne, sizeof(ligne), (ULONG)o->erreurs);
        ajouter(ligne, sizeof(ligne), " erreurs, ");
        ajouter_nombre(ligne, sizeof(ligne), o->prise >> 10);
        ajouter(ligne, sizeof(ligne), " Kio\n");
        noter(n, ligne);
        noter_memoire(n, "scripts", o->tenue, o->tenue_max, o->feuilles, o->prise, o->ms_compile << 10, o->refus, o->allegees << 10);
    }
    if (o->genre == ORDRE_PAGE) {
        /* Le filet : une page qui perd trop de ce qu'elle montrait reste comme elle était ; ses clics aussi. */
        s->la = o->rendu > 0 && o->sortie && o->manques < SCRIPTS_MANQUES && scripts_acceptable(n->lettres, o->lettres, n->texte, o->texte);
        if (!s->la) {
            noter_instant(n, "refus", o->lettres);
            if (o->gestes) geste_perdu(s), etat_page(n), vue_etat(&n->vue, n->etat);
            scripts_refuser(s);
            return;
        }
        if (o->gestes) etat_page(n), vue_etat(&n->vue, n->etat);
        if (o->largeur != n->gabarit.largeur) scripts_ordre(s, ORDRE_TAILLE, (LONG)n->vue.largeur << 16 | n->vue.page_hauteur, "");   /* changée entre-temps */
    }
    if (o->aller && (o->aller[0] == 'g' || o->aller[0] == 'p')) {   /* « get ADRESSE », « post ADRESSE\nCORPS » */
        char a[ADRESSE];
        const char *t = o->aller + (o->aller[0] == 'g' ? 4 : 5);
        struct Url u;
        int bon, k;
        for (k = 0; *t && *t != '\n' && k < ADRESSE - 1; k++) a[k] = *t++;
        a[k] = 0;
        bon = url_resoudre(&n->url, a, &u) == URL_OK;
        if (bon && o->aller[0] == 'p') bon = envoi_preparer(n, &u, *t == '\n' ? t + 1 : t, longueur(*t == '\n' ? t + 1 : t));
        scripts_rendre(s);
        if (bon) naviguer(n, &u);
        return;
    }
    if (AvailMem(MEMF_FAST) < 32UL * MIO) res_serrer(n->res, n->res->juste && AvailMem(MEMF_FAST) < 14UL * MIO);
    else if (n->res->juste) res_serrer(n->res, 0);
    if (o->rendu > 0 && o->sortie) {
        memoire_page(n, "avant");
        if (o->seule || (n->moteur->figee && AvailMem(MEMF_FAST) < n->prix + n->prix / 4 + PLACE_FEUILLES)) {   /* pas de place pour eux et pour la page : elle se montre sans eux */
            n->besoin = o->page;
            if (o->seule || !page_empruntera(n, n->moteur->doc.pris + n->moteur->liste.pris, o->sortie_n)) {
                noter_instant(n, o->seule ? "seule" : "conge", AvailMem(MEMF_FAST) >> 10);
                scripts_congedier(s, 0);
                return;
            }
        }
        s->conge = 0;                                    /* la place est revenue : ils restent */
        if (!page_refaire(n, &o->sortie)) {
            scripts_congedier(s, 1);
            return;
        }
        memoire_page(n, "refaite");
        noter_instant(n, "refaite", o->sortie_n);
    }
    scripts_rendre(s);
}

/* La valeur tapée dans ce champ, pour les scripts qui l'écoutent. */
static void champ_dire(struct Navigateur *n, int k)
{
    const struct Champ *c = page_champ_lu(n->page, k);
    LONG numero = n->scripts && n->scripts->la ? moteur_champ_script(n->moteur, k) : 0;
    if (c && numero) scripts_ordre(n->scripts, ORDRE_VALEUR, numero, c->valeur);
}

/* Le bout de page interne écrit dans n->html, lu ; la suite peut s'y écrire. */
static void morceau(struct Navigateur *n)
{
    page_lire(n->page, (const unsigned char *)n->html, (unsigned long)longueur(n->html));
    n->html[0] = 0;
}

static void page_finir(struct Navigateur *n)
{
    morceau(n);
    page_terminer(n->page);
    if (n->page->moteur) horizon_disposer(n, 0);
    else vue_dessiner(&n->vue, n->page);
    vue_titre(&n->vue, page_titre(n->page));
}

static void page_interne(struct Navigateur *n)
{
    nouvelle_page(n);
    page_finir(n);
}

/* Les liens d'une liste ; retirer : le début de l'adresse qui retire une entrée, NULL sans. */
static void liens_liste(struct Navigateur *n, const struct Liste *l, const char *retirer, int max)
{
    char adresse[LISTE_ADRESSE], titre[LISTE_TITRE + 1];
    int ou = 0, rang;
    for (rang = 0; rang < max && liste_suivante(l, &ou, adresse, sizeof(adresse), titre, sizeof(titre)); rang++) {
        ajouter(n->html, sizeof(n->html), "<p><a href=\"");
        ajouter_echappe(n->html, sizeof(n->html), adresse);
        ajouter(n->html, sizeof(n->html), "\">");
        adresse[80] = 0;
        ajouter_echappe(n->html, sizeof(n->html), titre[0] ? titre : adresse);
        ajouter(n->html, sizeof(n->html), "</a>");
        morceau(n);
        if (!retirer) continue;
        ajouter(n->html, sizeof(n->html), "<br><small>");
        ajouter_echappe(n->html, sizeof(n->html), adresse);
        ajouter(n->html, sizeof(n->html), " &nbsp; <a href=\"");
        ajouter(n->html, sizeof(n->html), retirer);
        ajouter_nombre(n->html, sizeof(n->html), (ULONG)rang);
        ajouter(n->html, sizeof(n->html), "\">");
        ajouter_echappe(n->html, sizeof(n->html), TEXTE(RETIRER));
        ajouter(n->html, sizeof(n->html), "</a></small>");
        morceau(n);
    }
}

static void accueil(struct Navigateur *n)
{
    nouvelle_page(n);
    n->html[0] = 0;
    /* Les textes du programme sont en Latin-1 (catalogue, ou anglais compilé en ISO-8859-1). */
    ajouter(n->html, sizeof(n->html), "<meta charset=iso-8859-1><title>Caravelle</title><h1>Caravelle</h1><p>");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(ACCUEIL));
    ajouter(n->html, sizeof(n->html), "</p><form action=/><p><input name=q size=48> <button>");   /* S162 : envoyé par soumettre */
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(CHERCHER));
    ajouter(n->html, sizeof(n->html), "</button></p></form>");
    if (n->signets.nb) {
        ajouter(n->html, sizeof(n->html), "<h2><a href=\"about:signets\">");
        ajouter_echappe(n->html, sizeof(n->html), TEXTE(SIGNETS));
        ajouter(n->html, sizeof(n->html), "</a></h2>");
        liens_liste(n, &n->signets, NULL, 12);
    }
    ajouter(n->html, sizeof(n->html), "<p>");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(AIDE));
    ajouter(n->html, sizeof(n->html), "</p><p>");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(AIDE_TOUCHES));
    ajouter(n->html, sizeof(n->html), "</p><p><a href=\"file:///\">");   /* S167 */
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(DISQUES));
    ajouter(n->html, sizeof(n->html), "</a></p><p>");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(AIDE_DISQUE));
    ajouter(n->html, sizeof(n->html), "</p><p><a href=\"about:reglages\">");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(REGLAGES));
    ajouter(n->html, sizeof(n->html), "</a></p><p><a href=\"about:\">");   /* S168 */
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(A_PROPOS));
    ajouter(n->html, sizeof(n->html), "</a></p>");
    n->a_url = 0;
    page_finir(n);
    vue_securite(&n->vue, 0);
    etat(n, TEXTE(PRET));
}

/* --- la page « À propos de cette machine » (S168) --- */

static void attendre_fin(struct Navigateur *n);
static void refresh_annuler(struct Navigateur *n);
static void empiler(struct Navigateur *n, struct Pile *p);
static void listes_sauver(struct Navigateur *n, int force);
static void cookies_sauver(struct Navigateur *n, int quitter);

static int est_a_propos(const char *t)                   /* « about: », et ce qui suit */
{
    static const char mot[] = "about:";
    int k;
    while (*t == ' ') t++;
    for (k = 0; mot[k]; k++) if ((t[k] | 32) != (mot[k] | 32)) return 0;
    return 1;
}

/* Ce qui suit « about: » commence par ce mot : son rang après lui, sinon 0. */
static int demande(const char *t, const char *mot)
{
    int k;
    for (k = 0; mot[k]; k++) if ((t[k] | 32) != (mot[k] | 32)) return 0;
    return k;
}

/* Une action sur ce que Caravelle garde (« about:signets-retirer-3 ») : à taper, ou dans une page interne, jamais depuis une autre page. */
static int est_action(const char *t)
{
    while (*t) if (*t++ == '-') return 1;
    return 0;
}

/* Les signets ou l'historique, d'abord changés si l'adresse le demande. */
static void page_liste(struct Navigateur *n, struct Liste *l, const char *t)
{
    int histoire = l == &n->historique, k;
    LONG y = 0;
    if ((k = demande(t, "-retirer-"))) {
        LONG rang = -1;
        if (StrToLong((CONST_STRPTR)t + k, &rang) > 0) liste_retirer(l, (int)rang);
        if (!n->a_url) y = n->vue.defilement;            /* la page reste où elle était */
    } else if (histoire && demande(t, "-vider")) liste_vider(l);
    listes_sauver(n, 1);
    nouvelle_page(n);
    n->html[0] = 0;
    ajouter(n->html, sizeof(n->html), "<meta charset=iso-8859-1><title>");
    ajouter_echappe(n->html, sizeof(n->html), histoire ? TEXTE(HISTORIQUE) : TEXTE(SIGNETS));
    ajouter(n->html, sizeof(n->html), "</title><h1>");
    ajouter_echappe(n->html, sizeof(n->html), histoire ? TEXTE(HISTORIQUE) : TEXTE(SIGNETS));
    ajouter(n->html, sizeof(n->html), "</h1>");
    if (!l->nb) {
        ajouter(n->html, sizeof(n->html), "<p>");
        ajouter_echappe(n->html, sizeof(n->html), histoire ? TEXTE(HISTORIQUE_VIDE) : TEXTE(SIGNETS_VIDE));
        ajouter(n->html, sizeof(n->html), "</p>");
    } else if (histoire) {
        ajouter(n->html, sizeof(n->html), "<p><a href=\"about:historique-vider\">");
        ajouter_echappe(n->html, sizeof(n->html), TEXTE(HISTORIQUE_VIDER));
        ajouter(n->html, sizeof(n->html), "</a></p>");
    }
    liens_liste(n, l, histoire ? "about:historique-retirer-" : "about:signets-retirer-", l->nb);
    n->a_url = 0;
    page_finir(n);
    vue_securite(&n->vue, 0);
    adresse_montrer(n, histoire ? "about:historique" : "about:signets");
    etat(n, TEXTE(PRET));
    if (y) vue_aller(&n->vue, n->page, y);
}

/* Les réglages : des variables d'environnement, écrites aussi dans ENVARC:. Un choix est un lien « about:reglages-<réglage>-<choix> ». */
#define DUCKDUCKGO "https://lite.duckduckgo.com/lite/?q=%s"
#define REGLAGE_CHOIX 4
#define DIT(cle) MSG_##cle, MSG_##cle##_TEXTE

struct Reglage {
    const char *variable;
    LONG titre;
    const char *defaut;
    int plus_tard;                                       /* lu au démarrage seulement */
    struct { const char *valeur; LONG texte; const char *nom; } choix[REGLAGE_CHOIX];   /* le premier : sans la variable */
};

enum { REGLAGE_DE_RECHERCHE, REGLAGE_DES_SCRIPTS, REGLAGE_DES_COOKIES, REGLAGE_DE_L_HISTORIQUE, REGLAGE_DU_CACHE, REGLAGES_NB };

static const struct Reglage reglages[REGLAGES_NB] = {
    {"CaravelleRecherche", DIT(REGLAGE_RECHERCHE), 0, {{DUCKDUCKGO, 0, "DuckDuckGo"}, {"http://frogfind.com/?q=%s", 0, "FrogFind"}, {"https://wiby.me/?q=%s", 0, "Wiby"}}},
    {"CaravelleScripts", DIT(REGLAGE_SCRIPTS), 1, {{"auto", DIT(REGLAGE_AUTO)}, {"1", DIT(REGLAGE_TOUJOURS)}, {"0", DIT(REGLAGE_JAMAIS)}}},
    {"CaravelleCookies", DIT(REGLAGE_COOKIES), 0, {{"1", DIT(REGLAGE_GARDER)}, {"0", DIT(REGLAGE_OUBLIER)}}},
    {"CaravelleHistorique", DIT(REGLAGE_HISTORIQUE), 0, {{"1", DIT(REGLAGE_GARDER)}, {"0", DIT(REGLAGE_RIEN)}}},
    {"CaravelleCache", DIT(REGLAGE_CACHE), 1, {{"20", 0, "20 MiB"}, {"100", 0, "100 MiB"}, {"5", 0, "5 MiB"}, {"0", DIT(REGLAGE_AUCUN)}}},
};

static void lien_reglage(struct Navigateur *n, const char *ou, const char *quoi)
{
    ajouter(n->html, sizeof(n->html), "<a href=\"about:");
    ajouter(n->html, sizeof(n->html), ou);
    ajouter(n->html, sizeof(n->html), "\">");
    ajouter_echappe(n->html, sizeof(n->html), quoi);
    ajouter(n->html, sizeof(n->html), "</a>");
}

/* Le choix de cette variable : son rang, REGLAGE_CHOIX pour une valeur écrite à la main. */
static int reglage_lire(const struct Reglage *r)
{
    char valeur[256];
    int c;
    if (GetVar((CONST_STRPTR)r->variable, (STRPTR)valeur, sizeof(valeur), 0) <= 0) return 0;
    for (c = 0; c < REGLAGE_CHOIX && r->choix[c].valeur; c++) if (memes(valeur, r->choix[c].valeur)) return c;
    return REGLAGE_CHOIX;
}

/* Écrit, et appliqué tout de suite quand c'est possible. */
static int reglage_changer(struct Navigateur *n, int rang, int c)
{
    const struct Reglage *r = &reglages[rang];
    const char *valeur = r->choix[c].valeur;
    if (!SetVar((CONST_STRPTR)r->variable, (CONST_STRPTR)valeur, longueur(valeur), GVF_GLOBAL_ONLY | GVF_SAVE_VAR)) return 0;
    if (rang == REGLAGE_DES_COOKIES) {
        n->cookies_disque = !c;
        if (c) carnet_ecrire(CARNET_COOKIES, "", 0);       /* « oublier » : ce qui était écrit aussi */
        else n->cookies.change = 1;
    } else if (rang == REGLAGE_DE_L_HISTORIQUE) {
        n->historique_disque = !c;
        if (c) {
            liste_vider(&n->historique);
            listes_sauver(n, 1);
        }
    }
    return 1;
}

static void page_reglages(struct Navigateur *n, const char *t)
{
    const char *dit = TEXTE(PRET);
    int rang, c;
    LONG y = n->a_url ? 0 : n->vue.defilement;
    if (demande(t, "-cookies")) {
        cookies_ouvrir(&n->cookies);
        n->cookies.change = 1;
        cookies_sauver(n, 1);
        dit = TEXTE(COOKIES_EFFACES);
    } else if (demande(t, "-historique")) {
        liste_vider(&n->historique);
        listes_sauver(n, 1);
    } else if (demande(t, "-cache") && n->res) depot_vider(&n->res->depot);
    else if (t[0] == '-' && t[1] >= '0' && t[1] < '0' + REGLAGES_NB && t[2] == '-' && t[3] >= '0' && t[3] < '0' + REGLAGE_CHOIX) {
        rang = t[1] - '0';
        c = t[3] - '0';
        if (reglages[rang].choix[c].valeur)
            dit = !reglage_changer(n, rang, c) ? TEXTE(REGLAGE_ECHEC) : reglages[rang].plus_tard ? TEXTE(REGLAGE_PLUS_TARD) : dit;
    }
    nouvelle_page(n);
    n->html[0] = 0;
    ajouter(n->html, sizeof(n->html), "<meta charset=iso-8859-1><title>");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(REGLAGES));
    ajouter(n->html, sizeof(n->html), "</title><h1>");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(REGLAGES));
    ajouter(n->html, sizeof(n->html), "</h1>");
    for (rang = 0; rang < REGLAGES_NB; rang++) {
        const struct Reglage *r = &reglages[rang];
        int pris = reglage_lire(r);
        ajouter(n->html, sizeof(n->html), "<p>");
        ajouter_echappe(n->html, sizeof(n->html), texte(r->titre, r->defaut));
        ajouter(n->html, sizeof(n->html), "<br>");
        for (c = 0; c < REGLAGE_CHOIX && r->choix[c].valeur; c++) {
            const char *nom = r->choix[c].texte ? texte(r->choix[c].texte, r->choix[c].nom) : r->choix[c].nom;
            char ou[] = "reglages-0-0";
            ou[9] = (char)('0' + rang);
            ou[11] = (char)('0' + c);
            if (c) ajouter(n->html, sizeof(n->html), " &nbsp;|&nbsp; ");
            if (c == pris) {
                ajouter(n->html, sizeof(n->html), "<b>");
                ajouter_echappe(n->html, sizeof(n->html), nom);
                ajouter(n->html, sizeof(n->html), "</b>");
            } else lien_reglage(n, ou, nom);
        }
        if (pris == REGLAGE_CHOIX) {
            ajouter(n->html, sizeof(n->html), " &nbsp;|&nbsp; <b>");
            ajouter_echappe(n->html, sizeof(n->html), TEXTE(REGLAGE_AUTRE));
            ajouter(n->html, sizeof(n->html), "</b>");
        }
        ajouter(n->html, sizeof(n->html), "</p>");
    }
    ajouter(n->html, sizeof(n->html), "<hr><p>");
    lien_reglage(n, "reglages-cookies", TEXTE(COOKIES_VIDER));
    ajouter(n->html, sizeof(n->html), "<br>");
    lien_reglage(n, "reglages-historique", TEXTE(HISTORIQUE_VIDER));
    if (n->res && n->res->depot.limite) {
        ajouter(n->html, sizeof(n->html), "<br>");
        lien_reglage(n, "reglages-cache", TEXTE(CACHE_VIDER));
    }
    ajouter(n->html, sizeof(n->html), "</p>");
    n->a_url = 0;
    page_finir(n);
    vue_securite(&n->vue, 0);
    adresse_montrer(n, "about:reglages");
    etat(n, dit);
    if (y) vue_aller(&n->vue, n->page, y);
}

static const char *rendu(const struct Navigateur *n)
{
    if (n->page->moteur) return TEXTE(RENDU_FIDELE);
    if (n->vue.rvb) return n->gabarit.lisse ? TEXTE(RENDU_MEMOIRE) : TEXTE(RENDU_POLICES);
    return rvb_raison() == RVB_PLANS ? TEXTE(RENDU_PLANS) : rvb_raison() == RVB_MEMOIRE ? TEXTE(RENDU_MEMOIRE) : TEXTE(RENDU_BIBLIOTHEQUE);
}

static void ligne_page(void *ctx, const char *nom, const char *valeur)
{
    struct Navigateur *n = ctx;
    ajouter(n->html, sizeof(n->html), "<tr><td><b>");
    ajouter_echappe(n->html, sizeof(n->html), nom);
    ajouter(n->html, sizeof(n->html), "</b></td><td>");
    ajouter_echappe(n->html, sizeof(n->html), valeur);
    ajouter(n->html, sizeof(n->html), "</td></tr>");
}

static void ligne_shell(void *ctx, const char *nom, const char *valeur)
{
    (void)ctx;
    PutStr((CONST_STRPTR)nom);
    PutStr((CONST_STRPTR)" : ");
    PutStr((CONST_STRPTR)valeur);
    PutStr((CONST_STRPTR)"\n");
}

static void decrire_machine(struct Navigateur *n, void (*ligne)(void *, const char *, const char *))
{
    struct Machine m = {0};
    m.fenetre = n->vue.fenetre;
    m.horloge = n->minuterie_ouverte ? n->minuterie->tr_node.io_Device : NULL;
    m.rendu = rendu(n);
    m.copier = n->vue.rvb ? vue_copier : NULL;
    m.copie = &n->vue;
    m.ligne = ligne;
    m.ctx = n;
    ligne(n, "Caravelle", CARAVELLE_VERSION);
    machine_decrire(&m);
}

static void a_propos(struct Navigateur *n, const char *t)
{
    const char *couleurs[3] = {TEXTE(ROUGE), TEXTE(VERT), TEXTE(BLEU)};
    static const char *const codes[3] = {"ff0000", "00ff00", "0000ff"};
    int k;
    attendre_fin(n);
    refresh_annuler(n);
    while (*t == ' ') t++;
    t += 6;
    if (n->res && demande(t, "vider")) depot_vider(&n->res->depot);   /* « about:vider » (S178) */
    if (n->a_url) {
        empiler(n, &n->histoire);
        n->suivantes.nb = 0;
    }
    if ((k = demande(t, "signets"))) { page_liste(n, &n->signets, t + k); return; }
    if ((k = demande(t, "reglages"))) { page_reglages(n, t + k); return; }
    if ((k = demande(t, "historique"))) { page_liste(n, &n->historique, t + k); return; }
    n->html[0] = 0;
    ajouter(n->html, sizeof(n->html), "<meta charset=iso-8859-1><title>");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(A_PROPOS));
    ajouter(n->html, sizeof(n->html), "</title><h1>");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(A_PROPOS));
    ajouter(n->html, sizeof(n->html), "</h1><table cellpadding=3>");
    decrire_machine(n, ligne_page);
    ajouter(n->html, sizeof(n->html), "</table><p><table cellpadding=8><tr>");
    for (k = 0; k < 3; k++) {
        ajouter(n->html, sizeof(n->html), "<td width=80 bgcolor=#");
        ajouter(n->html, sizeof(n->html), codes[k]);
        ajouter(n->html, sizeof(n->html), ">&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;</td><td>");
        ajouter_echappe(n->html, sizeof(n->html), couleurs[k]);
        ajouter(n->html, sizeof(n->html), "</td>");
    }
    ajouter(n->html, sizeof(n->html), "</tr></table><p>");
    if (n->res && n->res->depot.limite) {
        ajouter_echappe(n->html, sizeof(n->html), TEXTE(CACHE));
        ajouter(n->html, sizeof(n->html), ": ");
        ajouter_nombre(n->html, sizeof(n->html), (ULONG)n->res->depot.nb);
        ajouter(n->html, sizeof(n->html), " ");
        ajouter_echappe(n->html, sizeof(n->html), TEXTE(FICHIERS));
        ajouter(n->html, sizeof(n->html), ", ");
        ajouter_nombre(n->html, sizeof(n->html), n->res->depot.total >> 10);
        ajouter(n->html, sizeof(n->html), " / ");
        ajouter_nombre(n->html, sizeof(n->html), n->res->depot.limite >> 10);
        ajouter(n->html, sizeof(n->html), " KiB. <a href=\"about:vider\">");
        ajouter_echappe(n->html, sizeof(n->html), TEXTE(VIDER));
        ajouter(n->html, sizeof(n->html), "</a></p><p>");
    }
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(A_PROPOS_AIDE));
    ajouter(n->html, sizeof(n->html), "</p>");
    n->a_url = 0;
    page_interne(n);
    vue_securite(&n->vue, 0);
    adresse_montrer(n, "about:");
    etat(n, TEXTE(PRET));
}

static const char *raison(LONG statut)
{
    switch (statut) {
    case CHARGEUR_SANS_BIBLIOTHEQUE: return TEXTE(BIBLIOTHEQUE);
    case CHARGEUR_ABSENT: return TEXTE(ABSENT);
    case CHARGEUR_ILLISIBLE: return TEXTE(ILLISIBLE);
    case RH_MEMORY: return TEXTE(MEMOIRE);
    case RH_STACK: return TEXTE(RESEAU);
    case RH_DNS: return TEXTE(DNS);
    case RH_CONNECT: return TEXTE(CONNEXION_IMPOSSIBLE);
    case RH_IO: return TEXTE(LECTURE);
    case RH_PROTOCOL: return TEXTE(PROTOCOLE);
    case RH_LIMIT: return TEXTE(LIMITE);
    case RH_TLS: return TEXTE(TLS);
    default: return TEXTE(ERREUR_INCONNUE);
    }
}

static void page_erreur(struct Navigateur *n, const char *pourquoi)
{
    n->html[0] = 0;
    ajouter(n->html, sizeof(n->html), "<meta charset=iso-8859-1><title>");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(ERREUR));
    ajouter(n->html, sizeof(n->html), "</title><h1>");
    ajouter_echappe(n->html, sizeof(n->html), TEXTE(ERREUR));
    ajouter(n->html, sizeof(n->html), "</h1><p>");
    {
        char nom[URL_CHEMIN];
        int fichier = n->url.schema == SCHEMA_FICHIER && url_nom_fichier(n->url.chemin, nom, sizeof(nom)) > 0;
        ajouter_echappe(n->html, sizeof(n->html), fichier ? nom : n->url.hote);
    }
    ajouter(n->html, sizeof(n->html), "</p><p>");
    ajouter_echappe(n->html, sizeof(n->html), pourquoi);
    ajouter(n->html, sizeof(n->html), "</p>");
    page_interne(n);
    etat(n, pourquoi);
}

/* --- la sortie des essais --- */

struct Fichier {
    BPTR f;
    int n;
    char tampon[1024];
};

static void ecrire_fichier(void *ctx, const char *t, int n)
{
    struct Fichier *f = ctx;
    while (n > 0) {
        int k = (int)sizeof(f->tampon) - f->n;
        if (k > n) k = n;
        CopyMem((APTR)t, f->tampon + f->n, (ULONG)k);
        f->n += k;
        t += k;
        n -= k;
        if (f->n == (int)sizeof(f->tampon)) {
            Write(f->f, f->tampon, f->n);
            f->n = 0;
        }
    }
}

/* Après chaque chargement terminé : SORTIE pour le premier, puis SORTIE.2, SORTIE.3… (étape « Interface », essais). */
/* Pour les essais : SORTIE.vue (S77), la vue décrite pour peindre la page sur le PC comme ici ; suffixe .vue après
   chaque chargement, .fin.vue en quittant (les images ont pu changer d'état entre-temps). */
static void ecrire_vue(struct Navigateur *n, const char *suffixe)
{
    static struct Fichier f;
    char nom[256];
    nom[0] = 0;
    ajouter(nom, sizeof(nom), n->sortie);
    if (n->nb_sorties > 1) {
        ajouter(nom, sizeof(nom), ".");
        ajouter_nombre(nom, sizeof(nom), (ULONG)n->nb_sorties);
    }
    ajouter(nom, sizeof(nom), suffixe);
    f.f = Open((CONST_STRPTR)nom, MODE_NEWFILE);
    if (!f.f) return;
    f.n = 0;
    vue_decrire(&n->vue, n->page, ecrire_fichier, &f);
    if (f.n) Write(f.f, f.tampon, f.n);
    Close(f.f);
}

#ifdef CARAVELLE_MESURES
static void noter_mesures(struct Navigateur *n)
{
    static const char *const noms[M_NB] = {"lecture", "disposer", "peindre", "image", "avancer", "retour", "styles", "boites", "liste", "decoder", "ouvrir"};
    int k;
    for (k = 0; k < M_NB; k++) {
        char l[80];
        l[0] = 0;
        ajouter(l, sizeof(l), "mesure ");
        ajouter(l, sizeof(l), noms[k]);
        ajouter(l, sizeof(l), " ");
        ajouter_nombre(l, sizeof(l), mesures_temps[k] / 709);
        ajouter(l, sizeof(l), " ");
        ajouter_nombre(l, sizeof(l), mesures_fois[k]);
        ajouter(l, sizeof(l), "\n");
        noter(n, l);
    }
}
#endif

static void ecrire_sortie(struct Navigateur *n)
{
    static struct Fichier f;
    char nom[256];
    nom[0] = 0;
    ajouter(nom, sizeof(nom), n->sortie);
    if (++n->nb_sorties > 1) {
        ajouter(nom, sizeof(nom), ".");
        ajouter_nombre(nom, sizeof(nom), (ULONG)n->nb_sorties);
    }
    n->sortie_faite = 1;
    {                                                    /* dans les notes, « page N » : ce qui suit est à elle */
        char ligne[24];
        ligne[0] = 0;
        ajouter(ligne, sizeof(ligne), "page ");
        ajouter_nombre(ligne, sizeof(ligne), (ULONG)n->nb_sorties);
        ajouter(ligne, sizeof(ligne), "\n");
        noter(n, ligne);
#ifdef CARAVELLE_MESURES
        noter_mesures(n);
#endif
        notes_vider(n);
    }
    f.f = Open((CONST_STRPTR)nom, MODE_NEWFILE);
    if (!f.f) return;
    f.n = 0;
    page_decrire(n->page, ecrire_fichier, &f);
    if (f.n) Write(f.f, f.tampon, f.n);
    Close(f.f);
    ecrire_vue(n, ".vue");
}

/* --- le chargement --- */

static void attente_rendre(struct Navigateur *n);
static void feuilles_oublier(struct Navigateur *n);
static int horizon_recevoir(struct Navigateur *n, struct Message *m);

static void attendre_fin(struct Navigateur *n)
{
    attente_rendre(n);                                   /* RF1 : avant d'attendre le chargeur de la page */
    if (n->feuille_en_cours) chargeur_annuler(n->feuille_ch);
    if (n->fin_attendue) n->en_cours = 0;                /* sa fin est déjà arrivée */
    n->fin_attendue = 0;
    if (n->en_cours) chargeur_annuler(n->chargement);
    while (n->en_cours || n->feuille_en_cours) {
        struct Message *m;
        WaitPort(n->port);
        while ((m = GetMsg(n->port))) {
            if (m == &n->chargement->msg) n->en_cours = 0;
            else if (n->feuille_ch && m == &n->feuille_ch->msg) n->feuille_en_cours = 0;
            else if (n->scripts && scripts_message(n->scripts, n->res, m)) {   /* S173 : un ordre fini, alors que la page s'en va */
                if (!n->scripts->occupe) scripts_refuser(n->scripts);
            } else if (n->res && horizon_recevoir(n, m)) {}
            else ReplyMsg(m);
        }
    }
    feuilles_oublier(n);
}

/* RC2 : les chargeurs gardés sont arrêtés, leurs connexions fermées. Rien ne doit être en cours. */
static void chargeurs_terminer(struct Navigateur *n)
{
    int attendus = 0;
    if (n->chargement && chargeur_terminer(n->chargement, n->port)) attendus++;
    if (n->image_ch && chargeur_terminer(n->image_ch, n->port)) attendus++;
    if (n->feuille_ch && chargeur_terminer(n->feuille_ch, n->port)) attendus++;   /* RF1 */
    if (n->tele.c && chargeur_terminer(n->tele.c, n->port)) attendus++;
    while (attendus) {
        struct Message *m;
        WaitPort(n->port);
        while ((m = GetMsg(n->port))) {
            if (m == &n->chargement->msg || (n->tele.c && m == &n->tele.c->msg) || (n->image_ch && m == &n->image_ch->msg) ||
                (n->feuille_ch && m == &n->feuille_ch->msg))
                attendus--;
            else ReplyMsg(m);
        }
    }
}

/* --- la minuterie et le refresh (RC1) --- */

#ifdef CARAVELLE_MESURES
#include <proto/timer.h>
struct Device *TimerBase;
ULONG mesures_temps[M_NB], mesures_fois[M_NB];
ULONG mesure_debut(void)
{
    struct EClockVal e;
    if (!TimerBase) return 0;
    ReadEClock(&e);
    return e.ev_lo;
}
void mesure_fin(int quoi, ULONG debut)
{
    Forbid();
    mesures_temps[quoi] += mesure_debut() - debut;
    mesures_fois[quoi]++;
    Permit();
}
#endif

static void minuterie_ouvrir(struct Navigateur *n)
{
    n->port_minuterie = CreateMsgPort();
    if (n->port_minuterie)
        n->minuterie = (struct timerequest *)CreateIORequest(n->port_minuterie, sizeof(struct timerequest));
    if (n->minuterie && !OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_VBLANK, (struct IORequest *)n->minuterie, 0))
        n->minuterie_ouverte = 1;
#ifdef CARAVELLE_MESURES
    if (n->minuterie_ouverte) TimerBase = n->minuterie->tr_node.io_Device;
#endif
}

static void minuterie_arreter(struct Navigateur *n)
{
    if (!n->minuterie_en_cours) return;
    AbortIO((struct IORequest *)n->minuterie);
    WaitIO((struct IORequest *)n->minuterie);
    n->minuterie_en_cours = 0;
}

static void minuterie_fermer(struct Navigateur *n)
{
    minuterie_arreter(n);
    if (n->minuterie_ouverte) CloseDevice((struct IORequest *)n->minuterie);
    if (n->minuterie) DeleteIORequest((struct IORequest *)n->minuterie);
    if (n->port_minuterie) DeleteMsgPort(n->port_minuterie);
}

/* Le refresh prévu est oublié : une autre adresse, Échap. */
static void refresh_annuler(struct Navigateur *n)
{
    minuterie_arreter(n);
    n->refresh_prevu = 0;
}

/* Une demande HTTPS : les ancres (une fois), puis l'heure, refusée si l'horloge n'est pas à l'heure, puis la graine. Rend pourquoi c'est
   impossible, sinon NULL. */
static const char *https_preparer(struct Navigateur *n, struct Chargement *c, const struct Url *u)
{
    if (u->schema != SCHEMA_HTTPS) return NULL;
    if (!n->ancres.tableau && ancres_charger(&n->ancres, n->fichier_ancres) != ANCRES_OK) return TEXTE(ANCRES);
    c->utc = heure_unix();
    if (c->utc < 1735689600UL) return TEXTE(HORLOGE);    /* avant le 1er janvier 2025 : pas d'horloge sauvegardée */
    c->ancres = n->ancres.tableau;
    c->nb_ancres = n->ancres.nombre;
    alea_graine(c->graine);
    return NULL;
}

static void aller(struct Navigateur *n, const struct Url *u, int memoriser)
{
    const char *pourquoi;
    refresh_annuler(n);
    attendre_fin(n);
    if ((pourquoi = https_preparer(n, n->chargement, u))) {
        n->url = *u;
        page_erreur(n, pourquoi);
        return;
    }
    if (n->chargement->envoi) FreeVec(n->chargement->envoi);
    n->chargement->envoi = n->envoi_voulu;
    n->envoi_voulu = NULL;
    if (memoriser) empiler(n, &n->histoire);
    n->url = *u;
    n->a_url = 1;
    vue_securite(&n->vue, u->schema == SCHEMA_HTTPS);   /* le cadenas de la bande d'état (18/12) */
    if (!n->redirections && !n->refreshs) DateStamp(&n->page_depuis);   /* essais : depuis la demande (RF1) */
    vue_progres(&n->vue, 0, 0);
    nouvelle_page(n);
    souvenir_rappeler(n);                                /* S60 */
    char adresse[ADRESSE];
    if (url_ecrire(u, adresse, ADRESSE) <= 0) adresse[0] = 0;
    vue_titre(&n->vue, adresse);
    adresse_montrer(n, adresse);
    n->etat[0] = 0;
    if (u->schema == SCHEMA_FICHIER) {
        ajouter(n->etat, sizeof(n->etat), TEXTE(CHARGEMENT));
    } else {
        ajouter(n->etat, sizeof(n->etat), TEXTE(CONNEXION));
        ajouter(n->etat, sizeof(n->etat), " ");
        ajouter(n->etat, sizeof(n->etat), u->hote);
    }
    ajouter(n->etat, sizeof(n->etat), "...");
    vue_etat(&n->vue, n->etat);
    if (chargeur_lancer(n->chargement, n->port, u)) n->en_cours = 1;
    else etat(n, TEXTE(MEMOIRE));
}

/* La barre d'état d'une page arrivée : terminé ou arrêté, code HTTP, taille, lignes, mémoire. */
static void etat_page(struct Navigateur *n)
{
    struct Chargement *c = n->chargement;
    n->etat[0] = 0;
    ajouter(n->etat, sizeof(n->etat), c->annuler ? TEXTE(ARRETE) : TEXTE(TERMINE));
    ajouter(n->etat, sizeof(n->etat), " - ");
    if (c->schema != SCHEMA_FICHIER) {
        ajouter(n->etat, sizeof(n->etat), TEXTE(CODE_HTTP));
        ajouter(n->etat, sizeof(n->etat), " ");
        ajouter_nombre(n->etat, sizeof(n->etat), (ULONG)c->statut);
        ajouter(n->etat, sizeof(n->etat), " - ");
    }
    ajouter_nombre(n->etat, sizeof(n->etat), (c->octets + 1023) / 1024);
    ajouter(n->etat, sizeof(n->etat), " ");
    ajouter(n->etat, sizeof(n->etat), TEXTE(KIO));
    ajouter(n->etat, sizeof(n->etat), " - ");
    if (!n->page->moteur) {                              /* S160 : le moteur d'Horizon n'a pas de lignes */
        ajouter_nombre(n->etat, sizeof(n->etat), page_nb_lignes(n->page));
        ajouter(n->etat, sizeof(n->etat), " ");
        ajouter(n->etat, sizeof(n->etat), TEXTE(LIGNES));
        ajouter(n->etat, sizeof(n->etat), " - ");
    }
    ajouter_nombre(n->etat, sizeof(n->etat), page_memoire(n->page) / 1024);
    ajouter(n->etat, sizeof(n->etat), " ");
    ajouter(n->etat, sizeof(n->etat), TEXTE(KIO_MEMOIRE));
    if (c->erreur_lecture) {
        ajouter(n->etat, sizeof(n->etat), " - ");
        ajouter(n->etat, sizeof(n->etat), TEXTE(LECTURE));
    }
    if (page_tronquee(n->page)) {
        ajouter(n->etat, sizeof(n->etat), " - ");
        ajouter(n->etat, sizeof(n->etat), TEXTE(TRONQUEE));
    }
    if (n->scripts && n->scripts->perdu) {
        ajouter(n->etat, sizeof(n->etat), " - ");
        ajouter(n->etat, sizeof(n->etat), TEXTE(GESTE_PERDU));
    }
}

/* Les images de la page : celles du cache, puis les petites ; la touche I pour les grandes. */
static void images_page(struct Navigateur *n)
{
    n->etat_sans_touche = 0;
    if (images_preparer(n)) {                          /* des grandes images attendent la touche I */
        if (n->toutes_images || n->touche_images) {    /* IMAGES : les grandes aussi, sans la touche (RC2) */
            images_demander(n, 1);
            return;
        }
        if (!n->images_sur_touche) {
            images_voir(n);
            return;
        }
        n->etat_sans_touche = longueur(n->etat);
        ajouter(n->etat, sizeof(n->etat), " - ");
        ajouter(n->etat, sizeof(n->etat), TEXTE(IMAGES_TOUCHE));
        if (!n->image_en_cours) vue_etat(&n->vue, n->etat);
    }
}

/* --- les images sans taille (S47) : la page gardée, leurs tailles, la relecture --- */

/* La page peut être relue : par son journal (S64), même quand la copie de ses octets a été perdue (plus de SOURCE_MAX
   octets ; RC7 : canalplus.com, 1,5 Mo), sinon par cette copie (S47). */
static int relecture_possible(const struct Navigateur *n)
{
    return n->journal_pret || (!n->source_perdue && n->source);
}

/* Une relecture est en cours (S49), de la copie ou du journal (S64). */
static int relecture_en_cours(const struct Navigateur *n)
{
    return n->relecture || n->rejeu;
}

/* RF83 : plus de relecture à faire, sauf celle d'un bouton ☰ : le journal reste avec la page. */
static void relecture_oublier(struct Navigateur *n);

static void relecture_lacher(struct Navigateur *n)
{
    if (page_boutons_menu(n->page) && n->journal_pret) source_liberer(n);
    else relecture_oublier(n);
}

/* Plus de relecture à faire : la copie et le journal rendus. */
static void relecture_oublier(struct Navigateur *n)
{
    source_liberer(n);
    journal_vider(&n->journal);
    n->journal_pret = 0;
}

static void source_liberer(struct Navigateur *n)
{
    while (n->source) {
        struct BlocSource *b = n->source->suivant;
        FreeVec(n->source);
        n->source = b;
    }
    n->source_fin = NULL;
    n->source_octets = 0;
}

/* Garde k octets de la page lue ; au-delà de SOURCE_MAX, ou sans mémoire, la copie est perdue (pas de relecture). */
static void source_garder(struct Navigateur *n, const UBYTE *o, ULONG k)
{
    if (n->source_perdue) return;
    if (n->source_octets + k > SOURCE_MAX) {
        source_liberer(n);
        n->source_perdue = 1;
        return;
    }
    while (k) {
        struct BlocSource *b = n->source_fin;
        ULONG m;
        if (!b || b->n == SOURCE_BLOC) {
            b = (struct BlocSource *)AllocVec(sizeof(struct BlocSource), MEMF_ANY);
            if (!b) {
                source_liberer(n);
                n->source_perdue = 1;
                return;
            }
            b->suivant = NULL;
            b->n = 0;
            if (n->source_fin) n->source_fin->suivant = b;
            else n->source = b;
            n->source_fin = b;
        }
        m = SOURCE_BLOC - b->n < k ? SOURCE_BLOC - b->n : k;
        CopyMem((APTR)o, b->octets + b->n, m);
        b->n += m;
        o += m;
        k -= m;
        n->source_octets += m;
    }
}

/* La fonction des tailles donnée à la page relue : celles apprises. */
static int taille_connue(void *ctx, const char *src, int *largeur, int *hauteur)
{
    struct Navigateur *n = (struct Navigateur *)ctx;
    unsigned i;
    ULONG e = page_empreinte(src);
    for (i = 0; i < n->nb_tailles; i++)
        if (n->tailles[i].empreinte == e && n->tailles[i].largeur > 0 && memes(n->tailles[i].src, src)) {
            *largeur = n->tailles[i].largeur;
            *hauteur = n->tailles[i].hauteur;
            return 1;
        }
    return 0;
}

/* Ce qui a été tapé dans les champs, gardé d'une mise en forme à l'autre (RC7) : la seconde relecture peut venir quand
   on écrit déjà. */
static void valeurs_oublier(struct Navigateur *n)
{
    if (n->valeurs) FreeVec(n->valeurs);
    n->valeurs = NULL;
    n->valeurs_taille = 0;
    n->champ_repris = 0;
}

/* La place d'un champ dans les valeurs gardées : ce qui est coché, l'option prise, puis le texte (celui d'une option vient de la page). */
static ULONG valeur_place(const struct Champ *c) { return 3 + (c->genre == CHAMP_CHOIX ? 0 : (ULONG)c->max + 1); }

static void valeurs_garder(struct Navigateur *n)
{
    int k, i, nb = page_nb_champs(n->page), repris = n->champ_edite;
    ULONG taille = 0;
    char *d;
    valeurs_oublier(n);
    champ_quitter(n);
    for (k = 0; k < nb; k++) taille += valeur_place(page_champ(n->page, k));
    if (!taille || !(n->valeurs = (char *)AllocVec(taille, MEMF_ANY))) return;
    n->valeurs_taille = taille;
    n->champ_repris = repris;
    for (d = n->valeurs, k = 0; k < nb; k++) {
        const struct Champ *c = page_champ(n->page, k);
        *d++ = (char)c->coche;
        *d++ = (char)(c->choix >> 8);
        *d++ = (char)c->choix;
        for (i = 0; c->genre != CHAMP_CHOIX && i <= c->max; i++) *d++ = c->valeur[i];
    }
}

static void valeurs_rendre(struct Navigateur *n)
{
    int k, i, nb = page_nb_champs(n->page);
    ULONG taille = 0;
    const char *d = n->valeurs;
    for (k = 0; k < nb; k++) taille += valeur_place(page_champ(n->page, k));
    if (!d || taille != n->valeurs_taille) return;       /* les mêmes champs : la même page */
    for (k = 0; k < nb; k++) {
        struct Champ *c = page_champ(n->page, k);
        if (!n->page->moteur || !moteur_champ_script(n->moteur, k)) {   /* sinon son script l'a su, et la page le dit */
            c->coche = (unsigned char)d[0];
            if (n->page->moteur && c->genre == CHAMP_CHOIX) moteur_choisir(n->moteur, k, (short)((UBYTE)d[1] << 8 | (UBYTE)d[2]));
        }
        d += 3;
        for (i = 0; c->genre != CHAMP_CHOIX && i <= c->max; i++) c->valeur[i] = *d++;
    }
}

/* Pour les essais : les 1/50 s passés depuis d. */
static ULONG ticks_depuis(const struct DateStamp *d)
{
    struct DateStamp a;
    LONG t;
    DateStamp(&a);
    t = (a.ds_Days - d->ds_Days) * 24L * 60L * 60L * 50L + (a.ds_Minute - d->ds_Minute) * 60L * 50L +
        (a.ds_Tick - d->ds_Tick);
    return (ULONG)(t < 0 ? 0 : t);
}

/* La fin de la relecture : la position recalée, la vue redessinée, l'état et la description refaits, puis les
   images. */
static void relecture_finir(struct Navigateur *n)
{
    int repris = n->champ_repris;
    n->relecture = NULL;
    if (n->rejeu) page_rejoue(n->page, n->octets_lus, n->codage_lu);   /* ce que la lecture aurait laissé (S64) */
    n->rejeu = 0;
    page_terminer(n->page);
    valeurs_rendre(n);
    valeurs_oublier(n);
    if (!n->tailles_reste) souvenir_garder(n);           /* pour y revenir sans relecture (S60) */
    images_cases(n);                                     /* RC7 : les photos déjà là, dessinées avec la page */
    vue_recaler(&n->vue, n->page);
    vue_dessiner(&n->vue, n->page);
    etat_page(n);
    vue_progres(&n->vue, 0, 0);
    vue_etat(&n->vue, n->etat);
    if (n->sortie) {                                  /* la description des essais, réécrite ; le nombre de pas */
        char ligne[64];
        ligne[0] = 0;
        ajouter(ligne, sizeof(ligne), n->journal_pret ? "relecture journal " : "relecture ");
        ajouter_nombre(ligne, sizeof(ligne), n->journal_pret ? n->journal.octets : n->source_octets);
        ajouter(ligne, sizeof(ligne), " ");
        ajouter_nombre(ligne, sizeof(ligne), n->relecture_pas);
        ajouter(ligne, sizeof(ligne), " ");              /* RC7 : sa durée, en 1/50 s */
        ajouter_nombre(ligne, sizeof(ligne), ticks_depuis(&n->relecture_depuis));
        ajouter(ligne, sizeof(ligne), "\n");
        noter(n, ligne);
        n->nb_sorties--;
        ecrire_sortie(n);
    }
    if (!n->tailles_reste) relecture_lacher(n);          /* RC7 : sinon une autre relecture suivra */
    if (repris) champ_editer(n, repris - 1);
    images_page(n);
}

/* Un pas de la relecture (S49) : RELECTURE_PAS octets de la copie, les lignes nouvelles dessinées ; le signal du
   port est reposé pour revenir aussitôt, après les messages d'Intuition (comme les paquets du réseau, A6). */
static void relecture_avancer(struct Navigateur *n)
{                                                        /* RC7 : la seconde ne redessine qu'à la fin (muette) */
    ULONG reste = RELECTURE_PAS, nb, total = n->rejeu ? n->journal.octets : n->source_octets;
    if (n->rejeu) {                                      /* le journal (S64) : RELECTURE_PAS octets de jetons */
        ULONG k = page_rejouer(n->page, &n->lecture_journal, RELECTURE_PAS);
        n->relus += k;
        if (!k) n->rejeu = 2;                            /* fini : 2 jusqu'à relecture_finir */
    }
    while (reste && n->relecture) {
        ULONG k = n->relecture->n - n->relecture_pos;
        if (k > reste) k = reste;
        page_lire(n->page, n->relecture->octets + n->relecture_pos, k);
        n->relecture_pos += k;
        n->relus += k;
        reste -= k;
        if (n->relecture_pos == n->relecture->n) {
            n->relecture = n->relecture->suivant;
            n->relecture_pos = 0;
        }
    }
    n->relecture_pas++;
    /* « Mise en forme 42 % » (S60), un pas sur quatre (16 Kio) : chaque dessin de la barre coûte environ 17 ms à
       28 MHz, et les 58 pas d'Aminet en coûtaient une seconde (S64). Pas l'horloge des INTUITICKS : ils ne viennent
       qu'à la fenêtre active. */
    if ((n->relecture || n->rejeu == 1) && total && (n->relecture_pas & 3) == 1) {
        char t[80];
        t[0] = 0;
        ajouter(t, sizeof(t), TEXTE(MISE_EN_FORME));
        ajouter(t, sizeof(t), " ");
        ajouter_nombre(t, sizeof(t), n->relus * 100UL / total);
        ajouter(t, sizeof(t), " %...");
        vue_progres(&n->vue, (LONG)n->relus, (LONG)total);   /* la jauge du cadre de Rivage (18/12) */
        vue_etat(&n->vue, t);
    }
    nb = page_nb_lignes(n->page);
    if (!n->muette) vue_dessiner_lignes(&n->vue, n->page, n->examinees, nb);   /* par-dessus l'ancienne mise en page */
    n->examinees = nb;
    if (!n->relecture && n->rejeu != 1) {
        relecture_finir(n);
        return;
    }
    SetSignal(1UL << n->port->mp_SigBit, 1UL << n->port->mp_SigBit);
}

/* Relit la page gardée avec les tailles apprises, en flux (S49), une fois ou deux (RC7) ; la position de lecture est
   gardée. Sans rien d'appris, les images aussitôt. */
static void relire(struct Navigateur *n)
{
    int appris = n->a_relire || n->apprises;             /* S56, S60 */
    n->tailles_en_cours = 0;
    n->muette = n->relue || n->images;                   /* la seconde : ce qui est à l'écran ne change plus */
    n->apprises = n->a_relire = 0;
    if (!appris || !relecture_possible(n)) {
        if (!n->tailles_reste) {
            souvenir_garder(n);
            relecture_lacher(n);
        }
        images_page(n);
        return;
    }
    n->relue = 1;
    valeurs_garder(n);
    images_liberer(n, 1);
    page_fermer(n->page);
    page_ouvrir(n->page, &n->gabarit, allouer, liberer, NULL, BUDGET_PAGE);
    page_css(n->page, &n->css, 1);                       /* RF1 : ses règles, déjà toutes là */
    page_tailles(n->page, taille_connue, n);
    page_menus(n->page, n->menus);                       /* RF83 */
    page_mesures_connues(n->page, n->mesures, n->nb_mesures, n->largeur_page, 1);   /* S56 ; mêmes octets (S62) */
    if (n->chargement->type[0]) page_type(n->page, n->chargement->type);
    n->examinees = 0;
    n->vue.lien_choisi = 0;
    n->sel_ligne = 0;
    if (n->journal_pret) {                               /* le journal plutôt que les octets (S64) */
        n->rejeu = 1;
        n->relecture = NULL;
        journal_lire_debut(&n->journal, &n->lecture_journal);
    } else {
        n->relecture = n->source;
    }
    n->relecture_pos = 0;
    n->relecture_pas = 0;
    DateStamp(&n->relecture_depuis);
    n->relus = 0;
    relecture_avancer(n);
}

/* Demande la taille d'une image sans taille : du même site que la demande d'avant, sinon la première ; quand il n'y en
   a plus (RC7 : au-dessus de tailles_bas tant que l'écran n'est pas servi), relit la page. */
static void taille_demander(struct Navigateur *n)
{
    int hp = n->gabarit.hauteur_pixel == 2 ? 2 : 1;
    unsigned faites = 0;
    for (;;) {
        unsigned k, i = n->nb_tailles;
        struct TailleApprise *t;
        struct Url u;
        int pret;
        for (faites = 0, k = 0; k < n->nb_tailles; k++) {
            t = &n->tailles[k];
            if (t->largeur) faites++;
            if (t->largeur || (n->tailles_reste && t->y >= n->tailles_bas)) continue;
            if (i < n->nb_tailles && !meme_site(n, t->src)) continue;
            i = k;
            if (meme_site(n, t->src)) break;
        }
        if (i == n->nb_tailles) break;
        t = &n->tailles[i];
        if (!t->src[0] || !n->a_url || url_resoudre(&n->url, t->src, &u) != URL_OK ||
            (pret = chargeur_image_pret(n, &u)) == 0) {
            t->largeur = -1;
            continue;
        }
        if (pret < 0) {
            n->tailles_reste = 0;
            break;
        }
        icone_lue(t->src, &n->image_ch->icone);      /* RF87 */
        n->image_ch->img_largeur = 0;                 /* sa taille d'abord (chargeur.h) */
        n->image_ch->img_hauteur = 0;
        n->image_ch->attr_largeur = t->attr_largeur;
        n->image_ch->attr_hauteur = t->attr_hauteur;
        n->image_ch->img_max = (WORD)n->gabarit.largeur;
        n->image_ch->img_petite = PETITE;
        n->image_ch->img_fonds = (UBYTE)(n->vue.rvb && n->page->nb_fonds_images);   /* RF81 */
        n->image_ch->img_hp = (WORD)hp;
        n->image_ch->img_plans = (UBYTE)vue_image_plans(&n->vue, n->page, 0, &n->image_ch->img_decalage);   /* S200 */
        if (!chargeur_lancer(n->image_ch, n->port, &u)) {
            t->largeur = -1;
            continue;
        }
        n->image_en_cours = i + 1;
        lot_compter(n);
        images_etat(n, faites + 1, n->nb_tailles);
        return;
    }
    relire(n);
}

/* À la fin du chargement : s'il y a des images sans taille et que la page est gardée, leurs tailles d'abord ; celles
   qui sont à l'écran avant les autres s'il y en a au-dessous (RC7). Rend 1 si les demandes commencent. */
static int tailles_commencer(struct Navigateur *n)
{
    unsigned i, k, nb = n->image_ch ? page_nb_sans_taille(n->page) : 0, dessus = 0, dessous = 0;
    int m;
    if (n->relue || !relecture_possible(n)) return 0;
    n->a_relire = page_a_relire(n->page);                /* les tableaux comme Chrome (S56, S60) */
    n->nb_mesures = page_nb_mesures(n->page);
    for (m = 0; m < n->nb_mesures; m++) n->mesures[m] = *page_mesure(n->page, m);
    n->largeur_page = page_largeur(n->page);
    if (nb && !tailles_reserver(n, n->nb_tailles + nb)) nb = 0;
    if (!nb) {
        if (!n->a_relire) return 0;
        relire(n);                                       /* sans image à demander : la relecture tout de suite */
        return 1;
    }
    n->tailles_bas = n->vue.defilement + n->vue.hauteur;
    for (i = 0; i < nb; i++) {                           /* après celles d'un souvenir, déjà connues */
        const struct SansTaille *st = page_sans_taille(n->page, i);
        struct TailleApprise *t = &n->tailles[n->nb_tailles + i];
        const char *src = st->src;
        for (k = 0; src[k] && k < SRC_TAILLE - 1; k++) t->src[k] = src[k];
        t->src[src[k] ? 0 : k] = 0;                      /* trop longue : vide, pas apprise */
        t->empreinte = st->empreinte;
        t->y = st->y;
        t->largeur = t->hauteur = 0;
        t->attr_largeur = st->largeur;
        t->attr_hauteur = st->hauteur;
        if (t->y < n->tailles_bas) dessus++;
        else dessous++;
    }
    n->nb_tailles += nb;
    /* Quelque chose à montrer d'abord : des tailles à l'écran, ou des images dont la page donne la taille. */
    n->tailles_reste = dessous && (dessus || page_nb_images(n->page));
    n->tailles_en_cours = 1;
    taille_demander(n);
    return 1;
}

/* Une taille est revenue du chargeur : notée ; une petite image décodée va au cache, à la taille que la page
   relue lui donnera. */
static void taille_fin(struct Navigateur *n)
{
    struct Chargement *c = n->image_ch;
    unsigned k = n->image_en_cours - 1;
    UBYTE *px = c->pixels;
    n->image_en_cours = 0;
    c->pixels = NULL;
    if (k < n->nb_tailles) {
        if ((c->statut == 200 || c->statut == 206) && c->nat_largeur > 0 && c->nat_hauteur > 0) {
            n->tailles[k].largeur = c->nat_largeur;
            n->tailles[k].hauteur = c->nat_hauteur;
            n->apprises = 1;
        } else {
            n->tailles[k].largeur = -1;
        }
        if (px && c->img_code == 0 && n->tailles[k].largeur > 0) {
            struct Url u;
            char cle[CLE_IMAGE];
            if (url_resoudre(&n->url, n->tailles[k].src, &u) == URL_OK && url_ecrire(&u, cle, sizeof(cle)) > 0)
                cache_ajouter(&n->cache, cle, c->img_largeur, c->img_hauteur, px,
                              octets_image(n, c->img_largeur, c->img_hauteur));   /* il prend px */
            else image_rendre(px);
            px = NULL;
        }
    }
    if (px) image_rendre(px);
    if (!n->tailles_reste)                               /* S200 : une image qu'un défilement a amenée à l'écran passe avant les tailles des autres */
        for (k = 0; k < n->nb_images; k++)
            if (n->images[k].etat == IMAGE_DEMANDEE && n->images[k].visible) {
                n->tailles_en_cours = 0;
                n->tailles_reste = 1;                    /* image_suivante y revient */
                image_suivante(n);
                return;
            }
    taille_demander(n);
}

/* Les cookies qui durent, écrits s'ils ont changé : une fois par demi-minute au plus, et en quittant. */
static void cookies_sauver(struct Navigateur *n, int quitter)
{
    ULONG ici = heure_unix();
    char *t;
    if (!n->cookies_disque || !n->cookies.change || (!quitter && ici - n->cookies_ecrits < 30)) return;
    if (!(t = (char *)AllocVec(COOKIES_ECRIT, MEMF_ANY))) return;
    n->cookies_ecrits = ici;
    carnet_ecrire(CARNET_COOKIES, t, cookies_ecrire(&n->cookies, t, COOKIES_ECRIT, ici));
    FreeVec(t);
}

static void cookies_retrouver(struct Navigateur *n)
{
    char quoi[4] = "";
    char *t;
    GetVar((CONST_STRPTR)"CaravelleCookies", (STRPTR)quoi, sizeof(quoi), 0);
    n->cookies_disque = quoi[0] != '0';
    if (!n->cookies_disque || !(t = (char *)AllocVec(COOKIES_ECRIT, MEMF_ANY))) return;
    cookies_relire(&n->cookies, t, (int)carnet_lire(CARNET_COOKIES, t, COOKIES_ECRIT), heure_unix());
    FreeVec(t);
}

/* Les signets et l'historique, écrits s'ils ont changé ; l'historique, une fois par minute au plus, ou en quittant. */
static void listes_sauver(struct Navigateur *n, int force)
{
    ULONG ici = heure_unix();
    if (n->signets.change) {
        carnet_ecrire(CARNET_SIGNETS, n->signets.t, n->signets.n);
        n->signets.change = 0;
    }
    if (n->historique.change && (force || ici - n->historique_ecrit >= 60)) {
        n->historique_ecrit = ici;
        carnet_ecrire(CARNET_HISTORIQUE, n->historique.t, n->historique.n);
        n->historique.change = 0;
    }
}

static void listes_retrouver(struct Navigateur *n)
{
    char quoi[4] = "";
    LONG place = (n->listes = (char *)AllocVec(2 * LISTE_OCTETS, MEMF_ANY)) ? LISTE_OCTETS : 0;
    GetVar((CONST_STRPTR)"CaravelleHistorique", (STRPTR)quoi, sizeof(quoi), 0);
    n->historique_disque = quoi[0] != '0';
    liste_ouvrir(&n->signets, n->listes, place);
    liste_ouvrir(&n->historique, n->listes + place, place);
    if (!place) return;
    liste_relire(&n->signets, (int)carnet_lire(CARNET_SIGNETS, n->signets.t, place));
    if (n->historique_disque) liste_relire(&n->historique, (int)carnet_lire(CARNET_HISTORIQUE, n->historique.t, place));
}

/* Une page arrivée, dans l'historique. */
static void historique_noter(struct Navigateur *n)
{
    char adresse[ADRESSE];
    if (!n->historique_disque || n->chargement->statut < 200 || n->chargement->statut >= 300 || url_ecrire(&n->url, adresse, ADRESSE) <= 0) return;
    liste_ajouter(&n->historique, adresse, page_titre(n->page), 1, LISTE_ENTREES);
    listes_sauver(n, 0);
}

/* La page affichée, mise dans les signets ou retirée. */
static void signet_basculer(struct Navigateur *n)
{
    char adresse[ADRESSE];
    int rang;
    if (!n->a_url || url_ecrire(&n->url, adresse, ADRESSE) <= 0) return;
    rang = liste_trouver(&n->signets, adresse);
    if (rang >= 0) liste_retirer(&n->signets, rang);
    else if (!liste_ajouter(&n->signets, adresse, page_titre(n->page), 0, LISTE_ENTREES)) {
        etat(n, TEXTE(SIGNETS_PLEINS));
        return;
    }
    listes_sauver(n, 0);
    etat(n, rang >= 0 ? TEXTE(SIGNET_RETIRE) : TEXTE(SIGNET_AJOUTE));
}

/* Les Set-Cookie d'une réponse revenue du chargeur, page ou image (RC1). */
static void cookies_garder(struct Navigateur *n, const struct Chargement *c)
{
    if (c->set_cookie[0])
        cookies_recevoir_date(&n->cookies, c->set_cookie, c->hote, c->chemin, c->schema == SCHEMA_HTTPS, heure_unix(), c->date);
}

/* Une page arrivée qui demande d'aller ailleurs après un délai (en-tête Refresh, sinon <meta http-equiv="refresh">) :
   suivi si le délai est d'au plus REFRESH_DELAI secondes et s'il n'y en a pas eu REFRESH_SUITE de suite (RC1). */
static void refresh_prevoir(struct Navigateur *n)
{
    const char *t = n->chargement->refresh[0] ? n->chargement->refresh : page_refresh(n->page);
    char ref[ADRESSE];
    int delai;
    struct Url u;
    if (!t || !n->minuterie_ouverte || !url_refresh(t, &delai, ref, sizeof(ref)) || delai > REFRESH_DELAI ||
        n->refreshs >= REFRESH_SUITE)
        return;
    if (!ref[0]) u = n->url;                             /* la même page */
    else if (url_resoudre(&n->url, ref, &u) != URL_OK) return;
    n->refresh_url = u;
    n->refresh_prevu = 1;
    n->refresh_delai = delai;
    DateStamp(&n->refresh_depuis);
    n->minuterie->tr_node.io_Command = TR_ADDREQUEST;
    n->minuterie->tr_time.tv_secs = (ULONG)delai;
    n->minuterie->tr_time.tv_micro = delai ? 0 : 1;
    SendIO((struct IORequest *)n->minuterie);
    n->minuterie_en_cours = 1;
    ajouter(n->etat, sizeof(n->etat), " - ");
    ajouter(n->etat, sizeof(n->etat), TEXTE(SUITE_DANS));
    ajouter(n->etat, sizeof(n->etat), " ");
    ajouter_nombre(n->etat, sizeof(n->etat), (ULONG)delai);
    ajouter(n->etat, sizeof(n->etat), " s");
}

/* La minuterie a sonné : l'adresse du refresh, sans entrée d'histoire (comme une redirection). */
static void refresh_suivre(struct Navigateur *n)
{
    struct Url u = n->refresh_url;
    n->refresh_prevu = 0;
    if (n->sortie) {                                     /* essais : le délai attendu et le délai mesuré */
        struct DateStamp d;
        char ligne[64];
        LONG t;
        DateStamp(&d);
        t = (d.ds_Days - n->refresh_depuis.ds_Days) * 24L * 60L * 50L * 60L +
            (d.ds_Minute - n->refresh_depuis.ds_Minute) * 60L * 50L + (d.ds_Tick - n->refresh_depuis.ds_Tick);
        ligne[0] = 0;
        ajouter(ligne, sizeof(ligne), "refresh ");
        ajouter_nombre(ligne, sizeof(ligne), (ULONG)n->refresh_delai);
        ajouter(ligne, sizeof(ligne), " ");
        ajouter_nombre(ligne, sizeof(ligne), (ULONG)(t < 0 ? 0 : t));
        ajouter(ligne, sizeof(ligne), "\n");
        noter(n, ligne);
    }
    n->refreshs++;
    n->redirections = 0;
    aller(n, &u, 0);
}

/* S160 : après chaque message : les demandes, la mise en page quand elle vaut la peine, et la fin. Comme Chrome, rien n'est montré avant
   que les feuilles vues soient là ; ensuite la page qui arrive est refaite de temps en temps, puis à la fin ; et quand des images disent
   leur taille, une fois pour toutes celles de l'écran. */
static int trous_finis(struct Navigateur *n)             /* S194 : plus rien à disposer : les trous retournent au tas des scripts */
{
    if (!n->scripts || !n->scripts->prete || !n->dispositions || n->a_disposer || n->tailles_neuves || n->a_lister || n->res->a_retoucher) return 0;
    if (n->res_actifs && ticks_depuis(&n->disposee) < 100) return 0;   /* des lettres, des tailles d'images arrivent */
    page_figer(n);
    if (!n->moteur->figee) {                             /* pas même la place de ranger ses textes */
        noter_instant(n, "infigeable", AvailMem(MEMF_FAST) >> 10);
        scripts_ceder(n);
        return 0;
    }
    scripts_reveillables(n->scripts);
    n->res->revenue = 1;                                 /* les images que la mémoire a refusées */
    return 1;
}
/* La page est finie. Ce qu'elle garde pour plus tard ne doit pas manquer aux autres programmes : ce qui ne se voit pas s'en va d'abord, puis ce qui a servi à la disposer. */
#define RESTE_SYSTEME (3UL * MIO)
static void systeme_menager(struct Navigateur *n)
{
    if (!n->page->moteur || n->menagee == n->dispositions || AvailMem(MEMF_FAST) >= RESTE_SYSTEME) return;
    if (!n->res->juste) res_serrer(n->res, 1);
    if (AvailMem(MEMF_FAST) >= RESTE_SYSTEME) return;
    page_figer(n);
    n->menagee = n->dispositions;
    noter_instant(n, "menagee", AvailMem(MEMF_FAST) >> 10);
    if (n->res->manques) n->res->revenue = n->res->neuf = 1;
}
static void horizon_avancer(struct Navigateur *n)
{
    struct Moteur *m = n->moteur;
    LONG y0 = n->vue.defilement, y1 = y0 + n->vue.page_hauteur;
    int actifs;
    ULONG depuis = n->dispositions ? ticks_depuis(&n->disposee) : 0;
    if (!n->page->moteur || (n->a_url && n->chargement->location[0])) return;   /* une redirection : cette page ne se montre pas */
    if (n->res->occupee && !n->en_cours && !n->a_disposer && !(n->tailles_neuves && n->tailles_ecran)) n->res->neuf = 1;
    if (n->res->scripts && !(n->scripts && n->scripts->occupe && !n->scripts->perime)) n->res->neuf = 1;
    n->res->scripts = n->scripts && n->scripts->occupe && !n->scripts->perime;
    if (n->redisposer) return;                           /* quand ses scripts seront partis */
    if (n->scripts && n->res->feuilles_refusees && (n->scripts->prete || (n->scripts->la && !n->scripts->occupe && n->res->juste && n->res->feuilles_refusees > 1))) {   /* il lui manquerait des styles ; la première fois, elle est redemandée */
        noter_instant(n, "sans feuille", AvailMem(MEMF_FAST | MEMF_LARGEST) >> 10);
        scripts_ceder(n);
        return;
    }
    if (m->figee && !(n->scripts && n->scripts->occupe) && (n->a_disposer || n->tailles_neuves || n->a_lister || n->res->a_retoucher)) {   /* la page doit bouger : la refaire, quand les scripts ont rendu leur mémoire */
        if (n->scripts && n->scripts->la && !page_empruntera(n, n->moteur->doc.pris, 0)) {   /* elle est déjà là, et comptée dans besoin */
            scripts_ceder(n);
            return;
        }
        moteur_degeler(m);
        n->a_disposer = n->res->neuf = 1;
    }
    n->res->occupee = n->en_cours || n->a_disposer || (n->tailles_neuves && n->tailles_ecran);
    if (res_neuf(n->res) || n->res->y0 != y0) MESURER(M_AVANCER, n->res_actifs = res_avancer(n->res, y0, y1));
    actifs = n->res_actifs;
    if (n->res->polices_neuves) n->res->polices_neuves = 0, n->tailles_neuves = 1;
    if (!m->figee && (n->a_disposer || n->tailles_neuves || (n->res->a_retoucher && !actifs)) && m->arbre.corps && m->arbre.corps->premier && moteur_feuilles_finies(m)) {
        int fini = !n->en_cours, bon;
        if (!n->dispositions) bon = fini || m->arbre.nb_noeuds > 40;
        else if (!fini) bon = depuis >= 25 && depuis >= 6 * n->duree;
        else if (n->a_disposer) bon = 1;
        else bon = !actifs || !res_tailles_attendues(n->res, AFFICHE_CACHEE) || (n->tailles_ecran && !res_tailles_attendues(n->res, y1)) ||
                   depuis >= 25 + 8 * n->duree;          /* des tailles : ensemble, celles de l'écran d'abord */
        if (bon) {
            montrer_d_abord();
            horizon_disposer(n, 0);
            puis_comme_avant();
            lien_rechoisir(n);
            if (!n->titre_montre && page_titre(n->page)[0]) {
                vue_titre(&n->vue, page_titre(n->page));
                n->titre_montre = 1;
            }
            MESURER(M_AVANCER, actifs = n->res_actifs = res_avancer(n->res, n->vue.defilement, n->vue.defilement + n->vue.page_hauteur));
        }
    }
    if (!m->figee && n->a_lister && n->dispositions && (!actifs || (n->a_lister == 1 ? ticks_depuis(&n->listee) >= 4 + 4 * n->duree_liste :
                                           !n->en_cours && !n->a_disposer && ticks_depuis(&n->listee) >= 25 && !res_ecran_attend(n->res)))) {
        montrer_d_abord();
        horizon_disposer(n, 1);
        puis_comme_avant();
        MESURER(M_AVANCER, actifs = n->res_actifs = res_avancer(n->res, n->vue.defilement, n->vue.defilement + n->vue.page_hauteur));
    }
    /* Les images arrivées : aussitôt si peindre ne prend rien, sinon un cinquième du temps au plus ; puis dès que l'écran est complet. */
    if (vue_a_peindre(&n->vue) && (!n->duree_peinte || ticks_depuis(&n->peinte) >= 4 * n->duree_peinte || !res_ecran_attend(n->res))) {
        struct DateStamp d;
        DateStamp(&d);
        montrer_d_abord();
        MESURER(M_IMAGE, vue_peindre_images(&n->vue, n->page));
        puis_comme_avant();
        n->duree_peinte = ticks_depuis(&d);
        DateStamp(&n->peinte);
    }
    if (trous_finis(n)) MESURER(M_AVANCER, actifs = n->res_actifs = res_avancer(n->res, n->vue.defilement, n->vue.defilement + n->vue.page_hauteur));   /* ses images, maintenant */
    if (n->en_cours) return;
    if (n->scripts && !n->scripts->prevus) {             /* S173 : leurs fichiers, dès que la page est là */
        struct ScriptsPage *s = n->scripts;
        unsigned long i = 0;
        const char *t;
        int l;
        s->prevus = 1;
        if (n->a_url && n->chargement->statut == 200 && s->source && !s->absent)
            while ((t = scripts_suivant((const char *)s->source, s->n, &i, &l))) res_prevoir(n->res, t, l);
    }
    if (n->scripts && (n->scripts->reprise || !n->scripts->vus) && n->dispositions && !n->a_disposer && !res_ecran_attend(n->res) && !res_tailles_attendues(n->res, n->vue.defilement + n->vue.page_hauteur)) scripts_commencer(n);
    if (n->scripts && n->scripts->la && !n->scripts->occupe && !n->scripts->nb_file && y0 > 0 && n->dispositions && !n->a_disposer) {   /* le bas approche : la suite, s'ils en ont une */
        const LONG h = page_hauteur(n->page), e = n->vue.page_hauteur;
        if (y0 + 2 * e + e / 2 >= h && (h != n->defile_h || y0 >= n->defile_y + e / 2)) {
            n->defile_h = h;
            n->defile_y = y0;
            scripts_ordre(n->scripts, ORDRE_DEFILER, y0, "");
        }
    }
    if (actifs) {
        if (n->tics - n->tics_etat >= 3) {               /* la jauge des images */
            unsigned k, faites = 0;
            n->tics_etat = n->tics;
            for (k = 0; k < n->res->nb_vues; k++) faites += n->res->vues[k].etat == IMAGE_PRETE || n->res->vues[k].etat == IMAGE_ECHEC;
            if (n->res->nb_vues) images_etat(n, faites, n->res->nb_vues);
        }
        n->h_finie = 0;
    } else if (!n->h_finie && !n->a_disposer && !n->tailles_neuves && !n->a_lister && !n->res->a_retoucher) {   /* tout est là */
        n->h_finie = 1;
        if (n->a_url) etat_page(n);
        vue_progres(&n->vue, 0, 0);
        vue_etat(&n->vue, n->etat);
        if (n->sortie && !n->h_sortie) {
            n->h_sortie = 1;
            ecrire_sortie(n);
#ifdef CARAVELLE_MESURES
            {                                            /* PROFIL (ENV:) : 1 le chargement, 2 la mise en page, 3 la peinture, répétées */
                char quoi = profil_voulu(), nom[256] = "";
                int k;
                if (quoi == '2' || quoi == '3') {
                    if (profil_ouvrir((ULONG)_stext, (ULONG)_etext)) {
                        Delay(5);
                        profil_marcher(1);
                        for (k = 0; k < 60; k++) if (quoi == '2') horizon_disposer(n, 0); else vue_dessiner(&n->vue, n->page);
                    }
                }
                if (quoi && quoi != '1') {
                    ajouter(nom, sizeof(nom), n->sortie);
                    ajouter(nom, sizeof(nom), ".profil");
                    profil_ecrire(nom);
                }
            }
#endif
        }
    }
}

static void fin_chargement(struct Navigateur *n)
{
    struct Chargement *c = n->chargement;
    n->en_cours = 0;
    cookies_sauver(n, 0);
    vue_progres(&n->vue, 0, 0);                      /* la jauge du chargement s'arrête (S68) */
    page_terminer(n->page);
    if (n->page->moteur) {
        n->a_disposer = 1;
        if (c->statut >= 200 && c->statut < 300) refresh_prevoir(n);
        if (c->statut > 0 && (c->statut < 300 || c->statut >= 400)) {
            if (n->sortie) {
                char ligne[80];
                ligne[0] = 0;
                ajouter(ligne, sizeof(ligne), "page ");
                ajouter_nombre(ligne, sizeof(ligne), ticks_depuis(&n->page_depuis));
                ajouter(ligne, sizeof(ligne), " ");
                ajouter_nombre(ligne, sizeof(ligne), n->res->feuilles);
                ajouter(ligne, sizeof(ligne), " 0\n");
                noter(n, ligne);
            }
            etat_page(n);
            historique_noter(n);
            horizon_avancer(n);
            return;
        }
    } else {
    page_journal(n->page, NULL);                     /* le journal complet (S64) */
    n->codage_lu = page_codage(n->page);
    n->octets_lus = n->page->octets;
    n->journal_pret = n->journal.premier && !journal_perdu(&n->journal) && !page_tronquee(n->page);
    if (n->journal_pret) source_liberer(n);          /* le journal suffit : la copie des octets est rendue */
    couleurs_suivre(n);
    if (n->vue.rvb || vue_couleurs_rapprocher(&n->vue, n->page)) vue_dessiner(&n->vue, n->page);  /* RF90 : ses fonds ont maintenant leur hauteur ; S200 : ses couleurs, leurs stylos */
    else vue_dessiner_lignes(&n->vue, n->page, n->examinees, page_nb_lignes(n->page));
    n->examinees = page_nb_lignes(n->page);
    }
    /* Les barres à la taille finale de la page (S69) : une petite page arrive en un seul paquet, sans la mise à jour
       de recevoir, et ses barres restaient vides jusqu'au premier défilement. */
    vue_barres(&n->vue, n->page);
    if (c->statut < 0) {
        page_erreur(n, c->statut == RH_ARGUMENT && c->envoi && c->envoi->poste ? TEXTE(ENVOI_ANCIEN) : raison(c->statut));
    } else {
        if (page_titre(n->page)[0]) vue_titre(&n->vue, page_titre(n->page));
        n->etat[0] = 0;
        if (c->statut >= 300 && c->statut < 400 && c->location[0]) {
            struct Url u;
            int r = url_resoudre(&n->url, c->location, &u);
            if (r == URL_OK && n->redirections < 5) {
                n->redirections++;
                if ((c->statut == 307 || c->statut == 308) && u.schema == n->url.schema && memes(u.hote, n->url.hote)) {   /* la même demande, ailleurs sur ce site ; sinon un GET */
                    n->envoi_voulu = c->envoi;
                    c->envoi = NULL;
                }
                aller(n, &u, 0);              /* pas d'histoire : on revient à la page d'avant la redirection */
                return;
            }
            page_erreur(n, r == URL_OK ? TEXTE(REDIRECTIONS) : TEXTE(ADRESSE_INVALIDE));
            if (n->sortie) ecrire_sortie(n);
            return;
        }
        if (c->statut >= 300 && c->statut < 400) {
            ajouter(n->etat, sizeof(n->etat), TEXTE(REDIRECTION));
            ajouter(n->etat, sizeof(n->etat), " (");
            ajouter_nombre(n->etat, sizeof(n->etat), (ULONG)c->statut);
            ajouter(n->etat, sizeof(n->etat), ")");
        } else {
            etat_page(n);
            historique_noter(n);
            refresh_prevoir(n);                          /* RC1 */
            if (n->sortie) {                             /* essais (RF1) : « page ticks feuilles connexions » */
                struct DateStamp d;
                char ligne[80];
                LONG t;
                DateStamp(&d);
                t = (d.ds_Days - n->page_depuis.ds_Days) * 24L * 60L * 60L * 50L +
                    (d.ds_Minute - n->page_depuis.ds_Minute) * 60L * 50L + (d.ds_Tick - n->page_depuis.ds_Tick);
                ligne[0] = 0;
                ajouter(ligne, sizeof(ligne), "page ");
                ajouter_nombre(ligne, sizeof(ligne), (ULONG)(t < 0 ? 0 : t));
                ajouter(ligne, sizeof(ligne), " ");
                ajouter_nombre(ligne, sizeof(ligne), n->nb_feuilles);
                ajouter(ligne, sizeof(ligne), " ");
                ajouter_nombre(ligne, sizeof(ligne),
                               n->feuille_ch ? n->feuille_ch->ouvertures - n->feuilles_ouvertures : 0);
                ajouter(ligne, sizeof(ligne), "\n");
                noter(n, ligne);
            }
        }
        vue_etat(&n->vue, n->etat);
        if (n->sortie) ecrire_sortie(n);
        if (!tailles_commencer(n)) {                   /* les images sans taille d'abord (S47) */
            souvenir_garder(n);                        /* la page est dans sa forme finale (S60) */
            relecture_lacher(n);
            images_page(n);
        }
        return;
    }
    if (n->sortie) ecrire_sortie(n);
}

/* --- Les feuilles de styles externes (RF1) --- */

static void paquet_lire(struct Navigateur *n, struct Paquet *p, ULONG debut);

/* Rend au chargeur de la page les paquets gardés : la page ne les lira pas (arrêt, nouvelle page). */
static void attente_rendre(struct Navigateur *n)
{
    int i;
    for (i = 0; i < n->nb_attente; i++) ReplyMsg(&n->attente[i]->msg);
    n->nb_attente = 0;
    n->attente_pos = 0;
    n->html_arrete = 0;
}

static void feuille_liberer(UBYTE **t)
{
    if (*t) FreeVec(*t);
    *t = NULL;
}

/* Les feuilles en cours oubliées : textes rendus, pile vidée (le chargeur, lui, doit être arrivé ou annulé). */
static void feuilles_oublier(struct Navigateur *n)
{
    feuille_liberer(&n->feuille);
    while (n->nb_feuilles_pile) feuille_liberer(&n->feuilles_pile[--n->nb_feuilles_pile].texte);
}

/* Demande la feuille d'adresse ref (sur base) ; 0 si elle ne peut pas l'être (la lecture continue sans elle). */
static int feuille_demander(struct Navigateur *n, const char *ref, const struct Url *base)
{
    struct Url u;
    struct Chargement *c = n->feuille_ch;
    page_reprendre(n->page);
    if (!c || n->nb_feuilles >= FEUILLES_MAX || url_resoudre(base, ref, &u) < 0) return 0;
    if (u.schema == SCHEMA_HTTPS) {
        if (!n->ancres.tableau && ancres_charger(&n->ancres, n->fichier_ancres) != ANCRES_OK) return 0;
        c->utc = heure_unix();
        c->ancres = n->ancres.tableau;
        c->nb_ancres = n->ancres.nombre;
        alea_graine(c->graine);
    }
    c->palette = NULL;                                   /* une page : le texte arrive par paquets */
    if (!n->a_url || !url_referent(&n->url, &u, c->referent, sizeof(c->referent))) c->referent[0] = 0;
    if (!chargeur_lancer(c, n->port, &u)) return 0;
    n->feuille_url = u;
    n->feuille_en_cours = 1;
    n->feuille_n = n->feuille_pos = 0;
    n->nb_feuilles++;
    return 1;
}

/* Un paquet de la feuille qui arrive : ajouté à son texte (jusqu'à FEUILLE_MAX). */
static void feuille_ajouter(struct Navigateur *n, const struct Paquet *p)
{
    ULONG k = (ULONG)p->n;
    if (n->feuille_n + k > FEUILLE_MAX) k = FEUILLE_MAX - n->feuille_n;
    if (!k) return;
    if (!n->feuille || n->feuille_n + k > n->feuille_max) {
        ULONG max = n->feuille_max ? n->feuille_max : 16384UL;
        UBYTE *t;
        while (max < n->feuille_n + k) max *= 2;
        if (max > FEUILLE_MAX) max = FEUILLE_MAX;
        t = (UBYTE *)AllocVec(max, MEMF_ANY);
        if (!t) return;
        if (n->feuille) {
            CopyMem(n->feuille, t, n->feuille_n);
            FreeVec(n->feuille);
        }
        n->feuille = t;
        n->feuille_max = max;
    }
    CopyMem((APTR)p->donnees, n->feuille + n->feuille_n, k);
    n->feuille_n += k;
}

/* La page reprend après ses feuilles : les paquets gardés d'abord (l'un peut l'arrêter de nouveau), puis la fin
   de la page si elle est arrivée entre-temps. */
static void fin_chargement(struct Navigateur *n);
static void lecture_reprendre(struct Navigateur *n)
{
    n->html_arrete = 0;
    while (n->nb_attente && !n->html_arrete) {
        struct Paquet *p = n->attente[0];
        ULONG pos = n->attente_pos;
        int i;
        for (i = 1; i < n->nb_attente; i++) n->attente[i - 1] = n->attente[i];
        n->nb_attente--;
        n->attente_pos = 0;
        paquet_lire(n, p, pos);
    }
    if (!n->html_arrete && n->fin_attendue) {
        n->fin_attendue = 0;
        fin_chargement(n);
    }
}

/* Lit les feuilles arrivées : la feuille en cours, puis celles qui l'importaient (pile) ; un @import est demandé
   (la lecture reprendra à son arrivée) ; tout lu, la page reprend. */
static void feuilles_avancer(struct Navigateur *n)
{
    for (;;) {
        if (n->feuille) {
            n->feuille_pos += page_feuille_lire(n->page, (const char *)n->feuille + n->feuille_pos,
                                                n->feuille_n - n->feuille_pos);
            if (page_feuille(n->page)) {                 /* un @import de cette feuille */
                char ref[CSS_ADRESSE_MAX];
                ref[0] = 0;
                ajouter(ref, sizeof(ref), page_feuille(n->page));
                if (n->nb_feuilles_pile < FEUILLES_PILE) {
                    int k = n->nb_feuilles_pile++;
                    n->feuilles_pile[k].texte = n->feuille;
                    n->feuilles_pile[k].n = n->feuille_n;
                    n->feuilles_pile[k].pos = n->feuille_pos;
                    n->feuilles_pile[k].max = n->feuille_max;
                    n->feuilles_pile[k].url = n->feuille_url;
                    n->feuille = NULL;
                    n->feuille_max = 0;
                    if (feuille_demander(n, ref, &n->feuilles_pile[k].url)) return;
                    continue;                            /* pas demandée : l'importante reprend (pile) */
                }
                page_reprendre(n->page);                 /* trop d'imbrications : sautée */
                continue;
            }
            page_feuille_finie(n->page);
            feuille_liberer(&n->feuille);
            n->feuille_max = 0;
        }
        if (n->nb_feuilles_pile) {
            int k = --n->nb_feuilles_pile;
            n->feuille = n->feuilles_pile[k].texte;
            n->feuille_n = n->feuilles_pile[k].n;
            n->feuille_pos = n->feuilles_pile[k].pos;
            n->feuille_max = n->feuilles_pile[k].max;
            n->feuille_url = n->feuilles_pile[k].url;
            n->feuilles_pile[k].texte = NULL;
            continue;
        }
        lecture_reprendre(n);
        return;
    }
}

/* La feuille demandée est arrivée (ou a échoué) : lue si elle est là, puis la suite. */
static void feuille_arrivee(struct Navigateur *n)
{
    struct Chargement *c = n->feuille_ch;
    n->feuille_en_cours = 0;
    if (!n->html_arrete) {                               /* la page a été arrêtée entre-temps */
        feuilles_oublier(n);
        return;
    }
    if (c->statut < 200 || c->statut >= 300) feuille_liberer(&n->feuille), n->feuille_max = 0;
    if (!n->feuille) {                                   /* rien à lire : l'importante (ou la page) reprend */
        page_feuille_finie(n->page);
    }
    feuilles_avancer(n);
}

/* --- les fichiers à garder (telecharge.h, telecharge_disque.h) --- */

/* Le chargeur et le port du téléchargement, au premier besoin. */
static int tele_pret(struct Navigateur *n)
{
    struct Telechargement *t = &n->tele;
    if (!t->port) t->port = CreateMsgPort();
    if (!t->c && (t->c = (struct Chargement *)AllocMem(sizeof(struct Chargement), MEMF_PUBLIC | MEMF_CLEAR))) {
        t->c->jar = n->chargement->jar;
        t->c->garder = n->chargement->garder;
    }
    return t->port && t->c;
}

/* Où en est le téléchargement, dans la barre d'état ; elle est à la page tant que celle-ci arrive. */
static void tele_montrer(struct Navigateur *n)
{
    struct Telechargement *t = &n->tele;
    ULONG tout = t->c->longueur;
    DateStamp(&t->montre);
    if (n->en_cours) return;
    n->etat[0] = 0;
    n->etat_sans_touche = 0;
    ajouter(n->etat, sizeof(n->etat), TEXTE(TELE_EN_COURS));
    ajouter(n->etat, sizeof(n->etat), " ");
    ajouter(n->etat, sizeof(n->etat), t->nom);
    ajouter(n->etat, sizeof(n->etat), " - ");
    ajouter_nombre(n->etat, sizeof(n->etat), t->ecrits / 1024);
    if (tout) {
        ajouter(n->etat, sizeof(n->etat), " ");
        ajouter(n->etat, sizeof(n->etat), TEXTE(TELE_SUR));
        ajouter(n->etat, sizeof(n->etat), " ");
        ajouter_nombre(n->etat, sizeof(n->etat), (tout + 1023) / 1024);
    }
    ajouter(n->etat, sizeof(n->etat), " ");
    ajouter(n->etat, sizeof(n->etat), TEXTE(KIO));
    if (tout) {
        ajouter(n->etat, sizeof(n->etat), " - ");
        ajouter_nombre(n->etat, sizeof(n->etat), tout > 40000000 ? t->ecrits / (tout / 100) : t->ecrits * 100 / tout);
        ajouter(n->etat, sizeof(n->etat), " %");
    }
    vue_etat(&n->vue, n->etat);
}

/* Demande un fichier sans quitter la page ; entier : même si c'est une page. */
static void tele_demander(struct Navigateur *n, const struct Url *u)
{
    struct Telechargement *t = &n->tele;
    const char *pourquoi = https_preparer(n, t->c, u);
    t->url = *u;
    t->page = 0;
    t->renonce = 0;
    t->erreur = 0;
    if (!pourquoi && !chargeur_lancer(t->c, t->port, u)) pourquoi = TEXTE(MEMOIRE);
    t->etat = pourquoi ? TELE_LIBRE : TELE_DEMANDE;
    if (pourquoi) {
        etat(n, pourquoi);
    } else if (!n->en_cours) {
        etat(n, TEXTE(CONNEXION));
    }
}

static void tele_lancer(struct Navigateur *n, const struct Url *u, int entier)
{
    if (n->tele.etat) {
        etat(n, TEXTE(TELE_DEJA));
        return;
    }
    if (!tele_pret(n)) {
        etat(n, TEXTE(MEMOIRE));
        return;
    }
    n->tele.entier = entier;
    n->tele.redirections = 0;
    tele_demander(n, u);
}

/* Ctrl-S : la page affichée, telle que le serveur la rend. */
static void page_enregistrer(struct Navigateur *n)
{
    if (n->a_url) tele_lancer(n, &n->url, 1);
}

static void tele_arreter(struct Navigateur *n)
{
    if (!n->tele.etat) return;
    n->tele.renonce = 1;
    chargeur_annuler(n->tele.c);
}

/* Le premier paquet : où ranger le fichier. */
static void tele_commencer(struct Navigateur *n)
{
    struct Telechargement *t = &n->tele;
    char nom[FICHIER_NOM];
    int r;
    fichier_nom(nom, t->c->disposition, t->url.chemin, "index.html");
    panneau_fermer();
    r = tele_choisir(t, n->vue.fenetre, nom);
    t->etat = r == 1 ? TELE_ECRIT : TELE_LAISSE;
    if (r == 1) {
        tele_montrer(n);
        return;
    }
    if (!r) t->renonce = 1;
    chargeur_annuler(t->c);
}

static void tele_paquet(struct Navigateur *n, struct Paquet *p)
{
    struct Telechargement *t = &n->tele;
    struct Chargement *c = t->c;
    if (t->etat == TELE_DEMANDE && !t->renonce && c->code >= 200 && c->code < 300) {
        if (!t->entier && contenu_genre(c->type, c->disposition, p->donnees, (unsigned long)p->n) == CONTENU_PAGE) {   /* « .zip », mais c'est une page qui le propose */
            t->page = 1;
            t->etat = TELE_LAISSE;
            chargeur_annuler(c);
        } else tele_commencer(n);
    }
    if (t->etat == TELE_ECRIT && !tele_ecrire(t, p->donnees, p->n)) {
        t->etat = TELE_LAISSE;
        tele_finir(t, 0);
        chargeur_annuler(c);
    }
    ReplyMsg(&p->msg);
    if (t->etat == TELE_ECRIT && ticks_depuis(&t->montre) >= 50) tele_montrer(n);
}

/* Le chargeur a fini. */
static void tele_fini(struct Navigateur *n)
{
    struct Telechargement *t = &n->tele;
    struct Chargement *c = t->c;
    int avant = t->etat, entier = !t->renonce && c->statut >= 200 && c->statut < 300 && !c->erreur_lecture && (!c->longueur || c->longueur == c->octets);
    struct Url u;
    cookies_garder(n, c);
    t->etat = TELE_LIBRE;
    if (avant == TELE_DEMANDE && entier) {               /* un fichier vide */
        tele_commencer(n);
        avant = t->etat;
        t->etat = TELE_LIBRE;
    }
    if (avant == TELE_DEMANDE && !t->renonce && c->statut >= 300 && c->statut < 400 && c->location[0] && t->redirections < 5 &&
        url_resoudre(&t->url, c->location, &u) == URL_OK && u.schema != SCHEMA_FICHIER) {
        t->redirections++;
        tele_demander(n, &u);
        return;
    }
    if (avant == TELE_ECRIT && tele_finir(t, entier)) {
        n->etat[0] = 0;
        n->etat_sans_touche = 0;
        ajouter(n->etat, sizeof(n->etat), TEXTE(TELE_FAIT));
        ajouter(n->etat, sizeof(n->etat), " ");
        ajouter(n->etat, sizeof(n->etat), t->tiroir);
        if (t->tiroir[0] && t->tiroir[longueur(t->tiroir) - 1] != ':' && t->tiroir[longueur(t->tiroir) - 1] != '/') ajouter(n->etat, sizeof(n->etat), "/");
        ajouter(n->etat, sizeof(n->etat), t->nom);
        ajouter(n->etat, sizeof(n->etat), " - ");
        ajouter_nombre(n->etat, sizeof(n->etat), (t->ecrits + 1023) / 1024);
        ajouter(n->etat, sizeof(n->etat), " ");
        ajouter(n->etat, sizeof(n->etat), TEXTE(KIO));
        vue_etat(&n->vue, n->etat);
    } else if (t->page || (avant == TELE_DEMANDE && !t->renonce && c->statut >= 400)) {   /* la page, ou celle de l'erreur */
        naviguer(n, &t->url);
    } else {
        etat(n, t->erreur ? TEXTE(TELE_DISQUE) : t->renonce ? TEXTE(TELE_ARRETE) : avant == TELE_ECRIT ? TEXTE(TELE_COUPE) : TEXTE(TELE_REFUSE));
    }
    if (n->sortie) {                                     /* essais */
        noter(n, "fichier ");
        noter(n, n->etat);
        noter(n, "\n");
    }
}

/* Un message par appel, comme recevoir. */
static void tele_recevoir(struct Navigateur *n)
{
    struct Message *m = GetMsg(n->tele.port);
    if (!m) return;
    if (n->tele.port->mp_MsgList.lh_Head->ln_Succ) SetSignal(1UL << n->tele.port->mp_SigBit, 1UL << n->tele.port->mp_SigBit);
    if (m == &n->tele.c->msg) tele_fini(n);
    else tele_paquet(n, (struct Paquet *)m);
}

/* Caravelle s'en va : ce qui arrivait est abandonné. */
static void tele_abandonner(struct Navigateur *n)
{
    struct Telechargement *t = &n->tele;
    if (!t->etat) return;
    chargeur_annuler(t->c);
    while (t->etat) {
        struct Message *m;
        WaitPort(t->port);
        while ((m = GetMsg(t->port))) {
            if (m == &t->c->msg) t->etat = TELE_LIBRE;
            else ReplyMsg(m);
        }
    }
    tele_finir(t, 0);
}

static int peut_quitter(struct Navigateur *n)
{
    return !n->tele.etat || question(n->vue.fenetre, TEXTE(TELE_QUITTER), TEXTE(QUITTER), TEXTE(RESTER));
}

/* La page demandée est un fichier : son chargeur devient celui du téléchargement, avec le paquet p et les messages déjà arrivés. */
static void tele_prendre(struct Navigateur *n, struct Paquet *p)
{
    struct Telechargement *t = &n->tele;
    struct Chargement *c = n->chargement;
    struct Node *m, *suivant;
    if (t->etat || !tele_pret(n)) {
        const char *pourquoi = t->etat ? TEXTE(TELE_DEJA) : TEXTE(MEMOIRE);
        ReplyMsg(&p->msg);
        page_erreur(n, pourquoi);
        n->genre = CONTENU_FICHIER;                      /* le reste est laissé */
        chargeur_annuler(c);
        return;
    }
    n->chargement = t->c;
    t->c = c;
    t->url = n->url;
    t->entier = 1;                                       /* c'est décidé */
    t->page = t->renonce = t->redirections = 0;
    t->erreur = 0;
    t->etat = TELE_DEMANDE;
    Forbid();
    c->retour = t->port;
    c->msg.mn_ReplyPort = t->port;
    PutMsg(t->port, &p->msg);
    for (m = n->port->mp_MsgList.lh_Head; (suivant = m->ln_Succ); m = suivant)
        if (m == &c->msg.mn_Node || m == &c->paquets[0].msg.mn_Node || m == &c->paquets[1].msg.mn_Node) {
            Remove(m);
            AddTail(&t->port->mp_MsgList, m);
        }
    Permit();
    n->en_cours = 0;
    n->revenir = 1;
}

/* La page d'avant celle qui s'est révélée un fichier. */
static void page_avant(struct Navigateur *n)
{
    struct Url u;
    n->a_url = 0;
    if (n->histoire.nb && url_lire(&u, n->histoire.adresse[n->histoire.nb - 1]) == URL_OK) {
        n->histoire.nb--;
        n->redirections = 0;
        n->refreshs = 0;
        aller(n, &u, 0);
    } else {
        accueil(n);
        adresse_montrer(n, "");
    }
}

/* Du HTML de Caravelle dans la page qui arrive. */
static void page_donner(struct Navigateur *n, const char *t, ULONG k)
{
    if (!n->page->moteur) source_garder(n, (const UBYTE *)t, k);
    page_lire(n->page, (const unsigned char *)t, k);
}

/* Du texte, montré tel quel. */
static void texte_lire(struct Navigateur *n, const UBYTE *t, ULONG k)
{
    ULONG i, debut = 0;
    for (i = 0; i < k; i++) {
        const char *r = t[i] == '<' ? "&lt;" : t[i] == '&' ? "&amp;" : NULL;
        if (!r) continue;
        if (i > debut) page_donner(n, (const char *)t + debut, i - debut);
        page_donner(n, r, (ULONG)longueur(r));
        debut = i + 1;
    }
    if (k > debut) page_donner(n, (const char *)t + debut, k - debut);
}

/* Au premier paquet : une page, du texte, une image, ou un fichier à garder. 1 si le paquet n'est plus à lire. */
static int genre_poser(struct Navigateur *n, struct Paquet *p)
{
    struct Chargement *c = n->chargement;
    char nom[FICHIER_NOM], tete[ADRESSE + 160], adresse[ADRESSE];
    if (c->schema == SCHEMA_FICHIER) n->genre = c->type[0] ? CONTENU_PAGE : chemin_genre(c->chemin);
    else if (c->code >= 200 && c->code < 300) n->genre = contenu_genre(c->type, c->disposition, p->donnees, (unsigned long)p->n);
    if (n->genre == CONTENU_FICHIER && !c->disposition[0] && chemin_genre(c->chemin) == CONTENU_TEXTE)   /* un .readme sans type */
        n->genre = contenu_genre("text/plain", "", p->donnees, (unsigned long)p->n);
    if (n->genre == CONTENU_FICHIER) {
        tele_prendre(n, p);
        return 1;
    }
    if (n->genre == CONTENU_PAGE) return 0;
    fichier_nom(nom, "", c->chemin, c->hote);
    tete[0] = 0;
    ajouter(tete, sizeof(tete), "<title>");
    ajouter_echappe(tete, sizeof(tete), nom);
    ajouter(tete, sizeof(tete), "</title>");
    if (n->genre == CONTENU_TEXTE) {
        ajouter(tete, sizeof(tete), "<pre>\n");
    } else {                                             /* sa page la redemande, avec tout ce que fait une image d'une page */
        if (url_ecrire(&n->url, adresse, ADRESSE) <= 0) adresse[0] = 0;
        ajouter(tete, sizeof(tete), "<img src=\"");
        ajouter_echappe(tete, sizeof(tete), adresse);
        ajouter(tete, sizeof(tete), "\">");
    }
    page_donner(n, tete, (ULONG)longueur(tete));
    if (n->genre == CONTENU_IMAGE) chargeur_annuler(c);
    return 0;
}

/* Un paquet de la page : lu à partir de debut ; s'il arrête la page sur une feuille, il est gardé (sans réponse)
   et la feuille demandée. */
static void paquet_lire(struct Navigateur *n, struct Paquet *p, ULONG debut)
{
    ULONG k;
    int i;
    if (!n->type_pose) {
        if (n->chargement->type[0]) page_type(n->page, n->chargement->type);
        n->type_pose = 1;
        if (genre_poser(n, p)) return;
    }
    if (n->genre == CONTENU_TEXTE || n->genre == CONTENU_IMAGE) {
        if (n->genre == CONTENU_TEXTE) texte_lire(n, p->donnees, (ULONG)p->n);
        n->a_disposer = 1;
        ReplyMsg(&p->msg);
        return;
    }
    if (n->page->moteur && n->scripts) scripts_source(n->scripts, p->donnees, (ULONG)p->n);   /* S173 */
    if (!debut && !n->page->moteur) source_garder(n, p->donnees, (ULONG)p->n);   /* pour la relire avec les tailles des images (S47) */
    MESURER(M_LECTURE, k = page_lire(n->page, p->donnees + debut, (unsigned long)p->n - debut));
    if (n->page->moteur) {
        const struct FeuilleMoteur *f;
        n->a_disposer = 1;
        ReplyMsg(&p->msg);
        for (f = n->moteur->feuilles; f && !n->res->neuf; f = f->suivante) if (f->etat == FEUILLE_VOULUE) n->res->neuf = 1;   /* à demander aussitôt */
        return;
    }
    if (page_feuille(n->page)) {
        char ref[HTML_VALEUR_MAX];
        for (i = n->nb_attente; i > 0; i--) n->attente[i] = n->attente[i - 1];   /* gardé en tête */
        n->attente[0] = p;
        n->nb_attente++;
        n->attente_pos = debut + k;
        n->html_arrete = 1;
        ref[0] = 0;
        ajouter(ref, sizeof(ref), page_feuille(n->page));
        if (!feuille_demander(n, ref, &n->url)) lecture_reprendre(n);   /* sans elle */
        return;
    }
    ReplyMsg(&p->msg);
}

/* Arrête le chargement de la page (Échap, l'outil « arrêter ») : les paquets gardés rendus, la feuille en cours
   abandonnée ; la fin de la page arrive ensuite comme d'habitude. */
static void arreter_chargement(struct Navigateur *n)
{
    if (n->page->moteur) res_arreter(n->res);
    attente_rendre(n);
    if (n->feuille_en_cours) chargeur_annuler(n->feuille_ch);
    feuilles_oublier(n);
    if (n->fin_attendue) {                               /* elle était déjà arrivée */
        n->fin_attendue = 0;
        fin_chargement(n);
    } else {
        chargeur_annuler(n->chargement);
    }
}

/* Un message d'un chargeur du moteur d'Horizon : rend 0 si ce n'en est pas un. */
static int horizon_recevoir(struct Navigateur *n, struct Message *m)
{
    unsigned numero = 0;
    const struct Chargement *c = NULL;
    int r;
    MESURER(M_RETOUR, r = res_message(n->res, m, &numero, &c));
    if (r == RES_PAS_A_MOI) return 0;
    if (c) cookies_garder(n, c);
    if (r == RES_DISPOSER) n->a_disposer = 1;
    if (r == RES_TAILLE) n->tailles_neuves = 1;
    if (r == RES_LISTE) n->a_lister = 1;
    if (r == RES_LISTE_LOIN && !n->a_lister) n->a_lister = 2;
    if (c) noter_instant(n, r == RES_DISPOSER ? "feuille" : r == RES_TAILLE ? "taille" : r == RES_LISTE || r == RES_LISTE_LOIN ? "fond" : "venue", c->octets);
    if (r == RES_IMAGE) {
        if (n->sortie) {
            char ligne[64];
            ligne[0] = 0;
            ajouter_nombre(ligne, sizeof(ligne), numero);
            ajouter(ligne, sizeof(ligne), n->res->vues[numero - 1].etat == IMAGE_PRETE ? " 200 " : " 0 ");
            ajouter_nombre(ligne, sizeof(ligne), n->cache.total);
            ajouter(ligne, sizeof(ligne), " 0\n");
            noter(n, ligne);
        }
        if (n->vue.images == n->res->vues) vue_dessiner_image(&n->vue, n->page, numero);   /* bientôt : horizon_avancer */
        noter_instant(n, "image", numero);
#ifdef CARAVELLE_MESURES
        if (numero) {
            const struct ImageMoteur *im = n->moteur->images[numero];
            char l[100];
            int k = longueur(im->ip.src);
            l[0] = 0;
            ajouter(l, sizeof(l), "  y ");
            ajouter_nombre(l, sizeof(l), (ULONG)im->y);
            ajouter(l, sizeof(l), " ");
            ajouter_nombre(l, sizeof(l), im->ip.largeur);
            ajouter(l, sizeof(l), "x");
            ajouter_nombre(l, sizeof(l), im->ip.hauteur);
            ajouter(l, sizeof(l), " ");
            ajouter(l, sizeof(l), im->ip.src + (k > 60 ? k - 60 : 0));
            ajouter(l, sizeof(l), "\n");
            noter(n, l);
        }
#endif
    }
    return 1;
}

/* Un seul paquet par appel (choix A6) : si le réseau va plus vite que l'analyse, l'interface doit quand même
   reprendre la main entre deux paquets pour dessiner, répondre au clavier et à la souris. Quand il reste des
   messages, le signal du port est reposé : Wait rendra la main aussitôt, après les messages d'Intuition. */
static void recevoir(struct Navigateur *n)
{
    struct Message *m;
    int fini = 0, fait;
    GARDE_VERIFIER();
    if ((m = GetMsg(n->port))) {
        if (m == &n->chargement->msg) {
            if (n->genre == CONTENU_IMAGE && n->chargement->annuler) n->chargement->annuler = 0, n->chargement->statut = 200;   /* genre_poser : l'image a sa page */
            cookies_garder(n, n->chargement);            /* avant de suivre une redirection (RC1) */
            if (n->html_arrete || n->nb_attente) n->fin_attendue = 1;   /* après les feuilles (RF1) */
            else fini = 1;
        } else if (n->scripts && (place_faire(n, m), (fait = scripts_message(n->scripts, n->res, m)) != 0)) {   /* S173 */
            if (fait == 2) scripts_finis(n);
            if (fait == 3) page_refaire(n, &n->scripts->finie), memoire_page(n, "refaite");
            if (!n->scripts->occupe && n->res->juste && AvailMem(MEMF_FAST) >= 14UL * MIO) res_serrer(n->res, 0);
            if (!n->scripts->occupe && n->redisposer) n->redisposer = 0, n->a_disposer = n->res->neuf = n->res->revenue = 1, horizon_avancer(n);
            if (!n->scripts->occupe && (n->res->manques || fait == 3)) n->res->revenue = n->res->neuf = 1;
            if (!n->scripts->occupe && n->taille_attend && n->page->moteur) n->taille_attend = 0, page_retailler(n), tout_redessiner(n);
        } else if (n->res && horizon_recevoir(n, m)) {   /* S160 */
        } else if (n->image_ch && m == &n->image_ch->msg) {
            cookies_garder(n, n->image_ch);
            image_fin(n);
        } else if (n->feuille_ch && m == &n->feuille_ch->msg) {   /* RF1 */
            cookies_garder(n, n->feuille_ch);
            feuille_arrivee(n);
        } else if (n->feuille_ch && (struct Paquet *)m >= &n->feuille_ch->paquets[0] &&
                   (struct Paquet *)m <= &n->feuille_ch->paquets[1]) {
            if (n->feuille_en_cours) feuille_ajouter(n, (struct Paquet *)m);
            ReplyMsg(m);
        } else {
            struct Paquet *p = (struct Paquet *)m;
            alea_instant();
#ifdef CARAVELLE_SANS_ANALYSE
            n->page->octets += (unsigned long)p->n;   /* sonde S11 : le transport seul */
            ReplyMsg(m);
#else
            if (n->html_arrete && n->nb_attente < 4) n->attente[n->nb_attente++] = p;   /* RF1 : après la feuille */
            else paquet_lire(n, p, 0);
#endif
        }
    }
    if (n->port->mp_MsgList.lh_Head->ln_Succ) {        /* il reste des messages */
        ULONG s = 1UL << n->port->mp_SigBit;
        SetSignal(s, s);
    }
    if (n->page->moteur) {
        if (fini) fin_chargement(n);
        else horizon_avancer(n);
        if (!n->en_cours || fini) return;
    }
    if (!n->en_cours) return;
    unsigned long nb = page_nb_lignes(n->page);
    if (!n->page->moteur) {
        couleurs_suivre(n);
        vue_dessiner_lignes(&n->vue, n->page, n->examinees, nb);
    }
    n->examinees = nb;
    if (!n->titre_montre && page_titre(n->page)[0] && !n->page->dans_titre) {
        vue_titre(&n->vue, page_titre(n->page));      /* le titre dès qu'il est lu, pas à la fin */
        n->titre_montre = 1;
    }
    if (fini) {
        fin_chargement(n);
    } else if (n->tics - n->tics_etat >= 3) {     /* au plus trois fois par seconde (I5) */
        n->tics_etat = n->tics;
        if (n->chargement->longueur)                     /* la jauge du chargement (S68) */
            vue_progres(&n->vue, (LONG)n->page->octets, (LONG)n->chargement->longueur);
        else
            vue_progres(&n->vue, (LONG)++n->phase, VUE_TOTAL_INCONNU);
        vue_barres(&n->vue, n->page);                    /* la page grandit (S58) */
        n->etat[0] = 0;
        ajouter(n->etat, sizeof(n->etat), TEXTE(CHARGEMENT));
        ajouter(n->etat, sizeof(n->etat), " - ");
        ajouter_nombre(n->etat, sizeof(n->etat), (n->page->octets + 1023) / 1024);
        ajouter(n->etat, sizeof(n->etat), " ");
        ajouter(n->etat, sizeof(n->etat), TEXTE(KIO));
        vue_etat(&n->vue, n->etat);
    }
}

/* Ajoute une adresse en haut d'une pile de HISTOIRE adresses ; la plus ancienne est oubliée si elle est pleine. */
/* La page montrée, au bout de cette pile. */
static void empiler(struct Navigateur *n, struct Pile *p)
{
    if (!n->a_url) return;
    if (p->nb == HISTOIRE) {                             /* la plus ancienne est oubliée */
        CopyMem(p->adresse[1], p->adresse[0], (HISTOIRE - 1) * ADRESSE);
        CopyMem(&p->y[1], &p->y[0], (HISTOIRE - 1) * sizeof(LONG));
        p->nb--;
    }
    p->y[p->nb] = n->y_voulu ? n->y_voulu : n->vue.defilement;
    if (url_ecrire(&n->url, p->adresse[p->nb], ADRESSE) > 0) p->nb++;
}

/* La page arrive : la vue retourne où elle était, dès que la page est assez haute, ou à sa fin ; un défilement y
   renonce. */
static void position_rendre(struct Navigateur *n)
{
    LONG y = n->y_voulu;
    if (n->vue.defilement) n->y_voulu = 0;
    if (!n->y_voulu || (n->en_cours && page_hauteur(n->page) < y + n->vue.hauteur)) return;
    if (n->page->moteur && !n->dispositions) return;     /* pas encore disposée */
    n->y_voulu = 0;
    vue_aller(&n->vue, n->page, y);
}

/* Une nouvelle page demandée (lien, barre d'adresse) : la page actuelle va dans l'histoire, les suivantes sont
   oubliées (I3). */
static void naviguer(struct Navigateur *n, const struct Url *u)
{
    empiler(n, &n->histoire);
    n->suivantes.nb = 0;
    n->redirections = 0;
    n->refreshs = 0;
    aller(n, u, 0);
}

/* Le corps de la prochaine demande : un formulaire en POST. 0 sans la mémoire. */
static int envoi_preparer(struct Navigateur *n, const struct Url *u, const char *corps, ULONG l)
{
    static const char type[] = "Content-Type: application/x-www-form-urlencoded\r\n";
    struct Envoi *e;
    char *t;
    ULONG place = sizeof(type) + URL_HOTE + 40;
    if (n->envoi_voulu) FreeVec(n->envoi_voulu);
    if (u->schema == SCHEMA_FICHIER) { n->envoi_voulu = NULL; return 1; }
    if (!(n->envoi_voulu = e = (struct Envoi *)AllocVec(sizeof(struct Envoi) + place + l, MEMF_ANY))) return 0;
    t = (char *)(e + 1);
    t[0] = 0;
    ajouter(t, (LONG)place, type);
    if (n->a_url && n->url.schema != SCHEMA_FICHIER) {   /* d'où part le formulaire : des sites refusent sans cela */
        ajouter(t, (LONG)place, n->url.schema == SCHEMA_HTTPS ? "Origin: https://" : "Origin: http://");
        ajouter(t, (LONG)place, n->url.hote);
        if (n->url.port != (n->url.schema == SCHEMA_HTTPS ? 443 : 80)) {
            ajouter(t, (LONG)place, ":");
            ajouter_nombre(t, (LONG)place, n->url.port);
        }
        ajouter(t, (LONG)place, "\r\n");
    }
    e->poste = 1;
    e->etranger = !n->a_url || !site_parent(n->url.hote, u->hote);
    e->champs = t;
    e->corps = (UBYTE *)t + place;
    e->corps_n = l;
    if (l) CopyMem((APTR)corps, (APTR)e->corps, l);
    return 1;
}

/* Les champs (S38). champ_fermer : la valeur tapée est gardée dans la page, le gadget retiré, la ligne redessinée. 1 si elle a changé. */
static int champ_fermer(struct Navigateur *n)
{
    struct Champ *c;
    const char *tape;
    int change = 0;
    if (!n->champ_edite) return 0;
    c = page_champ(n->page, n->champ_edite - 1);
    tape = vue_champ_texte(&n->vue);
    if (c && tape) {
        int i;
        change = !memes(tape, c->valeur);
        for (i = 0; tape[i] && i < c->max; i++) c->valeur[i] = tape[i];
        c->valeur[i] = 0;
    }
    vue_champ_fermer(&n->vue);
    n->champ_edite = 0;
    vue_dessiner(&n->vue, n->page);
    return change;
}

/* Le même, et le script qui écoute ce champ l'apprend. */
static void champ_quitter(struct Navigateur *n)
{
    int k = n->champ_edite - 1;
    if (champ_fermer(n)) champ_dire(n, k);
}

/* Un champ choisi (clic, ou Entrée après Tab) : un gadget de saisie à sa place, amené dans la vue au besoin. */
static void champ_editer(struct Navigateur *n, int k)
{
    struct Champ *c = page_champ(n->page, k);
    unsigned long i;
    if (!c || !c->lien) return;
    champ_quitter(n);
    vue_choisir(&n->vue, n->page, NULL, NULL);
    if (n->page->moteur) vue_amener_lien(&n->vue, n->page, c->lien);
    for (i = 0; i < page_nb_lignes(n->page); i++) {
        const struct Ligne *l = page_ligne(n->page, i);
        unsigned m;
        for (m = 0; m < l->nb && l->morceaux[m].lien != c->lien; m++) {}
        if (m < l->nb) {
            vue_amener(&n->vue, n->page, i);
            break;
        }
    }
    if (vue_champ_ouvrir(&n->vue, n->page, c->lien, c->valeur, c->max)) n->champ_edite = k + 1;
}

/* S162 : l'adresse du moteur de recherche, « %s » à la place des mots. DuckDuckGo répond sans JavaScript ; ENV:CaravelleRecherche en donne un autre. */
static const char *moteur_recherche(char *modele, LONG taille)
{
    return GetVar((CONST_STRPTR)"CaravelleRecherche", (STRPTR)modele, taille, 0) > 0 ? modele : DUCKDUCKGO;
}

/* Cette adresse est celle du moteur de recherche, à sa requête près. */
static int est_recherche(const struct Url *u)
{
    char modele[256], adresse[ADRESSE];
    struct Url r;
    const char *a = u->chemin, *b = r.chemin;
    if (url_recherche(moteur_recherche(modele, sizeof(modele)), "", adresse, sizeof(adresse)) < 0 || url_lire(&r, adresse) != URL_OK) return 0;
    while (*a && *a != '?' && *a == *b) a++, b++;
    return (!*a || *a == '?') && (!*b || *b == '?') && u->schema == r.schema && u->port == r.port && memes(u->hote, r.hote);
}

static void chercher(struct Navigateur *n, const char *mots)
{
    char modele[256], adresse[ADRESSE];
    struct Url u;
    while (*mots == ' ') mots++;
    if (!*mots) return;
    if (url_recherche(moteur_recherche(modele, sizeof(modele)), mots, adresse, sizeof(adresse)) < 0 || url_lire(&u, adresse) != URL_OK) {
        etat(n, TEXTE(ADRESSE_INVALIDE));
        return;
    }
    naviguer(n, &u);
}

/* Les options d'un menu déroulant, dans le panneau (panneau.h). */
static int option_ligne(void *ctx, int rang, char *t, int taille)
{
    struct Navigateur *n = (struct Navigateur *)ctx;
    const char *o;
    if (!moteur_option(n->moteur, n->panneau_champ - 1, rang, &o)) return 0;
    t[0] = 0;
    ajouter(t, taille, o);
    return 1;
}

static void option_prise(struct Navigateur *n, int rang)
{
    int k = n->panneau_champ - 1;
    if (n->page->moteur && moteur_choisir(n->moteur, k, rang)) champ_dire(n, k);
    vue_dessiner(&n->vue, n->page);
}

/* Un champ choisi, à la souris, au clavier ou par son étiquette : la saisie d'un texte, une case changée, les options d'un menu. */
static void champ_activer(struct Navigateur *n, int k)
{
    struct Champ *c = page_champ(n->page, k);
    if (!c || c->fixe) return;
    if (c->genre != CHAMP_CASE && c->genre != CHAMP_RADIO && c->genre != CHAMP_CHOIX) {
        champ_editer(n, k);
        return;
    }
    champ_quitter(n);
    if (c->genre == CHAMP_CHOIX) {                       /* RF47 : sans le moteur en arbre, un menu déroulant ne se change pas */
        int x, y, l, h;
        if (!n->page->moteur || !n->page->moteur->pret || !affiche_lien(&n->page->moteur->affiche, c->lien, &x, &y, &l, &h)) return;
        n->panneau_champ = k + 1;
        n->panneau_prise = option_prise;
        panneau_ouvrir(&n->vue, n->vue.gauche + x - n->vue.decalage, n->vue.haut + (int)(y - n->vue.defilement), l, h, option_ligne, n, c->choix);
        return;
    }
    if (page_cocher(n->page, k)) vue_dessiner(&n->vue, n->page);   /* tout de suite ; un script qui l'écoute peut la changer encore */
    if (n->scripts && n->scripts->la && n->page->moteur && moteur_champ_script(n->moteur, k)) scripts_ordre(n->scripts, ORDRE_CLIC, moteur_champ_script(n->moteur, k), NULL);
}

/* Un formulaire en POST : son adresse, sans ses valeurs, qui partent dans le corps. */
static void poster(struct Navigateur *n, int f, const char *bouton)
{
    const struct Formulaire *q = page_formulaire(n->page, f);
    ULONG place = page_formulaire_taille(n->page, f, bouton);
    struct Url u;
    char *corps;
    int l;
    if (!q || url_resoudre(&n->url, q->action && q->action[0] ? q->action : n->url.chemin, &u) != URL_OK) {
        etat(n, TEXTE(ADRESSE_INVALIDE));
        return;
    }
    if (!(corps = (char *)AllocVec(place, MEMF_ANY))) {
        etat(n, TEXTE(MEMOIRE));
        return;
    }
    l = page_formulaire_corps(n->page, f, bouton, corps, (int)place);
    if (l >= 0 && envoi_preparer(n, &u, corps, (ULONG)l)) {
        FreeVec(corps);
        naviguer(n, &u);
        return;
    }
    FreeVec(corps);
    etat(n, TEXTE(FORMULAIRE));
}

/* Entrée dans un champ, ou un bouton : son formulaire part (S38). */
static void soumettre(struct Navigateur *n, int k, const char *bouton)   /* bouton : l'adresse de son lien (PAGE_ENVOI), NULL sans */
{
    char adresse[ADRESSE];
    struct Url u;
    int r;
    if (!bouton && n->scripts && n->scripts->la && moteur_champ_script(n->moteur, k)) {   /* S173 */
        scripts_ordre(n->scripts, ORDRE_ENTREE, moteur_champ_script(n->moteur, k), NULL);
        return;
    }
    if (!n->a_url) {                                     /* la page d'accueil : son seul champ est la recherche */
        const struct Champ *c = page_champ_lu(n->page, bouton ? 0 : k);
        if (c) chercher(n, c->valeur);
        return;
    }
    r = bouton ? page_formulaire_envoyer(n->page, (UBYTE)bouton[1] - 1, bouton + 2, adresse, sizeof(adresse)) :
                 page_formulaire_adresse(n->page, k, adresse, sizeof(adresse));
    if (!(r == PAGE_POST && url_resoudre(&n->url, adresse, &u) == URL_OK && est_recherche(&u))) {   /* le moteur de recherche prend aussi un GET, qui se retrouve dans l'historique */
        int f = bouton ? (UBYTE)bouton[1] - 1 : page_champ_lu(n->page, k)->formulaire;
        const struct Formulaire *q = page_formulaire(n->page, f);
        if (q && q->post) {
            poster(n, f, bouton ? bouton + 2 : NULL);
            return;
        }
    }
    if (r < 0 && r != PAGE_POST) {
        etat(n, TEXTE(FORMULAIRE));
        return;
    }
    if (url_resoudre(&n->url, adresse, &u) != URL_OK) {
        etat(n, TEXTE(ADRESSE_INVALIDE));
        return;
    }
    naviguer(n, &u);
}

/* RF83 : un bouton ☰ : la page est remise en forme, ses menus cachés montrés, ou cachés de nouveau. */
static void menus_basculer(struct Navigateur *n)
{
    if (n->en_cours || !relecture_possible(n)) return;
    if (n->image_en_cours || relecture_en_cours(n)) {    /* après l'image en cours (image_suivante) */
        n->menus_voulus = 1;
        return;
    }
    n->menus_voulus = 0;
    n->menus = !n->menus;
    n->a_relire = 1;
    relire(n);
}

static int sans_adresse(const char *t)                    /* « javascript: void(0) » */
{
    static const char j[] = "javascript:";
    int k;
    for (k = 0; j[k] && (t[k] | 32) == (j[k] | 32); k++) {}
    return !j[k];
}

/* Un bouton qui envoie un formulaire en POST où il n'y a rien à saisir : le script qui l'écoute le remplace presque toujours par une demande à lui (« Refuser » les cookies). */
static int envoi_sans_saisie(struct Navigateur *n, const char *t)
{
    const struct Formulaire *q = *t == PAGE_ENVOI ? page_formulaire(n->page, (UBYTE)t[1] - 1) : NULL;
    int k;
    if (!q || !q->post) return 0;
    for (k = 0; k < page_nb_champs(n->page); k++)
        if (page_champ_lu(n->page, k)->formulaire == (UBYTE)t[1] - 1 && page_champ_lu(n->page, k)->genre != CHAMP_CACHE) return 0;
    return 1;
}

static void suivre_lien(struct Navigateur *n, unsigned lien)
{
    const char *href = page_lien(n->page, lien);
    struct Url u;
    int champ = page_champ_de_lien(n->page, lien);
    if (champ >= 0) {                                    /* un champ : la saisie, pas une adresse (S38) */
        champ_activer(n, champ);
        return;
    }
    if (!href) return;
    if (href[0] == PAGE_SCRIPT) {                        /* S173 : un script l'écoute ; il dira si l'adresse doit être suivie */
        LONG numero = script_de_lien(n, lien);
        const char *t = href + 1;
        while (*t >= '0' && *t <= '9') t++;
        if (n->scripts && n->scripts->la) {
            char chemin[600];
            if (n->res->large_fichiers && moteur_chemin_script(n->moteur, numero, chemin, sizeof(chemin))) scripts_noter_geste(n->scripts, chemin);   /* la mémoire est comptée : ils partiront peut-être */
            champ_quitter(n);
            scripts_ordre(n->scripts, ORDRE_CLIC, numero, NULL);
            return;
        }
        const int seul = !*t || !*++t || (*t == '#' && !t[1]) || sans_adresse(t);
        if (seul || envoi_sans_saisie(n, t)) {           /* rien que son script : il revient, s'il est parti faute de place */
            char chemin[600];
            if (n->scripts && n->scripts->conge && moteur_chemin_script(n->moteur, numero, chemin, sizeof(chemin)) && scripts_geste(n->scripts, chemin)) {
                champ_quitter(n);
                n->res->neuf = 1;
                horizon_avancer(n);
                return;
            }
            if (seul || (n->scripts && n->scripts->conge && (n->scripts->reprise || n->scripts->occupe))) return;
        }
        href = t;
    }
    if (href[0] == PAGE_ETIQUETTE) {
        champ_activer(n, page_etiquette(href));
        return;
    }
    if (href[0] == PAGE_ENVOI) {                         /* un bouton : la saisie en cours d'abord */
        champ_quitter(n);
        soumettre(n, 0, href);
        return;
    }
    if (!n->a_url) {                                     /* la page d'accueil : son lien vers les disques (S167) */
        if (est_a_propos(href)) a_propos(n, href);
        else if (url_lire(&u, href) == URL_OK) naviguer(n, &u);
        return;
    }
    if (memes(href, PAGE_MENU)) {
        menus_basculer(n);
        return;
    }
    int r = url_resoudre(&n->url, href, &u);
    if (r == URL_FRAGMENT) {                             /* dans la page (S160) */
        LONG y = n->page->moteur ? moteur_ancre(n->moteur, href + 1) : -1;
        if (href[0] == '#' && !href[1]) y = 0;
        if (y >= 0) vue_aller(&n->vue, n->page, y);
        return;
    }
    if (r == URL_SCHEMA && n->url.schema == SCHEMA_FICHIER && est_a_propos(href)) { a_propos(n, est_action(href) ? "about:" : href); return; }   /* une page du disque y mène, comme celle d'accueil */
    if (r == URL_SCHEMA) { etat(n, TEXTE(SCHEMA)); return; }
    if (r != URL_OK) { etat(n, TEXTE(ADRESSE_INVALIDE)); return; }
    if (u.schema != SCHEMA_FICHIER && !n->envoi_voulu && chemin_a_garder(u.chemin)) tele_lancer(n, &u, 0);   /* la page reste là */
    else naviguer(n, &u);
}

/* Précédente (vers > 0 = suivante) : la page actuelle passe sur l'autre pile. */
static void parcourir(struct Navigateur *n, int vers)
{
    struct Pile *depart = vers > 0 ? &n->suivantes : &n->histoire;
    struct Url u;
    if (!depart->nb || url_lire(&u, depart->adresse[depart->nb - 1]) != URL_OK) return;
    depart->nb--;
    empiler(n, vers > 0 ? &n->histoire : &n->suivantes);
    n->redirections = 0;
    n->refreshs = 0;
    aller(n, &u, 0);
    n->y_voulu = depart->y[depart->nb];
}

/* --- Les onglets --- */

/* L'onglet montré, gardé tel qu'il est ; NULL sans la mémoire. */
static struct Onglet *onglet_garder(struct Navigateur *n)
{
    struct Onglet *o;
    char adresse[ADRESSE];
    ULONG taille;
    char *t;
    int i;
    adresse[0] = 0;
    if (n->a_url) url_ecrire(&n->url, adresse, ADRESSE);
    else if (est_a_propos(n->adresse_page) && !est_action(n->adresse_page)) ajouter(adresse, ADRESSE, n->adresse_page);
    taille = sizeof(*o) + (ULONG)longueur(adresse) + 1;
    for (i = 0; i < n->histoire.nb; i++) taille += (ULONG)longueur(n->histoire.adresse[i]) + 1;
    for (i = 0; i < n->suivantes.nb; i++) taille += (ULONG)longueur(n->suivantes.adresse[i]) + 1;
    if (!(o = AllocVec(taille, MEMF_ANY | MEMF_CLEAR))) return NULL;
    o->y[0] = n->y_voulu ? n->y_voulu : n->vue.defilement;
    o->nb_histoire = n->histoire.nb;
    o->nb_suivantes = n->suivantes.nb;
    ajouter(o->titre, sizeof(o->titre), page_titre(n->page)[0] ? page_titre(n->page) : adresse);
    CopyMem(adresse, o->adresses, (ULONG)longueur(adresse) + 1);
    t = o->adresses + longueur(adresse) + 1;
    for (i = 0; i < n->histoire.nb + n->suivantes.nb; i++) {
        const struct Pile *p = i < n->histoire.nb ? &n->histoire : &n->suivantes;
        int k = i < n->histoire.nb ? i : i - n->histoire.nb;
        o->y[i + 1] = p->y[k];
        CopyMem((APTR)p->adresse[k], t, (ULONG)longueur(p->adresse[k]) + 1);
        t += longueur(t) + 1;
    }
    return o;
}

/* La rangée d'onglets, telle qu'ils sont. */
static void onglets_dire(struct Navigateur *n)
{
    int i;
    for (i = 0; i < n->nb_onglets; i++)
        if (n->onglets[i]) vue_onglet_titre(&n->vue, i, n->onglets[i]->titre);
    if (vue_onglets(&n->vue, n->onglet + 1, n->nb_onglets)) n->rangee_changee = 1;
}

/* L'onglet rang prend la page ; celui qui la montrait est déjà gardé, ou fermé. */
static void onglet_prendre(struct Navigateur *n, int rang)
{
    struct Onglet *o = n->onglets[rang];
    const char *t = o->adresses + longueur(o->adresses) + 1;
    struct Url u;
    int i;
    attendre_fin(n);
    n->onglets[rang] = NULL;
    n->onglet = rang;
    n->histoire.nb = n->suivantes.nb = 0;
    for (i = 0; i < o->nb_histoire + o->nb_suivantes; i++) {
        struct Pile *p = i < o->nb_histoire ? &n->histoire : &n->suivantes;
        p->y[p->nb] = o->y[i + 1];
        CopyMem((APTR)t, p->adresse[p->nb++], (ULONG)longueur(t) + 1);
        t += longueur(t) + 1;
    }
    n->a_url = 0;
    n->redirections = n->refreshs = 0;
    onglets_dire(n);
    vue_titre(&n->vue, o->titre);
    if (est_a_propos(o->adresses)) a_propos(n, o->adresses);
    else if (o->adresses[0] && url_lire(&u, o->adresses) == URL_OK) {
        aller(n, &u, 0);
        n->y_voulu = o->y[0];
    } else {
        refresh_annuler(n);
        accueil(n);
        vue_securite(&n->vue, 0);
        adresse_montrer(n, "");
        etat(n, TEXTE(PRET));
    }
    FreeVec(o);
}

static void onglet_montrer(struct Navigateur *n, int rang)
{
    if (rang == n->onglet || rang >= n->nb_onglets || !(n->onglets[n->onglet] = onglet_garder(n))) return;
    onglet_prendre(n, rang);
}

/* Un onglet de plus, après les autres, pas encore montré : cette adresse, ou la page d'accueil. */
static int onglet_ajouter(struct Navigateur *n, const struct Url *u)
{
    char adresse[ADRESSE];
    struct Onglet *o = NULL;
    adresse[0] = 0;
    if (u && url_ecrire(u, adresse, ADRESSE) <= 0) return 0;
    if (n->nb_onglets < ONGLETS) o = AllocVec(sizeof(*o) + (ULONG)longueur(adresse), MEMF_ANY | MEMF_CLEAR);
    if (!o) {
        etat(n, TEXTE(ONGLET_PLEIN));
        return 0;
    }
    CopyMem(adresse, o->adresses, (ULONG)longueur(adresse) + 1);
    ajouter(o->titre, sizeof(o->titre), adresse[0] ? adresse : TEXTE(ONGLET_VIDE));
    n->onglets[n->nb_onglets++] = o;
    onglets_dire(n);
    if (u) etat(n, TEXTE(ONGLET_OUVERT));
    return 1;
}

static void onglet_nouveau(struct Navigateur *n)
{
    if (!onglet_ajouter(n, NULL)) return;
    onglet_montrer(n, n->nb_onglets - 1);
    vue_activer_adresse(&n->vue);
}

/* Ferme cet onglet ; 0 pour le dernier, qui ferme Caravelle. */
static int onglet_fermer(struct Navigateur *n, int rang)
{
    int i, montre = rang == n->onglet;
    if (n->nb_onglets < 2) return 0;
    if (!montre) FreeVec(n->onglets[rang]);
    for (i = rang; i < n->nb_onglets - 1; i++) n->onglets[i] = n->onglets[i + 1];
    n->onglets[--n->nb_onglets] = NULL;
    if (!montre) {
        if (rang < n->onglet) n->onglet--;
        onglets_dire(n);
        return 1;
    }
    onglet_prendre(n, rang < n->nb_onglets ? rang : rang - 1);
    return 1;
}

/* L'adresse où mène ce lien, sans la suivre ; 0 pour un champ, un bouton ou un endroit de la page. */
static int lien_adresse(struct Navigateur *n, unsigned lien, struct Url *u)
{
    const char *href = page_lien(n->page, lien);
    if (!href || page_champ_de_lien(n->page, lien) >= 0) return 0;
    if (href[0] == PAGE_SCRIPT) {
        for (href++; *href >= '0' && *href <= '9'; href++) {}
        if (!*href || !*++href) return 0;
    }
    if (href[0] == PAGE_ETIQUETTE || href[0] == PAGE_ENVOI || est_a_propos(href) || memes(href, PAGE_MENU)) return 0;
    return (n->a_url ? url_resoudre(&n->url, href, u) : url_lire(u, href)) == URL_OK;
}

/* --- copier et coller --- */

#define COPIE_MAX 262144

static void copie_dire(struct Navigateur *n, const char *t, LONG taille, const char *quoi)
{
    etat(n, taille > 0 && presse_ecrire(t, taille) ? quoi : TEXTE(COPIE_ECHEC));
}

/* Ctrl-C : ce qui est choisi dans le champ où l'on tape, ou dans la page ; sinon l'adresse de la page. */
static void copier(struct Navigateur *n)
{
    const struct Vue *v = &n->vue;
    char *t;
    LONG l;
    if (vue_saisie_ouverte(v)) {
        if (!(t = AllocVec(ZONE_MAX, MEMF_ANY))) return;
        if ((l = vue_saisie_copier(v, n->page, t, ZONE_MAX)) > 0) copie_dire(n, t, l, TEXTE(COPIE_FAITE));
        FreeVec(t);
    } else if (v->choisi) {
        l = page_texte_choisi(n->page, &n->gabarit, &v->choisi_a, &v->choisi_b, NULL, 0);
        if (l > COPIE_MAX) l = COPIE_MAX;
        if (l <= 0) return;
        t = AllocVec((ULONG)l, MEMF_ANY);
        if (t) page_texte_choisi(n->page, &n->gabarit, &v->choisi_a, &v->choisi_b, t, l);
        copie_dire(n, t, t ? l : 0, TEXTE(COPIE_FAITE));
        FreeVec(t);
    } else if (n->adresse_page[0]) copie_dire(n, n->adresse_page, (LONG)longueur(n->adresse_page), TEXTE(COPIE_ADRESSE));
}

/* Ctrl-V : dans le champ où l'on tape, sinon dans la barre d'adresse. */
static void coller(struct Navigateur *n)
{
    char *t = AllocVec(ZONE_MAX + 1, MEMF_ANY);
    if (t && presse_lire(t, ZONE_MAX + 1) > 0) {
        if (!vue_saisie_ouverte(&n->vue) && n->vue.rivage) vue_activer_adresse(&n->vue);
        vue_saisie_coller(&n->vue, n->page, t);
    }
    FreeVec(t);
}

/* Les touches de l'édition, avec Ctrl ou la touche Amiga droite ; 1 si c'en était une. */
static int touche_edition(struct Navigateur *n, UWORD code, UWORD qualif)
{
    if (qualif & IEQUALIFIER_RCOMMAND) code &= 31;
    if (code == 3 || (code == 24 && vue_saisie_choisie(&n->vue))) {
        copier(n);
        if (code == 24 && vue_adresse_touche(&n->vue, IDCMP_VANILLAKEY, 127, 0) == VUE_SAISIE_NON)
            vue_champ_touche(&n->vue, n->page, IDCMP_VANILLAKEY, 127, 0);
    } else if (code == 22) coller(n);
    else if (code == 1 && !vue_saisie_ouverte(&n->vue)) {   /* dans un champ : sa propre touche */
        struct Ancre a = {0, 0, 0}, b = ANCRE_FIN;
        vue_choisir(&n->vue, n->page, &a, &b);
    } else return 0;
    return 1;
}

/* Le bouton s'enfonce dans la page, hors d'un lien : un double-clic prend un mot, un glissement choisira du texte. */
static void choix_commencer(struct Navigateur *n, WORD x, WORD y, ULONG s, ULONG u)
{
    struct Vue *v = &n->vue;
    struct Ancre a, b;
    int deux = DoubleClick(n->clic_s, n->clic_u, s, u) && x - n->choix_x < 4 && n->choix_x - x < 4 && y - n->choix_y < 4 && n->choix_y - y < 4;
    if (v->choisi) vue_choisir(v, n->page, NULL, NULL);
    n->clic_s = deux ? 0 : s;
    n->clic_u = u;
    n->choix_x = x;
    n->choix_y = y;
    n->choix = 0;
    if (x < v->gauche || x >= v->gauche + v->largeur || y < v->haut || y >= v->haut + v->page_hauteur || !vue_ancre(v, n->page, x, y, &a)) return;
    if (deux) {
        page_ancre_mot(n->page, &a, &b);
        vue_choisir(v, n->page, &a, &b);
        return;
    }
    n->choix_de = a;
    n->choix = 1;
}

/* La souris bouge, bouton enfoncé ; au-delà du haut ou du bas, la page défile. */
static void choix_suivre(struct Navigateur *n, WORD x, WORD y)
{
    struct Vue *v = &n->vue;
    struct Ancre b;
    if (n->choix == 1 && x - n->choix_x < 4 && n->choix_x - x < 4 && y - n->choix_y < 4 && n->choix_y - y < 4) return;
    n->choix = 2;
    if (y < v->haut) {
        vue_defiler(v, n->page, -2 * v->hligne);
        y = v->haut;
    } else if (y >= v->haut + v->page_hauteur) {
        vue_defiler(v, n->page, 2 * v->hligne);
        y = (WORD)(v->haut + v->page_hauteur - 1);
    }
    if (!vue_ancre(v, n->page, x, y, &b)) return;
    if (v->choisi && b.i == v->choisi_b.i && b.j == v->choisi_b.j && b.o == v->choisi_b.o) return;
    vue_choisir(v, n->page, &n->choix_de, &b);
}

/* --- les pages du disque (S167) --- */

/* L'adresse du fichier ou du tiroir de ce nom, s'il existe ; dans : le tiroir d'où il est nommé, 0 pour le courant. Aucune requête « Insérez le volume ». */
static int fichier_nomme(const char *nom, BPTR dans, struct Url *u)
{
    struct Process *moi = (struct Process *)FindTask(NULL);
    APTR fenetre = moi->pr_WindowPtr;
    char complet[URL_CHEMIN];
    BPTR verrou, avant = 0;
    int trouve = 0;
    moi->pr_WindowPtr = (APTR)-1;
    if (dans) avant = CurrentDir(dans);
    if ((verrou = Lock((CONST_STRPTR)nom, ACCESS_READ))) {
        trouve = NameFromLock(verrou, (STRPTR)complet, sizeof(complet)) && url_fichier(complet, u) == URL_OK;
        UnLock(verrou);
    }
    if (dans) CurrentDir(avant);
    moi->pr_WindowPtr = fenetre;
    return trouve;
}

/* « Work:Docs/page.html » : un nom AmigaDOS plutôt qu'une adresse (« nas:8080 », « http://… ») : 1, et l'adresse du fichier, même s'il n'existe pas (la
   page le dira) ; un nom à espaces doit exister, sinon ce sont des mots à chercher. */
static int nom_amigados(const char *t, struct Url *u)
{
    int k, espace = 0;
    char nom[URL_CHEMIN];
    while (*t == ' ') t++;
    for (k = 0; t[k] && k < (int)sizeof(nom) - 1; k++) {
        nom[k] = t[k];
        espace |= t[k] == ' ';
    }
    while (k && nom[k - 1] == ' ') k--;
    nom[k] = 0;
    for (k = 0; nom[k] && nom[k] != ':' && nom[k] != '/'; k++) {}
    if (!k || nom[k] != ':' || nom[k + 1] == '/' || (nom[k + 1] >= '0' && nom[k + 1] <= '9')) return 0;
    if (k == 4 && (nom[0] | 32) == 'f' && (nom[1] | 32) == 'i' && (nom[2] | 32) == 'l' && (nom[3] | 32) == 'e') return 0;   /* « file: » */
    if (fichier_nomme(nom, 0, u)) return 1;
    return !espace && url_fichier(nom, u) == URL_OK;
}

/* Ctrl-O : le sélecteur d'asl.library ; sans elle, la liste des volumes. */
static void ouvrir_fichier(struct Navigateur *n)
{
    static char tiroir[URL_CHEMIN];
    struct Url u;
    struct FileRequester *q;
    struct Screen *s;
    LONG l, h;
    if (!AslBase) AslBase = OpenLibrary((CONST_STRPTR)"asl.library", 39);   /* rendue en quittant */
    if (!AslBase) {
        if (url_lire(&u, "file:///") == URL_OK) naviguer(n, &u);
        return;
    }
    s = n->vue.fenetre->WScreen;                         /* au milieu de l'écran, assez grand pour s'y retrouver */
    l = s->Width / 3 < 320 ? 320 : s->Width / 3;
    h = s->Height * 2 / 3;
    q = AllocAslRequestTags(ASL_FileRequest, ASLFR_Window, (ULONG)n->vue.fenetre, ASLFR_SleepWindow, TRUE, ASLFR_TitleText, (ULONG)TEXTE(OUVRIR),
                            ASLFR_InitialLeftEdge, (s->Width - l) / 2, ASLFR_InitialTopEdge, (s->Height - h) / 2, ASLFR_InitialWidth, l, ASLFR_InitialHeight, h,
                            ASLFR_RejectIcons, TRUE, ASLFR_InitialDrawer, (ULONG)tiroir, TAG_END);
    if (!q) return;
    if (AslRequest(q, NULL)) {
        char nom[URL_CHEMIN];
        int k;
        for (k = 0; q->fr_Drawer[k] && k < (int)sizeof(nom) - 1; k++) nom[k] = tiroir[k] = q->fr_Drawer[k];
        nom[k] = tiroir[k] = 0;
        if (AddPart((STRPTR)nom, q->fr_File, sizeof(nom)) && nom[0] && fichier_nomme(nom, 0, &u)) naviguer(n, &u);
        else etat(n, TEXTE(ABSENT));
    }
    FreeAslRequest(q);
}

/* --- Chercher un mot dans la page (Ctrl-F) --- */

static void mot_ouvrir(struct Navigateur *n)
{
    champ_quitter(n);
    vue_adresse_quitter(&n->vue);
    vue_adresse(&n->vue, n->mot);
    vue_activer_adresse(&n->vue);
    n->cherche = 1;
    etat(n, TEXTE(MOT_INVITE));
}

static void mot_fermer(struct Navigateur *n)
{
    adresse_montrer(n, n->adresse_page);
    if (n->vue.trouve.nb) {
        n->vue.trouve.nb = 0;
        vue_dessiner(&n->vue, n->page);
    }
    etat(n, TEXTE(PRET));
}

/* Le mot tapé, ou le dernier cherché : le premier depuis le haut de la vue, puis à chaque fois le suivant (sens : 1) ou
   le précédent (-1). */
static void mot_aller(struct Navigateur *n, int sens)
{
    struct Trouvaille *t = &n->vue.trouve;
    char mot[MOT_MAX];
    int rang = -1;
    if (!mot_preparer(mot, n->cherche ? vue_texte_adresse(&n->vue) : n->mot)) ajouter(mot, MOT_MAX, n->mot);
    if (!mot[0]) return;
    if (t->nb && memes(mot, n->mot)) rang = t->rang + sens < 0 ? t->total - 1 : t->rang + sens;
    n->mot[0] = 0;
    ajouter(n->mot, MOT_MAX, mot);
    if (page_chercher(n->page, &n->gabarit, n->mot, rang, n->vue.defilement, t)) {
        n->etat[0] = 0;
        ajouter_nombre(n->etat, sizeof(n->etat), t->rang + 1);
        ajouter(n->etat, sizeof(n->etat), " / ");
        ajouter_nombre(n->etat, sizeof(n->etat), t->total);
        ajouter(n->etat, sizeof(n->etat), " - ");
        ajouter(n->etat, sizeof(n->etat), TEXTE(MOT_TOUCHES));
    } else {
        n->etat[0] = 0;
        ajouter(n->etat, sizeof(n->etat), TEXTE(MOT_ABSENT));
    }
    vue_amener_trouve(&n->vue, n->page);
    vue_etat(&n->vue, n->etat);
}

/* L'adresse tapée dans la barre d'adresse (I1), GadTools ou Rivage UI. */
static void adresse_tapee(struct Navigateur *n)
{
    struct Url u;
    const char *tape = vue_texte_adresse(&n->vue);
    if (est_a_propos(tape)) a_propos(n, tape);
    else if (nom_amigados(tape, &u)) naviguer(n, &u);
    else if (url_a_chercher(tape)) chercher(n, tape);
    else if (tape[0] && url_lire(&u, tape) == URL_OK) naviguer(n, &u);
    else if (tape[0]) etat(n, TEXTE(ADRESSE_INVALIDE));
}

/* Le menu de Caravelle, dans le panneau : ses lignes, leur touche. */
enum { MENU_SIGNET, MENU_SIGNETS, MENU_HISTORIQUE, MENU_CHERCHER, MENU_ENREGISTRER, MENU_COPIER, MENU_REGLAGES, MENU_A_PROPOS, MENU_NOUVEAU, MENU_FERMER, MENU_ONGLETS };

static const char *menu_texte(struct Navigateur *n, int rang, const char **touche)
{
    char adresse[ADRESSE];
    *touche = "";
    switch (rang) {
    case MENU_SIGNET:
        *touche = "Ctrl-D";
        return n->a_url && url_ecrire(&n->url, adresse, ADRESSE) > 0 && liste_trouver(&n->signets, adresse) >= 0 ? TEXTE(SIGNET_RETIRER) : TEXTE(SIGNET_AJOUTER);
    case MENU_SIGNETS: *touche = "Ctrl-B"; return TEXTE(SIGNETS);
    case MENU_HISTORIQUE: return TEXTE(HISTORIQUE);
    case MENU_CHERCHER: *touche = "Ctrl-F"; return TEXTE(MOT_CHERCHER);
    case MENU_ENREGISTRER:                               /* un téléchargement à la fois : on peut l'arrêter, ou en demander un */
        if (n->tele.etat) return TEXTE(TELE_ARRETER);
        *touche = "Ctrl-S";
        return TEXTE(ENREGISTRER_PAGE);
    case MENU_COPIER: *touche = "Ctrl-C"; return n->vue.choisi ? TEXTE(COPIER_CHOIX) : TEXTE(COPIER_ADRESSE);
    case MENU_REGLAGES: return TEXTE(REGLAGES);
    case MENU_A_PROPOS: return TEXTE(A_PROPOS);
    case MENU_NOUVEAU: *touche = "Ctrl-T"; return TEXTE(ONGLET_NOUVEAU);
    case MENU_FERMER: *touche = "Ctrl-W"; return TEXTE(ONGLET_FERMER);
    }
    if (n->nb_onglets > 1 && rang < MENU_ONGLETS + n->nb_onglets) {
        const struct Onglet *o = n->onglets[rang - MENU_ONGLETS];
        const char *t = o ? o->titre : page_titre(n->page);
        return t[0] ? t : TEXTE(ONGLET_VIDE);
    }
    return NULL;
}

static int menu_ligne(void *ctx, int rang, char *t, int taille)
{
    struct Navigateur *n = ctx;
    const char *touche, *quoi = menu_texte(n, rang, &touche);
    if (!quoi) return 0;
    t[0] = 0;
    if (rang >= MENU_ONGLETS) {
        ajouter(t, taille, rang - MENU_ONGLETS == n->onglet ? "> " : "   ");
        ajouter_nombre(t, taille, (ULONG)(rang - MENU_ONGLETS + 1));
        ajouter(t, taille, ". ");
    }
    ajouter(t, taille, quoi);
    if (touche[0]) {
        ajouter(t, taille, "  (");
        ajouter(t, taille, touche);
        ajouter(t, taille, ")");
    }
    return 1;
}

static void menu_faire(struct Navigateur *n, int rang)
{
    vue_dessiner(&n->vue, n->page);
    if (rang == MENU_SIGNET) signet_basculer(n);
    else if (rang == MENU_SIGNETS) a_propos(n, "about:signets");
    else if (rang == MENU_HISTORIQUE) a_propos(n, "about:historique");
    else if (rang == MENU_CHERCHER) mot_ouvrir(n);
    else if (rang == MENU_ENREGISTRER && n->tele.etat) tele_arreter(n);
    else if (rang == MENU_ENREGISTRER) page_enregistrer(n);
    else if (rang == MENU_COPIER) copier(n);
    else if (rang == MENU_REGLAGES) a_propos(n, "about:reglages");
    else if (rang == MENU_A_PROPOS) a_propos(n, "about:");
    else if (rang == MENU_NOUVEAU) onglet_nouveau(n);
    else if (rang == MENU_FERMER) onglet_fermer(n, n->onglet);
    else if (rang >= MENU_ONGLETS) onglet_montrer(n, rang - MENU_ONGLETS);
}

static void menu_ouvrir(struct Navigateur *n)
{
    champ_quitter(n);
    n->panneau_prise = menu_faire;
    panneau_ouvrir(&n->vue, vue_outil_x(&n->vue, VUE_OUTIL_MENU), n->vue.haut - 1, 1, 1, menu_ligne, n, 0);
}

/* Un outil du cadre de Rivage (18/12) : précédent, suivant, recharger (arrêter pendant un chargement), accueil. */
static void outil(struct Navigateur *n, int id)
{
    if (id == VUE_OUTIL_PRECEDENT) {
        parcourir(n, -1);
    } else if (id == VUE_OUTIL_SUIVANT) {
        parcourir(n, 1);
    } else if (id == VUE_OUTIL_RECHARGER) {
        if (n->en_cours) {
            arreter_chargement(n);                       /* RF1 : les feuilles aussi */
        } else if (n->a_url) {
            struct Url u = n->url;
            n->redirections = 0;
            if (n->res) n->res->recharger = 1;
            aller(n, &u, 0);
        }
    } else if (id == VUE_OUTIL_ACCUEIL) {
        attendre_fin(n);
        empiler(n, &n->histoire);
        n->suivantes.nb = 0;
        accueil(n);
        adresse_montrer(n, "");
    } else if (id == VUE_OUTIL_MENU) {
        menu_ouvrir(n);
    }
}

/* Tab : le lien suivant après celui qui est choisi (ou depuis le haut de la zone visible), mis en évidence (I4). */
static void lien_suivant(struct Navigateur *n)
{
    if (n->page->moteur) {                               /* S160 : les numéros suivent l'ordre du document */
        unsigned l, haut = 0;
        int x, y, w, h;
        const struct Affiche *a = &n->page->moteur->affiche;
        if (!n->page->moteur->pret) return;
        for (l = n->vue.lien_choisi + 1; l <= n->page->moteur->d.nb_liens; l++) {
            const char *t = page_lien(n->page, l);
            if ((t && t[0] == PAGE_ETIQUETTE) || !affiche_lien(a, l, &x, &y, &w, &h)) continue;   /* une étiquette mène à son champ, qui vient lui-même */
            if (n->vue.lien_choisi || y >= n->vue.defilement) break;
            if (!haut) haut = l;
        }
        if (l > n->page->moteur->d.nb_liens) l = n->vue.lien_choisi ? 0 : haut;
        if (!l) return;
        n->vue.lien_choisi = l;
        if (!vue_amener_lien(&n->vue, n->page, l) && !vue_montrer_lien(&n->vue, n->page, l)) vue_dessiner(&n->vue, n->page);
        return;
    }
    unsigned long i = n->vue.lien_choisi ? n->sel_ligne : page_ligne_a(n->page, n->vue.defilement);
    unsigned actuel = n->vue.lien_choisi, suivant = 0;
    if (actuel && page_au_pixel(n->page)) {              /* RF90 : les colonnes ont leurs lignes mêlées */
        for (i = 0; i < page_nb_lignes(n->page); i++) {
            const struct Ligne *l = page_ligne(n->page, i);
            unsigned k;
            for (k = 0; k < l->nb; k++)
                if (!(l->morceaux[k].style & STYLE_FOND) && l->morceaux[k].lien > actuel &&
                    (!suivant || l->morceaux[k].lien < suivant))
                    suivant = l->morceaux[k].lien;
        }
        if (!suivant) return;
        i = 0;
    }
    for (; i < page_nb_lignes(n->page); i++) {
        const struct Ligne *l = page_ligne(n->page, i);
        unsigned k;
        for (k = 0; k < l->nb; k++) {
            unsigned lien = l->morceaux[k].lien;
            if (l->morceaux[k].style & STYLE_FOND) continue;
            if (lien && lien != actuel && (!actuel || lien > actuel) && (!suivant || lien == suivant)) {
                n->vue.lien_choisi = lien;
                n->sel_ligne = i;
                int amenee = vue_amener(&n->vue, n->page, i);
                if (!vue_montrer_lien(&n->vue, n->page, lien) && !amenee) vue_dessiner(&n->vue, n->page);   /* S57 */
                return;
            }
        }
    }
}

/* Tab dans un champ : le lien suivant ; d'un champ de texte au suivant, la saisie continue. */
static void champ_suivant(struct Navigateur *n)
{
    const struct Champ *c;
    int k;
    lien_suivant(n);
    k = page_champ_de_lien(n->page, n->vue.lien_choisi);
    c = page_champ_lu(n->page, k);
    if (c && (c->genre == CHAMP_TEXTE || c->genre == CHAMP_MOTDEPASSE || c->genre == CHAMP_ZONE)) champ_activer(n, k);
}

/* Tout repeindre : le cadre, la page, les barres et la bande d'état (Horizon : surface neuve, UI_H_REDRAW). */
/* La fenêtre a changé (Horizon), ou la rangée d'onglets : la page à sa nouvelle taille, au même endroit de la lecture ; ses scripts aussi. */
/* La page à la taille de sa fenêtre. */
static void page_retailler(struct Navigateur *n)
{
    struct Repere lu;
    long repere;
    int la;
    if (n->gabarit.largeur == n->vue.largeur && n->moteur->cascade.vue_h == n->vue.page_hauteur) return;
    if (n->moteur->figee && n->scripts && n->scripts->occupe) {   /* elle n'a pas la place de se refaire : quand ses scripts auront fini */
        n->taille_attend = 1;
        return;
    }
    la = n->vue.defilement > 0 && moteur_repere(n->moteur, (int)n->vue.defilement, &lu);
    n->gabarit.largeur = n->vue.largeur;
    moteur_taille(n->moteur, n->vue.largeur, n->vue.page_hauteur);
    n->a_disposer = 1;
    if (n->res) n->res->neuf = 1;                        /* une feuille qu'un @media écartait */
    horizon_avancer(n);
    if (la && !n->a_disposer && (repere = moteur_retrouver(n->moteur, &lu)) >= 0) n->vue.defilement = repere;
    if (n->scripts && n->scripts->la) scripts_ordre(n->scripts, ORDRE_TAILLE, (LONG)n->vue.largeur << 16 | n->vue.page_hauteur, "");
}

static int fenetre_changee(struct Navigateur *n)
{
    if (!vue_surface_changee(&n->vue) && !n->rangee_changee) return 0;
    if (n->rangee_changee && !n->cherche) panneau_fermer();   /* ouvert à l'ancienne place */
    n->rangee_changee = 0;
    if (n->page->moteur && n->gabarit.lisse) page_retailler(n);
    return 1;
}

static void tout_redessiner(struct Navigateur *n)
{
    vue_cadre(&n->vue);
    vue_recaler(&n->vue, n->page);
    vue_dessiner(&n->vue, n->page);
    vue_etat(&n->vue, n->etat);
}

/* L'élément choisi au clavier est une case ou un bouton rond. */
static int case_choisie(const struct Navigateur *n)
{
    const struct Champ *c = page_champ_lu(n->page, page_champ_de_lien(n->page, n->vue.lien_choisi));
    return c && (c->genre == CHAMP_CASE || c->genre == CHAMP_RADIO);
}

static void boucle(struct Navigateur *n, LONG secondes)
{
    struct Window *f = n->vue.fenetre;
    ULONG signal_fenetre = 1UL << f->UserPort->mp_SigBit, signal_port = 1UL << n->port->mp_SigBit;
    ULONG signal_minuterie = n->port_minuterie ? 1UL << n->port_minuterie->mp_SigBit : 0;
    BOOL quitter = FALSE;
    int barre_bouge = 0;                                 /* une barre a bougé dans ce tour de boucle (S58, S69) */
    while (!quitter) {
        LONG page_entiere = n->vue.hauteur - n->vue.hligne;
        ULONG signal_tele = n->tele.port ? 1UL << n->tele.port->mp_SigBit : 0;
        ULONG tous = signal_fenetre | signal_port | signal_minuterie | signal_tele | SIGBREAKF_CTRL_C, s;
        /* S160 : en attendant le réseau, les polices que la page va demander */
        while (n->res && n->en_cours && !n->dispositions && !(SetSignal(0, 0) & tous) && vue_police_avancer(&n->vue)) {}
        s = Wait(tous);
        if (s & SIGBREAKF_CTRL_C) quitter = TRUE;
        if ((s & signal_minuterie) && n->minuterie_en_cours && CheckIO((struct IORequest *)n->minuterie)) {
            WaitIO((struct IORequest *)n->minuterie);
            n->minuterie_en_cours = 0;
            if (n->refresh_prevu && !quitter) refresh_suivre(n);   /* RC1 */
        }
        if (s & signal_port) {
            recevoir(n);
            image_avancer(n);
            panneau_dessiner(&n->vue);                   /* la page a pu être peinte dessous */
        }
        if ((s & signal_port) && relecture_en_cours(n)) relecture_avancer(n);   /* la relecture en flux (S49) */
        if (s & signal_tele) tele_recevoir(n);
        if (n->revenir) {
            n->revenir = 0;
            page_avant(n);
        }
        struct IntuiMessage *m;
        int suite;
        LONG defile = 0;                                 /* S200 : une flèche tenue : ses répétitions déjà arrivées, d'un seul pas */
        while ((m = vue_message(&n->vue, &suite))) {
            if (suite != VUE_MESSAGE_PASSE) {             /* déjà traité par Rivage UI (Horizon, G5) */
                vue_rendre(&n->vue, m);
                if (suite == VUE_MESSAGE_FERMER) {
                    if (!(quitter = peut_quitter(n))) continue;
                    break;
                }
                if (suite == VUE_MESSAGE_REDESSINER) {
                    panneau_fermer();
                    fenetre_changee(n);
                    tout_redessiner(n);
                }
                continue;
            }
            ULONG classe = m->Class;
            UWORD code = m->Code, qualif = m->Qualifier;
            WORD x = m->MouseX, y = m->MouseY;
            struct Gadget *gadget = (struct Gadget *)m->IAddress;
            ULONG trace[4] = {m->Seconds, m->Micros, ((ULONG)(UWORD)x << 16) | (UWORD)y, classe ^ ((ULONG)code << 16)};
            alea_melanger(trace, sizeof(trace));
            vue_rendre(&n->vue, m);
            if (defile && classe != IDCMP_INTUITICKS && classe != IDCMP_MOUSEMOVE && !(classe == IDCMP_RAWKEY && (code == 0x4C || code == 0x4D || code >= 0x80))) {
                vue_defiler(&n->vue, n->page, defile);
                defile = 0;
            }
            if (panneau_ouvert()) {                      /* il passe avant la page */
                int r = panneau_message(&n->vue, classe, code, x, y);
                if (classe == IDCMP_MOUSEBUTTONS && code == SELECTDOWN && n->sortie) {
                    WORD v[2] = {x, y};
                    noter_nombres(n, "clic", v, 2);
                    noter_instant(n, "clique", 0);
                }
                if (r == PANNEAU_LAISSE) {
                    panneau_fermer();
                    vue_dessiner(&n->vue, n->page);
                } else if (r >= 0) {
                    panneau_fermer();
                    n->panneau_prise(n, r);
                }
                if (r != PANNEAU_AILLEURS) continue;
            }
            /* Les barres de défilement d'abord (S69) : la souris, la fenêtre désactivée, les ticks d'une flèche tenue.
               Elles ne changent que leur modèle ; la page les suit à la fin d'un geste, sinon une fois par tour de
               boucle (S58). Les ticks servent aussi au reste de Caravelle. */
            {
                if (classe == IDCMP_MOUSEBUTTONS && code == SELECTDOWN && n->sortie) {
                    WORD v[2] = {x, y};
                    noter_nombres(n, "clic", v, 2);
                    noter_instant(n, "clique", 0);
                }
                int tenue = vue_barre_tenue(&n->vue), axe = vue_barres_message(&n->vue, classe, code, x, y);
                if (axe && classe == IDCMP_MOUSEBUTTONS && code == SELECTDOWN && n->sortie) noter_barre(n, "prise", axe);
                if (axe || tenue) barre_bouge = 1;
                if ((axe || tenue) && !vue_barre_tenue(&n->vue)) {   /* relâchée, annulée, ou un clic sans suivi */
                    vue_barres_suivre(&n->vue, n->page);
                    barre_bouge = 0;
                    if (n->sortie) noter_barre(n, "barre", axe ? axe : tenue);
                }
                if (axe && classe != IDCMP_INTUITICKS) continue;
            }
            if (classe == IDCMP_VANILLAKEY && touche_edition(n, code, qualif)) continue;
            if (n->champ_edite && n->page->moteur && (classe == IDCMP_VANILLAKEY || classe == IDCMP_RAWKEY)) {   /* S160 */
                int k = n->champ_edite - 1, r = vue_champ_touche(&n->vue, n->page, classe, code, qualif);
                if (r == VUE_SAISIE_GARDEE) continue;
                if (r != VUE_SAISIE_NON) {
                    champ_quitter(n);
                    if (r == VUE_SAISIE_ALLER) soumettre(n, k, NULL);
                    else if (code == 9) champ_suivant(n);
                    continue;
                }
            }
            /* Une touche ou un clic qui arrive à la fenêtre : le gadget de saisie n'est plus actif (S38). */
            if (n->champ_edite && (classe == IDCMP_VANILLAKEY || classe == IDCMP_RAWKEY || (classe == IDCMP_MOUSEBUTTONS && code != SELECTUP)))
                champ_quitter(n);
            if (classe == IDCMP_VANILLAKEY || classe == IDCMP_RAWKEY) {   /* le champ d'adresse de Rivage (18/12) */
                int r, sens = qualif & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT) ? -1 : 1;
                if (classe == IDCMP_VANILLAKEY && code == 7) {   /* Ctrl-G */
                    mot_aller(n, sens);
                    continue;
                }
                if (classe == IDCMP_VANILLAKEY && (code == 6 || ((n->cherche || n->vue.trouve.nb) && code == 27))) {   /* Ctrl-F */
                    if (code == 6) mot_ouvrir(n); else mot_fermer(n);
                    continue;
                }
                if (n->cherche && classe == IDCMP_VANILLAKEY && (code == 12 || code == 9 || code == 15)) mot_fermer(n);
                r = vue_adresse_touche(&n->vue, classe, code, qualif);
                if (r == VUE_SAISIE_ALLER && n->cherche) {   /* le mot reste dans la barre : Entrée encore, le suivant */
                    mot_aller(n, sens);
                    vue_activer_adresse(&n->vue);
                } else if (r == VUE_SAISIE_ALLER) adresse_tapee(n);
                if (r != VUE_SAISIE_NON) continue;
            }
            switch (classe) {
            case IDCMP_CLOSEWINDOW:
                quitter = peut_quitter(n);
                break;
            case IDCMP_GADGETUP:
                if (gadget && (gadget->GadgetID == VUE_ID_CHAMP || gadget->GadgetID == VUE_ID_ADRESSE) && (code == 3 || code == 22)) {
                    if (gadget->GadgetID == VUE_ID_ADRESSE && n->champ_edite) champ_quitter(n);
                    touche_edition(n, code, 0);
                    if (code == 3) ActivateGadget(gadget, n->vue.fenetre, NULL);
                } else if (gadget && gadget->GadgetID == VUE_ID_CHAMP && n->champ_edite) {   /* fin de saisie (S38) */
                    int k = n->champ_edite - 1;
                    champ_quitter(n);
                    if (code == 9) champ_suivant(n);
                    else if (code != 0x5F) soumettre(n, k, NULL);   /* Entrée (pas Help) : le formulaire part */
                } else if (gadget && gadget->GadgetID == VUE_ID_ADRESSE) {   /* Entrée dans la barre d'adresse (I1) ; Tab : l'adresse de la page revient */
                    if (code == 9) mot_fermer(n);
                    else if (n->cherche) mot_aller(n, 1);
                    else adresse_tapee(n);
                }
                break;
            case IDCMP_VANILLAKEY:
                if (code == 27) {                       /* Échap : arrête un chargement, sinon quitte (I2) */
                    if (n->en_cours) arreter_chargement(n);   /* RF1 : les feuilles aussi */
                    else if (n->scripts && n->scripts->occupe && !n->scripts->perime) scripts_oublier(n->scripts, n->res), n->scripts->vus = 1;   /* S173 */
                    else if (n->refresh_prevu) {        /* ou le refresh prévu (RC1) */
                        refresh_annuler(n);
                        etat_page(n);
                        vue_etat(&n->vue, n->etat);
                    } else quitter = peut_quitter(n);
                } else if (code == ' ' && n->vue.lien_choisi && case_choisie(n)) {   /* la barre d'espace coche, comme Entrée */
                    suivre_lien(n, n->vue.lien_choisi);
                } else if (code == ' ') {
                    vue_defiler(&n->vue, n->page, (qualif & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT))
                                                  ? -page_entiere : page_entiere);
                } else if (code == 8) {
                    parcourir(n, -1);
                } else if (code == 12) {                /* Ctrl-L */
                    vue_activer_adresse(&n->vue);
                } else if (code == 18) {                /* Ctrl-R */
                    outil(n, VUE_OUTIL_RECHARGER);
                } else if (code == 4) {                 /* Ctrl-D */
                    signet_basculer(n);
                } else if (code == 2) {                 /* Ctrl-B */
                    a_propos(n, "about:signets");
                } else if (code == 20) {                /* Ctrl-T */
                    onglet_nouveau(n);
                } else if (code == 23) {                /* Ctrl-W */
                    if (!onglet_fermer(n, n->onglet)) quitter = peut_quitter(n);
                } else if (code == 14) {                /* Ctrl-N */
                    onglet_montrer(n, (n->onglet + (qualif & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT) ? n->nb_onglets - 1 : 1)) % n->nb_onglets);
                } else if (code == 19) {                /* Ctrl-S */
                    page_enregistrer(n);
                } else if (code == 15) {                /* Ctrl-O */
                    ouvrir_fichier(n);
                } else if (code == 9) {                 /* Tab */
                    lien_suivant(n);
                } else if (code == 13 && n->vue.lien_choisi) {
                    suivre_lien(n, n->vue.lien_choisi);
                } else if (code == 'i' || code == 'I') {   /* les images de la page (S21) */
                    if (n->etat_sans_touche) {           /* l'invitation n'a plus lieu d'être */
                        n->etat[n->etat_sans_touche] = 0;
                        n->etat_sans_touche = 0;
                    }
                    n->touche_images = 1;                /* RC7 : pour celles qui n'ont pas encore leur taille aussi */
                    images_demander(n, 1);
                } else if (code == 'c' || code == 'C') {   /* couleurs de la page ou de Rivage (S26) */
                    couleurs(n, !n->vue.couleurs_page);
                    vue_dessiner(&n->vue, n->page);
                }
                break;
            case IDCMP_RAWKEY: {
                LONG pas = (qualif & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) ? page_entiere : n->vue.hligne;
                if (code == 0x4C) defile -= pas;                                /* flèche haut */
                else if (code == 0x4D) defile += pas;                           /* flèche bas */
                else if (code == 0x59) menu_ouvrir(n);                          /* F10 */
                /* Comme Chrome (S57) : Alt + flèche gauche ou droite, page précédente ou suivante ; sans Alt, la vue
                   défile sur le côté dans une page plus large qu'elle. */
                else if ((code == 0x4F || code == 0x4E) && (qualif & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)))
                    parcourir(n, code == 0x4F ? -1 : 1);
                else if (code == 0x4F || code == 0x4E) {
                    n->vue.dessines = 0;
                    if (vue_decaler(&n->vue, n->page, code == 0x4F ? -40 : 40) && n->sortie) {   /* essais (S59) */
                        char ligne[64];
                        ligne[0] = 0;
                        ajouter(ligne, sizeof(ligne), "decaler ");
                        ajouter_nombre(ligne, sizeof(ligne), n->vue.dessines);
                        ajouter(ligne, sizeof(ligne), " ");
                        ajouter_nombre(ligne, sizeof(ligne), vue_morceaux_visibles(&n->vue, n->page));
                        ajouter(ligne, sizeof(ligne), "\n");
                        noter(n, ligne);
                    }
                }
                break;
            }
            case IDCMP_MOUSEBUTTONS: {
                int ferme, rang;
                if (code == SELECTDOWN) {
                    int id = vue_outil_a(&n->vue, x, y);      /* le cadre de Rivage (18/12) */
                    if (n->cherche && id) mot_fermer(n);
                    if (id == VUE_OUTIL_CHAMP) {
                        vue_adresse_clic(&n->vue, x);
                        break;
                    }
                    vue_adresse_quitter(&n->vue);
                    if (id) {
                        n->outil = id;
                        vue_outil_presser(&n->vue, id);
                        break;
                    }
                    if ((rang = vue_onglet_a(&n->vue, x, y, &ferme)) >= 0) {
                        champ_quitter(n);
                        if (n->cherche) mot_fermer(n);
                        if (ferme) onglet_fermer(n, rang);
                        else onglet_montrer(n, rang);
                        break;
                    }
                    unsigned numero = vue_lien_a(&n->vue, n->page, x, y);
                    struct Url u;
                    if (numero && (qualif & (IEQUALIFIER_CONTROL | IEQUALIFIER_LALT | IEQUALIFIER_RALT | IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) && lien_adresse(n, numero, &u)) {
                        if (qualif & IEQUALIFIER_CONTROL) onglet_ajouter(n, &u);
                        else if (qualif & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)) tele_lancer(n, &u, 0);
                        else {
                            char adresse[ADRESSE];
                            copie_dire(n, adresse, url_ecrire(&u, adresse, ADRESSE), TEXTE(COPIE_ADRESSE));
                        }
                    } else if (numero) suivre_lien(n, numero);
                    else choix_commencer(n, x, y, trace[0], trace[1]);
                } else if (code == MIDDLEDOWN && (rang = vue_onglet_a(&n->vue, x, y, &ferme)) >= 0) {
                    champ_quitter(n);
                    if (n->cherche) mot_fermer(n);
                    onglet_fermer(n, rang);
                } else if (code == MIDDLEDOWN && !vue_outil_a(&n->vue, x, y)) {
                    unsigned numero = vue_lien_a(&n->vue, n->page, x, y);
                    struct Url u;
                    if (numero && lien_adresse(n, numero, &u)) onglet_ajouter(n, &u);
                } else if (code == SELECTUP && n->choix) {
                    choix_suivre(n, x, y);
                    n->choix = 0;
                } else if (code == SELECTUP && n->outil) {   /* l'outil agit s'il est relâché sur lui-même */
                    int presse = n->outil;
                    n->outil = 0;
                    vue_outil_presser(&n->vue, 0);
                    if (vue_outil_a(&n->vue, x, y) == presse) outil(n, presse);
                }
                break;
            }
            case IDCMP_REFRESHWINDOW:
                if (n->vue.rvb) {                         /* les pixels gardés, présentés (G5, S166) */
                    vue_presenter(&n->vue);
                    break;
                }
                if (GadToolsBase) GT_BeginRefresh(f); else BeginRefresh(f);
                n->vue.rafraichissement = 1;          /* pas de région de découpe ici (S48) : ce qui dépasse de la page est recouvert ensuite */
                vue_dessiner(&n->vue, n->page);
                n->vue.rafraichissement = 0;
                vue_cadre(&n->vue);
                vue_etat(&n->vue, n->etat);
                vue_barres(&n->vue, n->page);
                if (GadToolsBase) GT_EndRefresh(f, TRUE); else EndRefresh(f, TRUE);
                break;
            case IDCMP_INTUITICKS:
                n->tics++;
                if (n->choix) choix_suivre(n, x, y);
                if (secondes > 0 && n->tics / 10 >= (ULONG)secondes) quitter = TRUE;
                break;
            }
        }
        if (defile && !quitter) vue_defiler(&n->vue, n->page, defile);
        if (!quitter && n->images_vues && n->images && n->images_vues != n->vue.defilement + 1 && !n->en_cours && !relecture_en_cours(n)) images_voir(n);
        /* Horizon (G5) : la surface renouvelée après la vidange ; un rangement ou une nouvelle taille la déplace. Une
           notification du bureau peut aussi réveiller la tâche sans message. */
        if (!quitter && fenetre_changee(n)) tout_redessiner(n);
        if (!quitter && n->y_voulu) position_rendre(n);
        if (barre_bouge) {                               /* les gestes du tour, en un défilement (S58, S69) */
            vue_barres_suivre(&n->vue, n->page);
            barre_bouge = 0;
        }
        if (!quitter && n->page->moteur && n->res && n->dispositions && n->res->y0 != n->vue.defilement) horizon_avancer(n);   /* S170 : défiler demande les images qui viennent, même page finie */
        if (!quitter && n->res && !n->en_cours && n->dispositions && !n->a_disposer && !n->res_actifs && !(n->scripts && n->scripts->occupe)) {
            struct ScriptsPage *s = n->scripts;
            trous_finis(n);
            if (s && s->la && !s->nb_file && !s->prete && n->page->moteur && n->moteur->figee && res_ecran_manque(n->res)) {   /* S194 : ce qui se voit passe avant des scripts qui dorment */
                noter_instant(n, "images", AvailMem(MEMF_FAST | MEMF_LARGEST) >> 10);
                s->conge = 1;
                scripts_refuser(s);
            }
            systeme_menager(n);
            res_deposer(n->res);
        }
        vue_outils(&n->vue, n->histoire.nb > 0, n->suivantes.nb > 0, n->en_cours);   /* redessinés s'ils changent */
    }
}

/* Deux noms égaux sans tenir compte de la casse (lettres ASCII ; « / » et les chiffres ne changent pas). */
static int meme_nom(const char *a, const char *b)
{
    while (*a && *b && (*a | 32) == (*b | 32)) a++, b++;
    return !*a && !*b;
}

/* Les tailles de la police par défaut, livrées avec elle (S43) : grand, très grand, petit (la normale), titre, géant, intertitre. S200 : aux proportions de Chrome sur un écran
   non entrelacé, aux points deux fois plus hauts que larges ; aux points carrés, le titre et les autres sont la très grande. */
static const char *const grandes_basses[6] = {"CaravelleA/14", "CaravelleA/16", NULL, "CaravelleA/19", "CaravelleA/19", "CaravelleA/19"};
static const char *const grandes_carrees[6] = {"CaravelleA/15", "CaravelleA/20", NULL, NULL, NULL, NULL};

/* Sur un écran en couleurs vraies (Rivage Horizon, G3) : CaravelleC, DejaVu Sans à pixels
   carrés, en 18 rangées (RF56 : DejaVu Sans Condensed 16 px) ; les titres dans les mêmes proportions que CaravelleA. RF39 : le titre
   (36 pixels et plus chez Chrome), 52 rangées (44 px). RF40 : le géant (72 pixels et plus), CaravelleG en quatre
   parties, 131 rangées (112 px) ; sous Horizon seulement. RF53 : titre et géant au plus près des tailles de Chrome
   (45,9 à 48 et 119 pixels). RF52 (S144) : ce jeu sur tous les écrans (le
   jeu de 20 rangées, 17 px, faisait le texte 15 % plus large que Chrome), chaque caractère à sa largeur chez Chrome. */
static const char *const grandes_c18[6] = {"CaravelleC/23", "CaravelleC/30", "CaravelleC/15",   /* RF7 : petite */
                                           "CaravelleC/52", "CaravelleG/131",   /* RF53 */
                                           "CaravelleC/34"};   /* RF61 : l'intertitre, 29 px (30 de Chrome) */

/* Caravelle apporte sa bibliothèque réseau, dans son tiroir : si celle du système manque ou ne sait pas envoyer un corps (2.6), la sienne sert. Tenue ouverte
   jusqu'à la fin : ses chargeurs, qui ouvrent « rivagehttp.library », la trouvent déjà là. NULL : celle du système. */
static struct Library *reseau_ouvrir(void)
{
    static const char nom[] = "rivagehttp.library";
    char chemin[256];
    struct Library *l = OpenLibrary((CONST_STRPTR)nom, 2), *q;
    const int suffit = l && (l->lib_Version > 2 || l->lib_Revision >= 7);
    BPTR f = 0;
    if (l) CloseLibrary(l);
    if (suffit || !GetProgramDir() || !NameFromLock(GetProgramDir(), (STRPTR)chemin, sizeof(chemin) - 40) || !AddPart((STRPTR)chemin, (CONST_STRPTR)"Libs", sizeof(chemin)) ||
        !AddPart((STRPTR)chemin, (CONST_STRPTR)nom, sizeof(chemin)) || !(f = Lock((CONST_STRPTR)chemin, ACCESS_READ))) return NULL;
    UnLock(f);
    Forbid();                                            /* l'ancienne, si personne ne s'en sert, laisse sa place en mémoire */
    if ((q = (struct Library *)FindName(&SysBase->LibList, (CONST_STRPTR)nom)) != NULL && !q->lib_OpenCnt) RemLibrary(q);
    Permit();
    return OpenLibrary((CONST_STRPTR)chemin, 2);
}

int main(void)
{
    LONG secondes = 0, rivage = 0, toutes_images = 0, infos = 0;
    /* La police de la page : CaravelleA (DejaVu Sans 9 rendue lisible, sondes S29 et S30), livrée
       dans PROGDIR:Fonts, ou CaravelleC en couleurs vraies (G3) ; POLICE=nom/hauteur en impose une ;
       POLICE=ECRAN : celle de l'écran. */
    const char *adresse = NULL, *sortie = NULL, *ancres = NULL, *police = "CaravelleA/12";
    int police_donnee = 0;
    struct RDArgs *rd = NULL;
    if (!_WBenchMsg) {
        LONG args[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        rd = ReadArgs("URL,SORTIE/K,SECONDES/N/K,ANCRES/K,RIVAGE/S,POLICE/K,IMAGES/S,INFOS/S", args, NULL);
        if (!rd) return RETURN_FAIL;
        adresse = (const char *)args[0];
        sortie = (const char *)args[1];
        secondes = args[2] ? *(LONG *)args[2] : 0;
        ancres = (const char *)args[3];
        rivage = args[4];
        toutes_images = args[6];
        infos = args[7];
        if (args[5]) {
            police = (const char *)args[5];
            police_donnee = 1;
        }
        if (police[0] && (police[0] | 32) == 'e' && (police[1] | 32) == 'c' && (police[2] | 32) == 'r' &&
            (police[3] | 32) == 'a' && (police[4] | 32) == 'n' && !police[5])
            police = NULL;
    }
    piege_poser();
    garde_pile(1);
    langue_ouvrir();

    int resultat = RETURN_FAIL;
    struct Ecran e = {0};
    struct Navigateur *n = NULL;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    GadToolsBase = OpenLibrary("gadtools.library", 39);
    DiskfontBase = OpenLibrary("diskfont.library", 36);   /* POLICE (S29), et Rivage.font du cadre (18/12) */
    LayersBase = OpenLibrary("layers.library", 39);
    struct Library *reseau = reseau_ouvrir();
    if (IntuitionBase && GfxBase && ecran_ouvrir(&e))
        n = (struct Navigateur *)AllocMem(sizeof(struct Navigateur), MEMF_ANY | MEMF_CLEAR);
    if (n) {
        n->page = (struct Page *)AllocMem(sizeof(struct Page), MEMF_ANY | MEMF_CLEAR);
        n->chargement = (struct Chargement *)AllocMem(sizeof(struct Chargement), MEMF_PUBLIC | MEMF_CLEAR);
        n->image_ch = (struct Chargement *)AllocMem(sizeof(struct Chargement), MEMF_PUBLIC | MEMF_CLEAR);
        n->feuille_ch = (struct Chargement *)AllocMem(sizeof(struct Chargement), MEMF_PUBLIC | MEMF_CLEAR);   /* RF1 */
        n->port = CreateMsgPort();
        reserve_ouvrir(&n->reserve_css, allouer, liberer, NULL, BUDGET_CSS);   /* RF1 */
        n->sortie = sortie;
        if (sortie) ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;   /* un essai n'attend personne : pas de « Volume plein » */
        n->toutes_images = toutes_images != 0;
        {                                                /* S200 : ENV:CaravelleImages à 0 : les grandes, seulement par la touche I ; à 2 : toutes, tout de suite */
            char quoi[4] = "";
            GetVar((CONST_STRPTR)"CaravelleImages", (STRPTR)quoi, sizeof(quoi), 0);
            n->images_sur_touche = quoi[0] == '0';
            if (quoi[0] == '2') n->toutes_images = 1;
        }
        if (n->image_ch && !n->vue.rvb) n->image_ch->priorite = -1;   /* S200 : décoder une image ne ralentit ni le défilement ni la page */
        n->fichier_ancres = ancres ? ancres : "PROGDIR:Caravelle.ancres";
        cache_ouvrir(&n->cache, BUDGET_IMAGES, cache_allouer, cache_liberer, NULL);
        journal_ouvrir(&n->journal, allouer, liberer, NULL, SOURCE_MAX);
        cookies_ouvrir(&n->cookies);                     /* RC1 */
        cookies_retrouver(n);
        listes_retrouver(n);
        if (n->chargement) n->chargement->jar = &n->cookies;
        if (n->image_ch) n->image_ch->jar = &n->cookies;
        if (n->feuille_ch) n->feuille_ch->jar = &n->cookies;
#ifndef CARAVELLE_SANS_REPRISE                           /* la mesure d'avant RC2 : une connexion par demande */
        if (n->chargement) n->chargement->garder = 1;    /* RC2 : les connexions gardées */
        if (n->image_ch) n->image_ch->garder = 1;
        if (n->feuille_ch) n->feuille_ch->garder = 1;    /* RF1 : une connexion pour les feuilles d'un site */
#endif
        minuterie_ouvrir(n);
        alea_instant();
    }
    const char *const *grandes = !police || !meme_nom(police, "CaravelleA/12") ? NULL : e.facteur == 1 ? grandes_basses : grandes_carrees;
    if (n && !police_donnee && vue_couleurs_vraies(e.ecran)) {               /* G3 */
        police = "CaravelleC/18";                        /* RF52 : sur tous les écrans */
        grandes = grandes_c18;
    }
    if (n && n->page && n->chargement && n->port &&
        vue_ouvrir(&n->vue, &e, &n->gabarit, IDCMP_CLOSEWINDOW | IDCMP_RAWKEY | IDCMP_VANILLAKEY |
                                             IDCMP_MOUSEBUTTONS | IDCMP_REFRESHWINDOW | IDCMP_INTUITICKS |
                                             IDCMP_GADGETUP | IDCMP_MOUSEMOVE | IDCMP_INACTIVEWINDOW, police,
                   grandes)) {
        if (n->vue.rvb) n->cache.budget = 3 * BUDGET_IMAGES;   /* RVB24 : autant de pixels gardés (S81) */
        if (n->vue.rvb && n->gabarit.lisse && FindTask(NULL)->tc_Node.ln_Type == NT_PROCESS) {   /* S160 */
            ULONG libre = AvailMem(MEMF_ANY);
            n->moteur = (struct Moteur *)AllocMem(sizeof(struct Moteur), MEMF_ANY | MEMF_CLEAR);
            n->res = n->moteur ? (struct Ressources *)AllocMem(sizeof(struct Ressources), MEMF_ANY | MEMF_CLEAR) : NULL;
            if (n->res && !res_ouvrir(n->res, &n->cache, n->port, &n->ancres, n->fichier_ancres, &n->cookies)) {
                res_fermer(n->res);
                FreeMem(n->res, sizeof(struct Ressources));
                n->res = NULL;
            }
            if (n->res) scripts_ouvrir(n);               /* S173 */
            if (n->res) {                                /* S178 : ENV:CaravelleCache, en Mio ; 0 : rien sur le disque */
                char quoi[12] = "";
                LONG mio = DEPOT_DEFAUT;
                if (GetVar((CONST_STRPTR)"CaravelleCache", (STRPTR)quoi, sizeof(quoi), 0) > 0 && StrToLong((CONST_STRPTR)quoi, &mio) <= 0) mio = DEPOT_DEFAUT;
                depot_ouvrir(&n->res->depot, mio, n->scripts && AvailMem(MEMF_FAST) < SCRIPTS_ETROIT + 24UL * MIO ? ECHANGE_PLACE : 0);   /* leur code qui dort ira sur le même disque */
            }
            if (n->res) n->chargement->priorite = 1;     /* la page elle-même : comme les chargeurs de ressources.c */
            if (n->res) n->cache.budget = libre / 4 > 32UL * 1024UL * 1024UL ? 32UL * 1024UL * 1024UL : libre / 4;
        }
        if (n->vue.rvb && n->image_ch) n->image_ch->img_max_octets = 4UL * CHARGEUR_IMAGE_MAX;   /* S87 */
        page_ouvrir(n->page, &n->gabarit, allouer, liberer, NULL, BUDGET_PAGE);
        css_ouvrir(&n->css, &n->reserve_css, n->gabarit.largeur);   /* RF1 */
        page_css(n->page, &n->css, 0);
        moteur_commencer(n);
        couleurs(n, rivage == 0);                     /* les couleurs de la page par défaut (S27) */
        struct Url u;
        int a_ouvrir = 0;
        if (_WBenchMsg && _WBenchMsg->sm_NumArgs > 1) {  /* une icône de fichier ou de tiroir (S167) */
            const struct WBArg *w = &_WBenchMsg->sm_ArgList[1];
            a_ouvrir = fichier_nomme((const char *)w->wa_Name, w->wa_Lock, &u);
            if (!a_ouvrir) adresse = (const char *)w->wa_Name;
        } else if (adresse && !est_a_propos(adresse)) {
            int k;
            for (k = 0; adresse[k] && !(adresse[k] == ':' && adresse[k + 1] == '/' && adresse[k + 2] == '/'); k++) {}
            a_ouvrir = (!adresse[k] && fichier_nomme(adresse, 0, &u)) || nom_amigados(adresse, &u) || url_lire(&u, adresse) == URL_OK;
        }
        if (infos) {                                     /* S168 : dans le Shell, puis la fin */
            decrire_machine(n, ligne_shell);
        } else if (adresse && est_a_propos(adresse)) {
            a_propos(n, adresse);
            if (n->sortie) ecrire_sortie(n);
        } else if (a_ouvrir) {
            aller(n, &u, 0);
        } else {
            accueil(n);
            if (adresse) etat(n, TEXTE(ADRESSE_INVALIDE));
            if (n->sortie) ecrire_sortie(n);
        }
        if (n->sortie) noter_idcmp(n, "debut");           /* le masque IDCMP avant et après (essais, S61) */
        if (n->sortie) noter_fenetre(n);
        n->nb_onglets = 1;
        if (!infos) boucle(n, secondes), memoire_page(n, "fin");
        if (n->sortie && n->sortie_faite) ecrire_vue(n, ".fin.vue");
        if (n->sortie) noter_idcmp(n, "fin");
        attendre_fin(n);
        tele_abandonner(n);
        cookies_sauver(n, 1);
        listes_sauver(n, 1);
        for (int k = 0; k < n->nb_onglets; k++) if (n->onglets[k]) FreeVec(n->onglets[k]);
        images_liberer(n, 0);
        valeurs_oublier(n);
        if (n->tailles) FreeVec(n->tailles);
        source_liberer(n);
        if (n->sortie && !n->sortie_faite) ecrire_sortie(n);
        page_fermer(n->page);
        if (n->scripts) scripts_fermer(n->scripts, n->res, n->port);   /* S173 */
        pile_rendre(n);
        if (n->res) res_fermer(n->res);
        cache_fermer(&n->cache);
        chargeurs_terminer(n);                           /* avant les ancres, que tient une connexion gardée */
        ancres_liberer(&n->ancres);
        vue_fermer(&n->vue);
        resultat = RETURN_OK;
    }
    if (n) {
        minuterie_fermer(n);
        garde_pile(0);
        if (notes.t) {
            notes_vider(n);
            FreeVec(notes.t);
        }
        journal_vider(&n->journal);
        if (n->port) DeleteMsgPort(n->port);
        if (n->envoi_voulu) FreeVec(n->envoi_voulu);
        if (n->chargement && n->chargement->envoi) FreeVec(n->chargement->envoi);
        if (n->chargement) FreeMem(n->chargement, sizeof(struct Chargement));
        if (n->image_ch) FreeMem(n->image_ch, sizeof(struct Chargement));
        if (n->feuille_ch) FreeMem(n->feuille_ch, sizeof(struct Chargement));
        if (n->tele.port) DeleteMsgPort(n->tele.port);
        if (n->tele.c) FreeMem(n->tele.c, sizeof(struct Chargement));
        if (n->listes) FreeVec(n->listes);
        reserve_vider(&n->reserve_css);
        if (n->palette) FreeMem(n->palette, sizeof(struct Palette));
        if (n->page) FreeMem(n->page, sizeof(struct Page));
        if (n->scripts) FreeMem(n->scripts, sizeof(struct ScriptsPage));
        if (n->res) FreeMem(n->res, sizeof(struct Ressources));
        if (n->moteur) FreeMem(n->moteur, sizeof(struct Moteur));
        FreeMem(n, sizeof(struct Navigateur));
    }
    ecran_fermer(&e);
    if (reseau) CloseLibrary(reseau);
    if (GadToolsBase) CloseLibrary(GadToolsBase);
    if (LayersBase) CloseLibrary(LayersBase);
    if (AslBase) CloseLibrary(AslBase);
    if (DiskfontBase) CloseLibrary(DiskfontBase);
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
    langue_fermer();
    if (rd) FreeArgs(rd);
    return resultat;
}
