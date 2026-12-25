/* icone.c : une icône d'une police de la page (icone.h). */
#include "icone.h"
#include "truetype.h"
#include "woff2.h"

static int chiffre(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static unsigned long nombre(const char *t, int *k, int base)
{
    unsigned long v = 0;
    while (chiffre(t[*k]) >= 0 && chiffre(t[*k]) < base && v < 0x8000000UL) v = v * (unsigned)base + (unsigned)chiffre(t[(*k)++]);
    if (t[*k] == '-') (*k)++;
    return v;
}

int icone_lue(const char *src, struct Icone *i)
{
    static const char marque[] = "#icone-";
    unsigned long c;
    int k, m;
    i->point = 0;
    for (k = 0; src[k] && src[k] != '#'; k++) {}
    for (m = 0; marque[m]; m++, k++) if (src[k] != marque[m]) return 0;
    c = nombre(src, &k, 16);
    i->px10 = (int)nombre(src, &k, 10);
    i->point = i->px10 >= 10 && i->px10 <= 5000 ? c : 0;
    c = nombre(src, &k, 16);
    i->encre[0] = (unsigned char)(c >> 16);
    i->encre[1] = (unsigned char)(c >> 8);
    i->encre[2] = (unsigned char)c;
    i->largeur = (int)nombre(src, &k, 10);
    if (i->largeur > 2000) i->largeur = 0;
    i->centre = src[k] == 'c';
    return i->point != 0;
}

unsigned long icone_police_taille(const unsigned char *o, unsigned long n)
{
    unsigned long t = tt_woff_taille(o, n);
    if (!t) t = woff2_taille(o, n);
    if (t) return t;
    return n > 12 && ((o[0] == 0 && o[1] == 1 && o[2] == 0 && o[3] == 0) || (o[0] == 't' && o[1] == 'r' && o[2] == 'u' && o[3] == 'e'))
               ? n : 0;
}

unsigned long icone_police_travail(const unsigned char *o, unsigned long n)
{
    unsigned long t = woff2_travail(o, n);
    return t ? t : TT_WOFF_TRAVAIL;
}

int icone_police(const unsigned char *o, unsigned long n, unsigned char *police, unsigned long taille, const unsigned char *mots, void *travail)
{
    unsigned long i;
    if (woff2_taille(o, n)) return woff2_lire(o, n, police, taille, mots, travail);
    if (tt_woff_taille(o, n)) return tt_woff(o, n, police, taille, travail);
    if (taille < n) return 0;
    for (i = 0; i < n; i++) police[i] = o[i];
    return 1;
}

int icone_dimensions(const unsigned char *police, unsigned long n, const struct Icone *i, int *l, int *h)
{
    struct Tt t;
    int g;
    if (!tt_ouvrir(&t, police, n) || !(g = tt_glyphe(&t, i->point))) return 0;
    *l = i->largeur ? i->largeur : (int)((tt_avance(&t, g, i->px10) + 32) >> 6);
    *h = (i->px10 + 5) / 10;
    return *l > 0 && *h > 0;
}

unsigned long icone_travail(int l, int h)
{
    return CONTOUR_CASES(l, h) * sizeof(struct ContourCase) + (unsigned long)l * (unsigned long)h;
}

int icone_dessiner(const unsigned char *police, unsigned long n, const struct Icone *i, int l, int h, const unsigned char *fond,
                   void *travail, unsigned char *rvb, long pas)
{
    struct Tt t;
    struct Contour c;
    unsigned char *parts;
    int g, x, y, k, dx = 0, base, lettres;
    if (l < 1 || h < 1 || !tt_ouvrir(&t, police, n) || !(g = tt_glyphe(&t, i->point)) || t.unites < 1) return 0;
    if (i->largeur && i->centre) dx = (int)(((long)i->largeur * 64 - tt_avance(&t, g, i->px10)) * 2);   /* la moitié, en 256es */
    /* La ligne de base, les lettres au milieu de la taille. */
    lettres = (int)(((long)(t.montee + t.descente) * i->px10 / 10 + t.unites / 2) / t.unites);
    base = (h - lettres) / 2 + (int)(((long)t.montee * i->px10 / 10 + t.unites / 2) / t.unites);
    contour_ouvrir(&c, (struct ContourCase *)travail, l, h);
    parts = (unsigned char *)((struct ContourCase *)travail + CONTOUR_CASES(l, h));
    tt_dessiner(&t, g, i->px10, 0, -base, dx, &c);
    contour_rendre(&c, parts, l);
    for (y = 0; y < h; y++)
        for (x = 0; x < l; x++) {
            int a = parts[(long)y * l + x];
            unsigned char *d = rvb + y * pas + x * 3;
            for (k = 0; k < 3; k++) d[k] = (unsigned char)(fond[k] + ((i->encre[k] - fond[k]) * a + (i->encre[k] >= fond[k] ? 127 : -127)) / 255);
        }
    return 1;
}
