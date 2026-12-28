/* tas.c : voir tas.h.
 * Demander chaque bloc au système émiette la mémoire (des milliers de trous de 4 Kio entre les arènes de QuickJS) et lui fait parcourir la liste de ces trous.
 * Ici il donne des terrains de 128 Kio, ou moins quand il n'a plus que de petits trous ; les blocs y sont découpés, et recollés à leurs voisins libres dès
 * qu'ils sont rendus. Un terrain vide repart. Les blocs libres sont rangés par taille, seize classes par puissance de deux : en prendre un ne coûte qu'un
 * regard à une table de bits. Les très grands blocs viennent du système et y retournent. */
#include "tas.h"

#define GRAIN sizeof(long)                               /* 4 octets sur l'Amiga : QuickJS n'y demande pas mieux */
#define PUISSANCES 14                                    /* de 16 octets à 256 Kio */
#define CLASSES 16
#define MINIMUM 16UL                                     /* un bloc libre garde sa place dans la liste de sa classe */
#define TERRAIN 131072UL
#define GRAND 32768UL                                    /* au-delà, au système */
#define ARENE 4096UL
#define LIBRE 1UL
#define SEUL 2UL                                         /* venu du système à lui tout seul */
#define TAILLE(b) ((b)->n & ~3UL)
struct Bloc { struct Bloc *avant; unsigned long n; };    /* le bloc d'avant dans le terrain, NULL au début ; la taille utile, et les deux signes */
struct Chaine { struct Bloc *suivant, *precedent; };     /* dans un bloc libre */
struct Morceau { struct Morceau *suivant, *precedent; unsigned long total; };   /* un terrain, ou un grand bloc */
struct Tas {
    void *(*allouer)(unsigned long, void *);
    void *(*tenter)(unsigned long, void *);
    void (*liberer)(void *, unsigned long, void *);
    void *ctx;
    struct Morceau *morceaux;
    unsigned long pris, utiles;
    unsigned long puissances;                            /* un bit par puissance qui a un bloc libre */
    unsigned short classes[PUISSANCES];
    struct Bloc *libres[PUISSANCES][CLASSES];
};
#define CONTENU(b) ((char *)((b) + 1))
#define BLOC(p) ((struct Bloc *)(p) - 1)
#define CHAINE(b) ((struct Chaine *)((b) + 1))
#define APRES(b) ((struct Bloc *)(CONTENU(b) + TAILLE(b)))

/* Le rang du bit le plus haut, et du plus bas ; v n'est pas nul. */
static inline int haut(unsigned long v)
{
#if defined(__mc68020__)                                 /* une instruction ; le compilateur en ferait un appel */
    int n;
    __asm__("bfffo %1{#0:#32},%0" : "=d"(n) : "d"(v) : "cc");
    return 31 - n;
#else
    return (int)(8 * sizeof(long)) - 1 - __builtin_clzl(v);
#endif
}
static inline int bas(unsigned long v) { return haut(v & (0UL - v)); }

static void ranger(struct Tas *t, struct Bloc *b)        /* un bloc devient libre */
{
    const unsigned long n = TAILLE(b);
    const int p = haut(n), c = (int)(n >> (p - 4)) & 15;
    struct Bloc *s = t->libres[p - 4][c];
    b->n |= LIBRE;
    CHAINE(b)->precedent = NULL;
    if ((CHAINE(b)->suivant = s) != NULL) CHAINE(s)->precedent = b;
    t->libres[p - 4][c] = b;
    t->classes[p - 4] |= (unsigned short)(1U << c);
    t->puissances |= 1UL << (p - 4);
}

static void sortir(struct Tas *t, struct Bloc *b)        /* il ne l'est plus */
{
    const unsigned long n = TAILLE(b);
    struct Bloc *s = CHAINE(b)->suivant, *q = CHAINE(b)->precedent;
    b->n &= ~LIBRE;
    if (s) CHAINE(s)->precedent = q;
    if (q) {
        CHAINE(q)->suivant = s;
    } else {
        const int p = haut(n), c = (int)(n >> (p - 4)) & 15;
        if (!(t->libres[p - 4][c] = s) && !(t->classes[p - 4] &= (unsigned short)~(1U << c))) t->puissances &= ~(1UL << (p - 4));
    }
}

