/* doubles.c : les nombres à virgule de JavaScript, au bit près.
 *
 * Sans coprocesseur, le compilateur confie ces opérations à la bibliothèque mathématique du système. Sa division tronque au lieu d'arrondir au plus
 * proche : 1/100 n'y vaut pas 0.01, et une page qui compare ce qu'elle calcule à ce que son serveur a écrit se croit différente. Celles-ci suivent
 * la norme IEEE 754 (au plus proche, le pair en cas d'égalité ; nombres minuscules, infinis, NaN). Elles portent les noms que le compilateur appelle. */
#include <stdint.h>

#ifndef NOM
#define NOM(n) __##n
#endif
#ifndef __stdargs                /* sur l'Amiga : les paramètres sur la pile, où le compilateur les met pour ces fonctions-là */
#define __stdargs
#endif
/* Sur 68020, les additions et les produits ordinaires ont un chemin en assembleur (à la fin) ; le C garde les cas à part, sous un autre nom. */
#if defined(__mc68020__) && !defined(SANS_ASSEMBLEUR)
#define ASSEMBLEUR
#define LENT(n) lent_##n
#else
#define LENT(n) NOM(n)
#endif
typedef union { double d; uint64_t u; } Mot;
#define HAUT(v) ((uint32_t)((v) >> 32))
#define BAS(v) ((uint32_t)(v))
#define JOINT(h, l) (((uint64_t)(uint32_t)(h) << 32) | (uint32_t)(l))
#define SIGNE 0x80000000UL
#define INFINI 0x7FF00000UL
#define PAS_UN 0x7FF80000UL
#define CACHE 0x00100000UL

__stdargs double LENT(adddf3)(double a, double b);
__stdargs double LENT(subdf3)(double a, double b);
__stdargs double LENT(muldf3)(double a, double b);
__stdargs double NOM(divdf3)(double a, double b);

static inline double rendre(uint32_t h, uint32_t l)
{
    Mot m;
    m.u = JOINT(h, l);
    return m.d;
}

static inline int zeros(uint32_t v)
{
#if defined(__mc68020__)                                 /* une instruction ; le compilateur en ferait un appel */
    int n;
    __asm__("bfffo %1{#0:#32},%0" : "=d"(n) : "d"(v) : "cc");
    return n;
#else
    return v ? __builtin_clz(v) : 32;
#endif
}
static inline int zeros64(uint32_t h, uint32_t l) { return h ? zeros(h) : 32 + zeros(l); }
static inline uint64_t gauche(uint32_t h, uint32_t l, int n)
{
    if (!n) return JOINT(h, l);
    return n < 32 ? JOINT(h << n | l >> (32 - n), l << n) : JOINT(l << (n - 32), 0);
}

/* À droite de n ; ce qui tombe reste dans le dernier bit. */
static inline uint64_t droite(uint32_t h, uint32_t l, int n)
{
    uint32_t p;
    if (!n) return JOINT(h, l);
    if (n < 32) {
        p = l << (32 - n);
        return JOINT(h >> n, h << (32 - n) | l >> n | (p != 0));
    }
    if (n == 32) return JOINT(0, h | (l != 0));
    if (n < 64) {
        p = h << (64 - n) | (l != 0);
        return JOINT(0, h >> (n - 32) | (p != 0));
    }
    return (h | l) != 0;
}

/* Une mantisse de 56 bits (1.52 et trois bits de reste, le bit de tête en 55) et son exposant : arrondie et assemblée. */
static double assembler(uint32_t s, int e, uint32_t h, uint32_t l)
{
    uint32_t r;
    if (e <= 0) {                                        /* un nombre minuscule : sans bit caché */
        uint64_t v = droite(h, l, 1 - e);
        h = HAUT(v);
        l = BAS(v);
        e = 0;
    }
    r = l & 7;
    l = l >> 3 | h << 29;
    h >>= 3;
    if (r > 4 || (r == 4 && (l & 1))) if (!++l) h++;
    if (e) h += (uint32_t)(e - 1) << 20;                 /* le bit caché compte pour un ; une retenue passe dans l'exposant */
    if (h >= INFINI) return rendre(s | INFINI, 0);
    return rendre(s | h, l);
}

static double sommer(uint32_t ha, uint32_t la, uint32_t hb, uint32_t lb)
{
    uint32_t s, ma = ha & ~SIGNE, mb = hb & ~SIGNE, t;
    int ea, eb, n;
    uint64_t v;
    if (ma < mb || (ma == mb && la < lb)) {              /* le plus grand devant */
        t = ha, ha = hb, hb = t;
        t = la, la = lb, lb = t;
        t = ma, ma = mb, mb = t;
    }
    s = ha & SIGNE;
    if (ma >= INFINI) {
        if (ma > INFINI || la) return rendre(ha | PAS_UN, la);
        if (mb == INFINI && !lb && (ha ^ hb) & SIGNE) return rendre(PAS_UN, 0);
        return rendre(ha, la);
    }
    if (!(mb | lb)) {
        if (!(ma | la)) return rendre(ha & hb, 0);       /* deux zéros : -0 si les deux le sont */
        return rendre(ha, la);
    }
    ea = (int)(ma >> 20);
    eb = (int)(mb >> 20);
    ma &= CACHE - 1;
    mb &= CACHE - 1;
    if (ea) ma |= CACHE; else ea = 1;
    if (eb) mb |= CACHE; else eb = 1;
    ma = ma << 3 | la >> 29;
    la <<= 3;
    mb = mb << 3 | lb >> 29;
    lb <<= 3;
    if ((n = ea - eb) != 0) {
        v = droite(mb, lb, n);
        mb = HAUT(v);
        lb = BAS(v);
    }
    if ((ha ^ hb) & SIGNE) {
        v = JOINT(ma, la) - JOINT(mb, lb);
        ma = HAUT(v);
        la = BAS(v);
        if (!(ma | la)) return rendre(0, 0);
        n = zeros64(ma, la) - 8;
        if (n >= ea) n = ea - 1;
        if (n > 0) {
            v = gauche(ma, la, n);
            ma = HAUT(v);
            la = BAS(v);
            ea -= n;
        }
        if (!(ma & CACHE << 3)) ea = 0;
        if (!ea) {                                       /* exact : rien à arrondir */
            return rendre(s | ma >> 3, la >> 3 | ma << 29);
        }
    } else {
        v = JOINT(ma, la) + JOINT(mb, lb);
        ma = HAUT(v);
        la = BAS(v);
        if (ma & CACHE << 4) {
            la = la >> 1 | ma << 31 | (la & 1);
            ma >>= 1;
            ea++;
        }
        if (!(ma & CACHE << 3)) return rendre(s | ma >> 3, la >> 3 | ma << 29);
    }
    return assembler(s, ea, ma, la);
}

