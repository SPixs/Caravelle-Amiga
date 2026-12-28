/* geometrie.h : la place et le style des éléments qui portent data-cvl (sonde S173), pour les scripts qui les demandent. */
#ifndef GEOMETRIE_H
#define GEOMETRIE_H
#include "disposer.h"
/* Une ligne par élément qui a une boîte : son numéro, puis ses champs (dom.js, mesure), séparés par des espaces. nombre : le plus grand numéro
   attendu ; reserve : de la place pour son travail, à vider ensuite. Rend le nombre d'éléments, -1 si elle a manqué. */
int geometrie_ecrire(const struct Disposition *d, int nombre, struct Reserve *reserve, void (*sortie)(void *ctx, const char *t, int n), void *ctx);
#endif
