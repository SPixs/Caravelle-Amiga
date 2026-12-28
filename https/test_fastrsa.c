/* fastrsa.c against BearSSL on the vectors of test_fastrsa.py, on the PC or on the Amiga: test_fastrsa VECTORS. */
#include <stdio.h>
#include <string.h>
#include "fastrsa.h"

static const unsigned char *const oid[] = {BR_HASH_OID_SHA256, BR_HASH_OID_SHA384, BR_HASH_OID_SHA1};

static size_t part(FILE *f, unsigned char *d)
{
    size_t n = (size_t)getc(f) << 8;
    n |= (size_t)getc(f);
    return fread(d, 1, n, f);
}

int main(int argc, char **argv)
{
    static unsigned char n[600], e[16], s[600], h[64], a[64], b[64];
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    int count, i, failures = 0, valid = 0;
    if (!f) return 20;
    count = getc(f) << 8;
    count |= getc(f);
    for (i = 0; i < count; i++) {
        int expected = getc(f), kind = getc(f);
        size_t hlen = (size_t)getc(f), slen;
        br_rsa_public_key pk = {n, 0, e, 0};
        uint32_t x, y;
        if (fread(h, 1, hlen, f) != hlen) return 20;
        pk.nlen = part(f, n);
        pk.elen = part(f, e);
        slen = part(f, s);
        memset(a, 0, sizeof(a));
        memset(b, 0, sizeof(b));
        x = fastrsa_vrfy(s, slen, oid[kind], hlen, &pk, a);
        y = br_rsa_i31_pkcs1_vrfy(s, slen, oid[kind], hlen, &pk, b);
        x = x == 1 && !memcmp(a, h, hlen) ? 1 : x ? 3 : 0;
        y = y == 1 && !memcmp(b, h, hlen) ? 1 : y ? 3 : 0;
        if (expected == 0 && x == 3) x = y = x == y ? 0 : 9;    /* another hash than the one given */
        valid += x == 1;
        if (x != y || (expected != 2 && x != (uint32_t)expected)) {
            if (failures++ < 10) printf("FAIL vector %d: %lu, BearSSL %lu, expected %d\n", i, (unsigned long)x, (unsigned long)y, expected);
        }
    }
    printf("fastrsa: %d failures, %d vectors, %d valid\n", failures, count, valid);
    return failures ? 20 : 0;
}
