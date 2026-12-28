/* masque.c : voir masque.h. */
#include "masque.h"

unsigned long masque_ecrire(unsigned char *o, const unsigned char *t, unsigned long n)
{
    unsigned char *const debut = o;
    while (n) {
        unsigned char *ou = o++;
        unsigned m = 0, b = 1;
        unsigned long k = n > 8 ? 8 : n;
        n -= k;
        for (; k; k--, b <<= 1) {
            const unsigned char c = *t++;
            if (c) *o++ = c, m |= b;
        }
        *ou = (unsigned char)m;
    }
    return (unsigned long)(o - debut);
}

const unsigned char *masque_lire(const unsigned char *p, const unsigned char *fin, unsigned char **d, unsigned long *n)
{
    unsigned char *o = *d;
    unsigned long reste = *n;
    while (reste && fin - p >= MASQUE_GROUPE) {
        unsigned m = *p++;
        unsigned long k = reste > 8 ? 8 : reste;
        reste -= k;
        for (; k; k--, m >>= 1) *o++ = m & 1 ? *p++ : 0;
    }
    *d = o;
    *n = reste;
    return p;
}
