/* hote.h : le programme des scripts (sonde S173) : une page HTML et ses scripts entrent, la page telle qu'ils la laissent sort.
 *
 * Rien ici ne connaît l'Amiga ni le PC : l'appelant donne de quoi lire une adresse, l'heure, et la mise en page de Caravelle quand un script
 * demande une mesure. Le temps des minuteries est virtuel ; le vrai n'est que borné. */
#ifndef HOTE_H
#define HOTE_H
#include "bouts.h"
#include "texte_mesure.h"

struct Passant;                      /* cascade.h */
struct ReponseJs { int etat; const char *type; char *texte; unsigned long n; int compile; unsigned long manque; const struct Bout *morceaux; int gzip, prete; };   /* texte : à l'appelant, repris par rendre ; compile : ce qu'il a reçu de compile ; manque, quand rien ne vient : ce que la mémoire a refusé d'un seul tenant, 1 si on ne sait pas; morceaux : un script, à la place de texte, tel qu'il est venu, à rendre aussi (bouts.h) ; prete : à qui les donne, pour rendre */
/* Ce qu'un script demande. genre : "script" (il peut être rendu compilé), "module", "fetch" ou "xhr" ; champs : ses en-têtes, des lignes « Nom: valeur\r\n ». */
struct DemandeJs { const char *adresse, *methode, *corps; unsigned long corps_n; const char *champs, *genre; int partir; unsigned billet; };   /* billet, partir : voir HoteJs.partir */
enum { DEMANDE_LIRE, DEMANDE_PARTIR, DEMANDE_OUBLIER };
struct HoteJs {
    int (*lire)(void *ctx, const struct DemandeJs *d, struct ReponseJs *r);   /* rend 0 si rien ne viendra */
    void (*rendre)(void *ctx, struct ReponseJs *r);
    /* Un script de cette adresse, compilé : à garder à la place de son texte ; octets NULL : celui qui a été rendu ne vaut rien. NULL sans. */
    void (*compile)(void *ctx, const char *adresse, const unsigned char *octets, unsigned long n);
    /* Des adresses que la page va lire, une par ligne : de quoi les demander d'avance ; NULL sans. */
    void (*prevoir)(void *ctx, const char *adresses);
    /* 1 : lire sait faire partir une demande de données sans en attendre la réponse (DEMANDE_PARTIR, avec un billet, jamais 0 ; il rend 1 si c'est fait), la donner plus
       tard (DEMANDE_LIRE, avec le même billet), ou l'oublier (DEMANDE_OUBLIER). */
    int partir;
    /* La géométrie de cette page (geometrie.h) ; NULL sans. Le texte est à l'appelant, bon jusqu'au prochain appel. */
    const char *(*mesurer)(void *ctx, const char *html, unsigned long n, const char *adresse, int largeur, int hauteur, unsigned long *m);   /* celle d'un cadre a les siennes */
    /* La même, sans jamais avoir la page entière : elle vient par morceaux ; préférée à mesurer, NULL sans. fin : nombre, le plus grand data-cvl
       de la page, -1 pour y renoncer ; appelée même si debut a rendu 0. */
    int (*mesure_debut)(void *ctx, const char *adresse, int largeur, int hauteur);
    void (*mesure_suite)(void *ctx, const char *html, unsigned long n);
    const struct TexteMesure *(*mesure_fin)(void *ctx, int nombre, unsigned long *m);
    void (*mesure_lue)(void *ctx);
    unsigned long (*mesure_besoin)(void *ctx);           /* NULL sans */
    int (*nomme)(void *ctx, const char *adresse, const char *nom);   /* mesure_nomme (places.h) ; NULL sans */
    /* La taille naturelle de l'image de cette adresse absolue, 0 sans ; chercher : la demander si elle n'est pas encore là. NULL sans. */
    int (*image)(void *ctx, const char *adresse, int chercher, int *l, int *h);
    /* Là où la mémoire est comptée : un fichier où les fonctions jamais appelées posent leur code (JS_SetCodeFile). ecrire rend la place, 0xFFFFFFFF s'il ne peut pas ; lire rend 0. NULL sans. */
    unsigned int (*echange_ecrire)(void *ctx, const void *t, unsigned int n);
    int (*echange_lire)(void *ctx, unsigned int ou, void *t, unsigned int n);
    void (*journal)(void *ctx, const char *t);
    unsigned long (*heure)(void *ctx);                   /* en ms, depuis n'importe quand */
    const volatile unsigned char *arret;                 /* non nul : tout s'arrête ; NULL sans */
    void *ctx;
    int largeur, hauteur;                                /* la fenêtre, en pixels */
    int mesures;                                         /* combien de mises en page un script peut demander, par page puis par clic */
    unsigned long memoire;                               /* au plus, en octets */
    unsigned long pile;                                  /* celle du programme, pour s'arrêter avant son bout ; 0 : pas de garde */
    unsigned long patience;                              /* ms réelles d'un seul tenant : au-delà, un script tourne sans fin */
    unsigned long total;                                 /* et en tout, par page puis par clic ; 0 : sans borne */
    const char *agent;
    struct Tas *tas;                                     /* tas.h, sur l'Amiga ; NULL ailleurs */
    int bavard;                                          /* 1 : console.log aussi, 2 : la pile des erreurs */
    void (*lu)(void *ctx);                               /* le texte donné à js_charger ne sert plus ; NULL sans */
    unsigned long (*libre)(void *ctx);                   /* la mémoire qui reste, demandée à l'étroit (js_presser) ; NULL sans */
    unsigned long (*reste)(void *ctx);                   /* ce que le système a encore, sans les trous du tas ; NULL sans */
    unsigned long (*grand)(void *ctx);                   /* le plus grand bloc qu'il donnerait maintenant ; NULL sans */
    double maintenant;                                   /* ms depuis 1970, UTC ; 0 : une date fixe, pour les essais */
    int (*vise)(void *ctx, int prof, const struct Passant *p);   /* mesure_vise et mesure_porte (places.h) ; NULL sans */
    int (*porte)(void *ctx, const char *nom, const struct Passant *e, int nb, unsigned char *qui);
    int jetons;                                          /* 1 : la mise en page saura redemander par js_feuille le texte d'un <style> qu'on lui a seulement nommé */
};
void js_fuseau_dire(int minutes, int ete);
int js_fuseau(long long s);                              /* minutes à l'est de Greenwich à cet instant (secondes depuis 1970) : celles de l'hiver, et une heure de plus aux dates d'été de l'Europe si ete ; pour l'Amiga, dont l'horloge n'a pas de fuseau */
struct PageJs;

