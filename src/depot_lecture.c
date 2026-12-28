/* depot_lecture.c : voir depot_lecture.h. exec.library et dos.library seulement. */
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "depot_lecture.h"

/* Aucune fenêtre « Insérez le volume » : un disque absent ou protégé est une erreur comme une autre. */
APTR depot_taire(void)
{
    struct Process *moi = (struct Process *)FindTask(NULL);
    APTR avant = moi->pr_WindowPtr;
    moi->pr_WindowPtr = (APTR)-1;
    return avant;
}
void depot_reparler(APTR avant) { ((struct Process *)FindTask(NULL))->pr_WindowPtr = avant; }

static int longueur(const char *t)
{
    int n = 0;
    while (t[n]) n++;
    return n;
}

void depot_cles(const char *t, ULONG cle[2])
{
    ULONG a = 2166136261UL, b = 5381UL;
    for (; *t; t++) {
        a = (a ^ (UBYTE)*t) * 16777619UL;
        b = b * 33UL + (UBYTE)*t;
    }
    cle[0] = a;
    cle[1] = b;
}

void depot_nommer(const ULONG cle[2], char *nom)        /* « PROGDIR:Cache/a/0123456789abcdef » */
{
    static const char base[] = DEPOT_TIROIR "/", hexa[] = "0123456789abcdef";
    int k = 0, i;
    while (base[k]) nom[k] = base[k], k++;
    nom[k++] = hexa[cle[0] >> 28];
    nom[k++] = '/';
    for (i = 0; i < 16; i++) nom[k++] = hexa[cle[i / 8] >> (28 - 4 * (i % 8)) & 15];
    nom[k] = 0;
}

ULONG depot_somme(ULONG s, const UBYTE *t, ULONG n)   /* par morceaux de 4 octets, sauf le dernier */
{
    ULONG k;
    for (k = 0; k + 4 <= n; k += 4) s = (s << 1 | s >> 31) ^ ((ULONG)t[k] << 24 | (ULONG)t[k + 1] << 16 | (ULONG)t[k + 2] << 8 | t[k + 3]);
    for (; k < n; k++) s = (s << 1 | s >> 31) ^ t[k];
    return s;
}
void depot_nom(const char *adresse, char nom[DEPOT_NOM])   /* celui du fichier de cette adresse, qu'il y soit ou non */
{
    ULONG cle[2];
    depot_cles(adresse, cle);
    depot_nommer(cle, nom);
}

void depot_finir(struct LectureDepot *l)
{
    if (l->f) Close(l->f);
    l->f = 0;
}

int depot_commencer(struct LectureDepot *l, const char *nom, const char *adresse, char *type, int place_type, ULONG ici)
{
    struct TeteDepot t;
    UBYTE *lue = NULL;
    int a = longueur(adresse), k, bon = 0;
    APTR avant = depot_taire();
    l->f = Open((CONST_STRPTR)nom, MODE_OLDFILE);
    depot_reparler(avant);
    if (!l->f) return 0;
    if (Read(l->f, &t, sizeof(t)) == sizeof(t) && (t.marque == DEPOT_MARQUE || t.marque == DEPOT_MARQUE_GZIP) && t.adresse == a && t.type < place_type && t.n && t.n < 64UL * 1024UL * 1024UL &&
        t.jusque > ici && (lue = (UBYTE *)AllocVec((ULONG)a + 1, MEMF_ANY)) && Read(l->f, lue, a) == a && Read(l->f, type, t.type) == t.type) {
        for (k = 0; k < a && lue[k] == (UBYTE)adresse[k]; k++) {}
        type[t.type] = 0;
        bon = k == a;
    }
    if (lue) FreeVec(lue);
    l->reste = l->somme = t.n;
    l->attendue = t.somme;
    l->jusque = t.jusque;
    l->gzip = t.marque == DEPOT_MARQUE_GZIP;
    if (!bon) depot_finir(l);
    return bon;
}

LONG depot_suite(struct LectureDepot *l, UBYTE *o, ULONG place)
{
    ULONG n = l->reste < place ? l->reste : place;
    if (!n) return l->somme == l->attendue ? 0 : -1;
    if (Read(l->f, o, (LONG)n) != (LONG)n) return -1;
    l->somme = depot_somme(l->somme, o, n);
    l->reste -= n;
    return (LONG)n;
}

struct Bout *bout_prendre(ULONG *place)
{
    struct Bout *b;
    while (!(b = (struct Bout *)AllocVec(sizeof(struct Bout) + *place, MEMF_ANY)) && *place > 4096) *place = *place / 2 & ~3UL;
    if (!b) return NULL;
    b->suivant = NULL;
    b->n = 0;
    return b;
}

void bouts_rendre(const struct Bout *b)
{
    while (b) {
        const struct Bout *q = b->suivant;
        FreeVec((APTR)b);
        b = q;
    }
}

#define MORCEAU_FEUILLE 262144UL         /* au plus : le disque va quatre fois plus vite par grands morceaux que par petits */
int depot_morceaux(const char *nom, const char *adresse, ULONG ici, long (*recevoir)(void *ctx, const char *t, unsigned long n, int fin), void *ctx)
{
    char type[64];
    struct LectureDepot l;
    ULONG place = MORCEAU_FEUILLE, n = 0, k, grand;
    UBYTE *o;
    int fait = -1;
    if (!depot_commencer(&l, nom, adresse, type, sizeof(type), ici)) return 0;
    if (l.gzip) {                                        /* un script : ce n'est pas pour ici */
        depot_finir(&l);
        return 0;
    }
    if (place > l.reste + 4) place = (l.reste + 7) & ~3UL;
    for (grand = AvailMem(MEMF_FAST | MEMF_LARGEST) / 2; place > grand && place > 8192; place = (place / 2 + 3) & ~3UL) {}   /* sans prendre tout le plus grand bloc */
    while (!(o = (UBYTE *)AllocVec(place, MEMF_ANY)) && place > 4096) place = (place / 2 + 3) & ~3UL;
    if (!o) fait = 0;
    while (o) {
        LONG lu = depot_suite(&l, o + n, (place - n) & ~3UL), pris;
        const int fin = lu >= 0 && !l.reste;
        if (lu < 0) break;
        if (fin && depot_suite(&l, o, 4) < 0) break;     /* sa somme de contrôle */
        n += (ULONG)lu;
        if ((pris = recevoir(ctx, (const char *)o, n, fin)) < 0 || fin) {
            fait = pris < 0 ? -2 : 1;
            break;
        }
        if (pris) {
            for (k = (ULONG)pris; k < n; k++) o[k - (ULONG)pris] = o[k];   /* le début d'une règle */
            n -= (ULONG)pris;
        }
        if (n + 4 > place) {                             /* une règle plus longue que le morceau */
            UBYTE *g = (UBYTE *)AllocVec(place * 2, MEMF_ANY);
            if (g) CopyMem(o, g, n);
            FreeVec(o);
            o = g;
            place *= 2;
        }
    }
    if (o) FreeVec(o);
    depot_finir(&l);
    return fait;
}
