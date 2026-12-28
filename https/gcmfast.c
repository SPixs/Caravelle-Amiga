/* gcmfast.c: AES in counter mode and GHASH with tables.
 *
 * BearSSL's portable versions never look anything up at an address that depends on a secret, because on most machines the time of
 * such a lookup depends on what the data cache holds, which another program can measure. They cost about 450 instructions a byte.
 * A 68020 has no data cache, and any program that could time ours on another 68k can read its memory: AmigaOS does not protect it.
 * So: one table of 1 KiB for the rounds of AES, 4 KiB of multiples per GHASH key, about 70 instructions a byte. Same results. */
#include <string.h>
#include "gcmfast.h"
#include "gcmfast_tables.h"

#ifdef GCMFAST_ASM
/* gcmfast_68k.s: blocks of 16 bytes at any address. The counter is the last word. */
void gcmfast_ctr_blocks(const uint32_t *keys, unsigned rounds, uint32_t counter[4], void *data, unsigned long blocks);
void gcmfast_ghash_blocks(const uint32_t multiple[256][4], uint32_t y[4], const void *data, unsigned long blocks);
#else
static uint32_t load(const unsigned char *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void store(unsigned char *p, uint32_t v) { p[0] = v >> 24, p[1] = v >> 16, p[2] = v >> 8, p[3] = v; }

static uint32_t turn(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t t = gcmfast_round[d & 255];
    t = (t >> 8 | t << 24) ^ gcmfast_round[c >> 8 & 255];
    t = (t >> 8 | t << 24) ^ gcmfast_round[b >> 16 & 255];
    return (t >> 8 | t << 24) ^ gcmfast_round[a >> 24];
}
static uint32_t last(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
#define S(x) (gcmfast_round[x] >> 8 & 255)
    return S(a >> 24) << 24 | S(b >> 16 & 255) << 16 | S(c >> 8 & 255) << 8 | S(d & 255);
#undef S
}

static void gcmfast_ctr_blocks(const uint32_t *keys, unsigned rounds, uint32_t counter[4], void *data, unsigned long blocks)
{
    unsigned char *p = data;
    for (; blocks; --blocks, p += 16) {
        const uint32_t *k = keys + 4;
        uint32_t a = counter[0] ^ keys[0], b = counter[1] ^ keys[1], c = counter[2] ^ keys[2], d = counter[3] ^ keys[3];
        for (unsigned r = 1; r < rounds; ++r, k += 4) {
            uint32_t e = turn(a, b, c, d) ^ k[0], f = turn(b, c, d, a) ^ k[1], g = turn(c, d, a, b) ^ k[2];
            d = turn(d, a, b, c) ^ k[3];
            a = e, b = f, c = g;
        }
        store(p, load(p) ^ last(a, b, c, d) ^ k[0]);
        store(p + 4, load(p + 4) ^ last(b, c, d, a) ^ k[1]);
        store(p + 8, load(p + 8) ^ last(c, d, a, b) ^ k[2]);
        store(p + 12, load(p + 12) ^ last(d, a, b, c) ^ k[3]);
        counter[3]++;
    }
}

static void gcmfast_ghash_blocks(const uint32_t multiple[256][4], uint32_t y[4], const void *data, unsigned long blocks)
{
    const unsigned char *p = data;
    for (; blocks; --blocks, p += 16) {
        unsigned char x[16];
        uint32_t z[4] = {0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) store(x + 4 * i, y[i] ^ load(p + 4 * i));
        for (int i = 15; i >= 0; --i) {
            uint32_t out = gcmfast_reduce[z[3] & 255];
            z[3] = z[3] >> 8 | z[2] << 24;
            z[2] = z[2] >> 8 | z[1] << 24;
            z[1] = z[1] >> 8 | z[0] << 24;
            z[0] = z[0] >> 8 ^ out << 16;
            for (int j = 0; j < 4; ++j) z[j] ^= multiple[x[i]][j];
        }
        memcpy(y, z, 16);
    }
}
#endif

static uint32_t word(const void *data)
{
    const unsigned char *p = data;
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t ctr_run(const br_block_ctr_class *const *context, const void *iv, uint32_t counter, void *data, size_t len)
{
    const br_aes_big_ctr_keys *k = (const br_aes_big_ctr_keys *)(const void *)context;
    unsigned char *p = data;
    uint32_t c[4];
    for (int i = 0; i < 3; ++i) c[i] = word((const unsigned char *)iv + 4 * i);
    c[3] = counter;
    gcmfast_ctr_blocks(k->skey, k->num_rounds, c, p, len >> 4);
    p += len & ~(size_t)15;
    len &= 15;
    if (len) {
        unsigned char rest[16];
        memset(rest, 0, 16);
        memcpy(rest, p, len);
        gcmfast_ctr_blocks(k->skey, k->num_rounds, c, rest, 1);
        memcpy(p, rest, len);
        memset(rest, 0, 16);
    }
    return c[3];
}

static void ctr_init(const br_block_ctr_class **context, const void *key, size_t len)
{
    br_aes_big_ctr_init((br_aes_big_ctr_keys *)(void *)context, key, len);
    *context = &gcmfast_ctr_vtable;
}

const br_block_ctr_class gcmfast_ctr_vtable = {sizeof(br_aes_big_ctr_keys), 16, 4, ctr_init, ctr_run};

/* multiple[b]: the byte b, its highest bit for x^0, times the key */
static void prepare(struct GcmfastKey *k, const unsigned char *h)
{
    uint32_t (*m)[4] = k->multiple;
    memset(m[0], 0, 16);
    for (int i = 0; i < 4; ++i) m[128][i] = word(h + 4 * i);
    for (int b = 64; b; b >>= 1) { /* one more x: a shift to the right */
        const uint32_t *v = m[2 * b];
        const uint32_t out = v[3] & 1 ? 0xE1000000UL : 0;
        m[b][3] = v[3] >> 1 | v[2] << 31;
        m[b][2] = v[2] >> 1 | v[1] << 31;
        m[b][1] = v[1] >> 1 | v[0] << 31;
        m[b][0] = v[0] >> 1 ^ out;
    }
    for (int b = 2; b < 256; b <<= 1)
        for (int c = 1; c < b; ++c)
            for (int i = 0; i < 4; ++i) m[b + c][i] = m[b][i] ^ m[c][i];
    memcpy(k->h, h, 16);
    k->ready = 1;
}

void gcmfast_ghash(struct GcmfastKey *k, void *y, const void *h, const void *data, size_t len)
{
    unsigned char *s = y;
    const unsigned char *p = data;
    uint32_t z[4];
    if (!k->ready || memcmp(k->h, h, 16)) prepare(k, h);
    for (int i = 0; i < 4; ++i) z[i] = word(s + 4 * i);
    gcmfast_ghash_blocks((const uint32_t(*)[4])k->multiple, z, p, len >> 4);
    p += len & ~(size_t)15;
    len &= 15;
    if (len) {
        unsigned char rest[16];
        memset(rest, 0, 16);
        memcpy(rest, p, len);
        gcmfast_ghash_blocks((const uint32_t(*)[4])k->multiple, z, rest, 1);
    }
    for (int i = 0; i < 4; ++i) s[4 * i] = z[i] >> 24, s[4 * i + 1] = z[i] >> 16, s[4 * i + 2] = z[i] >> 8, s[4 * i + 3] = z[i];
}
