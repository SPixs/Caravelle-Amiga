/* fastrsa.c: fast RSA signature verification (PKCS#1 v1.5) for rivagehttp on the 68020.
 *
 * BearSSL 0.6 takes 2.2 s for 2,048 bits on a 28 MHz 68020 (emulated), four times that for 4,096: 31-bit words, in C, and
 * a constant time that public data do not need. Here Montgomery arithmetic on 32-bit words, in variable time, with a row of
 * products in assembly and a square that forms each cross product once.
 *
 * It answers as br_rsa_i31_pkcs1_vrfy: same checks on the lengths, on the modulus (odd) and on the signature (below the
 * modulus), and BearSSL's own comparison of the padding.
 */
#pragma GCC optimize ("O2")      /* the library is built with -Os */
#include <stdint.h>
#include <string.h>
#include "bearssl.h"
#include "fastrsa.h"

#define BYTES 512                                /* 4,096 bits, as BR_MAX_RSA_SIZE */
#define W (BYTES / 4)

/* rsa_pkcs1_sig_unpad.c, inner.h: the signature, decrypted, is the padding of this hash; the hash in hash_out. */
extern uint32_t br_rsa_pkcs1_sig_unpad(const unsigned char *sig, size_t sig_len, const unsigned char *hash_oid, size_t hash_len,
                                       unsigned char *hash_out);

typedef struct {
    int nw;
    uint32_t m0i, m[W];                          /* m0i = -1 / m mod 2^32 */
} modulus;

#ifndef ECFAST_ASM
uint32_t fastrsa_row(uint32_t *r, const uint32_t *a, uint32_t k, int n)
{
    uint64_t c = 0;
    while (n-- > 0) {
        c += (uint64_t)*a++ * k + *r;
        *r++ = (uint32_t)c;
        c >>= 32;
    }
    return (uint32_t)c;
}
#endif

static int below(const uint32_t *a, const uint32_t *b, int nw)
{
    while (nw-- > 0)
        if (a[nw] != b[nw]) return a[nw] < b[nw];
    return 0;
}

static void minus(uint32_t *a, const uint32_t *b, int nw)
{
    uint32_t c = 0;
    int i;
    for (i = 0; i < nw; i++) {
        uint32_t s = a[i] - c;
        c = a[i] < c;
        c += s < b[i];
        a[i] = s - b[i];
    }
}

/* d = t / 2^(32 nw) mod m; t (2 nw words) is below m 2^(32 nw) and is destroyed. */
static void reduce(uint32_t *d, uint32_t *t, const modulus *q)
{
    uint32_t top = 0;
    int i, nw = q->nw;
    for (i = 0; i < nw; i++) {
        uint32_t c = fastrsa_row(t + i, q->m, t[i] * q->m0i, nw), s = t[i + nw] + top;
        top = s < top;
        t[i + nw] = s + c;
        top += t[i + nw] < c;
    }
    if (top || !below(t + nw, q->m, nw)) minus(t + nw, q->m, nw);
    memcpy(d, t + nw, 4 * (size_t)nw);
}

static void product(uint32_t *d, const uint32_t *a, const uint32_t *b, const modulus *q)
{
    uint32_t t[2 * W];
    int i;
    memset(t, 0, 4 * (size_t)q->nw);
    for (i = 0; i < q->nw; i++) t[i + q->nw] = fastrsa_row(t + i, a, b[i], q->nw);
    reduce(d, t, q);
}

static void square(uint32_t *d, const uint32_t *a, const modulus *q)
{
    uint32_t t[2 * W], out = 0;
    uint64_t c = 0;
    int i, nw = q->nw;
    memset(t, 0, 4 * (size_t)nw);
    for (i = 0; i < nw - 1; i++) t[i + nw] = fastrsa_row(t + 2 * i + 1, a + i + 1, a[i], nw - 1 - i);
    t[2 * nw - 1] = 0;
    for (i = 0; i < nw; i++) {                   /* twice that, and the squares */
        uint64_t s = (uint64_t)a[i] * a[i];
        uint32_t lo = t[2 * i], hi = t[2 * i + 1];
        c += (uint32_t)(lo << 1 | out);
        c += (uint32_t)s;
        t[2 * i] = (uint32_t)c;
        c >>= 32;
        c += (uint32_t)(hi << 1 | lo >> 31);
        c += (uint32_t)(s >> 32);
        t[2 * i + 1] = (uint32_t)c;
        c >>= 32;
        out = hi >> 31;
    }
    reduce(d, t, q);
}