__stdargs double LENT(adddf3)(double a, double b)
{
    Mot x, y;
    x.d = a;
    y.d = b;
    return sommer(HAUT(x.u), BAS(x.u), HAUT(y.u), BAS(y.u));
}

__stdargs double LENT(subdf3)(double a, double b)
{
    Mot x, y;
    x.d = a;
    y.d = b;
    if ((HAUT(y.u) & ~SIGNE) >= INFINI && ((HAUT(y.u) & ~SIGNE) > INFINI || BAS(y.u))) return b;
    return sommer(HAUT(x.u), BAS(x.u), HAUT(y.u) ^ SIGNE, BAS(y.u));
}

/* Un nombre minuscule remis avec son bit de tête en place ; rend son exposant. */
static int normer(uint32_t *h, uint32_t *l)
{
    int n = zeros64(*h, *l) - 11;
    uint64_t v = gauche(*h, *l, n);
    *h = HAUT(v);
    *l = BAS(v);
    return 1 - n;
}

/* Les cas à part d'un produit ou d'un quotient ; 0 : il faut calculer. */
static int cas(uint32_t ha, uint32_t la, uint32_t hb, uint32_t lb, int quotient, uint32_t s, double *r)
{
    if (ha >= INFINI || hb >= INFINI) {
        if (ha > INFINI || (ha == INFINI && la)) *r = rendre(ha | PAS_UN, la);
        else if (hb > INFINI || (hb == INFINI && lb)) *r = rendre(hb | PAS_UN, lb);
        else if (quotient) *r = hb < INFINI ? rendre(s | INFINI, 0) : ha < INFINI ? rendre(s, 0) : rendre(PAS_UN, 0);
        else *r = !(ha | la) || !(hb | lb) ? rendre(PAS_UN, 0) : rendre(s | INFINI, 0);
        return 1;
    }
    if (hb | lb) {
        if (ha | la) return 0;
        *r = rendre(s, 0);
    } else {
        *r = !quotient ? rendre(s, 0) : ha | la ? rendre(s | INFINI, 0) : rendre(PAS_UN, 0);
    }
    return 1;
}

__stdargs double LENT(muldf3)(double a, double b)
{
    Mot x, y;
    uint32_t ha, la, hb, lb, s;
    uint64_t p, q, r, m;
    int ea, eb, e;
    double z;
    x.d = a;
    y.d = b;
    ha = HAUT(x.u), la = BAS(x.u), hb = HAUT(y.u), lb = BAS(y.u);
    s = (ha ^ hb) & SIGNE;
    ha &= ~SIGNE;
    hb &= ~SIGNE;
    ea = (int)(ha >> 20);
    eb = (int)(hb >> 20);
    if ((!ea || !eb || ea == 2047 || eb == 2047) && cas(ha, la, hb, lb, 0, s, &z)) return z;
    ha &= CACHE - 1;
    hb &= CACHE - 1;
    if (ea) ha |= CACHE; else ea = normer(&ha, &la);
    if (eb) hb |= CACHE; else eb = normer(&hb, &lb);
    e = ea + eb - 1023;
    ha = ha << 11 | la >> 21;                            /* a calé à gauche : le bit de tête du produit est le 115 ou le 116 */
    la <<= 11;
    p = (uint64_t)la * lb;
    q = (uint64_t)ha * lb;
    r = (uint64_t)la * hb;
    m = (uint64_t)HAUT(p) + BAS(q) + BAS(r);
    lb = BAS(m);                                         /* le mot 1 ; le mot 0 est BAS(p) */
    q = (uint64_t)ha * hb + HAUT(q) + HAUT(r) + HAUT(m);
    ha = HAUT(q);
    la = BAS(q);
    if (ha & CACHE) {
        e++;
        ha = ha << 3 | la >> 29;
        la = la << 3 | lb >> 29;
        lb <<= 3;
    } else {
        ha = ha << 4 | la >> 28;
        la = la << 4 | lb >> 28;
        lb <<= 4;
    }
    return assembler(s, e, ha, la | ((lb | BAS(p)) != 0));
}

