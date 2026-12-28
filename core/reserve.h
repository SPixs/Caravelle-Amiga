/* reserve.h : la mémoire d'une page, prise au système par blocs de taille fixe et bornée par un budget (choix A4).
 *
 * Le cœur ne connaît ni malloc ni AllocMem : celui qui ouvre la réserve lui donne deux fonctions, et le cœur ne
 * réserve jamais plus de RESERVE_BLOC octets d'un seul tenant. Les petits morceaux sont pris à la suite dans le
 * bloc courant et rendus tous ensemble par reserve_vider : une page fermée rend toute sa mémoire d'un coup.
 * Quand le budget est atteint, ou que le système refuse un bloc, la réserve est « épuisée » : reserve_prendre rend
 * NULL, et la page s'arrête proprement (elle se dit tronquée). */
#ifndef RESERVE_H
#define RESERVE_H

#define RESERVE_BLOC 16384UL   /* chaque demande au système : 16 Kio, sous la limite de 64 Kio du choix A4 */
#define RESERVE_PETIT 4096UL   /* et ce qu'elle essaie quand il refuse : la mémoire qui reste est souvent en morceaux */

typedef void *(*Allouer)(unsigned long taille, void *ctx);
typedef void (*Liberer)(void *bloc, unsigned long taille, void *ctx);
/* S194 : là où la mémoire est en miettes, le plus grand trou qu'on ait sous la main, d'au moins mini octets et d'au plus *taille : *taille dit sa longueur ; NULL sans. Et son
   retour. */
typedef void *(*Trouer)(unsigned long mini, unsigned long *taille, void *ctx);
typedef void (*Combler)(void *trou, void *ctx);

struct BlocReserve;

struct Reserve {
    Allouer allouer;
    Liberer liberer;
    Trouer trouer;               /* essayé avant allouer ; NULL sans : à poser après reserve_ouvrir, avec combler */
    Combler combler;
    void *ctx;
    struct BlocReserve *blocs;   /* le bloc courant en tête */
    unsigned long budget;        /* octets que la réserve peut demander au système, blocs entiers */
    unsigned long pris;          /* octets demandés au système */
    unsigned long utilise;       /* octets rendus par reserve_prendre */
    int epuisee;
};

void reserve_ouvrir(struct Reserve *r, Allouer allouer, Liberer liberer, void *ctx, unsigned long budget);
/* Un morceau aligné (4 octets sur 68k, 8 sur un PC 64 bits), de taille 1 à RESERVE_BLOC - 16 ; NULL si la réserve est épuisée. */
void *reserve_prendre(struct Reserve *r, unsigned long taille);
/* S160 : de même, de n'importe quelle taille : au-delà d'un quart de bloc, d'un seul tenant (moteur d'Horizon seulement). */
void *reserve_grand(struct Reserve *r, unsigned long taille);
/* Le dernier morceau pris, de taille octets, n'en gardera que neuve. */
void reserve_reduire(struct Reserve *r, const void *p, unsigned long taille, unsigned long neuve);
/* Ce morceau vient-il de cette réserve ? *ici : NULL au premier appel ; le bloc de la dernière réponse, essayé d'abord. */
int reserve_contient(const struct Reserve *r, const void *p, const struct BlocReserve **ici);
/* Rend tous les blocs au système. La réserve peut ensuite être rouverte. */
void reserve_vider(struct Reserve *r);
#endif
