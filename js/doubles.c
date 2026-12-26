/* doubles.c : les nombres à virgule de JavaScript, au bit près.
 *
 * Sans coprocesseur, le compilateur confie ces opérations à la bibliothèque mathématique du système. Sa division tronque au lieu d'arrondir au plus
 * proche : 1/100 n'y vaut pas 0.01, et une page qui compare ce qu'elle calcule à ce que son serveur a écrit se croit différente. Celles-ci suivent
 * la norme IEEE 754 (au plus proche, le pair en cas d'égalité ; nombres minuscules, infinis, NaN). Elles portent les noms que le compilateur appelle. */
#include <stdint.h>

#ifndef NOM
#define NOM(n) __##n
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

double LENT(adddf3)(double a, double b);
double LENT(subdf3)(double a, double b);
double LENT(muldf3)(double a, double b);
double NOM(divdf3)(double a, double b);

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

double LENT(adddf3)(double a, double b)
{
    Mot x, y;
    x.d = a;
    y.d = b;
    return sommer(HAUT(x.u), BAS(x.u), HAUT(y.u), BAS(y.u));
}

double LENT(subdf3)(double a, double b)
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

double LENT(muldf3)(double a, double b)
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

double NOM(divdf3)(double a, double b)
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

int NOM(eqdf2)(double a, double b);
int NOM(nedf2)(double a, double b);
int NOM(ltdf2)(double a, double b);
int NOM(ledf2)(double a, double b);
int NOM(gtdf2)(double a, double b);
int NOM(gedf2)(double a, double b);
int NOM(eqdf2)(double a, double b) { return comparer(a, b, 1); }
int NOM(nedf2)(double a, double b) { return comparer(a, b, 1); }
int NOM(ltdf2)(double a, double b) { return comparer(a, b, 1); }
int NOM(ledf2)(double a, double b) { return comparer(a, b, 1); }
int NOM(gtdf2)(double a, double b) { return comparer(a, b, -1); }
int NOM(gedf2)(double a, double b) { return comparer(a, b, -1); }

/* --- entiers --- */

double NOM(floatunsidf)(uint32_t v);
double NOM(floatsidf)(int32_t v);
int32_t NOM(fixdfsi)(double a);
uint32_t NOM(fixunsdfsi)(double a);

static inline double entier(uint32_t s, uint32_t v)
{
    int n;
    if (!v) return rendre(0, 0);
    n = zeros(v);
    v <<= n;
    return rendre((s | (uint32_t)(1022 + 31 - n) << 20) + (v >> 11), v << 21);   /* le bit de tête compte pour un dans l'exposant */
}
double NOM(floatunsidf)(uint32_t v) { return entier(0, v); }
double NOM(floatsidf)(int32_t v) { return v < 0 ? entier(SIGNE, 0U - (uint32_t)v) : entier(0, (uint32_t)v); }

/* Vers zéro ; hors des bornes, la borne. */
static inline uint32_t tronquer(uint32_t h, uint32_t l)
{
    int e = (int)(h >> 20 & 2047) - 1023;
    uint32_t m = (h & (CACHE - 1)) << 11 | SIGNE | l >> 21;
    return e < 0 ? 0 : e > 31 ? 0xFFFFFFFFUL : m >> (31 - e);
}
int32_t NOM(fixdfsi)(double a)
{
    Mot x;
    uint32_t v;
    x.d = a;
    v = tronquer(HAUT(x.u), BAS(x.u));
    if (HAUT(x.u) & SIGNE) return v >= SIGNE ? (int32_t)(-2147483647 - 1) : -(int32_t)v;
    return v >= SIGNE ? 2147483647 : (int32_t)v;
}
uint32_t NOM(fixunsdfsi)(double a)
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
double frexp(double, int *);
double log(double);
double log2(double x);
double log2(double x)                                    /* juste pour les puissances de deux, sur quoi des scripts comptent */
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
/* d0:d1 la mantisse, d4 l'exposant, a0 le signe : au plus près, le pair en cas d'égalité */
".macro ARRONDIR sinon\n move.w %d1,%d7\n and.w #0x7ff,%d7\n jbeq 8f\n add.l #0x400,%d1\n jbcc 9f\n addq.l #1,%d0\n jbcc 9f\n add.w #16,%d4\n"
"9: cmp.w #0x400,%d7\n jbne 8f\n and.w #0xf7ff,%d1\n"
"8: tst.w %d4\n jble \\sinon\n cmp.w #0x7ff0,%d4\n jbcc \\sinon\n moveq #11,%d7\n lsr.l %d7,%d1\n ror.l %d7,%d0\n move.l %d0,%d2\n and.l #0xffe00000,%d2\n"
" or.l %d2,%d1\n and.l #0x000fffff,%d0\n swap %d4\n clr.w %d4\n or.l %d4,%d0\n move.l %a0,%d2\n jbpl 7f\n bset #31,%d0\n7: movem.l (%sp)+,%d2-%d7\n rts\n.endm\n"

".macro SOMME nom, lent, soustraire\n.even\n.globl \\nom\n\\nom:\n movem.l %d2-%d7,-(%sp)\n movem.l 28(%sp),%d0-%d3\n .if \\soustraire\n bchg #31,%d2\n .endif\n"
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
"6: ARRONDIR 99f\n"
"98: movem.l (%sp)+,%d2-%d7\n rts\n"                    /* zéro : d0 et d1 le sont */
"99: movem.l (%sp)+,%d2-%d7\n jbra \\lent\n.endm\n"

" SOMME ___adddf3, _lent_adddf3, 0\n"
" SOMME ___subdf3, _lent_subdf3, 1\n"

".even\n.globl ___muldf3\n___muldf3:\n movem.l %d2-%d7,-(%sp)\n movem.l 28(%sp),%d0-%d3\n move.l %d0,%d6\n eor.l %d2,%d6\n move.l %d6,%a0\n"
" EXPOSANT %d0,%d4,99f\n EXPOSANT %d2,%d5,99f\n lsr.w #4,%d4\n lsr.w #4,%d5\n add.w %d5,%d4\n sub.w #1022,%d4\n jble 99f\n cmp.w #2047,%d4\n jbcc 99f\n lsl.w #4,%d4\n move.l %d4,%a1\n"
" MANTISSE %d0,%d1,%d7\n MANTISSE %d2,%d3,%d7\n"
/* quatre produits ; le résultat en d2:d0:d4:d5 */
" move.l %d1,%d5\n mulu.l %d3,%d4:%d5\n move.l %d0,%d7\n mulu.l %d3,%d6:%d7\n mulu.l %d2,%d3:%d1\n mulu.l %d2,%d2:%d0\n"
" add.l %d7,%d4\n moveq #0,%d7\n addx.l %d7,%d6\n add.l %d1,%d4\n addx.l %d7,%d3\n add.l %d6,%d0\n addx.l %d7,%d2\n add.l %d3,%d0\n addx.l %d7,%d2\n"
" move.l %a1,%d6\n tst.l %d2\n jbmi 1f\n add.l %d4,%d4\n addx.l %d0,%d0\n addx.l %d2,%d2\n sub.w #16,%d6\n"
"1: or.l %d5,%d4\n jbeq 1f\n or.w #1,%d0\n1: move.l %d0,%d1\n move.l %d2,%d0\n move.w %d6,%d4\n"
" ARRONDIR 99f\n"
"99: movem.l (%sp)+,%d2-%d7\n jbra _lent_muldf3\n");
#endif
