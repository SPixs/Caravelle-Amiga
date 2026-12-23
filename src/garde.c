/* garde.c : voir include/garde.h. */
#if defined(CARAVELLE_PIEGE) && defined(GARDE_H)
#include <dos/dos.h>
#include <exec/execbase.h>
#include <proto/dos.h>
#define MUR 64
#define MOTIF 0xA5A55A5AUL
struct Bloc { struct Bloc *suivant, *precedent; ULONG n, ligne; const char *ou; ULONG marque, reste[2]; ULONG mur[MUR / 4]; };
static struct Bloc *blocs;
static int dit;

static char *mot(char *d, const char *t) { while (*t) *d++ = *t++; return d; }
static char *nombre(char *d, ULONG v, int base) { char b[12]; int k = 0; do b[k++] = "0123456789abcdef"[v % (ULONG)base]; while (v /= (ULONG)base); while (k) *d++ = b[--k]; return d; }

static void dire(const char *quoi, const struct Bloc *b, LONG ecart, ULONG v, const char *ou, int ligne)
{
    static char l[600];
    char *d = l;
    BPTR f;
    if (dit++ > 90) return;
    d = mot(d, quoi); d = mot(d, " ");
    if (b) { d = mot(d, b->ou); d = mot(d, ":"); d = nombre(d, b->ligne, 10); d = mot(d, " de "); d = nombre(d, b->n, 10); d = mot(d, " octets en "); d = nombre(d, (ULONG)(b + 1), 16); }
    d = mot(d, " ecart "); d = nombre(d, (ULONG)ecart, 10); d = mot(d, " vaut "); d = nombre(d, v, 16); d = mot(d, " vu en "); d = mot(d, ou); d = mot(d, ":"); d = nombre(d, (ULONG)ligne, 10);
    d = mot(d, " tache "); d = mot(d, FindTask(NULL)->tc_Node.ln_Name ? FindTask(NULL)->tc_Node.ln_Name : "?"); *d++ = '\n';
    if ((f = Open((CONST_STRPTR)"SYS:S/Car.garde", MODE_READWRITE))) { Seek(f, 0, OFFSET_END); Write(f, l, d - l); Close(f); }
}

static int examiner(struct Bloc *b, LONG *ecart, ULONG *v)
{
    ULONG *f = (ULONG *)((UBYTE *)(b + 1) + ((b->n + 3) & ~3UL));
    int k;
    if (b->marque != MOTIF) return *ecart = -1000, *v = b->marque, 1;
    for (k = 0; k < MUR / 4; k++) if (b->mur[k] != MOTIF) return *ecart = k * 4 - MUR, *v = b->mur[k], b->mur[k] = MOTIF, 1;
    for (k = 0; k < MUR / 4; k++) if (f[k] != MOTIF) return *ecart = (LONG)((b->n + 3) & ~3UL) + k * 4, *v = f[k], f[k] = MOTIF, 1;
    return 0;
}

void *garde_prendre(ULONG n, ULONG genre, const char *ou, int ligne)
{
    ULONG t = sizeof(struct Bloc) + ((n + 3) & ~3UL) + MUR, *f;
    struct Bloc *b = (struct Bloc *)exec_prendre(t, genre);
    int k;
    if (!b) return NULL;
    b->n = n; b->ligne = (ULONG)ligne; b->ou = ou; b->marque = MOTIF;
    for (k = 0; k < MUR / 4; k++) b->mur[k] = MOTIF;
    for (f = (ULONG *)((UBYTE *)(b + 1) + ((n + 3) & ~3UL)), k = 0; k < MUR / 4; k++) f[k] = MOTIF;
    if (!(genre & MEMF_CLEAR)) for (f = (ULONG *)(b + 1), t = n / 4; t--;) *f++ = 0xC0DEDBADUL;
    Forbid();
    b->suivant = blocs; b->precedent = NULL;
    if (blocs) blocs->precedent = b;
    blocs = b;
    Permit();
    return b + 1;
}

