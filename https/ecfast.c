/* ecfast.c: fast ECDSA signature verification for P-256 and P-384, for rivagehttp on the 68020.
 *
 * BearSSL 0.6 verifies a P-384 signature in about 25 s on a 28 MHz 68020: its generic code computes u1*G and u2*Q
 * separately and multiplies on 31-bit words. A TLS server that waits only a few seconds for the client then closes
 * the connection (hackaday.com waits less than 5 s).
 *
 * Verification only handles public data, so this code runs in variable time. It computes u1*G + u2*Q in one pass
 * (Straus with wNAF digits), with a precomputed table of odd multiples of G (ecfast_tables.h), Jacobian
 * coordinates and the a = -3 doubling. Field elements are reduced with the sparse form of p (Solinas): a full
 * product, or a dedicated square, then signed word folding, about 90 % of the time on the 68020. Arithmetic
 * modulo n (four products) uses Montgomery multiplication, and the binary extended Euclid algorithm inverts s.
 * x(R) is compared with r without inverting Z.
 *
 * It answers exactly as br_ecdsa_i31_vrfy_asn1: same DER decoding, same range checks on r and s, same hash
 * truncation, the public key must be on the curve and R must not be the point at infinity. Other curves are
 * passed to BearSSL.
 */
#include <stdint.h>
#include <string.h>
#include "bearssl.h"
#include "ecfast.h"
#include "ecfast_tables.h"

#define W 12                     /* 32-bit words of the largest supported field (P-384) */
#define QW 5                     /* wNAF width for the public key: 8 odd multiples per verification */
#define QN (1 << (QW - 2))
#define GN (1 << (ECFAST_GW - 2))
#define FIELD_LEN 66             /* (BR_MAX_EC_SIZE + 7) >> 3, as in br_ecdsa_i31_vrfy_asn1 */

typedef struct {
    int nw, bytes, glen;
    const uint32_t *p, *n, *nr2, *b, *g;
    uint32_t n0i;
    const signed char *fold, *top;
} curve;

static const curve curves[2] = {
    {8, 32, 65, p256_p, p256_n, p256_nr2, p256_b, p256_g, P256_N0I, p256_fold, p256_top},
    {12, 48, 97, p384_p, p384_n, p384_nr2, p384_b, p384_g, P384_N0I, p384_fold, p384_top},
};

typedef struct {
    uint32_t x[W], y[W], z[W];
    int inf;
} point;

/* Multiprecision helpers on nw little-endian 32-bit words. */

static int iszero(const uint32_t *a, int nw)
{
    uint32_t r = 0;
    while (nw-- > 0) r |= a[nw];
    return r == 0;
}

static int cmp(const uint32_t *a, const uint32_t *b, int nw)
{
    while (nw-- > 0)
        if (a[nw] != b[nw]) return a[nw] < b[nw] ? -1 : 1;
    return 0;
}

static uint32_t add(uint32_t *d, const uint32_t *a, const uint32_t *b, int nw)
{
    uint32_t c = 0;
    int i;
    for (i = 0; i < nw; i++) {
        uint32_t s = a[i] + c;
        c = s < c;
        d[i] = s + b[i];
        c += d[i] < s;
    }
    return c;
}

static uint32_t sub(uint32_t *d, const uint32_t *a, const uint32_t *b, int nw)
{
    uint32_t c = 0;
    int i;
    for (i = 0; i < nw; i++) {
        uint32_t s = a[i] - c;
        c = a[i] < c;
        c += s < b[i];
        d[i] = s - b[i];
    }
    return c;
}

#ifndef ECFAST_ASM
static void modadd(uint32_t *d, const uint32_t *a, const uint32_t *b, const uint32_t *m, int nw)
{
    if (add(d, a, b, nw) || cmp(d, m, nw) >= 0) sub(d, d, m, nw);
}
#endif

static void modsub(uint32_t *d, const uint32_t *a, const uint32_t *b, const uint32_t *m, int nw)
{
    if (sub(d, a, b, nw)) add(d, d, m, nw);
}

