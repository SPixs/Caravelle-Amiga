/* piege.h : voir src/piege.c. */
#ifndef PIEGE_H
#define PIEGE_H
#ifdef CARAVELLE_PIEGE
void piege_poser(void);
#ifndef GARDE_H
#define garde_pile(debut) ((void)0)
#define GARDE_VERIFIER() ((void)0)
#endif
#else
#define piege_poser() ((void)0)
#define garde_pile(debut) ((void)0)
#define GARDE_VERIFIER() ((void)0)
#endif
#endif
