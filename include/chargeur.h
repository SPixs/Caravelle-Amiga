/* chargeur.h : un chargement HTTP dans un processus à part (choix A5).
 *
 * Les appels de rivagehttp.library attendent le réseau : ils vivent dans un processus « chargeur », pour que
 * l'interface reste disponible. Le chargeur envoie les octets reçus par paquets sur le port de l'interface. Deux
 * paquets circulent : pendant que l'interface lit l'un, le chargeur remplit l'autre. Quand il a fini, le chargeur
 * renvoie la struct Chargement elle-même sur ce port : à partir de là il n'existe plus, sauf un chargeur gardé (RC2),
 * qui attend la demande suivante avec sa connexion.
 *
 * Une image (palette non nulle, S21) : le chargeur garde le fichier entier sans envoyer de paquet, puis le
 * décode, le réduit à img_largeur × img_hauteur et le trame vers la palette (core/image.h) ; il rend l'image en
 * stylos dans pixels (AllocVec, à libérer par l'interface), et le code du décodeur dans img_code. Avec img_rvb
 * (Rivage Horizon, S81), l'image est rendue en RVB24, sans trame.
 *
 * L'interface doit :
 *   - rendre chaque paquet par ReplyMsg dès qu'elle l'a lu ;
 *   - ne réutiliser ni libérer la struct Chargement qu'après l'avoir reçue en retour. */
#ifndef CHARGEUR_H
#define CHARGEUR_H
#include <exec/ports.h>
#include <exec/tasks.h>
#include "depot.h"
#include "url.h"
#include "trame.h"
#include "echelle.h"
#include "image.h"
#include "cookies.h"
#include "icone.h"

#define CARAVELLE_VERSION "0.7"   /* la même dans app.json */
#define PAQUET_OCTETS 4096
#define CHARGEUR_PILE 131072        /* la pile des essais de rivagehttp.library (http/LISEZMOI.md du kit) */
#define CHARGEUR_SANS_BIBLIOTHEQUE (-100)   /* rivagehttp.library version 2 absente */
#define CHARGEUR_ABSENT (-101)              /* S167 : pas de fichier ni de disque de ce nom ; ni page, ni image, ni texte */
#define CHARGEUR_ILLISIBLE (-102)
#define CHARGEUR_ADRESSE (URL_HOTE + URL_CHEMIN + 16)
#define CHARGEUR_CHAMPS 1024        /* les champs d'une demande : la limite de RH_Request (rivagehttp v2) */
#define CHARGEUR_COOKIES 4096       /* les Set-Cookie d'une réponse : les 4 Kio d'en-têtes gardés par rivagehttp */

struct Paquet {
    struct Message msg;
    LONG n;
    UBYTE donnees[PAQUET_OCTETS];
};

