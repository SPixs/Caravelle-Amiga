/* tas.h : la mémoire d'une page de scripts (sondes S173, S188) : des blocs de toutes tailles, tous rendus d'un coup à la fin. */
#ifndef TAS_H
#define TAS_H
#include <stddef.h>
struct Tas;
/* « tenter » demande au système sans insister : NULL s'il refuse, et le tas essaie plus petit. « allouer » peut faire de la place d'abord. */
struct Tas *tas_ouvrir(void *(*allouer)(unsigned long, void *), void *(*tenter)(unsigned long, void *), void (*liberer)(void *, unsigned long, void *), void *ctx);
void *tas_prendre(struct Tas *t, size_t n);              /* NULL si la mémoire manque */
void *tas_trou(struct Tas *t, size_t n);                 /* seulement dans ce qu'il a déjà, sans rien demander au système ; à rendre par tas_rendre */
void tas_rendre(struct Tas *t, void *p);
/* Le plus grand trou qu'il ait, d'au moins mini octets, coupé à *taille s'il est plus grand ; *taille : sa longueur. */
void *tas_grand_trou(struct Tas *t, size_t mini, size_t *taille);
unsigned long tas_trous(const struct Tas *t, unsigned long mini);   /* ce qui y est libre, en blocs d'au moins mini octets */
void *tas_changer(struct Tas *t, void *p, size_t n);     /* comme realloc */
size_t tas_taille(const void *p);
unsigned long tas_pris(const struct Tas *t);             /* ce que le système a donné */
unsigned long tas_utiles(const struct Tas *t);           /* ce qui sert */
void tas_fermer(struct Tas *t);                          /* rend tout, blocs compris */
#endif