#ifndef ECFAST_ASM
/* r (2 nw words) = a b, by product scanning with a 96-bit accumulator. */
void ecfast_mul(uint32_t *r, const uint32_t *a, const uint32_t *b, int nw)
{
    uint64_t acc = 0;
    uint32_t hi = 0;
    int k, i;
    for (k = 0; k < 2 * nw - 1; k++) {
        int up = k < nw ? k : nw - 1;
        for (i = k < nw ? 0 : k - nw + 1; i <= up; i++) {
            uint64_t t = (uint64_t)a[i] * b[k - i];
            acc += t;
            hi += acc < t;
        }
        r[k] = (uint32_t)acc;
        acc = (acc >> 32) | ((uint64_t)hi << 32);
        hi = 0;
    }
    r[2 * nw - 1] = (uint32_t)acc;
}

/* r (2 nw words) = a^2: each cross product once, doubled, then the squares. */
void ecfast_sqr(uint32_t *r, const uint32_t *a, int nw)
{
    uint64_t acc = 0;
    uint32_t hi = 0;
    int k, i;
    for (k = 0; k < 2 * nw - 1; k++) {
        uint64_t c = 0;
        uint32_t ch = 0;
        for (i = k < nw ? 0 : k - nw + 1; i < k - i; i++) {
            uint64_t t = (uint64_t)a[i] * a[k - i];
            c += t;
            ch += c < t;
        }
        ch = (ch << 1) | (uint32_t)(c >> 63);
        c <<= 1;
        if (!(k & 1)) {
            uint64_t t = (uint64_t)a[k >> 1] * a[k >> 1];
            c += t;
            ch += c < t;
        }
        acc += c;
        hi += (acc < c) + ch;
        r[k] = (uint32_t)acc;
        acc = (acc >> 32) | ((uint64_t)hi << 32);
        hi = 0;
    }
    r[2 * nw - 1] = (uint32_t)acc;
}

#endif

/* Coarsely integrated operand scanning (CIOS), for the arithmetic modulo n (four products: C is enough). */
void ecfast_mmul(uint32_t *d, const uint32_t *a, const uint32_t *b, const uint32_t *m, uint32_t m0i, int nw)
{
    uint32_t t[W + 2];
    int i, j;
    memset(t, 0, sizeof(t));
    for (i = 0; i < nw; i++) {
        uint64_t c = 0;
        uint32_t ai = a[i], u;
        for (j = 0; j < nw; j++) {
            c += (uint64_t)ai * b[j] + t[j];
            t[j] = (uint32_t)c;
            c >>= 32;
        }
        c += t[nw];
        t[nw] = (uint32_t)c;
        t[nw + 1] = (uint32_t)(c >> 32);
        u = t[0] * m0i;
        c = ((uint64_t)u * m[0] + t[0]) >> 32;
        for (j = 1; j < nw; j++) {
            c += (uint64_t)u * m[j] + t[j];
            t[j - 1] = (uint32_t)c;
            c >>= 32;
        }
        c += t[nw];
        t[nw - 1] = (uint32_t)c;
        t[nw] = t[nw + 1] + (uint32_t)(c >> 32);
    }
    if (t[nw] || cmp(t, m, nw) >= 0) sub(t, t, m, nw);
    memcpy(d, t, nw * sizeof(uint32_t));
}

/* Big-endian bytes to words. Leading zeros are allowed; 0 if the value is not lower than m (x is then zero). */
static int decode_mod(uint32_t *x, const unsigned char *src, size_t len, const uint32_t *m, int nw)
{
    int k;
    while (len > 0 && *src == 0) {
        src++;
        len--;
    }
    memset(x, 0, nw * sizeof(uint32_t));
    if (len > (size_t)nw * 4) return 0;
    for (k = 0; len > 0; k++) {
        len--;
        x[k >> 2] |= (uint32_t)src[len] << ((k & 3) << 3);
    }
    if (cmp(x, m, nw) >= 0) {
        memset(x, 0, nw * sizeof(uint32_t));
        return 0;
    }
    return 1;
}