/* h:l sur d, avec h < d : le quotient tient dans un mot. */
static inline uint32_t diviser(uint32_t h, uint32_t l, uint32_t d)
{
#if defined(__mc68020__) || defined(__mc68030__) || defined(__mc68040__)
    __asm__("divu%.l %2,%1:%0" : "+d"(l), "+d"(h) : "d"(d) : "cc");
    return l;
#else
    return (uint32_t)(JOINT(h, l) / d);
#endif
}

/* Un mot du quotient de r suivi de zéros par vh:vl, bit de tête en place ; r devient le reste. */
static inline uint32_t chiffre(uint32_t *rh, uint32_t *rl, uint32_t vh, uint32_t vl)
{
    uint32_t q = *rh >= vh ? 0xFFFFFFFFUL : diviser(*rh, *rl, vh);
    uint64_t k = JOINT(*rh, *rl) - (uint64_t)q * vh, p = (uint64_t)q * vl;
    while (!HAUT(k) && p > JOINT(BAS(k), 0)) {
        q--;
        k += vh;
        p -= vl;
    }
    k = JOINT(BAS(k), 0) - p;
    *rh = HAUT(k);
    *rl = BAS(k);
    return q;
}

__stdargs double NOM(divdf3)(double a, double b)
{
    Mot x, y;
    uint32_t ha, la, hb, lb, s, q1, q0;
    int ea, eb, e;
    double z;
    x.d = a;
    y.d = b;
    ha = HAUT(x.u), la = BAS(x.u), hb = HAUT(y.u), lb = BAS(y.u);
    s = (ha ^ hb) & SIGNE;
    ha &= ~SIGNE;
    hb &= ~SIGNE;
    ea = (int)(ha >> 20);
    eb = (int)(hb >> 20);
    if ((!ea || !eb || ea == 2047 || eb == 2047) && cas(ha, la, hb, lb, 1, s, &z)) return z;
    ha &= CACHE - 1;
    hb &= CACHE - 1;
    if (ea) ha |= CACHE; else ea = normer(&ha, &la);
    if (eb) hb |= CACHE; else eb = normer(&hb, &lb);
    e = ea - eb + 1023;
    ha = ha << 10 | la >> 22;                            /* a : bit de tête en 62 ; b : en 63 */
    la <<= 10;
    hb = hb << 11 | lb >> 21;
    lb <<= 11;
    q1 = chiffre(&ha, &la, hb, lb);
    q0 = chiffre(&ha, &la, hb, lb);
    ha = (ha | la) != 0;                                 /* il reste quelque chose */
    if (q1 & SIGNE) return assembler(s, e, q1 >> 8, q1 << 24 | q0 >> 8 | ((q0 & 255) != 0) | ha);
    return assembler(s, e - 1, q1 >> 7, q1 << 25 | q0 >> 7 | ((q0 & 127) != 0) | ha);
}

/* --- comparaisons --- */

static inline int comparer(double a, double b, int autrement)
{
    Mot x, y;
    uint32_t ha, la, hb, lb, ma, mb;
    int r;
    x.d = a;
    y.d = b;
    ha = HAUT(x.u), la = BAS(x.u), hb = HAUT(y.u), lb = BAS(y.u);
    ma = ha & ~SIGNE;
    mb = hb & ~SIGNE;
    if (ma >= INFINI && (ma > INFINI || la)) return autrement;
    if (mb >= INFINI && (mb > INFINI || lb)) return autrement;
    if (ha == hb && la == lb) return 0;
    if (!(ma | mb | la | lb)) return 0;
    if ((ha ^ hb) & SIGNE) return ha & SIGNE ? -1 : 1;
    r = ma != mb ? (ma < mb ? -1 : 1) : la < lb ? -1 : 1;
    return ha & SIGNE ? -r : r;
}

__stdargs int NOM(eqdf2)(double a, double b);
__stdargs int NOM(nedf2)(double a, double b);
__stdargs int NOM(ltdf2)(double a, double b);
__stdargs int NOM(ledf2)(double a, double b);
__stdargs int NOM(gtdf2)(double a, double b);
__stdargs int NOM(gedf2)(double a, double b);
__stdargs int NOM(eqdf2)(double a, double b) { return comparer(a, b, 1); }
__stdargs int NOM(nedf2)(double a, double b) { return comparer(a, b, 1); }
__stdargs int NOM(ltdf2)(double a, double b) { return comparer(a, b, 1); }
__stdargs int NOM(ledf2)(double a, double b) { return comparer(a, b, 1); }
__stdargs int NOM(gtdf2)(double a, double b) { return comparer(a, b, -1); }
__stdargs int NOM(gedf2)(double a, double b) { return comparer(a, b, -1); }

/* --- entiers --- */

__stdargs double NOM(floatunsidf)(uint32_t v);
__stdargs double NOM(floatsidf)(int32_t v);
__stdargs int32_t NOM(fixdfsi)(double a);
__stdargs uint32_t NOM(fixunsdfsi)(double a);

static inline double entier(uint32_t s, uint32_t v)
{
    int n;
    if (!v) return rendre(0, 0);
    n = zeros(v);
    v <<= n;
    return rendre((s | (uint32_t)(1022 + 31 - n) << 20) + (v >> 11), v << 21);   /* le bit de tête compte pour un dans l'exposant */
}
__stdargs double NOM(floatunsidf)(uint32_t v) { return entier(0, v); }
__stdargs double NOM(floatsidf)(int32_t v) { return v < 0 ? entier(SIGNE, 0U - (uint32_t)v) : entier(0, (uint32_t)v); }

