/* fast25519.c: the X25519 key exchange (RFC 7748) for rivagehttp on the 68020.
 *
 * BearSSL 0.6 takes 1.8 s for the two point multiplications of an exchange on a 28 MHz 68020 (emulated), in C on 31-bit
 * words. Here a field element is eight 32-bit words modulo 2^256 - 38, multiplied by ecfast_mul and ecfast_sqr:
 *
 *   mul     the shared secret: the Montgomery ladder of RFC 7748;
 *   mulgen  our public key: the same point on the Edwards curve, as 64 additions from a table and 28 doublings (signed
 *           digits in base 16), then u = (Z + Y) / (Z - Y).
 *
 * Both handle a secret scalar: no branch, no table index and no address depends on it. Table entries are read eight at a
 * time and selected with masks. The 68020 multiplies in a fixed time.
 */
#pragma GCC optimize ("O2")      /* the library is built with -Os */
#include <stdint.h>
#include <string.h>
#include "bearssl.h"
#include "ecfast.h"
#include "fast25519.h"
#include "fast25519_tables.h"

typedef uint32_t fe[8];

/* A compiler may see that a mask is 0 or all ones and branch on it: GCC 16 does for the 68020. It must not know. */
#ifdef __GNUC__
#define HIDE(m) __asm__ ("" : "+r" (m))
#else
#define HIDE(m) (void)0
#endif

#ifndef ECFAST_ASM
/* One pass: q, the top over 2^255, comes back as 19 q in the first carry. The result is below 2^255 + 2^245. */
void f25519_mac(uint32_t *r, const uint32_t *a, uint32_t k, const uint32_t *b)
{
    uint64_t top = (uint64_t)a[7] * k + b[7], c = (top >> 31) * 19;
    int i;
    for (i = 0; i < 7; i++) {
        c += (uint64_t)a[i] * k + b[i];
        r[i] = (uint32_t)c;
        c >>= 32;
    }
    r[7] = (uint32_t)(top & 0x7FFFFFFF) + (uint32_t)c;
}

void f25519_add(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    uint64_t c = 0;
    int i;
    for (i = 0; i < 8; i++) {
        c += (uint64_t)a[i] + b[i];
        r[i] = (uint32_t)c;
        c >>= 32;
    }
    c *= 38;
    for (i = 0; i < 8; i++) {
        c += r[i];
        r[i] = (uint32_t)c;
        c >>= 32;
    }
    r[0] += (uint32_t)c * 38;
}

void f25519_sub(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    uint64_t c = 0;                              /* the borrow, 0 or 1 */
    int i;
    for (i = 0; i < 8; i++) {
        c = (uint64_t)a[i] - b[i] - c;
        r[i] = (uint32_t)c;
        c = c >> 63;
    }
    c *= 38;
    for (i = 0; i < 8; i++) {
        c = (uint64_t)r[i] - c;
        r[i] = (uint32_t)c;
        c = c >> 63;
    }
    r[0] -= (uint32_t)c * 38;
}

void f25519_pick(uint32_t *n, const uint32_t *row, uint32_t size)
{
    uint32_t k;
    int i;
    for (k = 1; k <= 8; k++) {
        uint32_t m = -(((size ^ k) - 1) >> 31);
        HIDE(m);
        for (i = 0; i < 24; i++) n[i] |= m & *row++;
    }
}

void f25519_swap(uint32_t *a, uint32_t *b, uint32_t mask, int n)
{
    int i;
    HIDE(mask);
    for (i = 0; i < 4 * n; i++) {
        uint32_t t = mask & (a[i] ^ b[i]);
        a[i] ^= t;
        b[i] ^= t;
    }
}
#endif

static void mul(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    uint32_t t[16];
    ecfast_mul(t, a, b, 8);
    f25519_mac(r, t + 8, 38, t);
}

static void sqr(uint32_t *r, const uint32_t *a)
{
    uint32_t t[16];
    ecfast_sqr(t, a, 8);
    f25519_mac(r, t + 8, 38, t);
}

static void sqrs(uint32_t *r, const uint32_t *a, int n)
{
    sqr(r, a);
    while (--n > 0) sqr(r, r);
}

