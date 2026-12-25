/* tas.c : voir tas.h (sonde S173). Un bloc est précédé de sa taille utile. Les petits, arrondis à un mot, viennent de morceaux de 64 Kio et
   retournent dans la liste de leur taille ; les grands viennent du système et lui sont rendus aussitôt. */
#include "tas.h"

#define PETIT 512
#define MORCEAU 65536UL
struct Grand { struct Grand *avant, *apres; unsigned long total, n; };   /* n en dernier, juste devant le bloc */
struct Morceau { struct Morceau *suivant; unsigned long vide; };
struct Libre { struct Libre *suivant; };
struct Tas {
    void *(*allouer)(unsigned long, void *);
    void (*liberer)(void *, unsigned long, void *);
    void *ctx;
    struct Libre *libres[PETIT / sizeof(long) + 1];
    struct Morceau *morceaux;
    char *libre, *fin;
    struct Grand *grands;
    unsigned long pris, utiles;
};
#define GRAIN sizeof(long)           /* 4 octets sur l'Amiga : QuickJS n'y demande pas mieux */
#define TETE GRAIN                   /* la taille du bloc */
#define TAILLE(p) (*(unsigned long *)((char *)(p) - sizeof(unsigned long)))

struct Tas *tas_ouvrir(void *(*allouer)(unsigned long, void *), void (*liberer)(void *, unsigned long, void *), void *ctx)
{
    struct Tas *t = (struct Tas *)allouer(sizeof(*t), ctx);
    unsigned long i;
    if (!t) return 0;
    for (i = 0; i < sizeof(*t); i++) ((char *)t)[i] = 0;
    t->allouer = allouer;
    t->liberer = liberer;
    t->ctx = ctx;
    return t;
}

void *tas_prendre(struct Tas *t, size_t n)
{
    char *p;
    n = n ? (n + GRAIN - 1) & ~(size_t)(GRAIN - 1) : GRAIN;
    if (n <= PETIT) {
        struct Libre *l = t->libres[n / GRAIN];
        if (l) {
            t->libres[n / GRAIN] = l->suivant;
            t->utiles += n + TETE;
            return l;
        }
        if (!t->libre || (size_t)(t->fin - t->libre) < n + TETE) {
            struct Morceau *m = (struct Morceau *)t->allouer(MORCEAU, t->ctx);
            if (!m) return 0;
            m->suivant = t->morceaux;
            t->morceaux = m;
            t->pris += MORCEAU;
            t->libre = (char *)(m + 1);
            t->fin = (char *)m + MORCEAU;
        }
        p = t->libre + TETE;
        t->libre += n + TETE;
        t->utiles += n + TETE;
        TAILLE(p) = n;
        return p;
    } else {
        unsigned long total = n + sizeof(struct Grand);
        struct Grand *g = total > n ? (struct Grand *)t->allouer(total, t->ctx) : 0;
        if (!g) return 0;
        g->total = total;
        g->n = n;
        g->avant = 0;
        if ((g->apres = t->grands) != 0) g->apres->avant = g;
        t->grands = g;
        t->pris += total;
        return g + 1;
    }
}

size_t tas_taille(const void *p) { return TAILLE(p); }
unsigned long tas_pris(const struct Tas *t) { return t->pris; }
unsigned long tas_utiles(const struct Tas *t) { return t->utiles; }

void tas_rendre(struct Tas *t, void *p)
{
    size_t n = TAILLE(p);
    if (n <= PETIT) {
        struct Libre *l = (struct Libre *)p;
        t->utiles -= n + TETE;
        l->suivant = t->libres[n / GRAIN];
        t->libres[n / GRAIN] = l;
    } else {
        struct Grand *g = (struct Grand *)p - 1;
        if (g->avant) g->avant->apres = g->apres;
        else t->grands = g->apres;
        if (g->apres) g->apres->avant = g->avant;
        t->pris -= g->total;
        t->liberer(g, g->total, t->ctx);
    }
}

void *tas_changer(struct Tas *t, void *p, size_t n)
{
    size_t avant, i;
    long *q;
    if (!p) return tas_prendre(t, n);
    if (!n) {
        tas_rendre(t, p);
        return 0;
    }
    avant = TAILLE(p);
    if (n <= avant && (avant <= PETIT ? n + 64 > avant : n > avant / 2 && n > PETIT)) return p;
    if (!(q = (long *)tas_prendre(t, n))) return 0;
    if (n > avant) n = avant;
    for (i = 0; i < n / sizeof(long); i++) q[i] = ((long *)p)[i];
    for (i *= sizeof(long); i < n; i++) ((char *)q)[i] = ((char *)p)[i];
    tas_rendre(t, p);
    return q;
}

void tas_fermer(struct Tas *t)
{
    while (t->grands) tas_rendre(t, t->grands + 1);
    while (t->morceaux) {
        struct Morceau *m = t->morceaux;
        t->morceaux = m->suivant;
        t->liberer(m, MORCEAU, t->ctx);
    }
    t->liberer(t, sizeof(*t), t->ctx);
}
