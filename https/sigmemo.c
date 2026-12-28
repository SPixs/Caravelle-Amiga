/* sigmemo.c: the certificate signatures already verified, for all openers of rivagehttp.library.
 *
 * Sites that do not resume TLS sessions, or that serve several names with one certificate, send the same chain on every
 * connection: two or three signatures of 0.4 to 1.6 s each on a 28 MHz 68020. Only valid signatures are kept, in a small
 * table used in turn. The signature of each key exchange is new every time and never comes here.
 */
#include <string.h>
#include "bearssl.h"
#include "ecfast.h"
#include "fastrsa.h"
#include "sigmemo.h"
#ifdef SIGMEMO_HOST
#define Forbid() ((void)0)
#define Permit() ((void)0)
#else
#include <proto/exec.h>
#endif

#define SIGNATURES 24
#define HASH 32

/* out: the hash an RSA signature holds, which its verifier returns. */
static struct { unsigned char key[HASH], out[64], used; } known[SIGNATURES];
static unsigned next;

static void add(br_sha256_context *c, const void *data, size_t len)
{
    unsigned char n[4] = {len >> 24, len >> 16, len >> 8, len};
    br_sha256_update(c, n, 4);
    br_sha256_update(c, data, len);
}

static int find(const unsigned char *key, unsigned char *out, size_t out_len)
{
    int found = 0;
    Forbid();
    for (unsigned i = 0; i < SIGNATURES && !found; ++i)
        if (known[i].used && !memcmp(known[i].key, key, HASH)) {
            if (out) memcpy(out, known[i].out, out_len);
            found = 1;
        }
    Permit();
    return found;
}

static void keep(const unsigned char *key, const unsigned char *out, size_t out_len)
{
    Forbid();
    memcpy(known[next].key, key, HASH);
    if (out) memcpy(known[next].out, out, out_len);
    known[next].used = 1;
    next = (next + 1) % SIGNATURES;
    Permit();
}

uint32_t sigmemo_ecdsa(const br_ec_impl *impl, const void *hash, size_t hash_len,
                       const br_ec_public_key *pk, const void *sig, size_t sig_len)
{
    br_sha256_context c;
    unsigned char key[HASH], kind[2] = {1, pk->curve};
    br_sha256_init(&c);
    add(&c, kind, 2);
    add(&c, hash, hash_len);
    add(&c, pk->q, pk->qlen);
    add(&c, sig, sig_len);
    br_sha256_out(&c, key);
    if (find(key, NULL, 0)) return 1;
    if (ecfast_vrfy_asn1(impl, hash, hash_len, pk, sig, sig_len) != 1) return 0;
    keep(key, NULL, 0);
    return 1;
}

uint32_t sigmemo_rsa(const unsigned char *x, size_t xlen, const unsigned char *hash_oid, size_t hash_len,
                     const br_rsa_public_key *pk, unsigned char *hash_out)
{
    br_sha256_context c;
    unsigned char key[HASH], kind[2] = {2, hash_len};
    int kept = hash_len <= sizeof(known[0].out);
    br_sha256_init(&c);
    add(&c, kind, 2);
    add(&c, hash_oid, hash_oid ? hash_oid[0] + 1U : 0);
    add(&c, pk->n, pk->nlen);
    add(&c, pk->e, pk->elen);
    add(&c, x, xlen);
    br_sha256_out(&c, key);
    if (kept && find(key, hash_out, hash_len)) return 1;
    if (fastrsa_vrfy(x, xlen, hash_oid, hash_len, pk, hash_out) != 1) return 0;
    if (kept) keep(key, hash_out, hash_len);
    return 1;
}
