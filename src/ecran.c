/* ecran.c : l'écran public, sa géométrie et la mesure des textes (ecran.h). */
#include <proto/graphics.h>
#include <proto/intuition.h>
#include "ecran.h"

BOOL ecran_ouvrir(struct Ecran *e)
{
    e->facteur = 1;
    e->dri = NULL;
    e->ecran = LockPubScreen(NULL);
    if (e->ecran) e->dri = GetScreenDrawInfo(e->ecran);
    if (!e->dri) {
        ecran_fermer(e);                       /* l'écran a pu être verrouillé : il est rendu */
        return FALSE;
    }
    e->facteur = e->dri->dri_Resolution.Y < 2 * e->dri->dri_Resolution.X ? 2 : 1;
    return TRUE;
}

void ecran_fermer(struct Ecran *e)
{
    /* Le DrawInfo appartient à l'écran : il est rendu pendant que l'écran est encore verrouillé. */
    if (e->dri) FreeScreenDrawInfo(e->ecran, e->dri);
    if (e->ecran) UnlockPubScreen(NULL, e->ecran);
    e->dri = NULL;
    e->ecran = NULL;
}

WORD texte_largeur(struct RastPort *rp, const char *texte)
{
    /* Sans strlen, ni libc ni libnix. GCC 16 change la forme while (texte[n]) n++ en un appel à strlen, pas
       celle-ci : tests/amiga-new.sh vérifie que ecran.o n'attend que IntuitionBase et GfxBase. */
    const char *fin = texte;
    while (*fin) fin++;
    return TextLength(rp, (CONST_STRPTR)texte, fin - texte);
}

WORD texte_ligne_de_base(const struct RastPort *rp, WORD haut, WORD hauteur)
{
    return haut + (hauteur - rp->TxHeight) / 2 + rp->TxBaseline;
}