/* Binary extended Euclid: d = 1/a mod m for 0 < a < m and m an odd prime (variable time: public data only). */
static void modinv(uint32_t *d, const uint32_t *a, const uint32_t *m, int nw)
{
    uint32_t u[W], v[W], x1[W], x2[W];
    int i;
    memcpy(u, a, nw * 4);
    memcpy(v, m, nw * 4);
    memset(x1, 0, nw * 4);
    memset(x2, 0, nw * 4);
    x1[0] = 1;
    for (;;) {
        uint32_t *s, *x;
        int k;
        for (k = 0; k < 2; k++) {
            s = k ? v : u;
            x = k ? x2 : x1;
            while (!(s[0] & 1)) {
                uint32_t c = 0;
                for (i = 0; i < nw - 1; i++) s[i] = (s[i] >> 1) | (s[i + 1] << 31);
                s[nw - 1] >>= 1;
                if (x[0] & 1) c = add(x, x, m, nw);
                for (i = 0; i < nw - 1; i++) x[i] = (x[i] >> 1) | (x[i + 1] << 31);
                x[nw - 1] = (x[nw - 1] >> 1) | (c << 31);
            }
        }
        if (cmp(u, v, nw) >= 0) {
            sub(u, u, v, nw);
            modsub(x1, x1, x2, m, nw);
            if (iszero(u, nw)) break;
        } else {
            sub(v, v, u, nw);
            modsub(x2, x2, x1, m, nw);
        }
    }
    memcpy(d, x2, nw * 4);                       /* u reached 0: v is gcd = 1, and x2 * a = v mod m */
}

/* d = t mod p for a double-size t: each high word k is replaced by the signed words of 2^(32 k) mod p
   (ecfast_tables.py), the carries are propagated, and a carry out of the top word is folded back with
   2^(32 nw) mod p until there is none. Each fold changes the value by a multiple of p, toward [0, 2^(32 nw)). */
#ifndef ECFAST_ASM
static void reduce(const curve *c, uint32_t *d, const uint32_t *t)
{
    int64_t acc[W];
    const signed char *f;
    int nw = c->nw, j;
    for (j = 0; j < nw; j++) acc[j] = t[j];
    for (f = c->fold; f[0] >= 0; f += 3) acc[(int)f[1]] += (int64_t)f[2] * t[nw + f[0]];
    for (;;) {
        int64_t carry = 0;
        for (j = 0; j < nw; j++) {
            int64_t v = acc[j] + carry;
            uint32_t low = (uint32_t)v;
            carry = (v - (int64_t)low) / 4294967296LL;   /* exact division: floor for negative values too */
            acc[j] = low;
        }
        if (!carry) break;
        for (j = 0; j < nw; j++) acc[j] += carry * c->top[j];
    }
    for (j = 0; j < nw; j++) d[j] = (uint32_t)acc[j];
    while (cmp(d, c->p, nw) >= 0) sub(d, d, c->p, nw);
}
#define REDUCE(d, t) reduce(c, (d), (t))
#define FADD(d, a, b) modadd((d), (a), (b), c->p, c->nw)
#define FSUB(d, a, b) modsub((d), (a), (b), c->p, c->nw)
#else
/* The same field arithmetic in 68020 assembly (ecfast68k.s): reduction with the tables of ecfast_tables.h, and
   addition and subtraction modulo p. */
void ecfast_reduce(uint32_t *d, const uint32_t *t, const signed char *fold, const signed char *top,
                   const uint32_t *p, int nw);
void ecfast_modadd(uint32_t *d, const uint32_t *a, const uint32_t *b, const uint32_t *m, int nw);
void ecfast_modsub(uint32_t *d, const uint32_t *a, const uint32_t *b, const uint32_t *m, int nw);
#define REDUCE(d, t) ecfast_reduce((d), (t), c->fold, c->top, c->p, c->nw)
#define FADD(d, a, b) ecfast_modadd((d), (a), (b), c->p, c->nw)
#define FSUB(d, a, b) ecfast_modsub((d), (a), (b), c->p, c->nw)
#endif

static void fmul(const curve *c, uint32_t *d, const uint32_t *a, const uint32_t *b)
{
    uint32_t t[2 * W];
    ecfast_mul(t, a, b, c->nw);
    REDUCE(d, t);
}

static void fsqr(const curve *c, uint32_t *d, const uint32_t *a)
{
    uint32_t t[2 * W];
    ecfast_sqr(t, a, c->nw);
    REDUCE(d, t);
}

