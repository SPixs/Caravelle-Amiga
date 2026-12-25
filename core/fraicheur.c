/* fraicheur.c : voir fraicheur.h. */
#include "cookies.h"
#include "fraicheur.h"

static int blanc(char c) { return c == ' ' || c == '\t'; }
static int min_de(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int longueur(const char *t)
{
    int n = 0;
    while (t && t[n]) n++;
    return n;
}

static long nombre(const char *t, int n)                 /* -1 : pas un nombre ; un an au plus */
{
    long v = 0;
    int k;
    if (n > 1 && t[0] == '"') t++, n -= 2;
    if (n <= 0) return -1;
    for (k = 0; k < n; k++) {
        if (t[k] < '0' || t[k] > '9') return -1;
        if (v < FRAIS_AN) v = v * 10 + t[k] - '0';
    }
    return v > FRAIS_AN ? FRAIS_AN : v;
}

/* Le mot de « a, b=c, d » : 0 absent, 1 seul, 2 avec une valeur (v, nv). */
static int mot(const char *t, const char *nom, const char **v, int *nv)
{
    int i = 0, n = longueur(t), m = longueur(nom), k, d, f, q;
    while (i < n) {
        while (i < n && (blanc(t[i]) || t[i] == ',')) i++;
        for (d = i, q = 0; i < n && (t[i] != ',' || q); i++) if (t[i] == '"') q = !q;
        for (f = i; f > d && blanc(t[f - 1]); f--) {}
        for (k = 0; k < m && d + k < f && min_de(t[d + k]) == nom[k]; k++) {}
        if (k < m) continue;
        if (d + m == f) return 1;
        if (t[d + m] != '=') continue;
        *v = t + d + m + 1;
        *nv = f - d - m - 1;
        return 2;
    }
    return 0;
}

long fraicheur(const char *cache_control, const char *expires, const char *date, const char *age, const char *vary, unsigned long maintenant, int *garder)
{
    const char *v = 0;
    unsigned long fin, debut;
    long s = FRAIS_INCONNU, a;
    int nv = 0;
    *garder = 1;
    if (mot(cache_control, "no-store", &v, &nv) || mot(vary, "*", &v, &nv) || mot(vary, "cookie", &v, &nv)) {
        *garder = 0;
        return 0;
    }
    if (mot(cache_control, "private", &v, &nv)) *garder = 0;
    if (mot(cache_control, "no-cache", &v, &nv)) return 0;
    if (mot(cache_control, "max-age", &v, &nv) == 2) {
        if ((s = nombre(v, nv)) < 0) s = 0;              /* illisible : périmé */
    } else if (expires && *expires) {
        s = 0;
        if (cookies_date(expires, longueur(expires), &fin)) {
            if (!date || !*date || !cookies_date(date, longueur(date), &debut)) debut = maintenant;
            if (fin > debut) s = fin - debut > (unsigned long)FRAIS_AN ? FRAIS_AN : (long)(fin - debut);
        }
    }
    if (s > 0 && age && *age && (a = nombre(age, longueur(age))) > 0) s = s > a ? s - a : 0;
    return s;
}
