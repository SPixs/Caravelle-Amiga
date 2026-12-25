/* rvb.c : la zone de la page en vraies couleurs, sur un écran RTG ordinaire (rvb.h). Tout ce qui touche à Picasso96 et à CyberGraphX est ici. */
#include <exec/memory.h>
#include <cybergraphics/cybergraphics.h>
#include <libraries/Picasso96.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/cybergraphics.h>
#include <proto/Picasso96.h>
#include "rvb.h"

struct Library *P96Base, *CyberGfxBase;
#define RESTE (4UL * 1024UL * 1024UL)                    /* ce que le moteur d'une page demande au moins : en dessous, le rendu simplifié */

static UBYTE *pixels;
static LONG pas;
static int raison;

static int carte(const struct Screen *s)                 /* une bibliothèque qui sait écrire sur cet écran, ouverte */
{
    struct BitMap *b = s->RastPort.BitMap;
#ifndef CARAVELLE_SANS_P96                               /* un essai : par cybergraphics.library seulement */
    if ((P96Base = OpenLibrary((CONST_STRPTR)"Picasso96API.library", 2)) != NULL) {
        if (p96GetBitMapAttr(b, P96BMA_ISP96)) return 1;
        CloseLibrary(P96Base);
        P96Base = NULL;
    }
#endif
    if ((CyberGfxBase = OpenLibrary((CONST_STRPTR)"cybergraphics.library", 40)) != NULL) {
        if (GetCyberMapAttr(b, CYBRMATTR_ISCYBERGFX)) return 1;
        CloseLibrary(CyberGfxBase);
        CyberGfxBase = NULL;
    }
    return 0;
}

int rvb_ouvrir(const struct Screen *s, int largeur, int hauteur)
{
    raison = RVB_PLANS;
    if (GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH) <= 8 || largeur < 1 || hauteur < 1) return 0;
    raison = RVB_BIBLIOTHEQUE;
    if (!carte(s)) return 0;
    raison = RVB_MEMOIRE;
    pas = 3L * largeur;
    pixels = AllocVec((ULONG)pas * (ULONG)hauteur, MEMF_ANY | MEMF_CLEAR);
    if (pixels && AvailMem(MEMF_FAST) >= RESTE) return 1;
    rvb_fermer();
    return 0;
}

void rvb_fermer(void)
{
    if (pixels) FreeVec(pixels);
    pixels = NULL;
    if (P96Base) CloseLibrary(P96Base);
    if (CyberGfxBase) CloseLibrary(CyberGfxBase);
    P96Base = CyberGfxBase = NULL;
}

int rvb_raison(void) { return raison; }
UBYTE *rvb_pixels(void) { return pixels; }
LONG rvb_pas(void) { return pas; }

void rvb_presenter(struct RastPort *rp, int x, int y, int dx, int dy, int largeur, int hauteur)
{
    if (!pixels || largeur < 1 || hauteur < 1) return;
    if (P96Base) {
        struct RenderInfo r = {0};
        r.Memory = pixels;
        r.BytesPerRow = (WORD)pas;
        r.RGBFormat = RGBFB_R8G8B8;
        p96WritePixelArray(&r, (UWORD)x, (UWORD)y, rp, (UWORD)dx, (UWORD)dy, (UWORD)largeur, (UWORD)hauteur);
    } else
        WritePixelArray(pixels, (UWORD)x, (UWORD)y, (UWORD)pas, rp, (UWORD)dx, (UWORD)dy, (UWORD)largeur, (UWORD)hauteur, RECTFMT_RGB);
}
