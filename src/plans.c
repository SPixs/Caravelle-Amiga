/* plans.c : des pixels d'un octet en plans de bits (plans.h). Portable : make test l'essaie sur le PC. */
#include "plans.h"

typedef unsigned int Long;                               /* 32 bits, partout où Caravelle tourne */

/* Un échange : les bits de b sous le masque prennent la place de ceux de a, n rangs plus haut, et réciproquement. */
#define ECHANGER(a, b, n, masque) do { Long t_ = ((a) >> (n) ^ (b)) & (masque); (b) ^= t_; (a) ^= t_ << (n); } while (0)

#ifdef __mc68020__                                       /* il lit et écrit quatre octets à n'importe quelle adresse, le premier en haut */
#define LIRE(p) (*(const Long *)(p))
#define ECRIRE(p, v) (*(Long *)(p) = (v))
#else
#define LIRE(p) ((Long)(p)[0] << 24 | (Long)(p)[1] << 16 | (Long)(p)[2] << 8 | (p)[3])
#define ECRIRE(p, v) ((p)[0] = (unsigned char)((v) >> 24), (p)[1] = (unsigned char)((v) >> 16), (p)[2] = (unsigned char)((v) >> 8), (p)[3] = (unsigned char)(v))
#endif

/* 32 pixels en 8 mots longs. Un bit y est repéré par le rang de son pixel (5 bits) et le sien (3 bits) ; chaque étage échange un bit de ce repère entre le numéro du mot
   et la place dans le mot : 16, 8, 4, 2, 1. À la fin, chaque mot est un plan : h le premier, puis f, d, b (quatre plans), g, e, c, a. */
#define CONVERTIR(pixels, huit) do { \
        a = LIRE(pixels), b = LIRE((pixels) + 4), c = LIRE((pixels) + 8), d = LIRE((pixels) + 12); \
        e = LIRE((pixels) + 16), f = LIRE((pixels) + 20), g = LIRE((pixels) + 24), h = LIRE((pixels) + 28); \
        ECHANGER(e, a, 16, 0x0000FFFFU); \
        ECHANGER(f, b, 16, 0x0000FFFFU); \
        ECHANGER(g, c, 16, 0x0000FFFFU); \
        ECHANGER(h, d, 16, 0x0000FFFFU); \
        ECHANGER(c, a, 8, 0x00FF00FFU); \
        ECHANGER(d, b, 8, 0x00FF00FFU); \
        ECHANGER(g, e, 8, 0x00FF00FFU); \
        ECHANGER(h, f, 8, 0x00FF00FFU); \
        ECHANGER(b, a, 4, 0x0F0F0F0FU); \
        ECHANGER(d, c, 4, 0x0F0F0F0FU); \
        ECHANGER(f, e, 4, 0x0F0F0F0FU); \
        ECHANGER(h, g, 4, 0x0F0F0F0FU); \
        ECHANGER(e, a, 2, 0x33333333U); \
        ECHANGER(f, b, 2, 0x33333333U); \
        ECHANGER(g, c, 2, 0x33333333U); \
        ECHANGER(h, d, 2, 0x33333333U); \
        ECHANGER(d, b, 1, 0x55555555U); \
        ECHANGER(h, f, 1, 0x55555555U); \
        if (huit) { \
            ECHANGER(c, a, 1, 0x55555555U); \
            ECHANGER(g, e, 1, 0x55555555U); \
        } \
    } while (0)

void plans_rangee(const unsigned char *pixels, long n, unsigned char *const *plans, unsigned long debut, int gauche, int profondeur)
{
    const int huit = profondeur > 4;
    Long a, b, c, d, e, f, g, h;
    unsigned long o = debut;
    pixels -= gauche;                                    /* les groupes de 32 sont ceux de l'écran */
    n += gauche;
    for (; n > 0; n -= 32, pixels += 32, o += 4, gauche = 0) {
        if (gauche || n < 32) {                          /* un bord : ce qui n'est pas de la rangée reste tel quel */
            unsigned char bord[32];
            Long m = 0xFFFFFFFFU >> gauche, v[8];
            int i;
            if (n < 32) m &= 0xFFFFFFFFU << (32 - n);
            for (i = 0; i < 32; i++) bord[i] = i >= gauche && i < n ? pixels[i] : 0;
            CONVERTIR(bord, huit);
            v[0] = h, v[1] = f, v[2] = d, v[3] = b, v[4] = g, v[5] = e, v[6] = c, v[7] = a;
            for (i = 0; i < profondeur; i++) {
                unsigned char *const q = plans[i] + o;
                const Long avant = LIRE(q);
                ECRIRE(q, (avant & ~m) | (v[i] & m));
            }
            continue;
        }
        CONVERTIR(pixels, huit);
        ECRIRE(plans[0] + o, h);
        ECRIRE(plans[1] + o, f);
        ECRIRE(plans[2] + o, d);
        ECRIRE(plans[3] + o, b);
        if (profondeur <= 4) continue;
        ECRIRE(plans[4] + o, g);
        if (profondeur > 5) ECRIRE(plans[5] + o, e);
        if (profondeur > 6) ECRIRE(plans[6] + o, c);
        if (profondeur > 7) ECRIRE(plans[7] + o, a);
    }
}

