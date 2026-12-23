#ifndef RIVAGE_HTTP_ECFAST_H
#define RIVAGE_HTTP_ECFAST_H

#include "bearssl.h"

/* Same contract as br_ecdsa_i31_vrfy_asn1 (a br_ecdsa_vrfy): 1 if the ASN.1 signature of hash is valid for pk,
   0 otherwise. P-256 and P-384 use the fast code of ecfast.c; other curves are passed to BearSSL. */
uint32_t ecfast_vrfy_asn1(const br_ec_impl *impl, const void *hash, size_t hash_len,
                          const br_ec_public_key *pk, const void *sig, size_t sig_len);

/* The arithmetic ecfast.c spends its time in, on nw 32-bit little-endian words: r (2 nw words) = a b and
   r = a^2, and the Montgomery product d = a b / 2^(32 nw) mod m (odd m, a and b lower than m,
   m0i = -1/m mod 2^32, d may alias a or b). ecfast.c has C versions; ECFAST_ASM selects assembly ones. */
void ecfast_mul(uint32_t *r, const uint32_t *a, const uint32_t *b, int nw);
void ecfast_sqr(uint32_t *r, const uint32_t *a, int nw);
void ecfast_mmul(uint32_t *d, const uint32_t *a, const uint32_t *b, const uint32_t *m, uint32_t m0i, int nw);

#endif
