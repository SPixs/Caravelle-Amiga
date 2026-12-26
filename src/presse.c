/* presse.c : le presse-papiers du système (presse.h). */
#include <exec/types.h>
#include <libraries/iffparse.h>
#include <proto/exec.h>
#include <proto/iffparse.h>
#include "presse.h"

#define ID_FTXT MAKE_ID('F', 'T', 'X', 'T')
#define ID_CHRS MAKE_ID('C', 'H', 'R', 'S')

struct Library *IFFParseBase;            /* ouverte le temps d'une copie */

static struct IFFHandle *ouvrir(LONG sens)
{
    struct IFFHandle *iff;
    if (!(IFFParseBase = OpenLibrary((CONST_STRPTR)"iffparse.library", 37))) return NULL;
    if ((iff = AllocIFF())) {
        if ((iff->iff_Stream = (ULONG)OpenClipboard(0))) {
            InitIFFasClip(iff);
            if (!OpenIFF(iff, sens)) return iff;
            CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
        }
        FreeIFF(iff);
    }
    CloseLibrary(IFFParseBase);
    return NULL;
}

static void fermer(struct IFFHandle *iff)
{
    CloseIFF(iff);
    CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
    FreeIFF(iff);
    CloseLibrary(IFFParseBase);
}

int presse_ecrire(const char *t, LONG n)
{
    struct IFFHandle *iff = ouvrir(IFFF_WRITE);
    int bien;
    if (!iff) return 0;
    bien = !PushChunk(iff, ID_FTXT, ID_FORM, IFFSIZE_UNKNOWN) && !PushChunk(iff, 0, ID_CHRS, IFFSIZE_UNKNOWN) &&
           WriteChunkBytes(iff, (APTR)t, n) == n && !PopChunk(iff) && !PopChunk(iff);
    fermer(iff);
    return bien;
}

LONG presse_lire(char *t, LONG taille)
{
    struct IFFHandle *iff = ouvrir(IFFF_READ);
    LONG n = 0, lu;
    t[0] = 0;
    if (!iff) return 0;
    if (!StopChunk(iff, ID_FTXT, ID_CHRS))
        while (n < taille - 1 && !ParseIFF(iff, IFFPARSE_SCAN)) {   /* un texte peut être en plusieurs morceaux */
            const struct ContextNode *c = CurrentChunk(iff);
            if (!c || c->cn_Type != ID_FTXT || c->cn_ID != ID_CHRS) continue;
            if ((lu = ReadChunkBytes(iff, t + n, taille - 1 - n)) > 0) n += lu;
        }
    t[n] = 0;
    fermer(iff);
    return n;
}
