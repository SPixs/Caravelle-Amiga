/* geometrie.h : la place et le style des éléments qui portent data-cvl (sonde S173), pour les scripts qui les demandent. */
#ifndef GEOMETRIE_H
#define GEOMETRIE_H
#include "disposer.h"
#define GEOMETRIE_CHAMPS 30
/* Une ligne par élément qui a une boîte : son numéro, puis ses champs (dom.js, mesure), séparés par des espaces. nombre : le plus grand numéro
   attendu ; table : (nombre + 1) × 5 int, à l'appelant. Rend le nombre d'éléments. */
int geometrie_ecrire(const struct Disposition *d, int nombre, int *table, void (*sortie)(void *ctx, const char *t, int n), void *ctx);
#endif
