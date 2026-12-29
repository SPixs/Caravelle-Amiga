/* bits.h : les bits posés d'un masque, du plus bas au plus haut, sans passer par les autres (S200). */
#ifndef BITS_H
#define BITS_H

/* Le rang du plus bas des 32 premiers bits de v ; l'un d'eux au moins est posé. */
static inline int bit_bas(unsigned long v)
{
#if defined(__GNUC__) && defined(__mc68020__)
    int n;
    __asm__("bfffo %1{#0:#32},%0" : "=d"(n) : "d"(v & -v) : "cc");   /* les zéros en tête */
    return 31 - n;
#elif defined(__GNUC__)
    return __builtin_ctzl(v);
#else
    int n = 0;
    while (!(v & 1)) v >>= 1, n++;
    return n;
#endif
}

/* CHAQUE_BIT(k, m) { … } : k prend le rang de chaque bit posé du masque de 32 bits m. */
#define CHAQUE_BIT(k, m) for (unsigned long bits_ = (m); bits_ && ((k) = bit_bas(bits_), 1); bits_ &= bits_ - 1)

/* De même pour 64 bits. */
struct Bits64 { unsigned long bas, haut; };
static inline int bit_suivant(struct Bits64 *b)          /* -1 : plus aucun */
{
    int k;
    if (b->bas) {
        k = bit_bas(b->bas);
        b->bas &= b->bas - 1;
        return k;
    }
    if (!b->haut) return -1;
    k = bit_bas(b->haut) + 32;
    b->haut &= b->haut - 1;
    return k;
}
#define CHAQUE_BIT64(k, m) \
    for (struct Bits64 bits_ = {(unsigned long)((m) & 0xFFFFFFFFUL), (unsigned long)((m) >> 32)}; ((k) = bit_suivant(&bits_)) >= 0;)
#endif