/* Ce qu'un script envoie avec sa demande (S184), dans un seul AllocVec : à qui le tient. */
struct Envoi {
    WORD poste, etranger;           /* par POST ; vers un autre site que celui de la page : sans cookies */
    const char *champs;             /* ses en-têtes, « Nom: valeur\r\n » */
    const UBYTE *corps;
    ULONG corps_n;
};
struct Chargement {
    struct Message msg;             /* envoyé au chargeur, rendu quand il a fini */
    char hote[URL_HOTE];
    UWORD port;
    UWORD schema;
    char chemin[URL_CHEMIN];
    struct MsgPort *retour;         /* le port de l'interface */
    struct Task *tache;             /* le chargeur, pour l'interrompre */
    volatile LONG annuler;
    volatile LONG fini;             /* posé par le chargeur, sous Forbid, juste avant de rendre le message */
    LONG statut;                    /* code HTTP (> 0), ou erreur RH_ (< 0), ou CHARGEUR_SANS_BIBLIOTHEQUE */
    LONG erreur_lecture;            /* une lecture a échoué en cours de route (code RH_), 0 sinon */
    ULONG manque;                   /* S194 : les octets d'un seul tenant que la mémoire a refusés (RH_LIMIT), 0 sinon */
    ULONG octets;
    /* Champs de la réponse, écrits par le chargeur avant le premier paquet (ou avant la fin s'il n'y en a pas). */
    char type[128];                 /* Content-Type ; « multipart/mixed » y dit son séparateur */
    char disposition[256];          /* Content-Disposition : un fichier à garder, et son nom ; vide sans */
    LONG code;                      /* le code HTTP, dès le premier paquet */
    ULONG longueur;                 /* Content-Length (S68) ; 0 s'il manque ou n'est pas un seul nombre */
    LONG frais;                     /* brut (S178) : combien de secondes cette réponse peut resservir (fraicheur.h) */
    UBYTE a_garder;                 /* et si elle peut aller sur le disque */
    char location[CHARGEUR_ADRESSE];/* Location d'une redirection */
    char set_cookie[CHARGEUR_COOKIES]; /* les Set-Cookie, joints par « , » (RC1) ; vide sans */
    char date[40];                  /* l'en-tête Date (S182) : l'heure du serveur, pour ses cookies ; vide sans */
    char refresh[1024];   /* l'en-tête Refresh (RC1) ; vide sans, ou s'il ne tenait pas */
    /* Les cookies (RC1) : le jar de l'interface (NULL : aucun), lu par chargeur_lancer, dans la tâche de l'interface,
       pour écrire les champs de la demande ; le processus chargeur ne lit que champs. */
    const struct Cookies *jar;
    char champs[CHARGEUR_CHAMPS];
    WORD range;                     /* RC5 : où commence la ligne Range dans champs (la dernière), 0 sans */
    UBYTE gzip;                     /* S194 : la demande dit que la réponse peut venir compressée ; le chargeur l'ouvre */
    char referent[1024];    /* RC2 : le Referer, écrit par l'interface (url_referent) ; vide sans */
    /* RC2 : garder (écrit par l'interface, une fois) : le processus reste en vie entre deux demandes et garde la
       connexion réutilisable ; vivant : il attend la demande suivante ; terminer : chargeur_terminer l'arrête.
       Écrits par le chargeur : reprise (cette demande a pris la connexion gardée), ouvertures (connexions ouvertes
       par ce processus depuis le début, pour les essais). */
    UBYTE garder, vivant, terminer, reprise;
    ULONG ouvertures;
    ULONG img_max_octets;               /* un fichier d'image plus gros est abandonné ; 0 : CHARGEUR_IMAGE_MAX */
    /* HTTPS (écrits par l'interface avant le lancement) : ancres de BearSSL, heure Unix UTC, 32 octets neufs. */
    const void *ancres;
    unsigned long nb_ancres;
    unsigned long utc;
    unsigned char graine[32];
    /* Image (S21), écrits par l'interface : palette (NULL pour une page), taille affichée. */
    struct Palette *palette;
    WORD img_largeur, img_hauteur;
    struct Partie img_cadre;             /* S170 : la partie de l'image à montrer (echelle.h) ; l nul : entière */
    UBYTE img_partielle;                 /* S194 : seules les lignes de img_sert (image.h) en sont à garder */
    ULONG img_sert[IMAGE_SERT];
    UBYTE img_fonds;                /* RF81 : la page a des images de fond : une petite image à pixels transparents n'est
                                       que mesurée ; elle est chargée ensuite, sur la couleur de ce qui est derrière */
    UBYTE img_fond[3];              /* la couleur de la page, sous les pixels transparents (PNG, GIF) */
    UBYTE img_rvb;                  /* 1 : l'image en couleurs vraies (S81), sans trame */
    UBYTE img_plans, img_decalage;  /* S200 : rendue en plans (struct ImagePlans), combien ; 0 : un octet par pixel */
    UBYTE *pixels;                  /* écrit par le chargeur : img_hauteur rangées de IMAGE_RANGEE(img_largeur)
                                       stylos (img_rvb : de IMAGE_RANGEE_RVB(img_largeur) octets), ou NULL */
    /* S200 : l'image au fil de sa préparation : ce que pixels sera, et combien de ses rangées, depuis le haut, y sont finies. L'interface est réveillée toutes les huit. Le bloc lui revient par pixels,
       dès qu'une rangée y a été annoncée, même si la suite manque. */
    UBYTE *volatile img_partiel;    /* NULL : pas encore */
    volatile WORD img_pretes;
    LONG img_code;                  /* JPEG_OK (0), un code de jpeg.h, CHARGEUR_IMAGE_MEMOIRE ou _TAILLE */
    /* Une image sans taille (S47), img_largeur à 0 : le chargeur lit le début du fichier jusqu'à connaître sa taille
       (nat_largeur × nat_hauteur, écrits), la complète avec ce que la page donne (attr_largeur, attr_hauteur ; 0 si
       absents) par image_taille_html. Si elle est petite (moins de img_petite pixels de haut, au plus img_max de
       large), il lit la suite et la décode à cette taille, en rangées de hauteur / img_hp (img_largeur et
       img_hauteur écrits) ; sinon il s'arrête là (img_code CHARGEUR_IMAGE_TAILLE). */
    WORD attr_largeur, attr_hauteur, img_max, img_petite, img_hp;
    WORD nat_largeur, nat_hauteur;
    /* RF87 : une icône d'une police de la page (point non nul, écrit par l'interface). Le chargeur garde la dernière police dépliée :
       les autres icônes n'ont pas à la redemander. police_cle : l'empreinte de son adresse. */
    struct Icone icone;
    UBYTE *police;
    ULONG police_octets, police_cle;
    /* S160 (moteur d'Horizon). brut, écrit par l'interface : le fichier entier est rendu dans fichier (AllocVec, fichier_n octets), sans
       paquet ni décodage ; une police (accepte 2) y est rendue dépliée. donne : au contraire, décoder ces octets à img_largeur ×
       img_hauteur, sans réseau ; ils restent à l'interface, jusqu'au retour. opacite : deux rendus, et l'opacité de chaque pixel
       (IMAGE_AVEC_OPACITE, image.h). */
    BYTE priorite;                  /* celle du processus (moteur d'Horizon) : le réseau avant l'interface */
    UBYTE liaison;                  /* seulement ouvrir la connexion : elle servira à la demande suivante */
    volatile UBYTE relie;           /* écrit par le chargeur : la connexion de cette demande est ouverte ; l'interface est réveillée */
    UBYTE brut, accepte, opacite;   /* accepte : 0 une image, 1 une feuille, 2 une police, 3 un script ou des données */
    UBYTE partiel, debut;           /* partiel, écrit par l'interface : une image dont on ne veut que la taille ; faute de place pour elle entière, son début suffit, et debut le dit */
    /* S178 (depot.h). depot, écrit par l'interface : le fichier du disque à lire à la place du réseau, vide sans ; du_depot, écrit par le
       chargeur : il en vient. deposer : au contraire, écrire ces octets là, après avoir effacé ces fichiers-ci ; fait : écrit. adresse : celle
       du fichier, à l'interface jusqu'au retour. */
    char depot[DEPOT_NOM], effacer[DEPOT_EFFACER][DEPOT_NOM];
    WORD nb_effacer;
    const UBYTE *deposer;
    const struct Bout *deposer_bouts;   /* S195 : ou ces morceaux ; deposer_gzip : ils sont dans un gzip */
    UBYTE deposer_gzip;
    ULONG deposer_n, jusque, tics;   /* tics : ce que la lecture a pris */
    const char *adresse;
    UBYTE du_depot, fait;
    /* S195 : en_bouts, écrit par l'interface : un script ; il est rendu dans bouts (bouts.h), tel qu'il est venu, compressé si fichier_gzip le dit, au lieu de fichier. entier : sauf s'il
       vient du disque, où c'est lui compilé. */
    UBYTE en_bouts, entier, fichier_gzip;
    struct Bout *bouts;
    struct Envoi *envoi;            /* NULL sans ; rendu par l'interface au retour */
    const UBYTE *donne;
    ULONG donne_n;
    UBYTE *fichier;
    ULONG fichier_n;
    struct Paquet paquets[2];
};

