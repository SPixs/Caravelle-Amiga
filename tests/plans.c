/* plans.c : make test-plans : des pixels au hasard rangés en plans de bits puis relus (src/plans.c), à toutes les profondeurs, décalages et largeurs ; et chaque bit à la place où l'écran le lit. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plans.h"

int main(void)
{
    int essai, faux = 0;
    srand(1);
    for (essai = 0; essai < 20000; essai++) {
        const int prof = 4 + rand() % 5, l = 1 + rand() % 200, h = 1 + rand() % 4, dec = rand() % 32, mots = (dec + l + 31) / 32;
        const size_t rangee = (size_t)mots * 32, taille = rangee * (size_t)h;
        unsigned char *a = calloc(1, taille), *b = malloc(taille), lu[256], juste[256];
        int x, y, k;
        for (y = 0; y < h; y++) for (x = 0; x < l; x++) a[(size_t)y * rangee + (size_t)(dec + x)] = (unsigned char)(rand() & ((1 << prof) - 1));
        memcpy(b, a, taille);
        plans_ranger(b, mots, h, prof);
        for (y = 0; y < h; y++) {
            const int x0 = rand() % l, n = 1 + rand() % (l - x0);
            const unsigned char *plans = b + (size_t)y * (size_t)(mots * prof * 4);
            memset(lu, 0xAA, sizeof(lu)), memset(juste, 0xAA, sizeof(juste));
            plans_lire(plans, dec + x0, n, prof, lu);
            memcpy(juste, a + (size_t)y * rangee + dec + x0, (size_t)n);
            faux += memcmp(lu, juste, sizeof(lu)) != 0;
            for (x = 0; x < l; x++) {
                const unsigned char *groupe = plans + ((dec + x) >> 5) * prof * 4;
                int v = 0;
                for (k = 0; k < prof; k++) v |= (groupe[k * 4 + (((dec + x) & 31) >> 3)] >> (7 - ((dec + x) & 7)) & 1) << k;
                faux += v != a[(size_t)y * rangee + (size_t)(dec + x)];
            }
        }
        free(a), free(b);
    }
    printf("plans de bits : %d images, %d faux\n", essai, faux);
    return faux != 0;
}
