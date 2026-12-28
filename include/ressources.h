/* ressources.h : ce qu'une page de Rivage Horizon va chercher (sonde S160) : ses feuilles, ses polices d'icônes, ses images.
 *
 * Plusieurs chargeurs (chargeur.h) à la fois, chacun avec sa connexion gardée, rapportent des fichiers entiers ; un autre, sans
 * réseau, décode les images à leur taille affichée. Ce qui est à l'écran d'abord, le reste ensuite. Les fichiers restent en mémoire
 * d'une page à l'autre, dans un budget ; les images décodées aussi (cache.h). Rien n'attend : une nouvelle page laisse finir, ou
 * annule, ce que l'ancienne avait demandé. */
#ifndef RESSOURCES_H
#define RESSOURCES_H
#include "ancres.h"
#include "cache.h"
#include "chargeur.h"
#include "moteur.h"
#include "scripts_js.h"
#include "vue.h"

#define RES_CHARGEURS 6              /* demandes au plus à la fois */
#define RES_PAR_SITE 3               /* et par site : chacune y a sa connexion */
/* Les priorités, celle de l'interface étant 0. À égalité, chacun attendrait la fin du tour (80 ms) d'un décodage : le réseau d'abord, qui
   calcule peu et souvent, puis le décodage des images à l'écran, l'interface, et le décodage des autres. */
#define RES_PRIORITE 2
#define RES_PRIORITE_ECRAN 1
#define RES_PRIORITE_LOIN (-2)       /* après les scripts (-1, S173) */
#define RES_FICHIERS_OCTETS (6UL * 1024UL * 1024UL)   /* les fichiers gardés, tels que reçus : au moins ; un huitième de la Fast libre (S178) */
#define RES_FICHIERS_MAX (24UL * 1024UL * 1024UL)

