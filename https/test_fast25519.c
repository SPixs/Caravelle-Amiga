/* fast25519.c against BearSSL and RFC 7748, on the PC or on the Amiga: test_fast25519 [CASES] [ITERATIONS]. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fast25519.h"

static const char *const hex[] = {
    "a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4", "e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c",
    "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552",
    "4b66e9d4d1b4673c5ad22691957d6af5c11b6421e0ea01d42ca4169e7918ba0d", "e5210f12786811d3f4b7959d0538ae2c31dbe7106fc03c3efc4cd549c715a493",
    "95cbde9476e8907d7aade45cb4b873f88b595a68799fa152e6f8f7647aac7957",
    "77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", "0900000000000000000000000000000000000000000000000000000000000000",
    "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a"};
/* Points of small order, and coordinates that are not reduced: p - 1 to p + 1, 2^255 - 1, all ones. */
static const char *const odd[] = {
    "0000000000000000000000000000000000000000000000000000000000000000", "0100000000000000000000000000000000000000000000000000000000000000",
    "e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800", "5f9c95bca3508c24b1d0b1559c83ef5b04445cc4581c8e86d8224eddd09f1157",
    "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f", "edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
    "eeffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f", "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
    "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
static int failures;
static unsigned long state = 2463534242UL;

static unsigned char byte(void)
{
    state = (state ^ state << 13) & 0xFFFFFFFFUL;
    state ^= state >> 17;
    state = (state ^ state << 5) & 0xFFFFFFFFUL;
    return (unsigned char)(state >> 11);
}

static void read_hex(unsigned char *d, const char *t)
{
    int i;
    unsigned v;
    for (i = 0; i < 32; i++) {
        sscanf(t + 2 * i, "%2x", &v);
        d[i] = (unsigned char)v;
    }
}

static void check(const char *what, int good, long at)
{
    if (!good && failures++ < 10) printf("FAIL %s, case %ld\n", what, at);
}

static void both(const unsigned char *u, const unsigned char *k, size_t n, long at)
{
    const br_ec_impl *slow = br_ec_get_default();
    unsigned char a[32], b[32];
    memcpy(a, u, 32);
    memcpy(b, u, 32);
    check("mul result", fast25519_mul(a, 32, k, n, BR_EC_curve25519) == slow->mul(b, 32, k, n, BR_EC_curve25519), at);
    check("mul", !memcmp(a, b, 32), at);
    check("mulgen length", fast25519_mulgen(a, k, n, BR_EC_curve25519) == 32, at);
    slow->mulgen(b, k, n, BR_EC_curve25519);
    check("mulgen", !memcmp(a, b, 32), at);
}

/* v, nine words, modulo p: bit by bit, slow and plain. */
static void modulo(uint32_t *r, const uint32_t *v)
{
    int bit, i;
    memset(r, 0, 32);
    for (bit = 287; bit >= 0; bit--) {
        uint32_t c = v[bit >> 5] >> (bit & 31) & 1, t[8], d;
        for (i = 0; i < 8; i++) {
            d = r[i] >> 31;
            r[i] = r[i] << 1 | c;
            c = d;
        }
        c = 19;                                  /* r + 19 reaches 2^255: r is p or more */
        for (i = 0; i < 8; i++) {
            t[i] = r[i] + c;
            c = t[i] < c;
        }
        if (t[7] >> 31) {
            t[7] &= 0x7FFFFFFF;
            memcpy(r, t, 32);
        }
    }
}

/* Every field operation on words where carries run and tops overflow. */
static void operations(long cases)
{
    static const uint32_t edge[] = {0, 1, 2, 37, 38, 39, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFDA, 0xFFFFFFFE, 0xFFFFFFFF};
    static const uint32_t factor[] = {38, 121665, 1, (1UL << 20) - 1};
    uint32_t a[8], b[8], v[9], w[9], got[9], want[8], have[8];
    uint64_t c;
    long i;
    int j, op;
    for (i = 0; i < cases; i++) {
        int kind = (int)(i % 5);
        uint32_t k = factor[byte() & 3];
        for (j = 0; j < 8; j++) {
            a[j] = kind == 0 ? edge[byte() % 12] : kind == 1 ? edge[(i / 5) % 12] : kind == 2 ? 0 : (uint32_t)byte() << 24 | (uint32_t)byte() << 16 | (uint32_t)byte() << 8 | byte();
            b[j] = kind == 0 ? edge[byte() % 12] : kind == 1 ? edge[(i / 60) % 12] : kind == 2 ? edge[byte() & 1 ? 11 : j ? 0 : 10] : (uint32_t)byte() << 24 | (uint32_t)byte() << 8 | byte();
        }
        for (op = 0; op < 3; op++) {
            uint32_t m = op == 2 ? k : 1;
            for (c = 0, j = 0; j < 8; j++) {     /* a m + b, or a + ~b: a - b - 1 + 2^256 */
                c += (uint64_t)a[j] * m + (op == 1 ? ~b[j] : b[j]);
                v[j] = (uint32_t)c;
                c >>= 32;
            }
            v[8] = (uint32_t)c;
            if (op == 1) {                       /* + 1 - 2^256, that is - 37 modulo p: + 64 p - 37 to stay positive */
                static const uint32_t more[9] = {(uint32_t)-(64 * 19 + 37), ~0U, ~0U, ~0U, ~0U, ~0U, ~0U, ~0U, 31};
                for (c = 0, j = 0; j < 9; j++) {
                    c += (uint64_t)v[j] + more[j];
                    v[j] = (uint32_t)c;
                    c >>= 32;
                }
            }
            modulo(want, v);
            memcpy(w, a, 32);                    /* in place too */
            if (op == 0) f25519_add(got, a, b), f25519_add(w, w, b);
            else if (op == 1) f25519_sub(got, a, b), f25519_sub(w, w, b);
            else f25519_mac(got, a, k, b), f25519_mac(w, w, k, b);
            check("in place", !memcmp(got, w, 32), i);
            got[8] = 0;
            modulo(have, got);
            check(op == 0 ? "add" : op == 1 ? "sub" : "mac", !memcmp(have, want, 32), i);
        }
    }
}

int main(int argc, char **argv)
{
    long cases = argc > 1 ? atol(argv[1]) : 200, rounds = argc > 2 ? atol(argv[2]) : 1000, i;
    unsigned char k[32], u[32], w[32], s[32];
    int j, m;
    operations(10 * cases);
    for (i = 0; i < 9; i += 3) {                 /* RFC 7748, 5.2 and 6.1 */
        read_hex(k, hex[i]);
        read_hex(u, hex[i + 1]);
        read_hex(w, hex[i + 2]);
        fast25519_mul(u, 32, k, 32, BR_EC_curve25519);
        check("RFC 7748", !memcmp(u, w, 32), i);
    }
    fast25519_mulgen(u, k, 32, BR_EC_curve25519);
    check("RFC 7748 public key", !memcmp(u, w, 32), 0);
    memset(s, 0, 32);
    s[0] = 9;
    memcpy(u, s, 32);
    for (i = 1; i <= rounds; i++) {              /* the iterated test */
        unsigned char old[32];
        memcpy(old, s, 32);
        memcpy(k, s, 32);
        memcpy(s, u, 32);
        fast25519_mul(s, 32, k, 32, BR_EC_curve25519);
        memcpy(u, old, 32);
        if (i == 1 || i == 1000) {
            read_hex(w, i == 1 ? "422c8e7a6227d7bca1350b3e2bb7279f7897b87bb6854b783c60e80311ae3079" : "684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51");
            check("RFC 7748, iterated", !memcmp(s, w, 32), i);
        }
    }
    for (j = 0; j < 9; j++)
        for (m = 0; m < 4; m++) {
            read_hex(u, odd[j]);
            for (i = 0; i < 32; i++) k[i] = m == 0 ? 0 : m == 1 ? 0xFF : byte();
            both(u, k, 32, j);
        }
    for (i = 0; i < cases; i++) {
        for (j = 0; j < 32; j++) k[j] = byte(), u[j] = byte();
        both(u, k, i % 16 == 5 ? (size_t)(i % 33) : 32, i);     /* short scalars too */
        if (i % 7 == 3) {                        /* long runs of ones and zeros: every digit and every carry */
            for (j = 0; j < 32; j++) k[j] = byte() & 1 ? 0xFF : byte() & 1 ? 0x88 : 0;
            both(u, k, 32, i);
        }
    }
    {                                            /* other lengths and curves: BearSSL's answers */
        unsigned char g[65], q[65];
        size_t n;
        memset(k, 0x5A, 32);
        check("wrong length", !fast25519_mul(u, 31, k, 32, BR_EC_curve25519) && !fast25519_mul(u, 32, k, 33, BR_EC_curve25519), 0);
        memcpy(g, br_ec_get_default()->generator(BR_EC_secp256r1, &n), 65);
        check("P-256", fast25519_mul(g, 65, k, 32, BR_EC_secp256r1) == 1 && fast25519_mulgen(q, k, 32, BR_EC_secp256r1) == 65 && !memcmp(g, q, 65), 0);
    }
    printf("fast25519: %d failures, %ld cases, %ld iterations\n", failures, cases, rounds);
    return failures ? 20 : 0;
}
