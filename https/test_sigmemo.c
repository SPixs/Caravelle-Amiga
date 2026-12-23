/* test_sigmemo.c: sigmemo's verifiers against BearSSL's on a file of vectors, each one asked twice.
 *
 *     test_sigmemo ECDSA_VECTORS RSA_VECTORS
 *
 * ECDSA records are test_ecfast.c's. RSA records: hash length, expected result, then the modulus, the exponent, the
 * signature and the hash, each after its two-byte big-endian length. The second pass goes through the file backwards,
 * among other answers, then the last valid signature is asked again with one bit changed in each input: nothing
 * remembered may answer for it. Exit status 1 on any difference. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bearssl.h"
#include "sigmemo.h"

static unsigned char *load(const char *name, size_t *size)
{
    FILE *f = fopen(name, "rb");
    unsigned char *p;
    if (!f) exit(2);
    fseek(f, 0, SEEK_END);
    *size = (size_t)ftell(f);
    rewind(f);
    p = malloc(*size + 1);
    if (!p || fread(p, 1, *size, f) != *size) exit(2);
    fclose(f);
    return p;
}

struct ec { br_ec_public_key pk; const unsigned char *hash, *sig; size_t hlen, slen; };
struct rsa { br_rsa_public_key pk; const unsigned char *sig, *hash; size_t slen, hlen; int expected; };
static unsigned long count, valid, wrong;

static int ask_ec(const struct ec *v)
{
    uint32_t a = sigmemo_ecdsa(&br_ec_all_m31, v->hash, v->hlen, &v->pk, v->sig, v->slen);
    uint32_t b = br_ecdsa_i31_vrfy_asn1(&br_ec_all_m31, v->hash, v->hlen, &v->pk, v->sig, v->slen);
    count++;
    valid += b;
    if (a != b) wrong++;
    return (int)b;
}

static int ask_rsa(const struct rsa *v)
{
    const unsigned char *oid = v->hlen == 20 ? BR_HASH_OID_SHA1 : v->hlen == 32 ? BR_HASH_OID_SHA256 :
                               v->hlen == 48 ? BR_HASH_OID_SHA384 : BR_HASH_OID_SHA512;
    unsigned char x[64], y[64];
    uint32_t a = sigmemo_rsa(v->sig, v->slen, oid, v->hlen, &v->pk, x);
    uint32_t b = br_rsa_pkcs1_vrfy_get_default()(v->sig, v->slen, oid, v->hlen, &v->pk, y);
    int good = b && !memcmp(y, v->hash, v->hlen);
    count++;
    valid += good;
    if (a != b || (b && memcmp(x, y, v->hlen)) || good != v->expected) wrong++;
    return good;
}

static size_t two(const unsigned char *p) { return (size_t)p[0] << 8 | p[1]; }

int main(int argc, char **argv)
{
    size_t size, pos = 0, n = 0;
    unsigned char *buf;
    struct ec *e;
    struct rsa *r;
    if (argc != 3) return 2;
    buf = load(argv[1], &size);
    e = calloc(size / 8 + 1, sizeof(*e));
    while (pos + 4 <= size) {
        struct ec *v = &e[n++];
        v->pk.curve = buf[pos];
        v->hlen = buf[pos + 2];
        v->hash = buf + pos + 3;
        pos += 3 + v->hlen;
        v->pk.qlen = buf[pos++];
        v->pk.q = buf + pos;
        pos += v->pk.qlen;
        v->slen = two(buf + pos);
        v->sig = buf + pos + 2;
        pos += 2 + v->slen;
    }
    for (size_t i = 0; i < n; i++)
        if (ask_ec(&e[i]) && !ask_ec(&e[i])) wrong++;
    for (size_t i = n; i--;) ask_ec(&e[i]);
    for (size_t i = 0, tried = 0; i < n && tried < 200; i++) {
        unsigned char q[97], h[64], s[160];
        struct ec w = e[i];
        if (e[i].slen > sizeof(s) || e[i].pk.qlen > sizeof(q) || !e[i].hlen || !ask_ec(&e[i])) continue;
        tried++;
        memcpy(q, w.pk.q, w.pk.qlen), memcpy(h, w.hash, w.hlen), memcpy(s, w.sig, w.slen);
        w.pk.q = q, w.hash = h, w.sig = s;
        h[0] ^= 1, ask_ec(&w), h[0] ^= 1;
        q[w.pk.qlen - 1] ^= 1, ask_ec(&w), q[w.pk.qlen - 1] ^= 1;
        s[w.slen - 1] ^= 1, ask_ec(&w), s[w.slen - 1] ^= 1;
        w.hlen--, ask_ec(&w), w.hlen++;
        w.slen--, ask_ec(&w), w.slen++;
        w.pk.curve ^= 23 ^ 24, ask_ec(&w), w.pk.curve ^= 23 ^ 24;
        ask_ec(&w);
    }
    printf("ECDSA: %lu questions, %lu valid, %lu wrong\n", count, valid, wrong);
    count = valid = 0;
    buf = load(argv[2], &size);
    r = calloc(size / 100 + 1, sizeof(*r));
    for (pos = n = 0; pos + 2 <= size;) {
        struct rsa *v = &r[n++];
        v->hlen = buf[pos];
        v->expected = buf[pos + 1];
        pos += 2;
        v->pk.nlen = two(buf + pos), v->pk.n = buf + pos + 2, pos += 2 + v->pk.nlen;
        v->pk.elen = two(buf + pos), v->pk.e = buf + pos + 2, pos += 2 + v->pk.elen;
        v->slen = two(buf + pos), v->sig = buf + pos + 2, pos += 2 + v->slen;
        v->hash = buf + pos + 2, pos += 2 + two(buf + pos);
    }
    for (size_t i = 0; i < n; i++) ask_rsa(&r[i]), ask_rsa(&r[i]);
    for (size_t i = n; i--;) ask_rsa(&r[i]);
    printf("RSA: %lu questions, %lu valid, %lu wrong\n", count, valid, wrong);
    return wrong != 0;
}
