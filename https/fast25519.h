#ifndef RIVAGE_HTTP_FAST25519_H
#define RIVAGE_HTTP_FAST25519_H

#include "bearssl.h"

/* br_ec_impl's mul and mulgen: Curve25519 by fast25519.c, any other curve by BearSSL. Same answers. */
uint32_t fast25519_mul(unsigned char *G, size_t Glen, const unsigned char *kb, size_t kblen, int curve);
size_t fast25519_mulgen(unsigned char *R, const unsigned char *kb, size_t kblen, int curve);

/* Eight little-endian 32-bit words modulo 2^256 - 38, never fully reduced. fast25519.c has C versions, ECFAST_ASM
   selects fast25519_68k.s. No branch and no address depends on the values. r may alias a or b. */
void f25519_add(uint32_t *r, const uint32_t *a, const uint32_t *b);
void f25519_sub(uint32_t *r, const uint32_t *a, const uint32_t *b);
void f25519_mac(uint32_t *r, const uint32_t *a, uint32_t k, const uint32_t *b);     /* r = a k + b, k < 2^20 */
void f25519_pick(uint32_t *n, const uint32_t *row, uint32_t size);   /* n |= entry size (1 to 8, 24 words each) of row; 0: none */
void f25519_swap(uint32_t *a, uint32_t *b, uint32_t mask, int n);    /* 4 n words change places if mask is all ones, not if it is 0 */

#endif