/* r = 1 / a = a^(p - 2), 0 for 0. */
static void invert(uint32_t *r, const uint32_t *a)
{
    fe a11, x5, x10, x20, x50, x100, t;
    sqr(x5, a);                                  /* 2 */
    sqrs(t, x5, 2);                              /* 8 */
    mul(t, t, a);                                /* 9 */
    mul(a11, t, x5);                             /* 11 */
    sqr(x5, a11);                                /* 22 */
    mul(x5, x5, t);                              /* 2^5 - 1 */
    sqrs(t, x5, 5);
    mul(x10, t, x5);
    sqrs(t, x10, 10);
    mul(x20, t, x10);
    sqrs(t, x20, 20);
    mul(t, t, x20);                              /* 2^40 - 1 */
    sqrs(t, t, 10);
    mul(x50, t, x10);
    sqrs(t, x50, 50);
    mul(x100, t, x50);
    sqrs(t, x100, 100);
    mul(t, t, x100);                             /* 2^200 - 1 */
    sqrs(t, t, 50);
    mul(t, t, x50);                              /* 2^250 - 1 */
    sqrs(t, t, 5);
    mul(r, t, a11);                              /* 2^255 - 21 */
}

static void encode(unsigned char *d, const uint32_t *a)
{
    fe x, y;
    uint64_t c;
    uint32_t m;
    int i, k;
    memcpy(x, a, sizeof(x));
    for (k = 0; k < 2; k++) {                    /* below 2^255 */
        c = (uint64_t)(x[7] >> 31) * 19;
        x[7] &= 0x7FFFFFFF;
        for (i = 0; i < 8; i++) {
            c += x[i];
            x[i] = (uint32_t)c;
            c >>= 32;
        }
    }
    c = 19;                                      /* minus p, if that is not negative */
    for (i = 0; i < 8; i++) {
        c += x[i];
        y[i] = (uint32_t)c;
        c >>= 32;
    }
    m = -(y[7] >> 31);
    y[7] &= 0x7FFFFFFF;
    f25519_swap(x, y, m, 2);
    for (i = 0; i < 32; i++) d[i] = (unsigned char)(x[i >> 2] >> 8 * (i & 3));
}

/* The scalar: up to 32 little-endian bytes as in RFC 7748, clamped. */
static void scalar(uint32_t *e, const unsigned char *kb, size_t kblen)
{
    size_t i;
    memset(e, 0, 32);
    for (i = 0; i < kblen; i++) e[i >> 2] |= (uint32_t)kb[i] << 8 * (i & 3);
    e[0] &= ~(uint32_t)7;
    e[7] = (e[7] & 0x7FFFFFFF) | 0x40000000;
}

static void wipe(void *p, size_t n)
{
    volatile unsigned char *d = p;
    while (n--) *d++ = 0;
}

uint32_t fast25519_mul(unsigned char *G, size_t Glen, const unsigned char *kb, size_t kblen, int curve)
{
    struct { fe e, u, a, b, c, d, aa, bb; uint32_t p[16], q[16]; } s;
    uint32_t *x2 = s.p, *z2 = s.p + 8, *x3 = s.q, *z3 = s.q + 8;
    uint32_t last = 0;
    int i;
    if (curve != BR_EC_curve25519) return br_ec_get_default()->mul(G, Glen, kb, kblen, curve);
    if (Glen != 32 || kblen > 32) return 0;
    memset(&s, 0, sizeof(s));
    for (i = 0; i < 32; i++) s.u[i >> 2] |= (uint32_t)G[i] << 8 * (i & 3);
    s.u[7] &= 0x7FFFFFFF;
    scalar(s.e, kb, kblen);
    x2[0] = z3[0] = 1;
    memcpy(x3, s.u, sizeof(fe));
    for (i = 254; i >= 0; i--) {
        uint32_t bit = s.e[i >> 5] >> (i & 31) & 1;
        f25519_swap(s.p, s.q, -(bit ^ last), 4);
        last = bit;
        f25519_add(s.a, x2, z2);
        f25519_sub(s.b, x2, z2);
        f25519_add(s.c, x3, z3);
        f25519_sub(s.d, x3, z3);
        mul(s.d, s.d, s.a);
        mul(s.c, s.c, s.b);
        sqr(s.aa, s.a);
        sqr(s.bb, s.b);
        f25519_add(x3, s.d, s.c);
        sqr(x3, x3);
        f25519_sub(z3, s.d, s.c);
        sqr(z3, z3);
        mul(z3, z3, s.u);
        mul(x2, s.aa, s.bb);
        f25519_sub(s.a, s.aa, s.bb);
        f25519_mac(s.b, s.a, 121665, s.aa);
        mul(z2, s.a, s.b);
    }
    f25519_swap(s.p, s.q, -last, 4);
    invert(s.a, z2);
    mul(s.a, s.a, x2);
    encode(G, s.a);
    wipe(&s, sizeof(s));
    return 1;
}