enum { FICHIER_RIEN, FICHIER_EN_COURS, FICHIER_LA, FICHIER_ECHEC };
struct Telecharge {
    struct Telecharge *suivant;
    char *adresse;                   /* absolue ; ou l'image elle-même (« data: », « svg: ») */
    ULONG empreinte, n, age;
    UBYTE *octets;
    struct Bout *bouts;              /* S195 : un script, à la place d'octets : en morceaux, tel qu'il est venu ; n : ce qu'ils tiennent, compressés si gzip le dit */
    UBYTE gzip;
    WORD nat_l, nat_h;               /* une image : sa taille naturelle, 0 sans */
    UBYTE souple;                    /* des proportions seulement (image_dimensions) */
    UBYTE etat, police, pris;        /* pris : un décodage le lit */
    UBYTE epingle;                   /* une police dont la page affichée dessine les lettres */
    UBYTE veut;                      /* dans ce tour : demandé, et combien c'est pressé */
    LONG loin;
    /* S173 : une feuille, un script, des données : ce qu'en disait la réponse. */
    UBYTE texte;                     /* TEXTE_… ; 0 : une image ou une police */
    UBYTE prevu;                     /* un script que la page va lire */
    UBYTE avance;                    /* S194 : demandé d'avance par le programme des scripts, qui ne l'a pas encore lu : il reste là */
    ULONG rang;                      /* et dans quel ordre il le lira ; 0 : ce qui n'attend pas son tour */
    UBYTE module;                    /* demandé en texte */
    UBYTE compile, gardable;         /* un script : octets, c'est lui compilé ; son site permet de le garder */
    UBYTE a_deposer, depose;         /* S178 : à écrire sur le disque ; un chargeur l'écrit */
    UBYTE perime;                    /* « recharger » l'a écarté, alors qu'on le lisait encore */
    UBYTE manque;                    /* combien de fois la mémoire a manqué pour lui */
    ULONG voulus;                    /* S194 : et les octets d'un seul tenant qu'il lui fallait (Chargement.manque) */
    UBYTE prete;                     /* le programme des scripts lit ce texte-là, sans copie (S177) ; des morceaux : combien de fois */
    int visite;                      /* celle où il est venu */
    ULONG jusque;                    /* heure Unix où il faudra le redemander (S178) ; 0 : le site n'en dit rien */
    WORD statut;
    char type[128];
    struct Envoi *envoi;             /* des données : ce que le script envoie avec, jusqu'au départ ; NULL sans */
    char *finale;                    /* son adresse après une redirection (AllocVec), NULL sans */
};
enum { TEXTE_FEUILLE = 1, TEXTE_SCRIPT, TEXTE_DONNEES };
struct Renvoi {                      /* une adresse telle qu'écrite dans la page : son fichier */
    struct Renvoi *suivant;
    ULONG empreinte;
    struct Telecharge *f;
    WORD l, h;                       /* une icône : la taille de son dessin ; -1 : pas encore */
    char src[1];
};
struct Ressources {
    struct Chargement *c[RES_CHARGEURS], *local;
    struct { UBYTE genre, suites; void *objet; } t[RES_CHARGEURS];   /* 1 : une feuille ; 2 : un fichier ; 3 : une connexion d'avance ; 4 : le disque ; 5 : il s'arrête */
    struct Depot depot;              /* S178 */
    char ecrite[RES_CHARGEURS][CHARGEUR_ADRESSE + 8];   /* l'adresse que chacun lit, pour le disque */
    int sans_depot;                  /* cette page a été « rechargée » : tout vient du réseau */
    ULONG du_depot, deposes;         /* pour les essais */
    int local_actif, local_generation;
    unsigned local_numero;
    struct Telecharge *local_f;
    char local_cle[1200];
    int generation;                  /* une par page */
    int visite;                      /* la même, mais une page refaite par ses scripts n'en change pas (S173) */
    struct BesoinJs *besoin;         /* ce que le programme des scripts attend, et le fichier qui le lui donnera */
    struct Telecharge *attendu;
    struct Moteur *m;
    struct Url base;                 /* celle des adresses de la page (<base>, sinon elle-même) */
    const struct Url *page;
    int prete;                       /* elle a une adresse */
    struct Telecharge *fichiers;
    int revenue;                     /* de la mémoire vient d'être rendue : de quoi reprendre ce qui en a manqué */
    ULONG octets, plafond, horloge, manques;
    ULONG large_images, large_fichiers;   /* serré : les quotas d'avant, 0 sinon */
    UBYTE juste;                     /* serré au plus juste : 1, seulement ce qui se voit ; 2, rien, tant que les scripts tournent */
    int recharger;                   /* écrit par l'appelant : la prochaine page redemande tout */
    struct Renvoi *renvois[256];
    struct Reserve reserve;          /* les renvois */
    struct ImageVue *vues;           /* par numéro d'image, moins un */
    unsigned nb_vues, places;
    struct Cache *cache;
    struct MsgPort *port;
    struct Ancres *ancres;
    const char *fichier_ancres;
    const struct Cookies *jar;
    int neuf, reliees;               /* quelque chose a changé depuis le dernier res_avancer ; les connexions ouvertes alors */
    LONG y0, y1;                     /* les siens */
    int a_retoucher;                 /* la place des boîtes est juste à peu de chose près (AFFICHE_RETOUCHE) */
    int polices_neuves;              /* des lettres de la page sont arrivées : la mise en page est à refaire */
    int sites, montree;              /* les sites du moteur déjà reliés ; la page a été montrée une première fois */
    int occupee;                     /* écrit par l'appelant : la page arrive, ou il a à peindre : le calcul est pour lui */
    int scripts;                     /* écrit par l'appelant : ceux de la page s'exécutent (S173) : le reste charge plus doucement */
    int muette;                      /* plus rien à demander (arrêt) */
    ULONG rangs;                     /* le dernier donné (Telecharge.rang) */
    int feuilles_refusees;           /* S194 : combien de fois la mémoire a manqué pour une feuille de cette page */
    UBYTE sobre;                     /* S194 : la page se dispose dans une mémoire empruntée : ses feuilles et ses lettres d'abord, aucune image */
    ULONG demandes, feuilles;        /* pour les essais */
};

