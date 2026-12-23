/* essais_vp8l.inc : les essais du décodeur WebP sans perte (RC4, critère C4a pour VP8L), inclus par test_coeur.c
   (qui fournit VERIFIER et lire_fichier). Vecteurs : outils/essais_webp_sans_perte.py (Pillow, libwebp). */
#include "vp8l.h"
#include "webp_sans_perte_essais.h"

/* La somme de contrôle de Pillow : s = s × 31 + octet, sur R, V, B, A de chaque pixel. */
static unsigned long somme_argb(const unsigned long *px, unsigned long n)
{
    unsigned long s = 0, i;
    for (i = 0; i < n; i++) {
        unsigned long p = px[i];
        s = (s * 31 + ((p >> 16) & 0xFF)) & 0xFFFFFFFFUL;
        s = (s * 31 + ((p >> 8) & 0xFF)) & 0xFFFFFFFFUL;
        s = (s * 31 + (p & 0xFF)) & 0xFFFFFFFFUL;
        s = (s * 31 + ((p >> 24) & 0xFF)) & 0xFFFFFFFFUL;
    }
    return s;
}

/* Le chunk 'VP8L' d'un fichier RIFF/WEBP simple (octets 12 à 19 : 'VP8L' et sa longueur). */
static const unsigned char *chunk_vp8l(const unsigned char *f, unsigned long n, unsigned long *lg)
{
    unsigned long l;
    if (n < 20 || memcmp(f, "RIFF", 4) || memcmp(f + 8, "WEBP", 4) || memcmp(f + 12, "VP8L", 4)) return NULL;
    l = (unsigned long)f[16] | ((unsigned long)f[17] << 8) | ((unsigned long)f[18] << 16) | ((unsigned long)f[19] << 24);
    if (l > n - 20) return NULL;
    *lg = l;
    return f + 20;
}

/* Le filtre d'un chunk ALPH défait (RFC 9649, 2.7.1.2), comme libwebp. */
static void defiltrer_alpha(unsigned char *a, int w, int h, int filtre)
{
    int x, y;
    for (y = 0; y < h; y++) {
        unsigned char *l = a + y * w, *haut = y ? l - w : NULL;
        if (!filtre) continue;
        if (!haut || filtre == 1) {                    /* horizontal (et la première rangée des autres) */
            int pred = haut ? haut[0] : 0;
            for (x = 0; x < w; x++) {
                l[x] = (unsigned char)(pred + l[x]);
                pred = l[x];
            }
        } else if (filtre == 2) {                      /* vertical */
            for (x = 0; x < w; x++) l[x] = (unsigned char)(haut[x] + l[x]);
        } else {                                       /* dégradé */
            int gauche = haut[0], hg = haut[0];
            for (x = 0; x < w; x++) {
                int t = haut[x], p = gauche + t - hg;
                p = p < 0 ? 0 : p > 255 ? 255 : p;
                gauche = (unsigned char)(l[x] + p);
                hg = t;
                l[x] = (unsigned char)gauche;
            }
        }
    }
}