/* Field arithmetic modulo p, on reduced values. */
#define FMUL(d, a, b) fmul(c, (d), (a), (b))
#define FSQR(d, a) fsqr(c, (d), (a))

/* r = 2a, a = -3 (dbl-2001-b): 3M + 5S. r may alias a. */
static void pdbl(const curve *c, point *r, const point *a)
{
    uint32_t delta[W], gamma[W], beta[W], alpha[W], t[W], u[W];
    if (a->inf || iszero(a->y, c->nw)) {
        r->inf = 1;
        return;
    }
    FSQR(delta, a->z);
    FSQR(gamma, a->y);
    FMUL(beta, a->x, gamma);
    FSUB(t, a->x, delta);
    FADD(u, a->x, delta);
    FMUL(alpha, t, u);
    FADD(t, alpha, alpha);
    FADD(alpha, alpha, t);                       /* alpha = 3 (X - delta)(X + delta) */
    FADD(t, a->y, a->z);
    FSQR(u, t);
    FSUB(u, u, gamma);
    FSUB(r->z, u, delta);                        /* Z3 = (Y + Z)^2 - gamma - delta */
    FADD(beta, beta, beta);
    FADD(beta, beta, beta);                      /* 4 beta */
    FSQR(t, alpha);
    FSUB(t, t, beta);
    FSUB(r->x, t, beta);                         /* X3 = alpha^2 - 8 beta */
    FSUB(t, beta, r->x);
    FMUL(u, alpha, t);
    FSQR(t, gamma);
    FADD(t, t, t);
    FADD(t, t, t);
    FADD(t, t, t);                               /* 8 gamma^2 */
    FSUB(r->y, u, t);                            /* Y3 = alpha (4 beta - X3) - 8 gamma^2 */
    r->inf = 0;
}

/* r = a + (x2, y2) with the second point affine (z = 1): 8M + 3S. r may alias a. */
static void madd(const curve *c, point *r, const point *a, const uint32_t *x2, const uint32_t *y2)
{
    uint32_t z1z1[W], u2[W], s2[W], h[W], rr[W], hh[W], hhh[W], v[W], t[W];
    int nw = c->nw;
    if (a->inf) {
        memcpy(r->x, x2, nw * 4);
        memcpy(r->y, y2, nw * 4);
        memset(r->z, 0, nw * 4);
        r->z[0] = 1;
        r->inf = 0;
        return;
    }
    FSQR(z1z1, a->z);
    FMUL(u2, x2, z1z1);
    FMUL(t, a->z, z1z1);
    FMUL(s2, y2, t);
    FSUB(h, u2, a->x);
    FSUB(rr, s2, a->y);
    if (iszero(h, nw)) {
        if (iszero(rr, nw)) pdbl(c, r, a);
        else r->inf = 1;
        return;
    }
    FSQR(hh, h);
    FMUL(hhh, h, hh);
    FMUL(v, a->x, hh);
    FSQR(t, rr);
    FSUB(t, t, hhh);
    FSUB(t, t, v);
    FSUB(t, t, v);                               /* X3 = R^2 - H^3 - 2V */
    FMUL(r->z, a->z, h);                         /* Z3 = Z1 H (a->z is not read again) */
    FSUB(u2, v, t);
    FMUL(s2, rr, u2);
    FMUL(u2, a->y, hhh);
    FSUB(r->y, s2, u2);                          /* Y3 = R (V - X3) - Y1 H^3 */
    memcpy(r->x, t, nw * 4);
    r->inf = 0;
}

