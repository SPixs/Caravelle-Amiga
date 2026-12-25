/* cache.h : les images décodées, gardées par adresse et taille affichée (étape « Images », sonde S23).
 *
 * Une image du cache est l'image finale, en stylos de l'écran, à sa taille affichée : elle se redessine sans
 * demande au serveur ni décodage. Le cache a un budget (docs/CODE.md, « La mémoire » : 768 Kio) : quand il est
 * dépassé, les images les plus anciennement vues sont oubliées, sauf celles de la page affichée, que la vue
 * dessine encore. Aucune allocation propre : l'appelant donne ses fonctions. */
#ifndef CACHE_H
#define CACHE_H

struct CacheImage {
    struct CacheImage *suivante;
    unsigned char *pixels;          /* donnés par l'appelant ; le cache les rend par liberer */
    unsigned long octets;           /* la taille des pixels, comptée dans le budget */
    unsigned long vue;              /* l'horloge du cache à la dernière vue */
    unsigned long taille_entree;    /* les octets de cette entrée elle-même */
    int largeur, hauteur;
    int page;                       /* utilisée par la page affichée : jamais oubliée */
    char adresse[1];                /* allouée à sa longueur */
};

typedef void *(*CacheAllouer)(void *ctx, unsigned long n);
typedef void (*CacheLiberer)(void *ctx, void *p, unsigned long n);

struct Cache {
    struct CacheImage *tete;
    unsigned long total, budget, horloge;   /* total : les octets de pixels gardés */
    unsigned nombre;
    CacheAllouer allouer;
    CacheLiberer liberer;
    void *ctx;
};

void cache_ouvrir(struct Cache *c, unsigned long budget, CacheAllouer allouer, CacheLiberer liberer, void *ctx);
/* L'image de cette adresse et de cette taille, marquée vue et de la page affichée ; NULL si elle n'y est pas. */
const struct CacheImage *cache_trouver(struct Cache *c, const char *adresse, int largeur, int hauteur);
/* Ajoute une image de la page affichée ; le cache prend les pixels (s'il l'avait déjà, il rend les nouveaux et
   garde l'ancienne). Puis il oublie les plus anciennes hors de la page tant que le budget est dépassé. Rend
   l'entrée, ou NULL si elle n'a pas pu être allouée (les pixels sont alors rendus). */
const struct CacheImage *cache_ajouter(struct Cache *c, const char *adresse, int largeur, int hauteur,
                                       unsigned char *pixels, unsigned long octets);
/* Oublie l'image qui a ces pixels, même de la page affichée : l'appelant ne les dessine plus. */
void cache_retirer(struct Cache *c, const unsigned char *pixels);
/* Revient dans son budget (qui vient de baisser) : les images hors de la page affichée s'en vont. */
void cache_reduire(struct Cache *c);
/* La page affichée change : ses images ne sont plus protégées ; le cache revient dans son budget. */
void cache_nouvelle_page(struct Cache *c);
void cache_deproteger(struct Cache *c);                /* la même, sans rien oublier encore : cache_trouver protégera celles qui resservent */
/* Rend tout. */
void cache_fermer(struct Cache *c);
#endif
