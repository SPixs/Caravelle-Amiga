/* test_ecfast.c: compare ecfast_vrfy_asn1 with BearSSL's br_ecdsa_i31_vrfy_asn1 on a file of vectors.
 *
 *     test_ecfast VECTORS
 *
 * Each record: curve (23 or 24), expected result (0, 1, or 2 when only agreement is checked), hash length and
 * hash, public key length and key, signature length (two bytes, big-endian) and DER signature. Prints the counts;
 * exit status 1 on any vector where the two verifiers differ or where a verifier differs from the expected
 * result. Built for the PC and for the Amiga.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bearssl.h"
#include "ecfast.h"

int main(int argc, char **argv)
{
    unsigned char *buf;
    unsigned long count = 0, valid = 0, differ = 0, wrong = 0;
    size_t size, pos = 0;
    FILE *f;
    if (argc != 2 || !(f = fopen(argv[1], "rb"))) {
        fprintf(stderr, "usage: test_ecfast VECTORS\n");
        return 2;
    }
    fseek(f, 0, SEEK_END);
    size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc(size + 1);
    if (!buf || fread(buf, 1, size, f) != size) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 2;
    }
    fclose(f);
    while (pos + 4 <= size) {
        br_ec_public_key pk;
        const unsigned char *hash, *sig;
        size_t hlen, slen;
        uint32_t fast, bear, expected;
        pk.curve = buf[pos++];
        expected = buf[pos++];
        hlen = buf[pos++];
        hash = buf + pos;
        pos += hlen;
        pk.qlen = buf[pos++];
        pk.q = buf + pos;
        pos += pk.qlen;
        slen = ((size_t)buf[pos] << 8) | buf[pos + 1];
        pos += 2;
        sig = buf + pos;
        pos += slen;
        if (pos > size) break;
        fast = ecfast_vrfy_asn1(&br_ec_all_m31, hash, hlen, &pk, sig, slen);
        bear = br_ecdsa_i31_vrfy_asn1(&br_ec_all_m31, hash, hlen, &pk, sig, slen);
        count++;
        valid += fast;
        if (fast != bear) {
            differ++;
            if (differ <= 10) printf("differ: vector %lu, ecfast %lu, BearSSL %lu\n", count, (unsigned long)fast,
                                     (unsigned long)bear);
        }
        if (expected != 2 && (fast != expected || bear != expected)) {           /* 2: no expectation */
            wrong++;
            if (wrong <= 10) printf("unexpected: vector %lu, curve %d, expected %lu, ecfast %lu, hash %lu, key %lu, "
                                    "signature %lu bytes\n", count, pk.curve, (unsigned long)expected,
                                    (unsigned long)fast, (unsigned long)hlen, (unsigned long)pk.qlen,
                                    (unsigned long)slen);
        }
    }
    printf("vectors %lu, valid %lu, ecfast differs from BearSSL %lu, differs from expected %lu\n", count, valid,
           differ, wrong);
    return differ || wrong ? 1 : 0;
}