void garde_rendre(void *p, const char *ou, int ligne)
{
    struct Bloc *b = (struct Bloc *)p - 1;
    ULONG v, t, *f;
    LONG e;
    if (!p) return;
    if (b->marque != MOTIF) { dire("RENDU INCONNU", NULL, (LONG)p, b->marque, ou, ligne); return; }
    if (examiner(b, &e, &v)) dire("DEBORDE", b, e, v, ou, ligne);
    Forbid();
    if (b->suivant) b->suivant->precedent = b->precedent;
    if (b->precedent) b->precedent->suivant = b->suivant;
    else blocs = b->suivant;
    Permit();
    b->marque = 0xDEADBEEFUL;
    for (f = (ULONG *)p, t = b->n / 4; t--;) *f++ = 0xDEADBEEFUL;
    exec_rendre(b);
}

void garde_verifier(const char *ou, int ligne)
{
    struct Bloc *b;
    LONG e = 0;
    ULONG v = 0;
    Forbid();
    for (b = blocs; b && !examiner(b, &e, &v); b = b->suivant) {}
    Permit();
    if (b) dire("DEBORDE", b, e, v, ou, ligne);
}

/* Les listes de mémoire libre d'exec : un morceau dont l'en-tête ne tient pas debout. */
void garde_listes(const char *ou, int ligne)
{
    extern struct ExecBase *SysBase;
    struct MemHeader *h;
    ULONG mauvais = 0, tete = 0, total = 0, contenu[32];
    int k;
    Forbid();
    for (h = (struct MemHeader *)SysBase->MemList.lh_Head; h->mh_Node.ln_Succ && !mauvais; h = (struct MemHeader *)h->mh_Node.ln_Succ) {
        struct MemChunk *c, *avant = NULL;
        total = 0;
        for (c = h->mh_First; c; avant = c, c = c->mc_Next) {
            if ((ULONG)c & 7 || (APTR)c < h->mh_Lower || (APTR)c >= h->mh_Upper || (avant && (UBYTE *)c <= (UBYTE *)avant + avant->mc_Bytes) || !c->mc_Bytes ||
                c->mc_Bytes & 7 || (UBYTE *)c + c->mc_Bytes > (UBYTE *)h->mh_Upper) { mauvais = (ULONG)(avant ? avant : c); tete = (ULONG)c; break; }
            total += c->mc_Bytes;
        }
        if (!mauvais && total != h->mh_Free) mauvais = 1, tete = total;
    }
    if (mauvais > 1) for (k = 0; k < 32; k++) contenu[k] = ((ULONG *)mauvais)[k - 8];
    Permit();
    if (mauvais) {
        dire("LISTE ABIMEE", NULL, (LONG)mauvais, tete, ou, ligne);
        if (mauvais > 1) for (k = 0; k < 32; k++) dire("  contenu", NULL, (k - 8) * 4, contenu[k], "", 0);
    }
}

void garde_pile(int debut)
{
    struct Task *t = FindTask(NULL);
    ULONG *p = (ULONG *)(((ULONG)t->tc_SPLower + 3) & ~3UL), *ici = (ULONG *)(ULONG)&t;
    if (debut) { while ((ULONG)p + 512 < (ULONG)ici) *p++ = MOTIF; return; }
    {                                                    /* le plus long morceau intact, et où */
        ULONG *q = p, *fin = ici, *mieux = p, long_ = 0;
        while (q < fin) {
            ULONG *d = q;
            while (q < fin && *q == MOTIF) q++;
            if ((ULONG)(q - d) > long_) long_ = (ULONG)(q - d), mieux = d;
            q++;
        }
        dire("PILE INTACTE", NULL, (LONG)(long_ * 4), (ULONG)mieux - (ULONG)t->tc_SPLower, "", 0);
    }
    while (*p == MOTIF) p++;
    dire("PILE", NULL, (LONG)((ULONG)p - (ULONG)t->tc_SPLower), (ULONG)t->tc_SPUpper - (ULONG)t->tc_SPLower, "", 0);
}
#endif
