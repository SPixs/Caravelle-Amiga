/* test_woff2.inc : Brotli et WOFF 2 (sonde S170), puis les images à l'échelle de Chrome. */
#include "brotli.h"
#include "echelle.h"
#include "icone.h"
#include "woff2.h"
#include "woff2_essais.h"

static void essais_woff2(void)
{
    unsigned long n0, n, t, k;
    const unsigned char *d0 = face_essai(NULL, 0, &n0);
    unsigned char *mots = malloc(BROTLI_MOTS), *travail = malloc(BROTLI_TRAVAIL), clair[256], *police;
    FILE *f = fopen("ressources/Brotli.mots", "rb");
    struct Tt a, b;
    int c, e;
    VERIFIER(f && fread(mots, 1, BROTLI_MOTS, f) == BROTLI_MOTS);
    if (f) fclose(f);
    n = sizeof(clair);
    VERIFIER(brotli_lire(texte_brotli, sizeof(texte_brotli), clair, &n, mots, travail, BROTLI_TRAVAIL) == BROTLI_OK && n == strlen(texte_clair) &&
             !memcmp(clair, texte_clair, n));
    n = sizeof(clair);
    VERIFIER(brotli_lire(texte_brotli, sizeof(texte_brotli), clair, &n, NULL, travail, BROTLI_TRAVAIL) == BROTLI_DICTIONNAIRE);
    n = 20;                                              /* une sortie trop courte */
    VERIFIER(brotli_lire(texte_brotli, sizeof(texte_brotli), clair, &n, mots, travail, BROTLI_TRAVAIL) == BROTLI_ABIME);
    free(travail);

    t = icone_police_taille(police_woff2, sizeof(police_woff2));
    n = icone_police_travail(police_woff2, sizeof(police_woff2));
    VERIFIER(t >= n0 && t < 2 * n0 && n > BROTLI_TRAVAIL);
    police = malloc(t);
    travail = malloc(n);
    e = icone_police(police_woff2, sizeof(police_woff2), police, t, mots, travail);
    VERIFIER(e == 1 && tt_ouvrir(&a, d0, n0) && tt_ouvrir(&b, police, t) && a.nb == b.nb && a.montee == b.montee && a.unites == b.unites);
    for (c = k = 0; e == 1 && c < 256; c++) {            /* les mêmes lettres : place, boîte et dessin */
        int g = tt_glyphe(&a, (unsigned long)c), x[2], y[2], l[2], h[2], va = tt_boite(&a, g, 330, &x[0], &y[0], &l[0], &h[0]), vb;
        vb = tt_boite(&b, tt_glyphe(&b, (unsigned long)c), 330, &x[1], &y[1], &l[1], &h[1]);
        if (g != tt_glyphe(&b, (unsigned long)c) || tt_avance_fine(&a, g, 330) != tt_avance_fine(&b, g, 330) || va != vb) k++;
        else if (va && (x[0] != x[1] || y[0] != y[1] || l[0] != l[1] || h[0] != h[1])) k++;
        else if (va) {
            unsigned long m = CONTOUR_CASES(l[0], h[0]) * sizeof(struct ContourCase);
            struct ContourCase *cases = malloc(m);
            unsigned char *p = calloc((size_t)(l[0] * h[0]), 2), *q = p + l[0] * h[0];
            struct Contour z;
            contour_ouvrir(&z, cases, l[0], h[0]);
            tt_dessiner(&a, g, 330, x[0], y[0], 0, &z);
            contour_rendre(&z, p, l[0]);
            contour_ouvrir(&z, cases, l[0], h[0]);
            tt_dessiner(&b, g, 330, x[0], y[0], 0, &z);
            contour_rendre(&z, q, l[0]);
            if (memcmp(p, q, (size_t)(l[0] * h[0]))) k++;
            free(cases);
            free(p);
        }
    }
    VERIFIER(!k);
    for (k = 0; k < sizeof(police_woff2); k += 211) {    /* tronquée, puis abîmée : refusée ou lue, jamais hors de ses bornes */
        unsigned char *o = malloc(k ? k : 1), *w;
        memcpy(o, police_woff2, k);
        VERIFIER(!icone_police_taille(o, k) || icone_police(o, k, police, t, mots, travail) <= 0);
        free(o);
        o = malloc(sizeof(police_woff2));
        memcpy(o, police_woff2, sizeof(police_woff2));
        o[k] ^= (unsigned char)(1 + k % 255);
        if (icone_police_taille(o, sizeof(police_woff2))) {
            unsigned long u = icone_police_taille(o, sizeof(police_woff2));
            w = malloc(u);
            free(travail);
            travail = malloc(icone_police_travail(o, sizeof(police_woff2)));
            if (icone_police(o, sizeof(police_woff2), w, u, mots, travail) == 1 && tt_ouvrir(&b, w, u))
                for (c = 32; c < 127; c++) tt_boite(&b, tt_glyphe(&b, (unsigned long)c), 330, &e, &e, &e, &e);
            free(w);
        }
        free(o);
        free(travail);
        travail = malloc(icone_police_travail(police_woff2, sizeof(police_woff2)));
    }
    free(travail);
    free(police);
    free(mots);
}