static struct Bloc *trouver(struct Tas *t, unsigned long n)   /* un bloc libre d'au moins n */
{
    int p = haut(n), c = (int)(n >> (p - 4)) & 15, k;
    unsigned long v;
    struct Bloc *b;
    for (b = t->libres[p - 4][c], k = 0; b && k < 8; b = CHAINE(b)->suivant, k++) if (TAILLE(b) >= n) return b;   /* dans sa classe : pas tous assez grands */
    if (++c < CLASSES && (v = t->classes[p - 4] >> c) != 0) return t->libres[p - 4][c + bas(v)];
    if (!(v = t->puissances >> (p - 3))) return NULL;
    p += 1 + bas(v);
    return t->libres[p - 4][bas(t->classes[p - 4])];
}

/* Les arènes de QuickJS vont de 3 600 à 4 096 octets selon ce qu'elles contiennent : toutes pareilles, la place de l'une sert à n'importe quelle autre. */
static inline unsigned long arrondir(unsigned long n)
{
    return n < MINIMUM ? MINIMUM : n > ARENE - ARENE / 8 && n <= ARENE ? ARENE : (n + GRAIN - 1) & ~(GRAIN - 1);
}

static struct Morceau *morceau(struct Tas *t, unsigned long total, void *(*f)(unsigned long, void *))
{
    struct Morceau *m = (struct Morceau *)f(total, t->ctx);
    if (!m) return NULL;
    m->total = total;
    m->precedent = NULL;
    if ((m->suivant = t->morceaux) != NULL) m->suivant->precedent = m;
    t->morceaux = m;
    t->pris += total;
    return m;
}
static void morceau_rendre(struct Tas *t, struct Morceau *m)
{
    if (m->precedent) m->precedent->suivant = m->suivant;
    else t->morceaux = m->suivant;
    if (m->suivant) m->suivant->precedent = m->precedent;
    t->pris -= m->total;
    t->liberer(m, m->total, t->ctx);
}

static struct Bloc *terrain(struct Tas *t, unsigned long n)   /* de la place pour n, d'un seul bloc libre, hors des listes */
{
    const unsigned long au_moins = n + sizeof(struct Morceau) + 2 * sizeof(struct Bloc);
    unsigned long total = TERRAIN;
    struct Morceau *m = NULL;
    struct Bloc *b, *fin;
    for (; !m && total >= au_moins && total >= 4096; total /= 2) m = morceau(t, total, t->tenter);
    if (!m && !(m = morceau(t, au_moins, t->allouer))) return NULL;
    b = (struct Bloc *)(m + 1);
    b->avant = NULL;
    b->n = m->total - sizeof(*m) - 2 * sizeof(*b);
    fin = APRES(b);                                      /* un bloc vide, jamais libre, ferme le terrain */
    fin->avant = b;
    fin->n = 0;
    return b;
}

static void couper(struct Tas *t, struct Bloc *b, unsigned long n)   /* b garde n ; le reste redevient libre s'il en vaut la peine */
{
    const unsigned long reste = TAILLE(b) - n;
    struct Bloc *r, *s;
    if (reste < sizeof(*b) + MINIMUM) return;
    s = APRES(b);
    b->n = n;
    r = APRES(b);
    r->avant = b;
    r->n = reste - sizeof(*b);
    if (s->n & LIBRE) {
        sortir(t, s);
        r->n += sizeof(*b) + TAILLE(s);
        s = APRES(r);
    }
    s->avant = r;
    ranger(t, r);
}

struct Tas *tas_ouvrir(void *(*allouer)(unsigned long, void *), void *(*tenter)(unsigned long, void *), void (*liberer)(void *, unsigned long, void *), void *ctx)
{
    struct Tas *t = (struct Tas *)allouer(sizeof(*t), ctx);
    unsigned long i;
    if (!t) return NULL;
    for (i = 0; i < sizeof(*t); i++) ((char *)t)[i] = 0;
    t->allouer = allouer;
    t->tenter = tenter;
    t->liberer = liberer;
    t->ctx = ctx;
    return t;
}

void *tas_prendre(struct Tas *t, size_t n)
{
    struct Bloc *b;
    if (n > ~0UL / 2) return NULL;
    n = arrondir(n);
    if (n > GRAND) {
        struct Morceau *m = morceau(t, n + sizeof(*m) + sizeof(*b), t->allouer);
        if (!m) return NULL;
        b = (struct Bloc *)(m + 1);
        b->avant = NULL;
        b->n = n | SEUL;
    } else {
        if ((b = trouver(t, n)) != NULL) sortir(t, b);
        else if (!(b = terrain(t, n))) return NULL;
        couper(t, b, n);
    }
    t->utiles += TAILLE(b);
    return CONTENU(b);
}

