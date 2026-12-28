/* depot.c : voir depot.h. exec.library et dos.library seulement. */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "alea.h"
#include "depot.h"
#include "depot_lecture.h"

#define TIROIR DEPOT_TIROIR
#define INDEX TIROIR "/index"
#define MARQUE_INDEX 0x43564933UL

static int longueur(const char *t)
{
    int n = 0;
    while (t[n]) n++;
    return n;
}

static struct EntreeDepot *entree_de(struct Depot *d, const ULONG cle[2])
{
    int k;
    for (k = 0; k < d->nb; k++) if (d->e[k].cle[0] == cle[0] && d->e[k].cle[1] == cle[1]) return &d->e[k];
    return NULL;
}

static void retirer(struct Depot *d, struct EntreeDepot *e)
{
    d->total -= e->taille;
    *e = d->e[--d->nb];
    d->change = 1;
}

static int agrandir(struct Depot *d, int places)
{
    struct EntreeDepot *e;
    if (places <= d->places) return 1;
    places = places < 256 ? 256 : places + places / 2;
    if (!(e = (struct EntreeDepot *)AllocVec((ULONG)places * sizeof(*e), MEMF_ANY))) return 0;
    if (d->e) {
        CopyMem(d->e, e, (ULONG)d->nb * sizeof(*e));
        FreeVec(d->e);
    }
    d->e = e;
    d->places = places;
    return 1;
}

static int trop_lent(const struct Depot *d, ULONG taille) { return d->debit && taille / DEPOT_TICS > d->debit; }

void depot_ouvrir(struct Depot *d, LONG mio, ULONG laisser)
{
    APTR avant;
    BPTR f;
    ULONG tete[3];
    int k;
    d->e = NULL;
    d->nb = d->places = d->change = d->echecs = 0;
    d->total = d->rang = d->debit = 0;
    d->limite = mio <= 0 ? 0 : (ULONG)(mio > 1024 ? 1024 : mio) << 20;
    if (!d->limite) return;
    avant = depot_taire();
    if ((f = Open((CONST_STRPTR)INDEX, MODE_OLDFILE))) {
        if (Read(f, tete, sizeof(tete)) == sizeof(tete) && tete[0] == MARQUE_INDEX && tete[1] < 20000 && agrandir(d, (int)tete[1])) {
            LONG n = Read(f, d->e, tete[1] * sizeof(struct EntreeDepot));
            d->nb = n > 0 ? (int)(n / (LONG)sizeof(struct EntreeDepot)) : 0;
        }
        Close(f);
        if (d->nb) d->debit = tete[2];
        for (k = 0; k < d->nb; k++) {
            d->total += d->e[k].taille;
            if (d->e[k].vue > d->rang) d->rang = d->e[k].vue;
        }
    }
    if ((f = Lock((CONST_STRPTR)"PROGDIR:", ACCESS_READ))) {
        struct InfoData *i = (struct InfoData *)AllocVec(sizeof(*i), MEMF_PUBLIC | MEMF_CLEAR);
        if (i && Info(f, i)) {
            ULONG libre = (ULONG)(i->id_NumBlocks - i->id_NumBlocksUsed) / 2 * (i->id_BytesPerBlock ? i->id_BytesPerBlock / 4 : 128);
            libre = libre > 0x1FFFFFFFUL ? 0x7FFFFFFFUL : libre * 4;     /* la moitié de ce qui reste, sans dépasser 32 bits */
            if (i->id_DiskState != ID_VALIDATED) d->limite = 0;          /* protégé */
            else if (libre < 0x40000000UL) {
                ULONG place = d->total + libre;
                if (libre < laisser) place = place + libre > laisser + 1048576UL ? place + libre - laisser : 1048576UL;   /* il rend même une partie de ce qu'il a */
                if (d->limite > place) d->limite = place;
            }
        }
        if (i) FreeVec(i);
        UnLock(f);
    }
    depot_reparler(avant);
}

int depot_trouver(struct Depot *d, const char *adresse, char *nom)
{
    ULONG cle[2], ici = heure_unix();
    struct EntreeDepot *e;
    nom[0] = 0;
    if (!d->limite) return 0;
    depot_cles(adresse, cle);
    if (!(e = entree_de(d, cle))) return 0;
    if (e->jusque <= ici || trop_lent(d, e->taille)) return 0;   /* le nouveau prendra sa place */
    e->vue = ++d->rang;
    d->change = 1;
    depot_nommer(cle, nom);
    return 1;
}

