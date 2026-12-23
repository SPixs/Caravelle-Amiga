#ifndef RIVAGE_HTTP_SIGMEMO_H
#define RIVAGE_HTTP_SIGMEMO_H

#include "bearssl.h"

/* Verifiers for br_x509_minimal that remember the certificate signatures they found valid. A verification is a pure
   function of its inputs, and the whole of them is the key (as a SHA-256 hash), so a remembered answer is the answer.
   BearSSL still checks the dates, the names and the trust anchors of every chain. */
uint32_t sigmemo_ecdsa(const br_ec_impl *impl, const void *hash, size_t hash_len,
                       const br_ec_public_key *pk, const void *sig, size_t sig_len);
uint32_t sigmemo_rsa(const unsigned char *x, size_t xlen, const unsigned char *hash_oid, size_t hash_len,
                     const br_rsa_public_key *pk, unsigned char *hash_out);

#endif
