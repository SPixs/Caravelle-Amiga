/* js/doubles.c contre le processeur du PC : des millions de tirages, plus toutes les paires de cas limites. */
#define NOM(n) mien_##n
#include "../js/doubles.c"
#include <math.h>
#include <stdio.h>
#include <string.h>

static uint64_t g = 88172645463325252ULL;
static uint64_t alea(void) { g ^= g << 13; g ^= g >> 7; g ^= g << 17; return g; }
static long fautes, essais;
static void voir(const char *op, double a, double b, double r, double v)
{
    Mot x, y, p, q;
    essais++;
    x.d = r, y.d = v;
    if (x.u == y.u || (isnan(r) && isnan(v))) return;
    p.d = a, q.d = b;
    if (fautes++ < 12) printf("%s %016llx %016llx : %016llx au lieu de %016llx\n", op, (unsigned long long)p.u, (unsigned long long)q.u, (unsigned long long)x.u, (unsigned long long)y.u);
}
static void tout(double a, double b)
{
    volatile double x = a, y = b;
    voir("+", a, b, mien_adddf3(a, b), x + y);
    voir("-", a, b, mien_subdf3(a, b), x - y);
    voir("*", a, b, mien_muldf3(a, b), x * y);
    voir("/", a, b, mien_divdf3(a, b), x / y);
    voir("<", a, b, mien_ltdf2(a, b) < 0, x < y);
    voir("<=", a, b, mien_ledf2(a, b) <= 0, x <= y);
    voir(">", a, b, mien_gtdf2(a, b) > 0, x > y);
    voir(">=", a, b, mien_gedf2(a, b) >= 0, x >= y);
    voir("==", a, b, mien_eqdf2(a, b) == 0, x == y);
}
static double tirer(int genre)
{
    Mot m;
    m.u = alea();
    if (genre == 1) m.u = (m.u & 0x800FFFFFFFFFFFFFULL) | (uint64_t)(1023 - 40 + alea() % 80) << 52;   /* des ordres voisins */
    if (genre == 2) m.d = (double)(int64_t)(alea() % 2000001) / 100 - 10000;                            /* des prix */
    if (genre == 3) m.u &= 0x800FFFFFFFFFFFFFULL | (alea() % 60) << 52;                                 /* des minuscules */
    if (genre == 4) m.u &= ~0ULL << alea() % 53;                                                        /* des égalités à l'arrondi */
    if (genre == 5) m.u = (m.u & 0x800FFFFFFFFFFFFFULL & ~0ULL << alea() % 53) | (uint64_t)(1023 + alea() % 56) << 52;
    return m.d;
}

int main(void)
{
    static const uint64_t LIMITES[] = {0, 1, 2, 0xFFFFFFFFULL, 0x100000000ULL, 0xFFFFFFFFFFFFFULL, 0x10000000000000ULL, 0x10000000000001ULL, 0x1FFFFFFFFFFFFFULL, 0x20000000000000ULL, 0x3CA0000000000000ULL, 0x3FE0000000000000ULL, 0x3FEFFFFFFFFFFFFFULL, 0x3FF0000000000000ULL, 0x3FF0000000000001ULL, 0x3FFFFFFFFFFFFFFFULL, 0x4000000000000000ULL, 0x4059000000000000ULL, 0x4330000000000000ULL, 0x4340000000000000ULL, 0x7FE0000000000000ULL, 0x7FEFFFFFFFFFFFFFULL, 0x7FF0000000000000ULL, 0x7FF8000000000000ULL, 0x7FF0000000000001ULL};
    int n = sizeof(LIMITES) / sizeof(LIMITES[0]), i, j;
    long k;
    for (i = 0; i < 2 * n; i++) for (j = 0; j < 2 * n; j++) {
        Mot a, b;
        a.u = LIMITES[i % n] | (uint64_t)(i >= n) << 63;
        b.u = LIMITES[j % n] | (uint64_t)(j >= n) << 63;
        tout(a.d, b.d);
    }
    for (k = 0; k < 6000000; k++) tout(tirer((int)(k % 6)), tirer((int)(k / 6 % 6)));
    for (k = 0; k < 2000000; k++) {
        uint32_t v = (uint32_t)alea() >> alea() % 32;
        double d = tirer(5) / 16;
        voir("u", v, 0, mien_floatunsidf(v), (double)v);
        voir("i", v, 0, mien_floatsidf((int32_t)v), (double)(int32_t)v);
        if (d > -2147483648.0 && d < 2147483648.0) voir("fi", d, 0, mien_fixdfsi(d), (int32_t)d);
        if (d > 0 && d < 4294967296.0) voir("fu", d, 0, mien_fixunsdfsi(d), (uint32_t)d);
    }
    printf("doubles : %ld essais, %ld fautes\n", essais, fautes);
    return fautes != 0;
}