int depot_place(struct Depot *d, const char *adresse, ULONG taille, char *nom, char effacer[DEPOT_EFFACER][DEPOT_NOM], int *nb)
{
    ULONG cle[2];
    struct EntreeDepot *e;
    taille += 1024;                                      /* son en-tête, son bloc de dossier et ses blocs d'extension */
    *nb = 0;
    if (!d->limite || d->echecs > 2 || taille > d->limite / 2 || trop_lent(d, taille) || !agrandir(d, d->nb + 1)) return -1;
    depot_cles(adresse, cle);
    if ((e = entree_de(d, cle)) != NULL) retirer(d, e);  /* le même nom : réécrit */
    while (d->total + taille > d->limite) {
        struct EntreeDepot *vieux = NULL;
        int k;
        if (*nb == DEPOT_EFFACER) return 0;
        for (k = 0; k < d->nb; k++) if (!vieux || d->e[k].vue < vieux->vue) vieux = &d->e[k];
        if (!vieux) return -1;
        depot_nommer(vieux->cle, effacer[(*nb)++]);
        retirer(d, vieux);
    }
    depot_nommer(cle, nom);
    return 1;
}

void depot_noter(struct Depot *d, const char *adresse, ULONG taille, ULONG jusque)
{
    struct EntreeDepot *e;
    ULONG cle[2];
    depot_cles(adresse, cle);
    if ((e = entree_de(d, cle)) != NULL) retirer(d, e);
    if (!agrandir(d, d->nb + 1)) return;
    e = &d->e[d->nb++];
    e->cle[0] = cle[0];
    e->cle[1] = cle[1];
    e->taille = taille + 1024;
    e->jusque = jusque;
    e->vue = ++d->rang;
    d->total += e->taille;
    d->change = 1;
}

void depot_mesurer(struct Depot *d, ULONG n, ULONG tics)
{
    if (n >= 65536UL && tics >= 2 && n / tics > d->debit) d->debit = n / tics, d->change = 1;   /* plusieurs lectures à la fois : au moins */
}

void depot_oublier(struct Depot *d, const char *adresse)
{
    struct EntreeDepot *e;
    ULONG cle[2];
    depot_cles(adresse, cle);
    if ((e = entree_de(d, cle)) != NULL) retirer(d, e);
}

int depot_ecarter(struct Depot *d, const char *adresse, char *nom)
{
    struct EntreeDepot *e;
    ULONG cle[2];
    depot_cles(adresse, cle);
    if (!(e = entree_de(d, cle))) return 0;
    depot_nommer(cle, nom);
    retirer(d, e);
    return 1;
}

void depot_ecrire_index(struct Depot *d)
{
    ULONG tete[3] = {MARQUE_INDEX, (ULONG)d->nb, d->debit};
    APTR avant;
    BPTR f;
    if (!d->change || !d->limite || d->echecs > 2) return;
    avant = depot_taire();
    if ((f = Open((CONST_STRPTR)INDEX, MODE_NEWFILE))) {
        LONG n = (LONG)((ULONG)d->nb * sizeof(struct EntreeDepot));
        int bon = Write(f, tete, sizeof(tete)) == sizeof(tete) && (!n || Write(f, d->e, n) == n);
        if (!Close(f)) bon = 0;
        if (!bon) DeleteFile((CONST_STRPTR)INDEX);
        d->change = !bon;
    }
    depot_reparler(avant);
}

/* Tout ce qui est dans le tiroir, connu de l'index ou non. */
static void vider_tiroir(const char *nom, int prof)
{
    struct FileInfoBlock *i = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    char dedans[80];
    int k, j, encore = i != NULL;
    while (encore) {                                     /* un nom à la fois : effacer pendant ExNext n'est pas sûr */
        BPTR l = Lock((CONST_STRPTR)nom, ACCESS_READ);
        encore = 0;
        if (!l) break;
        if (Examine(l, i) && ExNext(l, i)) encore = 1;
        UnLock(l);
        if (!encore) break;
        for (k = 0; nom[k]; k++) dedans[k] = nom[k];
        dedans[k++] = '/';
        for (j = 0; i->fib_FileName[j] && k < (int)sizeof(dedans) - 1; j++) dedans[k++] = (char)i->fib_FileName[j];
        dedans[k] = 0;
        if (i->fib_DirEntryType > 0 && prof) vider_tiroir(dedans, prof - 1);
        if (!DeleteFile((CONST_STRPTR)dedans)) break;
    }
    if (i) FreeDosObject(DOS_FIB, i);
}

void depot_vider(struct Depot *d)
{
    APTR avant = depot_taire();
    vider_tiroir(TIROIR, 1);
    depot_reparler(avant);
    d->nb = d->change = d->echecs = 0;
    d->total = 0;
}

void depot_fermer(struct Depot *d)
{
    depot_ecrire_index(d);
    if (d->e) FreeVec(d->e);
    d->e = NULL;
    d->nb = d->places = 0;
    d->limite = 0;
}

