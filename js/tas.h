/* tas.h : la mémoire d'une page de scripts (sonde S173) : beaucoup de petits blocs, tous rendus d'un coup à la fin. */
#ifndef TAS_H
#define TAS_H
#include <stddef.h>
struct Tas;
struct Tas *tas_ouvrir(void *(*allouer)(unsigned long, void *), void (*liberer)(void *, unsigned long, void *), void *ctx);
void *tas_prendre(struct Tas *t, size_t n);              /* NULL si la mémoire manque */
void tas_rendre(struct Tas *t, void *p);
void *tas_changer(struct Tas *t, void *p, size_t n);     /* comme realloc */
size_t tas_taille(const void *p);
unsigned long tas_pris(const struct Tas *t);             /* ce que le système a donné */
unsigned long tas_utiles(const struct Tas *t);           /* les petits blocs qui servent */
void tas_fermer(struct Tas *t);                          /* rend tout, blocs compris */
#endif