void *tas_trou(struct Tas *t, size_t n)
{
    struct Bloc *b;
    n = n <= GRAND ? arrondir(n) : 0;
    if (!n || !(b = trouver(t, n))) return NULL;
    sortir(t, b);
    couper(t, b, n);
    t->utiles += TAILLE(b);
    return CONTENU(b);
}

size_t tas_taille(const void *p) { return TAILLE(BLOC(p)); }

void *tas_grand_trou(struct Tas *t, size_t mini, size_t *taille)
{
    const size_t n = *taille <= GRAND ? arrondir(*taille) : GRAND;
    struct Bloc *b;
    if (mini > n) return NULL;
    b = trouver(t, n);
    if (!b) {                                            /* aucun n'est assez grand : la classe la plus haute qui en ait */
        int p;
        if (!t->puissances) return NULL;
        p = haut(t->puissances);
        b = t->libres[p][haut(t->classes[p])];
        if (TAILLE(b) < mini) return NULL;
    }
    sortir(t, b);
    if (TAILLE(b) > n) couper(t, b, n);
    t->utiles += TAILLE(b);
    *taille = TAILLE(b);
    return CONTENU(b);
}

unsigned long tas_trous(const struct Tas *t, unsigned long mini)
{
    unsigned long n = 0;
    int p, c;
    for (p = haut(mini) - 4; p < PUISSANCES; p++)
        for (c = 0; c < CLASSES; c++) {
            const struct Bloc *b;
            for (b = t->libres[p][c]; b; b = CHAINE(b)->suivant) if (TAILLE(b) >= mini) n += TAILLE(b);
        }
    return n;
}
unsigned long tas_pris(const struct Tas *t) { return t->pris; }
unsigned long tas_utiles(const struct Tas *t) { return t->utiles; }

void tas_rendre(struct Tas *t, void *p)
{
    struct Bloc *b = BLOC(p), *s;
    t->utiles -= TAILLE(b);
    if (b->n & SEUL) {
        morceau_rendre(t, (struct Morceau *)b - 1);
        return;
    }
    s = APRES(b);
    if (s->n & LIBRE) {
        sortir(t, s);
        b->n += sizeof(*b) + TAILLE(s);
        s = APRES(b);
    }
    if (b->avant && b->avant->n & LIBRE) {
        struct Bloc *a = b->avant;
        sortir(t, a);
        a->n += sizeof(*b) + TAILLE(b);
        b = a;
    }
    s->avant = b;
    if (!b->avant && !s->n) morceau_rendre(t, (struct Morceau *)b - 1);   /* plus rien dans ce terrain */
    else ranger(t, b);
}

void *tas_changer(struct Tas *t, void *p, size_t n)
{
    struct Bloc *b;
    unsigned long avant, i;
    long *q;
    if (!p) return tas_prendre(t, n);
    if (!n) {
        tas_rendre(t, p);
        return NULL;
    }
    if (n > ~0UL / 2) return NULL;
    b = BLOC(p);
    avant = TAILLE(b);
    n = arrondir(n);
    if (!(b->n & SEUL)) {                                /* sur place : il se raccourcit, ou s'étend sur son voisin libre */
        struct Bloc *s = APRES(b);
        if (n > avant && s->n & LIBRE && avant + sizeof(*b) + TAILLE(s) >= n) {
            sortir(t, s);
            b->n += sizeof(*b) + TAILLE(s);
            APRES(b)->avant = b;
        }
        if (TAILLE(b) >= n) {
            couper(t, b, n);
            t->utiles += TAILLE(b) - avant;
            return p;
        }
    } else if (n <= avant && n > avant - avant / 8 && n > GRAND) {
        return p;
    }
    if (!(q = (long *)tas_prendre(t, n))) return n <= avant ? p : NULL;
    if (n > avant) n = avant;
    for (i = 0; i < n / sizeof(long); i++) q[i] = ((long *)p)[i];
    tas_rendre(t, p);
    return q;
}

void tas_fermer(struct Tas *t)
{
    while (t->morceaux) morceau_rendre(t, t->morceaux);
    t->liberer(t, sizeof(*t), t->ctx);
}