struct PageJs *js_ouvrir(const struct HoteJs *h, const char *adresse);   /* NULL : la mémoire manque */
int js_charger(struct PageJs *p, const char *html, unsigned long n);     /* lit la page et exécute ses scripts ; 0 : arrêté (temps, mémoire) */
int js_evenement(struct PageJs *p, const char *genre, int numero, const char *valeur);   /* "clic", "valeur", "entree" ; 1 : la page a changé, 0 : non, -1 : arrêté */
void js_avancer(struct PageJs *p, long ms);              /* le temps des minuteries */
/* La page, en UTF-8, sans scripts ; à rendre par js_liberer. NULL si elle n'a plus rien. */
char *js_html(struct PageJs *p, unsigned long *n);
/* La même, par morceaux de 12 Kio au plus : une page fait souvent un mégaoctet, rarement libre d'un seul tenant. recevoir rend 0 s'il n'a plus de place ;
   0 : la page n'a pas pu être écrite en entier. */
int js_html_morceaux(struct PageJs *p, int (*recevoir)(void *ctx, const char *t, unsigned long n), void *ctx);
/* Une page demandée par un script ou un formulaire : « get ADRESSE », « post ADRESSE\nDONNÉES » ; NULL sans. À rendre par js_liberer. */
char *js_aller(struct PageJs *p);
void js_liberer(struct PageJs *p, char *t);
unsigned long js_memoire(const struct PageJs *p);
int js_plein(void);                                      /* un petit bloc a été refusé depuis la dernière fois (avec tas.h seulement) */
void js_presser(struct PageJs *p);                       /* la place manque : au prochain moment sûr, elle rend ce qui peut l'être */
void js_oublier_scripts(struct PageJs *p);              /* plus aucun script ne tournera : leur code s'en va, le document reste ; js_html_morceaux seulement, après elle */
unsigned long js_compile(const struct PageJs *p);        /* ms passées à compiler, pour les essais */
const char *js_feuille(struct PageJs *p, const char *jeton, unsigned long *n);   /* bon jusqu'à la fin de la mesure ; NULL s'il manque */
void js_fermer(struct PageJs *p);
#endif