/* RC5 : le début d'une image demandé pour sa taille (Range), et le plus gros fichier lu en entier par un serveur qui
   l'ignore : le lire coûte moins qu'une connexion neuve (HTTPS : 0,3 à 0,5 s de calcul sur une machine rapide). */
#define CHARGEUR_DEBUT 8192UL
#define CHARGEUR_LIRE_TOUT (128UL * 1024UL)

#define CHARGEUR_IMAGE_MEMOIRE (-50)
#define CHARGEUR_IMAGE_TAILLE (-51)    /* taille seule (S47) : grande image, pas décodée */
#define CHARGEUR_IMAGE_MAX (1024UL * 1024UL)   /* un fichier d'image plus gros est abandonné (img_max_octets 0) */

/* Lance le chargement de u ; FALSE si le processus n'a pas pu être créé (rien n'est alors en cours). */
BOOL chargeur_lancer(struct Chargement *c, struct MsgPort *retour, const struct Url *u);
/* Demande l'arrêt : le chargeur referme sa connexion et rend le message dès que possible. */
UBYTE *image_tasser(UBYTE *pixels, LONG hauteur);      /* S200 : une image en plans, sur un écran qui en a moins de huit : dans un bloc à sa taille, s'il s'en trouve un */
void image_rendre(UBYTE *pixels);                        /* les pixels d'une image décodée : un bloc, ou des bandes (IMAGE_EN_BANDES) */
ULONG image_octets(const UBYTE *pixels, int l, int h);   /* ce qu'ils prennent */
void chargeur_annuler(struct Chargement *c);
/* Arrête un chargeur gardé qui attend (rien n'est en cours) : il ferme sa connexion et rend le message sur retour,
   puis n'existe plus. FALSE s'il n'y en a pas (le message ne reviendra pas). */
BOOL chargeur_terminer(struct Chargement *c, struct MsgPort *retour);
#endif