/* Vers zéro ; hors des bornes, la borne. */
static inline uint32_t tronquer(uint32_t h, uint32_t l)
{
    int e = (int)(h >> 20 & 2047) - 1023;
    uint32_t m = (h & (CACHE - 1)) << 11 | SIGNE | l >> 21;
    return e < 0 ? 0 : e > 31 ? 0xFFFFFFFFUL : m >> (31 - e);
}
__stdargs int32_t NOM(fixdfsi)(double a)
{
    Mot x;
    uint32_t v;
    x.d = a;
    v = tronquer(HAUT(x.u), BAS(x.u));
    if (HAUT(x.u) & SIGNE) return v >= SIGNE ? (int32_t)(-2147483647 - 1) : -(int32_t)v;
    return v >= SIGNE ? 2147483647 : (int32_t)v;
}
__stdargs uint32_t NOM(fixunsdfsi)(double a)
{
    Mot x;
    x.d = a;
    return HAUT(x.u) & SIGNE ? 0 : tronquer(HAUT(x.u), BAS(x.u));
}

/* --- la bibliothèque mathématique --- */

#ifdef HOTE_TAS
/* Les fonctions (pow, sin, log…) viennent de la bibliothèque de Sun livrée avec le compilateur : celles du système rendent 0.9999999999999998 pour
 * log10(10) et n'ont pas de sens au-delà de quelques milliards. Elle range ses codes d'erreur derrière ce pointeur ; personne ne les lit ici. */
static long erreurs[256];
void *_impure_ptr = erreurs;
__stdargs double frexp(double, int *);
__stdargs double log(double);
__stdargs double log2(double x);
__stdargs double log2(double x)                                    /* juste pour les puissances de deux, sur quoi des scripts comptent */
{
    int e;
    double m = frexp(x, &e);
    return m == 0.5 ? (double)(e - 1) : log(x) * 1.4426950408889633870;
}
#endif

/* --- l'ordinaire, en assembleur --- */

#ifdef ASSEMBLEUR
/* a en d0:d1, b en d2:d3, les exposants en 4 à 14 de d4 et d5 (un quart de mot de marge) ; la mantisse calée à gauche, bit de tête en 31, laisse onze bits
 * de reste, le dernier disant s'il reste encore quelque chose. a0 : le signe du résultat. Zéro, minuscule, infini, NaN, ou un résultat hors des bornes :
 * les arguments n'ont pas bougé, le C recommence. */