/* r = a + b, both Jacobian: 12M + 4S. r may alias a. */
static void padd(const curve *c, point *r, const point *a, const point *b)
{
    uint32_t z1z1[W], z2z2[W], u1[W], u2[W], s1[W], s2[W], h[W], rr[W], hh[W], hhh[W], v[W], t[W];
    int nw = c->nw;
    if (a->inf) {
        if (r != b) *r = *b;
        return;
    }
    if (b->inf) {
        if (r != a) *r = *a;
        return;
    }
    FSQR(z1z1, a->z);
    FSQR(z2z2, b->z);
    FMUL(u1, a->x, z2z2);
    FMUL(u2, b->x, z1z1);
    FMUL(t, b->z, z2z2);
    FMUL(s1, a->y, t);
    FMUL(t, a->z, z1z1);
    FMUL(s2, b->y, t);
    FSUB(h, u2, u1);
    FSUB(rr, s2, s1);
    if (iszero(h, nw)) {
        if (iszero(rr, nw)) pdbl(c, r, a);
        else r->inf = 1;
        return;
    }
    FSQR(hh, h);
    FMUL(hhh, h, hh);
    FMUL(v, u1, hh);
    FSQR(t, rr);
    FSUB(t, t, hhh);
    FSUB(t, t, v);
    FSUB(t, t, v);                               /* X3 = R^2 - H^3 - 2V */
    FMUL(u2, a->z, b->z);
    FMUL(r->z, u2, h);                           /* Z3 = Z1 Z2 H */
    FSUB(u2, v, t);
    FMUL(s2, rr, u2);
    FMUL(u2, s1, hhh);
    FSUB(r->y, s2, u2);                          /* Y3 = R (V - X3) - S1 H^3 */
    memcpy(r->x, t, nw * 4);
    r->inf = 0;
}

/* Width-w NAF of k (nw words, k < 2^(32 nw - 1)): digits[i] odd in [-(2^(w-1) - 1), 2^(w-1) - 1] or 0, least
   significant first. Returns the number of digits. */
static int wnaf(signed char *digits, const uint32_t *k, int nw, int w)
{
    uint32_t e[W + 1];
    int len = 0, i;
    memcpy(e, k, nw * 4);
    e[nw] = 0;
    while (!iszero(e, nw + 1)) {
        int d = 0;
        if (e[0] & 1) {
            d = (int)(e[0] & ((1u << w) - 1));
            if (d >= 1 << (w - 1)) d -= 1 << w;
            if (d > 0) {
                e[0] -= (uint32_t)d;            /* e[0] >= d: no borrow */
            } else {
                uint32_t c = (uint32_t)(-d);
                for (i = 0; i <= nw && c; i++) {
                    e[i] += c;
                    c = e[i] < c;
                }
            }
        }
        digits[len++] = (signed char)d;
        for (i = 0; i < nw; i++) e[i] = (e[i] >> 1) | (e[i + 1] << 31);
        e[nw] >>= 1;
    }
    return len;
}

