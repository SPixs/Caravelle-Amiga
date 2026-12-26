/* hote.h : le programme des scripts (sonde S173) : une page HTML et ses scripts entrent, la page telle qu'ils la laissent sort.
 *
 * Rien ici ne connaît l'Amiga ni le PC : l'appelant donne de quoi lire une adresse, l'heure, et la mise en page de Caravelle quand un script
 * demande une mesure. Le temps des minuteries est virtuel ; le vrai n'est que borné. */
#ifndef HOTE_H
#define HOTE_H

struct Passant;                      /* cascade.h */
struct ReponseJs { int etat; const char *type; char *texte; unsigned long n; int compile; };   /* texte : à l'appelant, repris par rendre ; compile : ce qu'il a reçu de compile */
/* Ce qu'un script demande. genre : "script" (il peut être rendu compilé), "module", "fetch" ou "xhr" ; champs : ses en-têtes, des lignes « Nom: valeur\r\n ». */
struct DemandeJs { const char *adresse, *methode, *corps; unsigned long corps_n; const char *champs, *genre; };
struct HoteJs {
    int (*lire)(void *ctx, const struct DemandeJs *d, struct ReponseJs *r);   /* rend 0 si rien ne viendra */
    void (*rendre)(void *ctx, struct ReponseJs *r);
    /* Un script de cette adresse, compilé : à garder à la place de son texte ; octets NULL : celui qui a été rendu ne vaut rien. NULL sans. */
    void (*compile)(void *ctx, const char *adresse, const unsigned char *octets, unsigned long n);
    /* Des adresses que la page va lire, une par ligne : de quoi les demander d'avance ; NULL sans. */
    void (*prevoir)(void *ctx, const char *adresses);
    /* La géométrie de cette page (geometrie.h) ; NULL sans. Le texte est à l'appelant, bon jusqu'au prochain appel. */
    const char *(*mesurer)(void *ctx, const char *html, unsigned long n, const char *adresse, int largeur, int hauteur, unsigned long *m);   /* celle d'un cadre a les siennes */
    /* La même, sans jamais avoir la page entière : elle vient par morceaux ; préférée à mesurer, NULL sans. fin : nombre, le plus grand data-cvl
       de la page, -1 pour y renoncer ; appelée même si debut a rendu 0. */
    int (*mesure_debut)(void *ctx, const char *adresse, int largeur, int hauteur);
    void (*mesure_suite)(void *ctx, const char *html, unsigned long n);
    const char *(*mesure_fin)(void *ctx, int nombre, unsigned long *m);
    int (*nomme)(void *ctx, const char *adresse, const char *nom);   /* mesure_nomme (places.h) ; NULL sans */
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
    double maintenant;                                   /* ms depuis 1970, UTC ; 0 : une date fixe, pour les essais */
    int (*vise)(void *ctx, int prof, const struct Passant *p);   /* mesure_vise et mesure_porte (places.h) ; NULL sans */
    int (*porte)(void *ctx, const char *nom, const struct Passant *e, int nb, unsigned char *qui);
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
/* La même, par morceaux de 32 Kio au plus : une page fait souvent un mégaoctet, rarement libre d'un seul tenant. recevoir rend 0 s'il n'a plus de place ;
   0 : la page n'a pas pu être écrite en entier. */
int js_html_morceaux(struct PageJs *p, int (*recevoir)(void *ctx, const char *t, unsigned long n), void *ctx);
/* Une page demandée par un script ou un formulaire : « get ADRESSE », « post ADRESSE\nDONNÉES » ; NULL sans. À rendre par js_liberer. */
char *js_aller(struct PageJs *p);
void js_liberer(struct PageJs *p, char *t);
unsigned long js_memoire(const struct PageJs *p);
unsigned long js_compile(const struct PageJs *p);        /* ms passées à compiler, pour les essais */
void js_fermer(struct PageJs *p);
#endif
