/* sha256.c : SHA-256 (FIPS 180-4) (sha256.h). Les mots de 32 bits sont gardés dans des unsigned long, masqués
   à 32 bits : le même code donne le même résultat sur 68k (long de 32 bits) et sur un PC 64 bits. */
#include "sha256.h"

#define M32 0xFFFFFFFFUL
#define ROTD(x, n) ((((x) >> (n)) | ((x) << (32 - (n)))) & M32)

static const unsigned long K[64] = {
    0x428a2f98UL, 0x71374491UL, 0xb5c0fbcfUL, 0xe9b5dba5UL, 0x3956c25bUL, 0x59f111f1UL, 0x923f82a4UL, 0xab1c5ed5UL,
    0xd807aa98UL, 0x12835b01UL, 0x243185beUL, 0x550c7dc3UL, 0x72be5d74UL, 0x80deb1feUL, 0x9bdc06a7UL, 0xc19bf174UL,
    0xe49b69c1UL, 0xefbe4786UL, 0x0fc19dc6UL, 0x240ca1ccUL, 0x2de92c6fUL, 0x4a7484aaUL, 0x5cb0a9dcUL, 0x76f988daUL,
    0x983e5152UL, 0xa831c66dUL, 0xb00327c8UL, 0xbf597fc7UL, 0xc6e00bf3UL, 0xd5a79147UL, 0x06ca6351UL, 0x14292967UL,
    0x27b70a85UL, 0x2e1b2138UL, 0x4d2c6dfcUL, 0x53380d13UL, 0x650a7354UL, 0x766a0abbUL, 0x81c2c92eUL, 0x92722c85UL,
    0xa2bfe8a1UL, 0xa81a664bUL, 0xc24b8b70UL, 0xc76c51a3UL, 0xd192e819UL, 0xd6990624UL, 0xf40e3585UL, 0x106aa070UL,
    0x19a4c116UL, 0x1e376c08UL, 0x2748774cUL, 0x34b0bcb5UL, 0x391c0cb3UL, 0x4ed8aa4aUL, 0x5b9cca4fUL, 0x682e6ff3UL,
    0x748f82eeUL, 0x78a5636fUL, 0x84c87814UL, 0x8cc70208UL, 0x90befffaUL, 0xa4506cebUL, 0xbef9a3f7UL, 0xc67178f2UL
};

void sha256_ouvrir(struct Sha256 *s)
{
    static const unsigned long depart[8] = {0x6a09e667UL, 0xbb67ae85UL, 0x3c6ef372UL, 0xa54ff53aUL,
                                            0x510e527fUL, 0x9b05688cUL, 0x1f83d9abUL, 0x5be0cd19UL};
    int i;
    for (i = 0; i < 8; i++) s->etat[i] = depart[i];
    s->longueur = 0;
    s->n = 0;
}

static void compresser(struct Sha256 *s, const unsigned char *b)
{
    unsigned long w[64], a, bb, c, d, e, f, g, h;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = ((unsigned long)b[4 * i] << 24) | ((unsigned long)b[4 * i + 1] << 16) |
               ((unsigned long)b[4 * i + 2] << 8) | (unsigned long)b[4 * i + 3];
    for (i = 16; i < 64; i++) {
        unsigned long s0 = ROTD(w[i - 15], 7) ^ ROTD(w[i - 15], 18) ^ (w[i - 15] >> 3);
        unsigned long s1 = ROTD(w[i - 2], 17) ^ ROTD(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = (w[i - 16] + s0 + w[i - 7] + s1) & M32;
    }
    a = s->etat[0]; bb = s->etat[1]; c = s->etat[2]; d = s->etat[3];
    e = s->etat[4]; f = s->etat[5]; g = s->etat[6]; h = s->etat[7];
    for (i = 0; i < 64; i++) {
        unsigned long S1 = ROTD(e, 6) ^ ROTD(e, 11) ^ ROTD(e, 25);
        unsigned long ch = (e & f) ^ (~e & M32 & g);
        unsigned long t1 = (h + S1 + ch + K[i] + w[i]) & M32;
        unsigned long S0 = ROTD(a, 2) ^ ROTD(a, 13) ^ ROTD(a, 22);
        unsigned long maj = (a & bb) ^ (a & c) ^ (bb & c);
        unsigned long t2 = (S0 + maj) & M32;
        h = g; g = f; f = e;
        e = (d + t1) & M32;
        d = c; c = bb; bb = a;
        a = (t1 + t2) & M32;
    }
    s->etat[0] = (s->etat[0] + a) & M32; s->etat[1] = (s->etat[1] + bb) & M32;
    s->etat[2] = (s->etat[2] + c) & M32; s->etat[3] = (s->etat[3] + d) & M32;
    s->etat[4] = (s->etat[4] + e) & M32; s->etat[5] = (s->etat[5] + f) & M32;
    s->etat[6] = (s->etat[6] + g) & M32; s->etat[7] = (s->etat[7] + h) & M32;
}

void sha256_ajouter(struct Sha256 *s, const void *donnees, unsigned long n)
{
    const unsigned char *p = (const unsigned char *)donnees;
    s->longueur += n;
    while (n) {
        unsigned k = 64 - s->n;
        if (k > n) k = (unsigned)n;
        unsigned i;
        for (i = 0; i < k; i++) s->bloc[s->n + i] = p[i];
        s->n += k;
        p += k;
        n -= k;
        if (s->n == 64) {
            compresser(s, s->bloc);
            s->n = 0;
        }
    }
}

void sha256_finir(struct Sha256 *s, unsigned char empreinte[32])
{
    unsigned long long bits = s->longueur * 8;
    unsigned char un = 0x80, zero = 0, taille[8];
    int i;
    sha256_ajouter(s, &un, 1);
    while (s->n != 56) sha256_ajouter(s, &zero, 1);
    for (i = 0; i < 8; i++) taille[i] = (unsigned char)(bits >> (56 - 8 * i));
    sha256_ajouter(s, taille, 8);
    for (i = 0; i < 32; i++) empreinte[i] = (unsigned char)(s->etat[i / 4] >> (24 - 8 * (i % 4)));
}
