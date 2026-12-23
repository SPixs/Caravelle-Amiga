/* garde.h : la mémoire surveillée (essais, CARAVELLE_PIEGE seulement ; inclus de force par `make PLUS="-DCARAVELLE_PIEGE -include include/garde.h"`) :
 * 64 octets de motif de part et d'autre de chaque allocation, le motif DEADBEEF dans ce qui est rendu, une vérification de tout à chaque
 * message ; un débordement est écrit dans SYS:S/Car.garde avec le fichier et la ligne qui avaient demandé cette mémoire. */
#ifndef GARDE_H
#define GARDE_H
#ifdef CARAVELLE_PIEGE
#include <exec/memory.h>
#include <proto/exec.h>
void *garde_prendre(ULONG n, ULONG genre, const char *ou, int ligne);
void garde_rendre(void *p, const char *ou, int ligne);
void garde_verifier(const char *ou, int ligne);
void garde_pile(int debut);                              /* 1 : la pile de cette tâche remplie du motif ; 0 : ce qu'il en reste, noté */
static inline void *exec_prendre(ULONG n, ULONG g) { return AllocVec(n, g); }   /* les vrais appels, pour garde.c */
static inline void exec_rendre(void *p) { FreeVec(p); }
#undef AllocVec
#undef FreeVec
#undef AllocMem
#undef FreeMem
#define AllocVec(n, g) garde_prendre((ULONG)(n), (ULONG)(g), __FILE__, __LINE__)
#define AllocMem(n, g) garde_prendre((ULONG)(n), (ULONG)(g), __FILE__, __LINE__)
#define FreeVec(p) garde_rendre((void *)(p), __FILE__, __LINE__)
#define FreeMem(p, n) garde_rendre((void *)(p), __FILE__, __LINE__)
void garde_listes(const char *ou, int ligne);
#define GARDE_VERIFIER() (garde_verifier(__FILE__, __LINE__), garde_listes(__FILE__, __LINE__))
#endif
#endif
