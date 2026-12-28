#ifndef RIVAGE_HTTP_FASTRSA_H
#define RIVAGE_HTTP_FASTRSA_H

#include "bearssl.h"

/* Same contract as br_rsa_i31_pkcs1_vrfy (a br_rsa_pkcs1_vrfy). Exponents below 3 or above 32 bits go to BearSSL. */
uint32_t fastrsa_vrfy(const unsigned char *x, size_t xlen, const unsigned char *hash_oid, size_t hash_len,
                      const br_rsa_public_key *pk, unsigned char *hash_out);

/* r[0 .. n - 1] += a[0 .. n - 1] k, little-endian words; returns the carry, to add at r[n]. fastrsa.c has a C version,
   ECFAST_ASM selects fastrsa_68k.s. */
uint32_t fastrsa_row(uint32_t *r, const uint32_t *a, uint32_t k, int n);

#endif