UBYTE *depot_lire(const char *nom, const char *adresse, char *type, int place_type, ULONG *n, ULONG *jusque, ULONG *tics)
{
    struct LectureDepot l;
    struct DateStamp a0, a1;
    UBYTE *o = NULL;
    DateStamp(&a0);
    type[0] = 0;
    *n = 0;
    if (!depot_commencer(&l, nom, adresse, type, place_type, heure_unix())) {
        type[0] = 0;
        return NULL;
    }
    if (l.gzip) {                                        /* un script : pas pour ici */
        depot_finir(&l);
        type[0] = 0;
        return NULL;
    }
    *n = l.reste;
    *jusque = l.jusque;
    if ((o = (UBYTE *)AllocVec(l.reste + 1, MEMF_ANY)) != NULL && (depot_suite(&l, o, l.reste) < 0 || depot_suite(&l, o, 1) < 0)) {
        FreeVec(o);
        o = NULL;
        *n = 0;
    }
    depot_finir(&l);
    DateStamp(&a1);
    *tics = (ULONG)((a1.ds_Minute - a0.ds_Minute) * 3000L + a1.ds_Tick - a0.ds_Tick);
    if (o) o[*n] = 0;
    else type[0] = 0;
    return o;
}

struct Bout *depot_lire_bouts(const char *nom, const char *adresse, char *type, int place_type, ULONG *n, ULONG *jusque, ULONG *tics, UBYTE *gzip)
{
    struct LectureDepot l;
    struct DateStamp a0, a1;
    struct Bout *premier = NULL, **fin = &premier, *b;
    LONG lu = 1;
    DateStamp(&a0);
    type[0] = 0;
    *n = 0;
    if (!depot_commencer(&l, nom, adresse, type, place_type, heure_unix())) {
        type[0] = 0;
        return NULL;
    }
    *n = l.reste;
    *jusque = l.jusque;
    *gzip = l.gzip;
    while (l.reste && lu > 0) {
        ULONG place = l.reste < BOUT_OCTETS ? (l.reste + 3) & ~3UL : BOUT_OCTETS;
        if (!(b = bout_prendre(&place))) break;
        *fin = b;
        fin = &b->suivant;
        if ((lu = depot_suite(&l, b->o, place)) > 0) b->n = (ULONG)lu;
    }
    if (lu > 0 && !l.reste) lu = depot_suite(&l, (UBYTE *)&a1, 4) < 0 ? -1 : 1;   /* sa somme de contrôle */
    if (lu < 0) *n = 0;
    if (lu < 0 || l.reste) {
        bouts_rendre(premier);
        premier = NULL;
        type[0] = 0;
    }
    depot_finir(&l);
    DateStamp(&a1);
    *tics = (ULONG)((a1.ds_Minute - a0.ds_Minute) * 3000L + a1.ds_Tick - a0.ds_Tick);
    return premier;
}

static void tiroir(const char *nom)
{
    BPTR l = CreateDir((CONST_STRPTR)nom);
    if (l) UnLock(l);
}

int depot_ecrire(const char *nom, const char *adresse, const char *type, const UBYTE *octets, const struct Bout *bouts, int gzip, ULONG n, ULONG jusque)
{
    struct TeteDepot t;
    BPTR f = Open((CONST_STRPTR)nom, MODE_NEWFILE);
    const struct Bout *b;
    int bon;
    if (!f) {                                            /* la première fois : ses tiroirs */
        char dedans[DEPOT_NOM];
        int k;
        tiroir(TIROIR);
        for (k = 0; k < (int)sizeof(TIROIR) + 1; k++) dedans[k] = nom[k];
        dedans[k] = 0;
        tiroir(dedans);
        if (!(f = Open((CONST_STRPTR)nom, MODE_NEWFILE))) return 0;
    }
    t.marque = gzip ? DEPOT_MARQUE_GZIP : DEPOT_MARQUE;
    t.n = n;
    t.jusque = jusque;
    t.somme = octets ? depot_somme(n, octets, n) : n;
    for (b = bouts; b; b = b->suivant) t.somme = depot_somme(t.somme, b->o, b->n);
    t.adresse = (UWORD)longueur(adresse);
    t.type = (UWORD)longueur(type);
    bon = Write(f, &t, sizeof(t)) == sizeof(t) && Write(f, (APTR)adresse, t.adresse) == t.adresse && Write(f, (APTR)type, t.type) == t.type &&
          (!octets || Write(f, (APTR)octets, (LONG)n) == (LONG)n);
    for (b = bouts; b && bon; b = b->suivant) bon = Write(f, (APTR)b->o, (LONG)b->n) == (LONG)b->n;
    if (!Close(f)) bon = 0;
    if (!bon) DeleteFile((CONST_STRPTR)nom);
    return bon;
}

int depot_deposer(struct Depot *d, const char *adresse, const char *type, const UBYTE *octets, ULONG n, ULONG jusque)
{
    char nom[DEPOT_NOM], effacer[DEPOT_EFFACER][DEPOT_NOM];
    int bon, nb, tours = 4;
    APTR avant;
    if (!d->limite) return 0;
    avant = depot_taire();
    do {
        bon = depot_place(d, adresse, n, nom, effacer, &nb);
        while (nb > 0) DeleteFile((CONST_STRPTR)effacer[--nb]);
    } while (!bon && --tours);
    if (bon > 0 && !(bon = depot_ecrire(nom, adresse, type, octets, NULL, 0, n, jusque))) d->echecs++;
    depot_reparler(avant);
    if (bon <= 0) return 0;
    depot_noter(d, adresse, n, jusque);
    return 1;
}
