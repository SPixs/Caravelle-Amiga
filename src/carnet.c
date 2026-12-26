/* carnet.c : les petits fichiers gardés d'une séance à l'autre (carnet.h). */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include "carnet.h"

/* Aucune requête « Insérez le volume » ni « Disque protégé ». */
static APTR taire(void)
{
    struct Process *moi = (struct Process *)FindTask(NULL);
    APTR avant = moi->pr_WindowPtr;
    moi->pr_WindowPtr = (APTR)-1;
    return avant;
}
static void reparler(APTR avant) { ((struct Process *)FindTask(NULL))->pr_WindowPtr = avant; }

static void neuf(const char *nom, char *t, int taille)
{
    int n = 0, k;
    while (nom[n] && n < taille - 6) t[n] = nom[n], n++;
    for (k = 0; ".neuf"[k]; k++) t[n++] = ".neuf"[k];
    t[n] = 0;
}

LONG carnet_lire(const char *nom, char *sortie, LONG taille)
{
    char autre[64];
    APTR avant = taire();
    BPTR f = Open((CONST_STRPTR)nom, MODE_OLDFILE);
    LONG n = 0;
    neuf(nom, autre, sizeof(autre));
    if (!f) f = Open((CONST_STRPTR)autre, MODE_OLDFILE); /* la machine s'est arrêtée entre l'effacement et le changement de nom */
    if (f) {
        n = Read(f, sortie, taille);
        Close(f);
    }
    reparler(avant);
    return n > 0 ? n : 0;
}

int carnet_ecrire(const char *nom, const char *octets, LONG n)
{
    char autre[64];
    APTR avant = taire();
    BPTR f;
    int bon = 0;
    neuf(nom, autre, sizeof(autre));
    if ((f = Open((CONST_STRPTR)autre, MODE_NEWFILE))) {
        bon = Write(f, (APTR)octets, n) == n;
        bon &= Close(f) != 0;
        if (bon) {
            DeleteFile((CONST_STRPTR)nom);
            bon = Rename((CONST_STRPTR)autre, (CONST_STRPTR)nom) != 0;
        } else {
            DeleteFile((CONST_STRPTR)autre);
        }
    }
    reparler(avant);
    return bon;
}
