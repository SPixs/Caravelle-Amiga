/* test_variable.inc : les polices variables (sonde S182) ; les points attendus sont ceux de FreeType. */
#include "variable.h"
#include "variable_essais.h"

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

static void essais_variable(void)
{
    unsigned long n = sizeof(police_variable), t, m, k;
    unsigned char *s, *w, *o;
    struct Tt f;
    unsigned q;
    int fautes = 0;
    VERIFIER(!variable_taille(police_variable, n, 400) && !variable_taille((const unsigned char *)"rien", 4, 700));   /* sa graisse par défaut : rien à faire */
    for (q = 0; q < sizeof(figes) / sizeof(figes[0]); q++) {
        short p[14][2];
        int nb, i;
        t = variable_taille(police_variable, n, figes[q].poids);
        VERIFIER(t != 0);
        s = malloc(t);
        w = malloc(variable_travail(police_variable, n));
        m = variable_figer(police_variable, n, figes[q].poids, s, t, w);
        VERIFIER(m && m <= t && tt_ouvrir(&f, s, m) && f.nb == 4 && f.unites == 1000);
        nb = points_figes(s, &f, figes[q].glyphe, 0, 0, p, 0);
        VERIFIER(nb == figes[q].nb && s16_essai(s + f.hmtx + 4 * figes[q].glyphe) == figes[q].avance);
        for (i = 0; i < nb; i++) if (p[i][0] != figes[q].p[i][0] || p[i][1] != figes[q].p[i][1]) fautes++, printf("graisse %d, glyphe %d, point %d : %d %d au lieu de %d %d\n", figes[q].poids, figes[q].glyphe, i, p[i][0], p[i][1], figes[q].p[i][0], figes[q].p[i][1]);
        VERIFIER(!variable_figer(police_variable, n, figes[q].poids, s, t - 1, w));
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
            if ((t = variable_taille(o, r, 700)) != 0) {
                s = malloc(t);
                w = malloc(variable_travail(o, r));
                m = variable_figer(o, r, 700, s, t, w);
                if (m > t) fautes++;
                free(s);
                free(w);
            }
            free(o);
        }
    }
    VERIFIER(!fautes);
}
