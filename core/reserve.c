/* reserve.c : la mémoire d'une page (reserve.h). */
#include "reserve.h"

struct BlocReserve {
    struct BlocReserve *suivant;
    unsigned long libre;         /* position du prochain morceau, depuis le début du bloc */
    unsigned long taille;        /* octets demandés au système */
};

/* 4 octets suffisent sur 68k ; le PC en 64 bits veut ses pointeurs sur 8. */
#define ALIGNEMENT (sizeof(void *) > 4 ? 8UL : 4UL)
#define ENTETE ((sizeof(struct BlocReserve) + ALIGNEMENT - 1) & ~(ALIGNEMENT - 1))

void reserve_ouvrir(struct Reserve *r, Allouer allouer, Liberer liberer, void *ctx, unsigned long budget)
{
    r->allouer = allouer;
    r->liberer = liberer;
    r->ctx = ctx;
    r->blocs = 0;
    r->budget = budget;
    r->pris = 0;
    r->utilise = 0;
    r->epuisee = 0;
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
        if (r->pris + RESERVE_BLOC > r->budget) {
            r->epuisee = 1;
            return 0;
        }
        b = (struct BlocReserve *)r->allouer(RESERVE_BLOC, r->ctx);
        if (!b) {
            r->epuisee = 1;
            return 0;
        }
        r->pris += RESERVE_BLOC;
        b->suivant = r->blocs;
        b->taille = RESERVE_BLOC;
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
    struct BlocReserve *b;
    if (taille <= RESERVE_BLOC / 4) return reserve_prendre(r, taille);
    taille = (taille + ALIGNEMENT - 1) & ~(ALIGNEMENT - 1);
    if (r->epuisee || r->pris + taille + ENTETE > r->budget || !(b = (struct BlocReserve *)r->allouer(taille + ENTETE, r->ctx))) {
        r->epuisee = 1;
        return 0;
    }
    r->pris += taille + ENTETE;
    r->utilise += taille;
    b->taille = b->libre = taille + ENTETE;              /* plein ; derrière le bloc courant, qui garde sa place */
    if (r->blocs) {
        b->suivant = r->blocs->suivant;
        r->blocs->suivant = b;
    } else {
        b->suivant = 0;
        r->blocs = b;
    }
    return (char *)b + ENTETE;
}

void reserve_vider(struct Reserve *r)
{
    struct BlocReserve *b = r->blocs;
    while (b) {
        struct BlocReserve *s = b->suivant;
        r->liberer(b, b->taille, r->ctx);
        b = s;
    }
    r->blocs = 0;
    r->pris = 0;
    r->utilise = 0;
    r->epuisee = 0;
}
