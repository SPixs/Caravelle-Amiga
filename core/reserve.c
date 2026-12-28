/* reserve.c : la mémoire d'une page (reserve.h). */
#include "reserve.h"

struct BlocReserve {
    struct BlocReserve *suivant;
    unsigned long libre;         /* position du prochain morceau, depuis le début du bloc */
    unsigned long taille;        /* octets demandés au système ; plus un : c'est un trou (Trouer), un bloc a toujours une taille paire */
};

/* 4 octets suffisent sur 68k ; le PC en 64 bits veut ses pointeurs sur 8. */
#define ALIGNEMENT (sizeof(void *) > 4 ? 8UL : 4UL)
#define ENTETE ((sizeof(struct BlocReserve) + ALIGNEMENT - 1) & ~(ALIGNEMENT - 1))

void reserve_ouvrir(struct Reserve *r, Allouer allouer, Liberer liberer, void *ctx, unsigned long budget)
{
    r->allouer = allouer;
    r->liberer = liberer;
    r->trouer = 0;
    r->combler = 0;
    r->ctx = ctx;
    r->blocs = 0;
    r->budget = budget;
    r->pris = 0;
    r->utilise = 0;
    r->epuisee = 0;
}

#define MIETTE 1024UL            /* un trou plus petit ne vaut pas son en-tête, si le système a mieux */
static struct BlocReserve *trou(struct Reserve *r, unsigned long mini, unsigned long *n)
{
    struct BlocReserve *b = r->trouer ? (struct BlocReserve *)r->trouer(mini, n, r->ctx) : 0;
    if (!b) return 0;
    *n &= ~(ALIGNEMENT - 1);
    b->taille = *n + 1;
    return b;
}

void *reserve_prendre(struct Reserve *r, unsigned long taille)
{
    if (r->epuisee || taille == 0 || taille > RESERVE_BLOC - ENTETE) {
        if (taille > RESERVE_BLOC - ENTETE) r->epuisee = 1;
        return 0;
    }
    taille = (taille + ALIGNEMENT - 1) & ~(ALIGNEMENT - 1);
    struct BlocReserve *b = r->blocs;
    if (!b || b->libre + taille > b->taille) {            /* en tête, un grand morceau est plein */
        unsigned long n = RESERVE_BLOC;
        if (r->pris + RESERVE_BLOC > r->budget) {
            r->epuisee = 1;
            return 0;
        }
        b = trou(r, taille + ENTETE > MIETTE ? taille + ENTETE : MIETTE, &n);
        if (!b) {
            b = (struct BlocReserve *)r->allouer(n = RESERVE_BLOC, r->ctx);
            if (!b && taille <= RESERVE_PETIT - ENTETE) b = (struct BlocReserve *)r->allouer(n = RESERVE_PETIT, r->ctx);
            if (b) b->taille = n;
        }
        if (!b) {
            r->epuisee = 1;
            return 0;
        }
        r->pris += n;
        b->suivant = r->blocs;
        b->libre = ENTETE;
        r->blocs = b;
    }
    void *p = (char *)b + b->libre;
    b->libre += taille;
    r->utilise += taille;
    return p;
}

void *reserve_grand(struct Reserve *r, unsigned long taille)
{
    struct BlocReserve *b = 0;
    unsigned long n;
    if (taille <= RESERVE_BLOC / 4) return reserve_prendre(r, taille);
    taille = (taille + ALIGNEMENT - 1) & ~(ALIGNEMENT - 1);
    n = taille + ENTETE;
    if (!r->epuisee && r->pris + n <= r->budget && !(b = trou(r, n, &n)) && (b = (struct BlocReserve *)r->allouer(n, r->ctx)) != 0) b->taille = n;
    if (!b) {
        r->epuisee = 1;
        return 0;
    }
    r->pris += n;
    r->utilise += taille;
    b->libre = b->taille;                                /* plein ; derrière le bloc courant, qui garde sa place */
    if (r->blocs) {
        b->suivant = r->blocs->suivant;
        r->blocs->suivant = b;
    } else {
        b->suivant = 0;
        r->blocs = b;
    }
    return (char *)b + ENTETE;
}

void reserve_reduire(struct Reserve *r, const void *p, unsigned long taille, unsigned long neuve)
{
    struct BlocReserve *b = r->blocs;
    taille = (taille + ALIGNEMENT - 1) & ~(ALIGNEMENT - 1);
    neuve = (neuve + ALIGNEMENT - 1) & ~(ALIGNEMENT - 1);
    if (!b || neuve >= taille || (const char *)p + taille != (const char *)b + b->libre) return;
    b->libre -= taille - neuve;
    r->utilise -= taille - neuve;
}

int reserve_contient(const struct Reserve *r, const void *p, const struct BlocReserve **ici)
{
    const struct BlocReserve *b = *ici;
    const char *c = (const char *)p;
    if (b && c >= (const char *)b && c < (const char *)b + b->taille) return 1;
    for (b = r->blocs; b; b = b->suivant)
        if (c >= (const char *)b && c < (const char *)b + b->taille) return *ici = b, 1;
    return 0;
}

void reserve_vider(struct Reserve *r)
{
    struct BlocReserve *b = r->blocs;
    while (b) {
        struct BlocReserve *s = b->suivant;
        if (b->taille & 1) r->combler(b, r->ctx);
        else r->liberer(b, b->taille, r->ctx);
        b = s;
    }
    r->blocs = 0;
    r->pris = 0;
    r->utilise = 0;
    r->epuisee = 0;
}