/* Points of -x^2 + y^2 = 1 + d x^2 y^2 in extended coordinates (Hisil, Wong, Carter and Dawson 2008, a = -1): X, Y, Z and T with
   x = X/Z, y = Y/Z, xy = T/Z. The formulas have no exception. */
typedef struct { fe x, y, z, t; } point;

/* From E, F, G, H to the point; with_t: T is wanted. */
static void finish(point *p, const uint32_t *e, const uint32_t *f, const uint32_t *g, const uint32_t *h, int with_t)
{
    mul(p->x, e, f);
    mul(p->y, g, h);
    mul(p->z, f, g);
    if (with_t) mul(p->t, e, h);
}

static void twice(point *p, int with_t)
{
    fe a, b, c, e, f, g, h;
    sqr(a, p->x);
    sqr(b, p->y);
    sqr(c, p->z);
    f25519_add(c, c, c);
    f25519_add(h, a, b);
    f25519_add(e, p->x, p->y);
    sqr(e, e);
    f25519_sub(e, h, e);
    f25519_sub(g, a, b);
    f25519_add(f, c, g);
    finish(p, e, f, g, h, with_t);
}

/* p + n: y + x, y - x and 2 d x y of an affine point. */
static void more(point *p, const uint32_t n[24], int with_t)
{
    fe a, b, c, d, e, f, g, h;
    f25519_sub(a, p->y, p->x);
    mul(a, a, n + 8);
    f25519_add(b, p->y, p->x);
    mul(b, b, n);
    mul(c, p->t, n + 16);
    f25519_add(d, p->z, p->z);
    f25519_sub(e, b, a);
    f25519_sub(f, d, c);
    f25519_add(g, d, c);
    f25519_add(h, b, a);
    finish(p, e, f, g, h, with_t);
}

/* n = digit times the base of this row, digit from -8 to 8. Every entry is read. */
static void pick(uint32_t n[24], const uint32_t row[192], int digit)
{
    uint32_t minus = (uint32_t)digit >> 31, size = ((uint32_t)digit ^ -minus) + minus, m;
    fe neg;
    memset(n, 0, 24 * sizeof(*n));
    n[0] = n[8] = (size - 1) >> 31;              /* digit 0: the neutral point */
    f25519_pick(n, row, size);
    m = -minus;                                  /* -(x, y) = (-x, y): the first two change places */
    f25519_swap(n, n + 8, m, 2);
    memset(neg, 0, sizeof(neg));
    f25519_sub(neg, neg, n + 16);
    f25519_swap(n + 16, neg, m, 2);
}

size_t fast25519_mulgen(unsigned char *R, const unsigned char *kb, size_t kblen, int curve)
{
    struct { fe e, a, b; uint32_t n[24]; point p; signed char d[64]; } s;
    int i, j, carry = 0;
    if (curve != BR_EC_curve25519) return br_ec_get_default()->mulgen(R, kb, kblen, curve);
    if (kblen > 32) return 0;
    scalar(s.e, kb, kblen);
    for (i = 0; i < 64; i++) {                   /* digits from -8 to 7, the last one from 4 to 8 */
        int v = (int)(s.e[i >> 3] >> 4 * (i & 7) & 15) + carry;
        carry = i < 63 ? (v + 8) >> 4 : 0;
        s.d[i] = (signed char)(v - (carry << 4));
    }
    memset(&s.p, 0, sizeof(s.p));
    s.p.y[0] = s.p.z[0] = 1;
    for (j = 7; j >= 0; j--) {
        if (j < 7)
            for (i = 0; i < 4; i++) twice(&s.p, i == 3);
        for (i = 0; i < 8; i++) {
            pick(s.n, base[i], s.d[8 * i + j]);
            more(&s.p, s.n, i < 7);
        }
    }
    f25519_sub(s.a, s.p.z, s.p.y);
    invert(s.a, s.a);
    f25519_add(s.b, s.p.z, s.p.y);
    mul(s.a, s.a, s.b);
    encode(R, s.a);
    wipe(&s, sizeof(s));
    return 32;
}
