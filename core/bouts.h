/* bouts.h : un texte en morceaux, tel qu'il est arrivé, le plus souvent compressé (gzip). Un script d'un mégaoctet n'a alors jamais besoin d'un grand bloc, et il attend son tour
 * dans le quart de sa place ; il ne s'ouvre qu'en étant lu. Rien n'est alloué ici. */
#ifndef BOUTS_H
#define BOUTS_H
#include "inflate.h"

struct Bout { struct Bout *suivant; unsigned long n; unsigned char o[4]; };   /* n octets, à partir de o */
struct LectureBouts { const struct Bout *m; int gzip; unsigned long lus; struct Inflate z; };

void bouts_commencer(struct LectureBouts *l, const struct Bout *m, int gzip);
/* La suite du texte, à partir de o[n] et jusqu'à o[max] au plus, à 512 octets de là au moins : rend combien d'octets, 0 à la fin, -1 s'il est abîmé. Ce qu'elle a donné avant est resté
   juste devant o[n] : GZIP_FENETRE octets, ou tout s'il y en a moins. */
long bouts_lire(struct LectureBouts *l, unsigned char *o, unsigned long n, unsigned long max);
/* Combien d'octets fera ce texte une fois ouvert ; 0 si rien ne le dit. */
unsigned long bouts_longueur(const struct Bout *m, int gzip);
#endif