static void decode(uint32_t *d, const unsigned char *s, size_t len, int nw)
{
    size_t i;
    memset(d, 0, 4 * (size_t)nw);
    for (i = 0; i < len; i++) d[i >> 2] |= (uint32_t)s[len - 1 - i] << 8 * (i & 3);
}

/* r = 2^(64 nw) mod m: doublings up to 2^(32 nw + 4 nw), then three Montgomery squares. */
static void prepare(uint32_t *r, const modulus *q)
{
    int i, nw = q->nw, top = 31, left;
    while (!(q->m[nw - 1] >> top)) top--;
    memset(r, 0, 4 * (size_t)nw);
    r[nw - 1] = (uint32_t)1 << top;
    if (nw == 1 && r[0] == q->m[0]) r[0] = 0;    /* m = 1 */
    for (left = 32 - top + 4 * nw; left > 0; left--) {
        uint32_t c = 0;
        for (i = 0; i < nw; i++) {
            uint32_t v = r[i];
            r[i] = v << 1 | c;
            c = v >> 31;
        }
        if (c || !below(r, q->m, nw)) minus(r, q->m, nw);
    }
    for (i = 0; i < 3; i++) square(r, r, q);
}

uint32_t fastrsa_vrfy(const unsigned char *x, size_t xlen, const unsigned char *hash_oid, size_t hash_len,
                      const br_rsa_public_key *pk, unsigned char *hash_out)
{
    unsigned char sig[BYTES];
    uint32_t plain[W], a[W], acc[W], e = 0, bit = 1;
    modulus q;
    const unsigned char *n = pk->n, *pe = pk->e;
    size_t nlen = pk->nlen, elen = pk->elen, i;
    while (nlen > 0 && !*n) n++, nlen--;
    while (elen > 0 && !*pe) pe++, elen--;
    for (i = 0; i < elen && i < 4; i++) e = e << 8 | pe[i];
    if (elen > 4 || e < 3) return br_rsa_i31_pkcs1_vrfy(x, xlen, hash_oid, hash_len, pk, hash_out);
    if (!nlen || nlen > BYTES || xlen != nlen || !(n[nlen - 1] & 1)) return 0;
    q.nw = (int)((nlen + 3) >> 2);
    decode(q.m, n, nlen, q.nw);
    decode(plain, x, xlen, q.nw);
    if (!below(plain, q.m, q.nw)) return 0;
    q.m0i = q.m[0];                              /* its inverse: three bits right, twice as many at each step */
    for (i = 0; i < 4; i++) q.m0i *= 2 - q.m[0] * q.m0i;
    q.m0i = -q.m0i;
    prepare(a, &q);
    product(a, a, plain, &q);
    memcpy(acc, a, 4 * (size_t)q.nw);
    while (e >> 1 >= bit) bit <<= 1;
    while (bit >>= 1) {
        square(acc, acc, &q);
        if (e & bit && bit > 1) product(acc, acc, a, &q);
    }
    if (!(e & 1)) {                              /* out of Montgomery's form: by x itself for an odd exponent, by 1 otherwise */
        memset(plain, 0, 4 * (size_t)q.nw);
        plain[0] = 1;
    }
    product(acc, acc, plain, &q);
    for (i = 0; i < nlen; i++) sig[nlen - 1 - i] = (unsigned char)(acc[i >> 2] >> 8 * (i & 3));
    return br_rsa_pkcs1_sig_unpad(sig, nlen, hash_oid, hash_len, hash_out);
}