static uint32_t vrfy_raw(const curve *c, const void *hash, size_t hash_len, const br_ec_public_key *pk,
                         const unsigned char *sig, size_t sig_len)
{
    uint32_t r[W], s[W], e[W], w[W], u1[W], u2[W], t[W], one[W], zero[W], qx[W], qy[W], rhs[W];
    signed char n1[W * 32 + 1], n2[W * 32 + 1];
    point q[QN], q2, acc;
    int nw = c->nw, len1, len2, i;
    size_t rlen;
    const unsigned char *h = hash;

    if (sig_len & 1) return 0;
    rlen = sig_len >> 1;
    if (pk->qlen != (size_t)c->glen) return 0;
    if (!decode_mod(r, sig, rlen, c->n, nw)) return 0;
    if (!decode_mod(s, sig + rlen, rlen, c->n, nw)) return 0;
    if (iszero(s, nw) || iszero(r, nw)) return 0;

    /* The public key: uncompressed, coordinates lower than p, on y^2 = x^3 - 3x + b. */
    if (pk->q[0] != 0x04) return 0;
    if (!decode_mod(qx, pk->q + 1, c->bytes, c->p, nw)) return 0;
    if (!decode_mod(qy, pk->q + 1 + c->bytes, c->bytes, c->p, nw)) return 0;
    FSQR(t, qx);
    FMUL(rhs, t, qx);
    FSUB(rhs, rhs, qx);
    FSUB(rhs, rhs, qx);
    FSUB(rhs, rhs, qx);
    FADD(rhs, rhs, c->b);
    FSQR(t, qy);
    if (cmp(t, rhs, nw) != 0) return 0;

    /* e: the hash truncated to the length of n (256 or 384 bits, whole bytes), then reduced once. */
    if (hash_len > (size_t)c->bytes) hash_len = c->bytes;
    memset(e, 0, sizeof(e));
    for (i = 0; (size_t)i < hash_len; i++) e[i >> 2] |= (uint32_t)h[hash_len - 1 - i] << ((i & 3) << 3);
    if (cmp(e, c->n, nw) >= 0) sub(e, e, c->n, nw);

    /* u1 = e / s, u2 = r / s mod n. A Montgomery product by R^2 mod n undoes the 1/R of the first product. */
    modinv(w, s, c->n, nw);
    ecfast_mmul(t, e, w, c->n, c->n0i, nw);
    ecfast_mmul(u1, t, c->nr2, c->n, c->n0i, nw);
    ecfast_mmul(t, r, w, c->n, c->n0i, nw);
    ecfast_mmul(u2, t, c->nr2, c->n, c->n0i, nw);

    /* Odd multiples Q, 3Q, ..., (2^(QW-1) - 1)Q in Jacobian coordinates. */
    memset(one, 0, sizeof(one));
    memset(zero, 0, sizeof(zero));
    one[0] = 1;
    memcpy(q[0].x, qx, nw * 4);
    memcpy(q[0].y, qy, nw * 4);
    memcpy(q[0].z, one, nw * 4);
    q[0].inf = 0;
    pdbl(c, &q2, &q[0]);
    for (i = 1; i < QN; i++) padd(c, &q[i], &q[i - 1], &q2);

    /* R = u1 G + u2 Q (Straus): one doubling per bit, an addition per nonzero digit. */
    len1 = wnaf(n1, u1, nw, ECFAST_GW);
    len2 = wnaf(n2, u2, nw, QW);
    acc.inf = 1;
    for (i = (len1 > len2 ? len1 : len2) - 1; i >= 0; i--) {
        int d;
        if (!acc.inf) pdbl(c, &acc, &acc);
        d = i < len1 ? n1[i] : 0;
        if (d) {
            const uint32_t *gx = c->g + (size_t)((d < 0 ? -d : d) >> 1) * 2 * nw, *gy = gx + nw;
            if (d < 0) {
                FSUB(t, zero, gy);
                madd(c, &acc, &acc, gx, t);
            } else {
                madd(c, &acc, &acc, gx, gy);
            }
        }
        d = i < len2 ? n2[i] : 0;
        if (d) {
            point *m = &q[(d < 0 ? -d : d) >> 1];
            if (d < 0) {
                point neg = *m;
                FSUB(neg.y, zero, m->y);
                padd(c, &acc, &acc, &neg);
            } else {
                padd(c, &acc, &acc, m);
            }
        }
    }
    if (acc.inf) return 0;

    /* x(R) mod n == r, with x(R) = X / Z^2 < p < 2n: X == r Z^2, or X == (r + n) Z^2 when r + n < p. */
    FSQR(w, acc.z);
    FMUL(t, r, w);
    if (cmp(t, acc.x, nw) == 0) return 1;
    if (add(t, r, c->n, nw) == 0 && cmp(t, c->p, nw) < 0) {
        FMUL(t, t, w);
        if (cmp(t, acc.x, nw) == 0) return 1;
    }
    return 0;
}

uint32_t ecfast_vrfy_asn1(const br_ec_impl *impl, const void *hash, size_t hash_len,
                          const br_ec_public_key *pk, const void *sig, size_t sig_len)
{
    unsigned char rsig[(FIELD_LEN << 2) + 24];
    const curve *c;
    if (pk->curve == BR_EC_secp256r1) c = &curves[0];
    else if (pk->curve == BR_EC_secp384r1) c = &curves[1];
    else return br_ecdsa_i31_vrfy_asn1(impl, hash, hash_len, pk, sig, sig_len);
    if (((impl->supported_curves >> pk->curve) & 1) == 0) return 0;
    if (sig_len > (sizeof(rsig) >> 1)) return 0;
    memcpy(rsig, sig, sig_len);
    sig_len = br_ecdsa_asn1_to_raw(rsig, sig_len);
    return vrfy_raw(c, hash, hash_len, pk, rsig, sig_len);
}
