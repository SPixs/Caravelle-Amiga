/* gcmfast.h: AES-GCM with tables, for a machine without a data cache. See gcmfast.c. */
#ifndef GCMFAST_H
#define GCMFAST_H
#include <bearssl.h>

/* The multiples of one GHASH key, 4 KiB: filled again when the key changes. Start with ready at zero. */
struct GcmfastKey {
    unsigned char h[16];
    int ready;
    uint32_t multiple[256][4];
};
extern const br_block_ctr_class gcmfast_ctr_vtable; /* its context is br_aes_big_ctr_keys, as BearSSL's */
void gcmfast_ghash(struct GcmfastKey *k, void *y, const void *h, const void *data, size_t len); /* as a br_ghash, with k */
#endif