__asm__(
".text\n.even\n"
".macro EXPOSANT de, a, sinon\n move.l \\de,\\a\n swap \\a\n and.w #0x7ff0,\\a\n jbeq \\sinon\n cmp.w #0x7ff0,\\a\n jbeq \\sinon\n.endm\n"
".macro MANTISSE haut, bas, t\n move.l \\bas,\\t\n swap \\t\n lsr.w #5,\\t\n lsl.l #8,\\haut\n lsl.l #3,\\haut\n or.w \\t,\\haut\n bset #31,\\haut\n lsl.l #8,\\bas\n lsl.l #3,\\bas\n.endm\n"
/* D'où viennent a et b, où va le résultat. Direct (quickjs.c, FAST_ARITH ; les cas que les calculs courts, plus bas, laissent) : a2, le sommet de la pile de l'interpréteur ; a et b sont les deux valeurs du dessous, des
 * nombres à virgule à une constante près dans leur premier mot, ou des entiers (premier mot nul) ; le résultat prend la place de a, et la fonction rend 1. Elle rend 0
 * sans rien faire si l'un n'est pas un nombre, ou pour un cas à part. NOMBRE : l'un des deux, mis en nombre à virgule ; zéro reste zéro, un cas à part. */
".macro NOMBRE haut, bas\n move.l \\haut,%d4\n addq.l #8,%d4\n moveq #15,%d5\n cmp.l %d4,%d5\n jbcc 1f\n add.l #0x7FF80008,\\haut\n jbra 3f\n"
"1: tst.l \\haut\n jbne 97f\n move.l \\bas,%d4\n jbeq 97f\n jbpl 2f\n neg.l \\bas\n2: bfffo \\bas{#0:#32},%d5\n lsl.l %d5,\\bas\n move.w #1053,%d6\n sub.w %d5,%d6\n"
" swap %d6\n clr.w %d6\n lsl.l #4,%d6\n move.l \\bas,\\haut\n moveq #11,%d5\n lsr.l %d5,\\haut\n add.l %d6,\\haut\n moveq #21,%d5\n lsl.l %d5,\\bas\n tst.l %d4\n jbpl 3f\n bset #31,\\haut\n3:\n.endm\n"
".macro PRENDRE direct\n .if \\direct\n movem.l %d2-%d7/%a2,-(%sp)\n move.l 32(%sp),%a2\n movem.l -16(%a2),%d0-%d3\n NOMBRE %d0, %d1\n NOMBRE %d2, %d3\n"
" .else\n movem.l %d2-%d7,-(%sp)\n movem.l 28(%sp),%d0-%d3\n .endif\n.endm\n"
".macro RENDRE direct\n .if \\direct\n sub.l #0x7FF80008,%d0\n move.l %d0,-16(%a2)\n move.l %d1,-12(%a2)\n moveq #1,%d0\n movem.l (%sp)+,%d2-%d7/%a2\n rts\n"
" .else\n movem.l (%sp)+,%d2-%d7\n rts\n .endif\n.endm\n"
".macro RENONCER direct, lent\n .if \\direct\n97: moveq #0,%d0\n movem.l (%sp)+,%d2-%d7/%a2\n rts\n .else\n movem.l (%sp)+,%d2-%d7\n jbra \\lent\n .endif\n.endm\n"
/* d0:d1 la mantisse, d4 l'exposant, a0 le signe : au plus près, le pair en cas d'égalité */
".macro ARRONDIR sinon, direct\n move.w %d1,%d7\n and.w #0x7ff,%d7\n jbeq 8f\n add.l #0x400,%d1\n jbcc 9f\n addq.l #1,%d0\n jbcc 9f\n add.w #16,%d4\n"
"9: cmp.w #0x400,%d7\n jbne 8f\n and.w #0xf7ff,%d1\n"
"8: tst.w %d4\n jble \\sinon\n cmp.w #0x7ff0,%d4\n jbcc \\sinon\n moveq #11,%d7\n lsr.l %d7,%d1\n ror.l %d7,%d0\n move.l %d0,%d2\n and.l #0xffe00000,%d2\n"
" or.l %d2,%d1\n and.l #0x000fffff,%d0\n swap %d4\n clr.w %d4\n or.l %d4,%d0\n move.l %a0,%d2\n jbpl 7f\n bset #31,%d0\n7: RENDRE \\direct\n.endm\n"

".macro SOMME nom, lent, soustraire, direct\n.even\n.globl \\nom\n\\nom:\n PRENDRE \\direct\n .if \\soustraire\n bchg #31,%d2\n .endif\n"
" move.l %d0,%a0\n move.l %d0,%d6\n eor.l %d2,%d6\n EXPOSANT %d0,%d4,99f\n EXPOSANT %d2,%d5,99f\n MANTISSE %d0,%d1,%d7\n MANTISSE %d2,%d3,%d7\n"
" move.w %d4,%d7\n sub.w %d5,%d7\n jbeq 4f\n jbcc 1f\n"
/* b est le plus grand : il passe devant, et son signe avec lui */
" exg %d0,%d2\n exg %d1,%d3\n move.w %d5,%d4\n neg.w %d7\n move.l %a0,%d5\n eor.l %d6,%d5\n move.l %d5,%a0\n"
"1: lsr.w #4,%d7\n moveq #32,%d5\n cmp.w %d5,%d7\n jbcc 2f\n"
/* l'autre à droite de 1 à 31 ; ce qui tombe marque le dernier bit */
" move.l %d6,%a1\n sub.w %d7,%d5\n move.l %d3,%d6\n lsl.l %d5,%d6\n jbeq 3f\n bset %d7,%d3\n3: lsr.l %d7,%d3\n move.l %d2,%d6\n lsl.l %d5,%d6\n or.l %d6,%d3\n"
" lsr.l %d7,%d2\n move.l %a1,%d6\n jbra 4f\n"
"2: sub.w %d5,%d7\n cmp.w %d5,%d7\n jbcs 3f\n moveq #0,%d2\n moveq #1,%d3\n jbra 4f\n"   /* plus de 63 : il n'en reste qu'une trace */
"3: move.l %d6,%a1\n sub.w %d7,%d5\n move.l %d2,%d6\n lsl.l %d5,%d6\n or.l %d3,%d6\n jbeq 3f\n bset %d7,%d2\n3: lsr.l %d7,%d2\n move.l %d2,%d3\n moveq #0,%d2\n move.l %a1,%d6\n"
"4: tst.l %d6\n jbmi 5f\n add.l %d3,%d1\n addx.l %d2,%d0\n jbcc 6f\n roxr.l #1,%d0\n roxr.l #1,%d1\n jbcc 3f\n or.w #1,%d1\n3: add.w #16,%d4\n jbra 6f\n"
"5: sub.l %d3,%d1\n subx.l %d2,%d0\n jbcc 3f\n neg.l %d1\n negx.l %d0\n move.l %a0,%d7\n bchg #31,%d7\n move.l %d7,%a0\n"
"3: tst.l %d0\n jbmi 6f\n jbne 3f\n move.l %d1,%d0\n jbeq 98f\n moveq #0,%d1\n sub.w #512,%d4\n"
"3: bfffo %d0{#0:#32},%d7\n lsl.l %d7,%d0\n moveq #32,%d5\n sub.w %d7,%d5\n move.l %d1,%d2\n lsr.l %d5,%d2\n or.l %d2,%d0\n lsl.l %d7,%d1\n lsl.w #4,%d7\n sub.w %d7,%d4\n"
"6: ARRONDIR 99f, \\direct\n"
"98: RENDRE \\direct\n"                    /* zéro : d0 et d1 le sont */
"99: RENONCER \\direct, \\lent\n.endm\n"

" SOMME ___adddf3, _lent_adddf3, 0, 0\n"
" SOMME ___subdf3, _lent_subdf3, 1, 0\n"
" SOMME _reste_add, _, 0, 1\n"
" SOMME _reste_sub, _, 1, 1\n"

".macro PRODUIT nom, lent, direct\n.even\n.globl \\nom\n\\nom:\n PRENDRE \\direct\n move.l %d0,%d6\n eor.l %d2,%d6\n move.l %d6,%a0\n"
" EXPOSANT %d0,%d4,99f\n EXPOSANT %d2,%d5,99f\n lsr.w #4,%d4\n lsr.w #4,%d5\n add.w %d5,%d4\n sub.w #1022,%d4\n jble 99f\n cmp.w #2047,%d4\n jbcc 99f\n lsl.w #4,%d4\n move.l %d4,%a1\n"
" MANTISSE %d0,%d1,%d7\n MANTISSE %d2,%d3,%d7\n"
/* quatre produits ; le résultat en d2:d0:d4:d5 */
" move.l %d1,%d5\n mulu.l %d3,%d4:%d5\n move.l %d0,%d7\n mulu.l %d3,%d6:%d7\n mulu.l %d2,%d3:%d1\n mulu.l %d2,%d2:%d0\n"
" add.l %d7,%d4\n moveq #0,%d7\n addx.l %d7,%d6\n add.l %d1,%d4\n addx.l %d7,%d3\n add.l %d6,%d0\n addx.l %d7,%d2\n add.l %d3,%d0\n addx.l %d7,%d2\n"
" move.l %a1,%d6\n tst.l %d2\n jbmi 1f\n add.l %d4,%d4\n addx.l %d0,%d0\n addx.l %d2,%d2\n sub.w #16,%d6\n"
"1: or.l %d5,%d4\n jbeq 1f\n or.w #1,%d0\n1: move.l %d0,%d1\n move.l %d2,%d0\n move.w %d6,%d4\n"
" ARRONDIR 99f, \\direct\n"
"99: RENONCER \\direct, \\lent\n.endm\n"
" PRODUIT ___muldf3, _lent_muldf3, 0\n"
" PRODUIT _reste_mul, _, 1\n"

/* Les calculs courts. a0 : le sommet de la pile de l'interpréteur ; a en d0:d1, b en d2:d3. Un nombre à virgule y est rangé à une constante près (quickjs.h), un entier avec un premier mot nul ;
 * tout ce qui n'est pas un nombre a l'exposant 2047 une fois la constante rendue. Les cas à part (zéro, minuscule, infini, NaN, plus de 31 rangs d'écart) vont aux macros du dessus, qui relisent
 * tout : la pile n'a pas bougé.
 * Somme : le plus grand garde sa forme, signe et exposant compris. La mantisse de l'autre, glissée à son rang (d2:d3, et d5 ce qui dépasse), s'y ajoute ou s'en retire d'un coup ; un exposant qui
 * change au passage dit qu'il faut glisser d'un rang de plus. */
".macro RANGER haut, bas\n sub.l #0x7FF80008,\\haut\n move.l \\haut,-16(%a0)\n move.l \\bas,-12(%a0)\n movem.l (%sp)+,%d2-%d7\n moveq #1,%d0\n rts\n.endm\n"
/* d2:d3 à droite de d6, de 1 à 31 */
".macro GLISSER\n and.l #0xFFFFF,%d2\n bset #20,%d2\n moveq #32,%d7\n sub.l %d6,%d7\n move.l %d3,%d5\n lsl.l %d7,%d5\n lsr.l %d6,%d3\n move.l %d2,%d4\n lsl.l %d7,%d4\n or.l %d4,%d3\n lsr.l %d6,%d2\n.endm\n"
".macro COURTE nom, reste, constante, retourne\n.even\n.globl \\nom\n\\nom:\n move.l 4(%sp),%a0\n movem.l %d2-%d7,-(%sp)\n movem.l -16(%a0),%d0-%d3\n"
" tst.l %d2\n jbeq 60f\n tst.l %d0\n jbeq 61f\n add.l #0x7FF80008,%d0\n add.l #\\constante,%d2\n bfextu %d0{#1:#11},%d4\n bfextu %d2{#1:#11},%d5\n"
"10: move.l %d4,%d6\n sub.l %d5,%d6\n jbcc 1f\n exg %d0,%d2\n exg %d1,%d3\n exg %d4,%d5\n neg.l %d6\n"
"1: tst.l %d5\n jbeq 90f\n cmp.l #0x7FD,%d4\n jbhi 90f\n moveq #31,%d7\n cmp.l %d7,%d6\n jbhi 90f\n move.l %d0,%d7\n eor.l %d2,%d7\n jbmi 20f\n tst.l %d6\n jbeq 30f\n GLISSER\n"
/* même signe */
"14: move.l %d0,%d7\n add.l %d3,%d1\n addx.l %d2,%d0\n eor.l %d0,%d7\n btst #20,%d7\n jbne 15f\n"
/* au plus près, le pair en cas d'égalité */
"11: add.l %d5,%d5\n jbcc 13f\n jbne 12f\n btst #0,%d1\n jbeq 13f\n12: addq.l #1,%d1\n jbcc 13f\n addq.l #1,%d0\n13: RANGER %d0, %d1\n"
"15: move.l %d0,%d7\n and.l #0xFFF00000,%d7\n eor.l %d7,%d0\n lsr.l #1,%d0\n roxr.l #1,%d1\n roxr.l #1,%d5\n jbcc 16f\n bset #0,%d5\n16: or.l %d7,%d0\n jbra 11b\n"
/* signes contraires : l'exposant a baissé d'un ; un rang de plus à gauche suffit, sauf si les deux étaient voisins */
"20: tst.l %d6\n jbeq 40f\n GLISSER\n"
"24: move.l %d0,%d7\n neg.l %d5\n subx.l %d3,%d1\n subx.l %d2,%d0\n eor.l %d0,%d7\n btst #20,%d7\n jbeq 11b\n"
" move.l %d0,%d7\n and.l #0xFFF00000,%d7\n add.l %d5,%d5\n addx.l %d1,%d1\n addx.l %d0,%d0\n and.l #0x1FFFFF,%d0\n bclr #20,%d0\n jbeq 50f\n or.l %d7,%d0\n jbra 11b\n"
/* même exposant, même signe : la somme a un bit de trop */
"30: and.l #0xFFFFF,%d2\n move.l %d0,%d7\n and.l #0xFFF00000,%d7\n eor.l %d7,%d0\n add.l %d3,%d1\n addx.l %d2,%d0\n lsr.l #1,%d0\n roxr.l #1,%d1\n jbcc 31f\n btst #0,%d1\n jbeq 31f\n"
" addq.l #1,%d1\n jbcc 31f\n addq.l #1,%d0\n31: add.l %d7,%d0\n add.l #0x100000,%d0\n jbra 13b\n"
/* même exposant, signes contraires : exact */
"40: move.l %d0,%d7\n and.l #0xFFF00000,%d7\n and.l #0xFFFFF,%d0\n and.l #0xFFFFF,%d2\n sub.l %d3,%d1\n subx.l %d2,%d0\n jbcc 50f\n neg.l %d1\n negx.l %d0\n bchg #31,%d7\n"
/* d0:d1 sous le bit 52, d7 son signe et son exposant : remis à sa place, d6 rangs plus à gauche */
"50: tst.l %d0\n jbeq 55f\n bfffo %d0{#0:#32},%d6\n moveq #11,%d5\n sub.l %d5,%d6\n moveq #32,%d5\n sub.l %d6,%d5\n lsl.l %d6,%d0\n move.l %d1,%d4\n lsr.l %d5,%d4\n or.l %d4,%d0\n lsl.l %d6,%d1\n"
"52: bfextu %d7{#1:#11},%d5\n cmp.l %d6,%d5\n jbls 90f\n addq.l #1,%d6\n swap %d6\n lsl.l #4,%d6\n sub.l %d6,%d7\n add.l %d7,%d0\n jbra 13b\n"
"55: tst.l %d1\n jbeq 13b\n bfffo %d1{#0:#32},%d6\n lsl.l %d6,%d1\n move.l %d1,%d0\n moveq #11,%d5\n lsr.l %d5,%d0\n moveq #21,%d5\n lsl.l %d5,%d1\n add.l %d5,%d6\n jbra 52b\n"
/* un nombre (d0:d1) et un entier (d3 ; d2, le signe à retourner). Pas plus grand que lui, l'entier glisse à son rang sans passer par un nombre à virgule. */
"60: add.l #0x7FF80008,%d0\n .if \\retourne\n move.l #0x80000000,%d2\n .endif\n"
"62: tst.l %d3\n jbeq 70f\n jbpl 1f\n neg.l %d3\n bchg #31,%d2\n1: eor.l %d0,%d2\n bfextu %d0{#1:#11},%d5\n move.l #1075,%d6\n sub.l %d5,%d6\n moveq #52,%d7\n cmp.l %d7,%d6\n jbhi 65f\n"
" bfffo %d3{#0:#32},%d4\n moveq #21,%d7\n add.l %d7,%d4\n sub.l %d6,%d4\n jbcs 65f\n move.l %d2,%a1\n move.l %d3,%d2\n moveq #32,%d7\n sub.l %d6,%d7\n jbcs 63f\n lsr.l %d7,%d2\n lsl.l %d6,%d3\n"
"64: moveq #0,%d5\n move.l %a1,%d7\n jbmi 66f\n tst.l %d4\n jbne 14b\n jbra 30b\n66: tst.l %d4\n jbne 24b\n jbra 40b\n"
"63: neg.l %d7\n lsl.l %d7,%d2\n moveq #0,%d3\n jbra 64b\n"
"61: add.l #\\constante,%d2\n exg %d0,%d2\n exg %d1,%d3\n jbra 62b\n"
/* un entier plus grand que le nombre, ou un nombre sous 1 : lui aussi à virgule */
"65: eor.l %d0,%d2\n and.l #0x80000000,%d2\n bfextu %d0{#1:#11},%d4\n bfffo %d3{#0:#32},%d7\n lsl.l %d7,%d3\n move.l #1054,%d5\n sub.l %d7,%d5\n move.l %d5,%d6\n subq.l #1,%d6\n swap %d6\n lsl.l #4,%d6\n"
" or.l %d6,%d2\n move.l %d3,%d6\n moveq #11,%d7\n lsr.l %d7,%d6\n add.l %d6,%d2\n moveq #21,%d7\n lsl.l %d7,%d3\n jbra 10b\n"
/* plus ou moins l'entier zéro */
"70: bfextu %d0{#1:#11},%d5\n jbeq 90f\n cmp.l #0x7FF,%d5\n jbne 13b\n"
"90: movem.l (%sp)+,%d2-%d7\n jbra \\reste\n.endm\n"
" COURTE _js_direct_add, _reste_add, 0x7FF80008, 0\n"
" COURTE _js_direct_sub, _reste_sub, 0xFFF80008, 1\n"

/* Produit : quatre multiplications, ou deux si l'un est un entier. a calé à gauche, le produit de deux nombres à virgule tombe juste à la limite des mots : d0:d2 la mantisse, d4 et d5 le reste. */
".even\n.globl _js_direct_mul\n_js_direct_mul:\n move.l 4(%sp),%a0\n movem.l %d2-%d7,-(%sp)\n movem.l -16(%a0),%d0-%d3\n tst.l %d2\n jbeq 60f\n tst.l %d0\n jbeq 61f\n"
" add.l #0x7FF80008,%d0\n add.l #0x7FF80008,%d2\n move.l %d0,%d7\n eor.l %d2,%d7\n and.l #0x80000000,%d7\n bfextu %d0{#1:#11},%d4\n subq.l #1,%d4\n cmp.l #0x7FE,%d4\n jbcc 90f\n"
" bfextu %d2{#1:#11},%d5\n subq.l #1,%d5\n cmp.l #0x7FE,%d5\n jbcc 90f\n add.l %d5,%d4\n sub.l #1022,%d4\n cmp.l #0x7FC,%d4\n jbcc 90f\n swap %d4\n lsl.l #4,%d4\n or.l %d7,%d4\n move.l %d4,%a1\n"
" moveq #11,%d7\n lsl.l %d7,%d0\n bset #31,%d0\n bfextu %d1{#0:#11},%d6\n or.l %d6,%d0\n lsl.l %d7,%d1\n and.l #0xFFFFF,%d2\n bset #20,%d2\n"
" move.l %d1,%d5\n mulu.l %d3,%d4:%d5\n mulu.l %d2,%d6:%d1\n mulu.l %d0,%d7:%d3\n mulu.l %d0,%d0:%d2\n"
" add.l %d1,%d4\n moveq #0,%d1\n addx.l %d1,%d6\n add.l %d3,%d4\n addx.l %d1,%d7\n add.l %d6,%d2\n addx.l %d1,%d0\n add.l %d7,%d2\n addx.l %d1,%d0\n btst #20,%d0\n jbne 2f\n"
" add.l %d5,%d5\n addx.l %d4,%d4\n addx.l %d2,%d2\n addx.l %d0,%d0\n jbra 3f\n2: add.l #0x100000,%d0\n"
"3: add.l %d4,%d4\n jbcc 5f\n jbne 4f\n tst.l %d5\n jbne 4f\n btst #0,%d2\n jbeq 5f\n4: addq.l #1,%d2\n jbcc 5f\n addq.l #1,%d0\n5: add.l %a1,%d0\n RANGER %d0, %d2\n"
/* par un entier : d3, son bit de tête en 31 ; le produit en d2:d0, d1 le reste */
"60: add.l #0x7FF80008,%d0\n62: move.l %d0,%d7\n tst.l %d3\n jbeq 90f\n jbpl 1f\n neg.l %d3\n bchg #31,%d7\n1: and.l #0x80000000,%d7\n bfextu %d0{#1:#11},%d5\n subq.l #1,%d5\n cmp.l #0x7DC,%d5\n jbhi 90f\n"
" bfffo %d3{#0:#32},%d6\n lsl.l %d6,%d3\n sub.l %d6,%d5\n moveq #31,%d6\n add.l %d6,%d5\n swap %d5\n lsl.l #4,%d5\n or.l %d7,%d5\n and.l #0xFFFFF,%d0\n bset #20,%d0\n"
" mulu.l %d3,%d6:%d1\n mulu.l %d3,%d2:%d0\n add.l %d6,%d0\n moveq #0,%d6\n addx.l %d6,%d2\n btst #20,%d2\n jbne 2f\n add.l %d1,%d1\n addx.l %d0,%d0\n addx.l %d2,%d2\n jbra 3f\n"
"2: add.l #0x100000,%d2\n3: add.l %d1,%d1\n jbcc 5f\n jbne 4f\n btst #0,%d0\n jbeq 5f\n4: addq.l #1,%d0\n jbcc 5f\n addq.l #1,%d2\n5: add.l %d5,%d2\n RANGER %d2, %d0\n"
"61: add.l #0x7FF80008,%d2\n exg %d0,%d2\n exg %d1,%d3\n jbra 62b\n"
"90: movem.l (%sp)+,%d2-%d7\n jbra _reste_mul\n"

/* « a >>> b », a à virgule, b entier : de 0 à 2^52, le reste au C. e = l'exposant ; la mantisse (53 bits, d0:d1) glisse pour que son unité tombe au bit 0. */
".even\n.globl _js_direct_shr\n_js_direct_shr:\n movem.l %d2-%d3,-(%sp)\n move.l 12(%sp),%a0\n move.l -16(%a0),%d0\n add.l #0x7FF80008,%d0\n jbmi 9f\n move.l -12(%a0),%d1\n"
" move.l %d0,%d2\n swap %d2\n lsr.w #4,%d2\n and.l #0x000fffff,%d0\n bset #20,%d0\n sub.w #1043,%d2\n jble 2f\n cmp.w #31,%d2\n jbhi 9f\n"
" lsl.l %d2,%d0\n moveq #32,%d3\n sub.w %d2,%d3\n lsr.l %d3,%d1\n or.l %d1,%d0\n"
"1: moveq #31,%d3\n and.l -4(%a0),%d3\n lsr.l %d3,%d0\n jbmi 3f\n clr.l -16(%a0)\n move.l %d0,-12(%a0)\n moveq #1,%d0\n movem.l (%sp)+,%d2-%d3\n rts\n"
"2: neg.w %d2\n cmp.w #20,%d2\n jbhi 4f\n lsr.l %d2,%d0\n jbra 1b\n4: moveq #0,%d0\n jbra 1b\n"
/* 2^31 et plus : un nombre à virgule */
"3: move.l %d0,%d1\n bclr #31,%d0\n moveq #11,%d2\n lsr.l %d2,%d0\n add.l #0x41E00000-0x7FF80008,%d0\n moveq #21,%d2\n lsl.l %d2,%d1\n move.l %d0,-16(%a0)\n move.l %d1,-12(%a0)\n"
" moveq #1,%d0\n movem.l (%sp)+,%d2-%d3\n rts\n"
"9: moveq #0,%d0\n movem.l (%sp)+,%d2-%d3\n rts\n");
#endif