void plans_ranger(unsigned char *pixels, long mots, long hauteur, int profondeur) { plans_ranger_vers(pixels, pixels, mots, hauteur, profondeur); }

void plans_ranger_vers(unsigned char *o, const unsigned char *pixels, long mots, long hauteur, int profondeur)
{
    const int huit = profondeur > 4;
    long n;
    for (n = mots * hauteur; n > 0; n--, pixels += 32, o += profondeur * 4) {   /* jamais plus loin que ce qui est déjà lu */
        Long a, b, c, d, e, f, g, h;
        CONVERTIR(pixels, huit);
        ECRIRE(o, h);
        ECRIRE(o + 4, f);
        ECRIRE(o + 8, d);
        ECRIRE(o + 12, b);
        if (profondeur <= 4) continue;
        ECRIRE(o + 16, g);
        if (profondeur > 5) ECRIRE(o + 20, e);
        if (profondeur > 6) ECRIRE(o + 24, c);
        if (profondeur > 7) ECRIRE(o + 28, a);
    }
}

void plans_lire(const unsigned char *groupes, long x, long n, int profondeur, unsigned char *pixels)
{
    const unsigned char *q = groupes + (x >> 5) * profondeur * 4;
    for (x &= 31; n > 0; x = 0, q += profondeur * 4) {
        unsigned char v[32];
        long i;
        Long a, b, c, d, e, f, g, h;                     /* les échanges de CONVERTIR, du dernier au premier : chacun se défait lui-même */
        h = LIRE(q), f = LIRE(q + 4), d = LIRE(q + 8), b = LIRE(q + 12);
        g = profondeur > 4 ? LIRE(q + 16) : 0, e = profondeur > 5 ? LIRE(q + 20) : 0, c = profondeur > 6 ? LIRE(q + 24) : 0, a = profondeur > 7 ? LIRE(q + 28) : 0;
        ECHANGER(g, e, 1, 0x55555555U);
        ECHANGER(c, a, 1, 0x55555555U);
        ECHANGER(h, f, 1, 0x55555555U);
        ECHANGER(d, b, 1, 0x55555555U);
        ECHANGER(h, d, 2, 0x33333333U);
        ECHANGER(g, c, 2, 0x33333333U);
        ECHANGER(f, b, 2, 0x33333333U);
        ECHANGER(e, a, 2, 0x33333333U);
        ECHANGER(h, g, 4, 0x0F0F0F0FU);
        ECHANGER(f, e, 4, 0x0F0F0F0FU);
        ECHANGER(d, c, 4, 0x0F0F0F0FU);
        ECHANGER(b, a, 4, 0x0F0F0F0FU);
        ECHANGER(h, f, 8, 0x00FF00FFU);
        ECHANGER(g, e, 8, 0x00FF00FFU);
        ECHANGER(d, b, 8, 0x00FF00FFU);
        ECHANGER(c, a, 8, 0x00FF00FFU);
        ECHANGER(h, d, 16, 0x0000FFFFU);
        ECHANGER(g, c, 16, 0x0000FFFFU);
        ECHANGER(f, b, 16, 0x0000FFFFU);
        ECHANGER(e, a, 16, 0x0000FFFFU);
        ECRIRE(v, a), ECRIRE(v + 4, b), ECRIRE(v + 8, c), ECRIRE(v + 12, d);
        ECRIRE(v + 16, e), ECRIRE(v + 20, f), ECRIRE(v + 24, g), ECRIRE(v + 28, h);
        for (i = x; i < 32 && n > 0; i++, n--) *pixels++ = v[i];
    }
}
