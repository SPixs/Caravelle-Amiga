/* test_gcmfast.c: gcmfast.c against the constant-time versions of BearSSL 0.6, on the PC and on a 68020.
 *
 *   cc -O2 -I bearssl-0.6/inc -o t test_gcmfast.c gcmfast.c bearssl-0.6/build/libbearssl.a && ./t [ROUNDS]
 *
 * Random keys of 128, 192 and 256 bits, counters that wrap, lengths of 0 to 300 at any alignment, GHASH in several calls, and the
 * AES-128-GCM and AES-256-GCM cases of NIST SP 800-38D (test cases 4 and 16 of the GCM specification). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gcmfast.h"

static unsigned long seed = 1;
static unsigned next(void) { seed = (seed * 1103515245UL + 12345) & 0xFFFFFFFFUL; return seed >> 16 & 0x7FFF; }
static void fill(unsigned char *p, unsigned n) { while (n--) *p++ = next(); }
static struct GcmfastKey table;
static void table_ghash(void *y, const void *h, const void *data, size_t len) { gcmfast_ghash(&table, y, h, data, len); }

static void unhex(unsigned char *p, const char *t) { unsigned v; for (; *t; t += 2) sscanf(t, "%2x", &v), *p++ = v; }
static int known(const char *key, const char *cipher, const char *tag)
{
    unsigned char k[32], iv[12], p[60], a[20], c[60], t[16], got[16];
    br_aes_big_ctr_keys keys;
    br_gcm_context g;
    unhex(k, key), unhex(iv, "cafebabefacedbaddecaf888"), unhex(a, "feedfacedeadbeeffeedfacedeadbeefabaddad2"), unhex(c, cipher), unhex(t, tag);
    unhex(p, "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
    gcmfast_ctr_vtable.init((const br_block_ctr_class **)(void *)&keys.vtable, k, strlen(key) / 2);
    br_gcm_init(&g, (const br_block_ctr_class **)(void *)&keys.vtable, table_ghash);
    br_gcm_reset(&g, iv, 12);
    br_gcm_aad_inject(&g, a, 20);
    br_gcm_flip(&g);
    br_gcm_run(&g, 1, p, 60);
    br_gcm_get_tag(&g, got);
    return !memcmp(p, c, 60) && !memcmp(got, t, 16);
}

int main(int argc, char **argv)
{
    long rounds = argc > 1 ? atol(argv[1]) : 20000, bad = 0;
    static unsigned char a[400], b[400];
    bad += !known("feffe9928665731c6d6a8f9467308308",
                  "42831ec2217774244b7221b784d0d49ce3aa212f2c02a4e035c17e2329aca12e21d514b25466931c7d8f6a5aac84aa051ba30b396a0aac973d58e091",
                  "5bc94fbc3221a5db94fae95ae7121a47");
    bad += !known("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308",
                  "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662",
                  "76fc6ece0f4e1768cddf8853bb2d551b");
    for (long i = 0; i < rounds; ++i) {
        unsigned char key[32], iv[12], h[16], y[16], z[16];
        br_aes_ct_ctr_keys slow;
        br_aes_big_ctr_keys fast;
        unsigned size = 16 + 8 * (next() % 3), at = next() % 4, n = next() % 301, cut = n ? next() % n & ~15U : 0;
        uint32_t counter = next() % 3 ? next() : 0xFFFFFFFFUL - next() % 8, r, s;
        fill(key, size), fill(iv, 12), fill(h, 16), fill(y, 16);
        fill(a, sizeof(a));
        memcpy(b, a, sizeof(b)), memcpy(z, y, 16);
        br_aes_ct_ctr_init(&slow, key, size);
        gcmfast_ctr_vtable.init((const br_block_ctr_class **)(void *)&fast.vtable, key, size);
        r = br_aes_ct_ctr_run(&slow, iv, counter, a + at, n);
        s = gcmfast_ctr_vtable.run((const br_block_ctr_class *const *)(const void *)&fast.vtable, iv, counter, b + at, n);
        if (memcmp(a, b, sizeof(a)) || (!(n & 15) && r != s)) bad++;
        br_ghash_ctmul32(y, h, a + at, cut), br_ghash_ctmul32(y, h, a + at + cut, n - cut);
        table_ghash(z, h, a + at, cut), table_ghash(z, h, a + at + cut, n - cut);
        if (memcmp(y, z, 16)) bad++;
    }
    printf("gcmfast: %ld rounds, %ld wrong\n", rounds, bad);
    return bad ? 1 : 0;
}