static unsigned char fine_sortie[64 * 64 * 3];
static int fine_largeur, fine_lignes;
static void fine_recue(void *ctx, int y, const unsigned char *rvb)
{
    (void)ctx;
    memcpy(fine_sortie + y * fine_largeur * 3, rvb, (size_t)fine_largeur * 3);
    fine_lignes++;
}

/* Une image de l × h, dont le pixel (x, y) vaut 4x, 4y, 0, vers dl × dh. */
static void fine_faire(int l, int h, int dl, int dh, struct Partie k)
{
    unsigned char ligne[64 * 3];
    void *t = malloc(fine_travail(l, h, dl, &k));
    struct Fine e;
    int x, y;
    fine_largeur = dl;
    fine_lignes = 0;
    fine_ouvrir(&e, l, h, 1, l, h, dl, dh, &k, t, fine_recue, NULL);
    for (y = 0; y < h; y++) {
        for (x = 0; x < l; x++) ligne[3 * x] = (unsigned char)(4 * x), ligne[3 * x + 1] = (unsigned char)(4 * y), ligne[3 * x + 2] = 0;
        fine_ligne(&e, ligne);
    }
    free(t);
}

static void essais_fine(void)
{
    struct Partie meme = {40 * 64, 30 * 64, 0, 0}, moitie = {20 * 64, 15 * 64, 0, 0}, coin = {40 * 64, 30 * 64, 10 * 64, 5 * 64}, demi = {40 * 64, 30 * 64, 32, 0},
                  double_ = {80 * 64, 60 * 64, 0, 0};
#define PIXEL(x, y, c) fine_sortie[((y) * fine_largeur + (x)) * 3 + (c)]
    fine_faire(40, 30, 40, 30, meme);
    VERIFIER(fine_lignes == 30 && PIXEL(0, 0, 0) == 0 && PIXEL(39, 29, 0) == 156 && PIXEL(39, 29, 1) == 116);
    fine_faire(40, 30, 20, 15, moitie);                  /* la moyenne de quatre */
    VERIFIER(fine_lignes == 15 && PIXEL(0, 0, 0) == 2 && PIXEL(7, 3, 0) == 58 && PIXEL(7, 3, 1) == 26);
    fine_faire(40, 30, 12, 9, coin);                     /* une partie */
    VERIFIER(fine_lignes == 9 && PIXEL(0, 0, 0) == 40 && PIXEL(0, 0, 1) == 20 && PIXEL(11, 8, 0) == 84);
    fine_faire(40, 30, 40, 30, demi);                    /* un demi-pixel plus loin */
    VERIFIER(PIXEL(0, 0, 0) == 2 && PIXEL(10, 4, 0) == 42 && PIXEL(39, 4, 0) == 156);
    fine_faire(40, 30, 60, 60, double_);                 /* agrandie : entre deux pixels */
    VERIFIER(fine_lignes == 60 && PIXEL(0, 0, 0) == 0 && PIXEL(1, 0, 0) == 1 && PIXEL(2, 0, 0) == 3 && PIXEL(20, 21, 0) == 39 && PIXEL(20, 21, 1) == 41);
#undef PIXEL
}