static void essais_vp8l(void)
{
    unsigned k;
    for (k = 0; k < sizeof(essais_sans_perte) / sizeof(essais_sans_perte[0]); k++) {
        const struct EssaiSansPerte *t = &essais_sans_perte[k];
        unsigned long n, lg = 0, tr, np;
        unsigned char *f = lire_fichier(t->fichier, &n);
        const unsigned char *d;
        int w = 0, h = 0, alpha = -1, r;
        VERIFIER(f != NULL);
        if (!f) continue;
        d = chunk_vp8l(f, n, &lg);
        VERIFIER(d != NULL);
        if (!d) {
            free(f);
            continue;
        }
        VERIFIER(vp8l_info(d, lg, &w, &h, &alpha) == VP8L_OK && w == t->largeur && h == t->hauteur &&
                 (alpha == 0 || alpha == 1));
        np = (unsigned long)w * (unsigned long)h;
        tr = vp8l_travail(w, h);
        {
            unsigned long *px = malloc(np * sizeof(unsigned long));
            void *travail = malloc(tr);
            r = vp8l_decoder(d, lg, px, travail, tr);
            if (r != VP8L_OK || somme_argb(px, np) != t->somme)
                fprintf(stderr, "VP8L %s : code %d, somme %08lX au lieu de %08lX\n", t->nom, r,
                        r == VP8L_OK ? somme_argb(px, np) : 0UL, t->somme);
            VERIFIER(r == VP8L_OK && somme_argb(px, np) == t->somme);
            /* trop peu de travail : refusé proprement */
            VERIFIER(vp8l_decoder(d, lg, px, travail, 64) == VP8L_TRAVAIL);
            free(travail);
            free(px);
        }
        free(f);
    }
    /* Le canal alpha compressé d'un chunk ALPH : un flux VP8L sans en-tête, l'alpha dans le vert, puis le filtre. */
    for (k = 0; k < sizeof(essais_alpha) / sizeof(essais_alpha[0]); k++) {
        const struct EssaiAlpha *t = &essais_alpha[k];
        unsigned long n, np = (unsigned long)t->largeur * (unsigned long)t->hauteur, i, tr = vp8l_travail(t->largeur, t->hauteur);
        unsigned char *f = lire_fichier(t->fichier, &n), *a = malloc(np);
        unsigned long *px = malloc(np * sizeof(unsigned long)), s = 0;
        void *travail = malloc(tr);
        int r;
        VERIFIER(f != NULL && t->debut + t->longueur <= n);
        if (f && t->debut + t->longueur <= n) {
            r = vp8l_decoder_brut(f + t->debut, t->longueur, t->largeur, t->hauteur, px, travail, tr);
            VERIFIER(r == VP8L_OK);
            for (i = 0; i < np; i++) a[i] = (unsigned char)((px[i] >> 8) & 0xFF);
            defiltrer_alpha(a, t->largeur, t->hauteur, t->filtre);
            for (i = 0; i < np; i++) s = (s * 31 + a[i]) & 0xFFFFFFFFUL;
            if (s != t->somme) fprintf(stderr, "ALPH %s : somme %08lX au lieu de %08lX\n", t->nom, s, t->somme);
            VERIFIER(r == VP8L_OK && s == t->somme);
        }
        free(travail);
        free(px);
        free(a);
        free(f);
    }
    /* Version autre que 0 : non prise ; signature fausse : abîmé. */
    {
        unsigned char faux[5] = {0x2F, 0, 0, 0, 0x20};   /* version 1 (bits 29 à 31) */
        int w, h, al;
        VERIFIER(vp8l_info(faux, 5, &w, &h, &al) == VP8L_NON_PRIS);
        faux[0] = 0x2E;
        VERIFIER(vp8l_info(faux, 5, &w, &h, &al) == VP8L_ABIME);
    }
    /* Tronqué à toutes les longueurs, puis 400 fichiers abîmés au hasard (un octet changé), pour chaque cas qui
       emploie des transformations ou des références : jamais de plantage (ASan, UBSan) ; la réponse est un code
       d'erreur ou une image. */
    {
        static const int choisis[] = {1, 4, 6, 7, 9, 12};
        unsigned c;
        unsigned long graine = 2026;
        for (c = 0; c < sizeof(choisis) / sizeof(choisis[0]); c++) {
            const struct EssaiSansPerte *t = &essais_sans_perte[choisis[c]];
            unsigned long n, lg = 0, i, np = (unsigned long)t->largeur * (unsigned long)t->hauteur;
            unsigned long tr = vp8l_travail(t->largeur, t->hauteur);
            unsigned char *f = lire_fichier(t->fichier, &n), *copie;
            const unsigned char *d;
            unsigned long *px = malloc(np * sizeof(unsigned long));
            void *travail = malloc(tr);
            int abimes = 0;
            d = f ? chunk_vp8l(f, n, &lg) : NULL;
            VERIFIER(d != NULL);
            if (d) {
                for (i = 0; i < lg; i++) abimes += vp8l_decoder(d, i, px, travail, tr) != VP8L_OK;
                VERIFIER(abimes > 0);
                copie = malloc(lg);
                for (i = 0; i < 400; i++) {
                    memcpy(copie, d, lg);
                    graine = graine * 1103515245UL + 12345UL;
                    unsigned long ou = 5 + (graine >> 8) % (lg > 5 ? lg - 5 : 1);   /* l'en-tête garde la taille */
                    graine = graine * 1103515245UL + 12345UL;
                    if (ou < lg) copie[ou] = (unsigned char)(graine >> 16);
                    (void)vp8l_decoder(copie, lg, px, travail, tr);
                }
                free(copie);
            }
            free(travail);
            free(px);
            free(f);
        }
    }
}
