/* test_variable.inc : les polices variables (sonde S182) ; les points attendus sont ceux de FreeType. */
#include "variable.h"
#include "variable_essais.h"
#include "crenage_essais.h"

static int s16_essai(const unsigned char *o) { int v = o[0] << 8 | o[1]; return v >= 32768 ? v - 65536 : v; }

/* Les points du glyphe g d'une police figée (loca longue, écarts en mots), ses morceaux compris ; leur nombre. */
static int points_figes(const unsigned char *s, const struct Tt *t, int g, int dx, int dy, short p[][2], int n)
{
    const unsigned char *l = s + t->loca + 4 * g, *e = s + t->glyf + ((unsigned long)l[0] << 24 | (unsigned long)l[1] << 16 | (unsigned long)l[2] << 8 | l[3]);
    int nc = s16_essai(e), k, nb, c, x = dx, y = dy;
    if (nc < 0) {
        e += 10;
        do {
            c = s16_essai(e);
            n = points_figes(s, t, s16_essai(e + 2), dx + s16_essai(e + 4), dy + s16_essai(e + 6), p, n);
            e += 8;
        } while (c & 32);
        return n;
    }
    nb = s16_essai(e + 10 + 2 * (nc - 1)) + 1;
    e += 12 + 2 * nc + nb;
    for (k = 0; k < nb && n < 14; k++, n++) p[n][0] = (short)(x += s16_essai(e + 2 * k)), p[n][1] = (short)(y += s16_essai(e + 2 * (nb + k)));
    return n;
}

/* La police d'essai figée à cette graisse et à cette taille optique, ou telle quelle, dans un bloc à rendre ; NULL si elle n'est pas lisible. */
static unsigned char *crenage_figer(const unsigned char *o, unsigned long n, int poids, int corps, struct Tt *f)
{
    unsigned long t = variable_taille(o, n, poids, corps), m = n;
    unsigned char *s = malloc(t ? t : n), *w;
    if (t) {
        w = malloc(variable_travail(o, n) + 1);
        m = variable_figer(o, n, poids, corps, s, t, w);
        free(w);
    } else memcpy(s, o, n);
    if (m && tt_ouvrir(f, s, m)) return s;
    free(s);
    return NULL;
}

static void essais_crenage(void)
{
    static const unsigned short tous[256] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    unsigned long n = sizeof(police_crenage), k;
    unsigned char *s, *o, couverts[12];
    struct Tt f;
    unsigned q, x;
    int fautes = 0;
    VERIFIER(variable_optique(police_crenage, n) && !variable_optique(police_variable, sizeof(police_variable)));
    for (q = 0; q < sizeof(crenages) / sizeof(crenages[0]); q++) {
        if (!(s = crenage_figer(police_crenage, n, crenages[q].poids, crenages[q].corps, &f))) { fautes++; continue; }
        f.pas = 64;
        for (x = 0; x < sizeof(textes_crenage) / sizeof(textes_crenage[0]); x++) {
            int a = tt_glyphe(&f, (unsigned char)textes_crenage[x][0]), b = tt_glyphe(&f, (unsigned char)textes_crenage[x][1]);
            long l = tt_avance(&f, a, 64000) / 64 + tt_avance(&f, b, 64000) / 64 + tt_paire(&f, a, b) - crenages[q].l[x];   /* mille pixels : des unités */
            short rang[16] = {0};
            tt_crenages(&f, a, tous, rang);
            if (l < -1 || l > 1 || rang[b] != tt_paire(&f, a, b)) fautes++, printf("crénage %d %d « %s » : %ld de trop\n", crenages[q].poids, crenages[q].corps, textes_crenage[x], l);
        }
        tt_crenes(&f, couverts, 12);
        if (!couverts[tt_glyphe(&f, 'A')] || !couverts[tt_glyphe(&f, 'V')] || couverts[tt_glyphe(&f, 'o')] || couverts[11]) fautes++;
        free(s);
    }
    VERIFIER(!fautes);
    for (k = 0; k < 3 * n; k++) {                        /* un octet abîmé : une autre avance peut-être, jamais une lecture hors du fichier */
        long somme = 0;
        o = malloc(n);
        memcpy(o, police_crenage, n);
        o[k / 3] = k % 3 == 0 ? 0xFF : k % 3 == 1 ? 0 : (unsigned char)(o[k / 3] + 1);
        if ((s = crenage_figer(o, n, 700, 40, &f)) != NULL) {
            short rang[16] = {0};
            for (x = 0; x < 100; x++) somme += tt_paire(&f, (int)x / 10, (int)x % 10) + tt_avance(&f, (int)x % 10, 160);
            if (f.nb <= 16) tt_crenages(&f, 5, tous, rang);
            tt_crenes(&f, couverts, 12);
            free(s);
        }
        (void)somme;
        free(o);
    }
}

static void essais_variable(void)
{
    unsigned long n = sizeof(police_variable), t, m, k;
    unsigned char *s, *w, *o;
    struct Tt f;
    unsigned q;
    int fautes = 0;
    VERIFIER(!variable_taille(police_variable, n, 400, 0) && !variable_taille((const unsigned char *)"rien", 4, 700, 0));   /* sa graisse par défaut : rien à faire */
    for (q = 0; q < sizeof(figes) / sizeof(figes[0]); q++) {
        short p[14][2];
        int nb, i;
        t = variable_taille(police_variable, n, figes[q].poids, 0);
        VERIFIER(t != 0);
        s = malloc(t);
        w = malloc(variable_travail(police_variable, n));
        m = variable_figer(police_variable, n, figes[q].poids, 0, s, t, w);
        VERIFIER(m && m <= t && tt_ouvrir(&f, s, m) && f.nb == 4 && f.unites == 1000);
        nb = points_figes(s, &f, figes[q].glyphe, 0, 0, p, 0);
        VERIFIER(nb == figes[q].nb && s16_essai(s + f.hmtx + 4 * figes[q].glyphe) == figes[q].avance);
        for (i = 0; i < nb; i++) if (p[i][0] != figes[q].p[i][0] || p[i][1] != figes[q].p[i][1]) fautes++, printf("graisse %d, glyphe %d, point %d : %d %d au lieu de %d %d\n", figes[q].poids, figes[q].glyphe, i, p[i][0], p[i][1], figes[q].p[i][0], figes[q].p[i][1]);
        VERIFIER(!variable_figer(police_variable, n, figes[q].poids, 0, s, t - 1, w));
        free(s);
        free(w);
    }
    VERIFIER(!fautes);
    for (k = 0; k < n; k++) {                            /* chaque octet abîmé, puis la police coupée là : lue ou refusée, jamais hors de ses bornes */
        int e;
        for (e = 0; e < 3; e++) {
            unsigned long r = e == 2 ? k : n;
            o = malloc(r ? r : 1);
            memcpy(o, police_variable, r);
            if (e < 2) o[k] = e ? 0xFF : (unsigned char)(o[k] + 1);
            if ((t = variable_taille(o, r, 700, 0)) != 0) {
                s = malloc(t);
                w = malloc(variable_travail(o, r));
                m = variable_figer(o, r, 700, 0, s, t, w);
                if (m > t) fautes++;
                free(s);
                free(w);
            }
            free(o);
        }
    }
    VERIFIER(!fautes);
    essais_crenage();
}