/* Ce qu'un message rendu a apporté. */
enum { RES_PAS_A_MOI, RES_RIEN, RES_DISPOSER, RES_TAILLE, RES_LISTE, RES_LISTE_LOIN, RES_IMAGE };
/* RES_TAILLE : celle d'une image dont la place des boîtes dépend ; RES_LISTE : seulement ce qui se peint en dépend, à l'écran ou loin de lui. */

/* Rien ne presse : un fichier de plus sur le disque, ou l'index s'ils y sont tous. */
void res_deposer(struct Ressources *r);
int res_ouvrir(struct Ressources *r, struct Cache *cache, struct MsgPort *port, struct Ancres *ancres, const char *fichier_ancres, const struct Cookies *jar);
/* Une nouvelle page, avec ce moteur ; page : son adresse (NULL : une page interne, sans réseau). */
void res_page(struct Ressources *r, struct Moteur *m, const struct Url *page);
/* La même page, refaite par ses scripts : ses feuilles et ses images sont déjà là (S173). */
void res_prets_rendus(struct Ressources *r);   /* il a oublié sa page */
void res_page_refaite(struct Ressources *r, struct Moteur *m);
/* Ce que le programme des scripts demande : il lui sera répondu, tout de suite ou plus tard ; ou plus du tout. */
void res_besoin(struct Ressources *r, struct BesoinJs *b);
void res_besoin_lacher(struct Ressources *r);
/* Un script que la page va lire (son adresse telle qu'écrite, l lettres) : après ce qui est à l'écran, avant le reste. */
void res_prevoir(struct Ressources *r, const char *src, int l);
/* Les scripts d'une page manquent de mémoire : fichiers et images décodées réduits, jusqu'à la page suivante ; ce que cela peut rendre. */
void res_serrer(struct Ressources *r, int fort);
ULONG res_serrable(const struct Ressources *r);
void res_alleger(struct Ressources *r, ULONG octets);   /* ne garder que ces octets de fichiers, au plus ; les plus anciens s'en vont */
/* Un message du port : RES_PAS_A_MOI, ou ce qu'il apporte ; *numero : l'image prête ; *c : le chargeur, pour ses cookies. */
int res_message(struct Ressources *r, struct Message *m, unsigned *numero, const struct Chargement **c);
/* Après chaque mise en page : les images déjà décodées reprennent leur place ; 1 s'il y en a de nouvelles à l'écran. */
int res_disposee(struct Ressources *r);
/* La page vient d'être montrée : ce qui se faisait dans l'ombre peut se presser. */
void res_montree(struct Ressources *r);
/* Demande ce qui manque, ce qui touche [y0, y1) d'abord. Rend le nombre de demandes en cours. */
int res_avancer(struct Ressources *r, LONG y0, LONG y1);
/* A-t-il quelque chose de neuf à faire : un message reçu, une connexion ouverte ? */
int res_neuf(struct Ressources *r);
/* Des tailles d'images qui changent la mise en page sont-elles en route, à l'écran ? */
int res_tailles_attendues(const struct Ressources *r, LONG y1);   /* au-dessus de y1 */
/* Des images de l'écran sont-elles encore à charger ou à décoder ? */
int res_ecran_attend(const struct Ressources *r);
/* Une image de l'écran que la mémoire a refusée, plusieurs fois. */
int res_ecran_manque(const struct Ressources *r);
/* La taille d'une image, pour le moteur (ctx : le Ressources). */
int res_taille(void *ctx, const char *src, int *l, int *h);
int site_parent(const char *a, const char *b);          /* deux hôtes du même site */
void res_arreter(struct Ressources *r);              /* Échap : ce qui est en route est abandonné */
void res_fermer(struct Ressources *r);               /* attend les chargeurs, rend tout */
#endif
