/* tas.c : des millions de demandes au hasard ; chaque bloc garde ce qu'on y a écrit, et tout ce que le système a donné lui revient, même quand il refuse. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../js/tas.c"

static unsigned long donne, plus_haut, limite, demandes, plus_grand;
static unsigned long g = 88172645463325252UL;
static unsigned long alea(void) { g ^= g << 13; g ^= g >> 7; g ^= g << 17; return g; }
static void *prendre(unsigned long n, void *c)
{
    void *p;
    (void)c;
    demandes++;
    if (donne + n > limite || (plus_grand && n > plus_grand)) return NULL;
    donne += n;
    if (donne > plus_haut) plus_haut = donne;
    p = malloc(n);
    memset(p, 0xA5, n);
    return p;
}
static void rendre(void *p, unsigned long n, void *c) { (void)c; donne -= n; memset(p, 0x5A, n); free(p); }

#define PLACES 6000
static struct { unsigned char *p; size_t n; unsigned char v; } B[PLACES];
static int juste(int k)
{
    size_t i;
    for (i = 0; i < B[k].n; i++) if (B[k].p[i] != B[k].v) return 0;
    return 1;
}
static size_t tirer(int genre)
{
    const unsigned long r = alea();
    if (genre == 0) return 3600 + r % 497;               /* des arènes */
    switch (r % 16) {
    case 0: return 1 + (r >> 8) % 200000;
    case 1: case 2: return 1 + (r >> 8) % 40000;
    case 3: case 4: case 5: return 4096;
    default: return 1 + (r >> 8) % 3000;
    }
}

int main(void)
{
    int essai, fautes = 0;
    for (essai = 0; essai < 6; essai++) {
        struct Tas *t;
        long k, n = 300000, refus = 0;
        unsigned long utiles = 0;
        limite = essai == 1 ? 9000000 : essai == 2 ? 3000000 : 400000000;
        plus_grand = essai == 2 ? 50000 : essai == 3 ? 20000 : 0;   /* une mémoire en miettes */
        plus_haut = demandes = 0;
        t = tas_ouvrir(prendre, prendre, rendre, NULL);
        memset(B, 0, sizeof(B));
        for (k = 0; k < n; k++) {
            const int i = (int)(alea() % PLACES), genre = essai == 4 ? 0 : 1;
            if (!B[i].p) {
                const size_t m = tirer(genre);
                if (!(B[i].p = alea() % 8 ? tas_prendre(t, m) : tas_trou(t, m))) { refus++; continue; }   /* un trou de ses terrains, sans rien demander */
                B[i].n = m;
            } else if (alea() & 1) {
                size_t m = tirer(genre), avant = B[i].n;
                unsigned char *p;
                if (alea() & 1) m = avant + alea() % (avant + 1);   /* il grandit peu à peu */
                if (!juste(i)) fautes++;
                if (!(p = tas_changer(t, B[i].p, m))) { refus++; if (!juste(i)) fautes++; continue; }
                B[i].p = p;
                B[i].n = m < avant ? m : avant;
                if (!juste(i)) fautes++;
                B[i].n = m;
            } else {
                if (!juste(i)) fautes++;
                tas_rendre(t, B[i].p);
                B[i].p = NULL;
                continue;
            }
            if (tas_taille(B[i].p) < B[i].n || (size_t)B[i].p % sizeof(long)) fautes++;
            memset(B[i].p, B[i].v = (unsigned char)alea(), B[i].n);
        }
        for (k = 0; k < PLACES; k++) if (B[k].p) utiles += tas_taille(B[k].p);
        if (utiles != tas_utiles(t)) fautes++;
        if (tas_pris(t) + sizeof(struct Tas) != donne) fautes++;
        printf("essai %d : %lu Kio au plus haut, %lu utiles sur %lu à la fin, %lu demandes au système, %ld refus\n", essai, plus_haut >> 10, utiles >> 10, tas_pris(t) >> 10, demandes, refus);
        for (k = 0; k < PLACES; k += 2) if (B[k].p) { if (!juste((int)k)) fautes++; tas_rendre(t, B[k].p); B[k].p = NULL; }
        if (essai & 1) for (k = 1; k < PLACES; k += 2) if (B[k].p) tas_rendre(t, B[k].p);
        if (essai & 1 && tas_pris(t)) fautes++;          /* tout est rendu : plus aucun terrain */
        tas_fermer(t);
        if (donne) fautes++;
    }
    printf("tas : %d fautes\n", fautes);
    return fautes != 0;
}
