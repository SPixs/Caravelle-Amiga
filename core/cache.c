/* cache.c : les images décodées, gardées par adresse et taille affichée (cache.h). */
#include "cache.h"

void cache_ouvrir(struct Cache *c, unsigned long budget, CacheAllouer allouer, CacheLiberer liberer, void *ctx)
{
    c->tete = 0;
    c->total = 0;
    c->budget = budget;
    c->horloge = 0;
    c->nombre = 0;
    c->allouer = allouer;
    c->liberer = liberer;
    c->ctx = ctx;
}

static int egales(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

const struct CacheImage *cache_trouver(struct Cache *c, const char *adresse, int largeur, int hauteur)
{
    struct CacheImage *e;
    for (e = c->tete; e; e = e->suivante)
        if (e->largeur == largeur && e->hauteur == hauteur && egales(e->adresse, adresse)) {
            e->vue = ++c->horloge;
            e->page = 1;
            return e;
        }
    return 0;
}

static void oublier(struct Cache *c, struct CacheImage **lien)
{
    struct CacheImage *e = *lien;
    *lien = e->suivante;
    c->total -= e->octets;
    c->nombre--;
    c->liberer(c->ctx, e->pixels, e->octets);
    c->liberer(c->ctx, e, e->taille_entree);
}

/* Oublie la plus anciennement vue hors de la page affichée tant que le budget est dépassé. */
void cache_reduire(struct Cache *c)
{
    while (c->total > c->budget) {
        struct CacheImage **lien, **ancienne = 0;
        for (lien = &c->tete; *lien; lien = &(*lien)->suivante)
            if (!(*lien)->page && (!ancienne || (*lien)->vue < (*ancienne)->vue)) ancienne = lien;
        if (!ancienne) return;                        /* tout est de la page affichée */
        oublier(c, ancienne);
    }
}

const struct CacheImage *cache_ajouter(struct Cache *c, const char *adresse, int largeur, int hauteur,
                                       unsigned char *pixels, unsigned long octets)
{
    const struct CacheImage *deja = cache_trouver(c, adresse, largeur, hauteur);
    if (deja) {
        c->liberer(c->ctx, pixels, octets);
        return deja;
    }
    unsigned long n = 0;
    while (adresse[n]) n++;
    unsigned long taille = sizeof(struct CacheImage) + n;
    struct CacheImage *e = (struct CacheImage *)c->allouer(c->ctx, taille);
    if (!e) {
        c->liberer(c->ctx, pixels, octets);
        return 0;
    }
    unsigned long k;
    for (k = 0; k <= n; k++) e->adresse[k] = adresse[k];
    e->pixels = pixels;
    e->octets = octets;
    e->taille_entree = taille;
    e->largeur = largeur;
    e->hauteur = hauteur;
    e->page = 1;
    e->vue = ++c->horloge;
    e->suivante = c->tete;
    c->tete = e;
    c->total += octets;
    c->nombre++;
    cache_reduire(c);
    return e;
}

void cache_retirer(struct Cache *c, const unsigned char *pixels)
{
    struct CacheImage **lien;
    for (lien = &c->tete; *lien; lien = &(*lien)->suivante)
        if ((*lien)->pixels == pixels) {
            oublier(c, lien);
            return;
        }
}

void cache_deproteger(struct Cache *c)
{
    struct CacheImage *e;
    for (e = c->tete; e; e = e->suivante) e->page = 0;
}

void cache_nouvelle_page(struct Cache *c)
{
    cache_deproteger(c);
    cache_reduire(c);
}

void cache_fermer(struct Cache *c)
{
    while (c->tete) oublier(c, &c->tete);
}
