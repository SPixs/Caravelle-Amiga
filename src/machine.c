/* machine.c : le relevé de la machine (machine.h). Rien n'y vient des disques ni du réseau, sauf la présence de deux bibliothèques. */
#include <cybergraphics/cybergraphics.h>
#include <dos/datetime.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <libraries/Picasso96.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include "langue.h"
#include "machine.h"
#include "textes.h"
#define __NOLIBBASE__                                    /* les bases d'ici : ouvertes et rendues dans cette page */
#include <proto/cybergraphics.h>
#include <proto/Picasso96.h>
#include <proto/timer.h>

struct Texte { char t[160]; int n; };

static void mots(struct Texte *d, const char *t) { while (*t && d->n < (int)sizeof(d->t) - 1) d->t[d->n++] = *t++; d->t[d->n] = 0; }

static void nombre(struct Texte *d, ULONG v, int base)
{
    char c[12];
    int k = sizeof(c) - 1;
    c[k] = 0;
    do c[--k] = "0123456789ABCDEF"[v % (ULONG)base]; while (v /= (ULONG)base);
    mots(d, c + k);
}

static void dire(const struct Machine *m, const char *nom, struct Texte *d)
{
    m->ligne(m->ctx, nom, d->t);
    d->n = 0;
    d->t[0] = 0;
}

static void version(struct Texte *d, const struct Library *l)
{
    nombre(d, l->lib_Version, 10);
    mots(d, ".");
    nombre(d, l->lib_Revision, 10);
}

/* « nom 40.12 », ou « nom : absente ». */
static void bibliotheque(struct Texte *d, const char *nom, ULONG v)
{
    struct Library *l = OpenLibrary((CONST_STRPTR)nom, v);
    mots(d, nom);
    mots(d, " ");
    if (l) version(d, l), CloseLibrary(l);
    else mots(d, TEXTE(ABSENTE));
}

static void memoire(struct Texte *d, ULONG sorte)
{
    nombre(d, AvailMem(sorte) >> 10, 10);
    mots(d, " / ");
    nombre(d, AvailMem(sorte | MEMF_TOTAL) >> 10, 10);
    mots(d, " ");
    mots(d, TEXTE(KIO));
}

static void processeur(struct Texte *d)
{
    UWORD f = SysBase->AttnFlags;
    mots(d, f & 0x80 ? "68060" : f & AFF_68040 ? "68040" : f & AFF_68030 ? "68030" : f & AFF_68020 ? "68020" : "68000");
    mots(d, f & (AFF_68881 | AFF_68882 | AFF_FPU40) ? " + FPU" : ", ");
    if (!(f & (AFF_68881 | AFF_68882 | AFF_FPU40))) mots(d, TEXTE(SANS_FPU));
    mots(d, ", ");
    mots(d, GfxBase->ChipRevBits0 & GFXF_AA_LISA ? "AGA" : GfxBase->ChipRevBits0 & (GFXF_HR_AGNUS | GFXF_HR_DENISE) ? "ECS" : "OCS");
    mots(d, GfxBase->DisplayFlags & PAL ? " PAL" : " NTSC");
}

/* La bibliothèque qui tient cet écran, le nom de sa carte et l'ordre des couleurs dans un pixel. */
static void graphique(struct Texte *d, struct BitMap *b, ULONG mode)
{
    static const char *const p96[] = {"planar", "CLUT", "R8G8B8", "B8G8R8", "R5G6B5PC", "R5G5B5PC", "A8R8G8B8", "A8B8G8R8", "R8G8B8A8", "B8G8R8A8", "R5G6B5", "R5G5B5", "B5G6R5PC", "B5G5R5PC"};
    static const char *const cgx[] = {"LUT8", "RGB15", "BGR15", "RGB15PC", "BGR15PC", "RGB16", "BGR16", "RGB16PC", "BGR16PC", "RGB24", "BGR24", "ARGB32", "BGRA32", "RGBA32"};
    struct Library *P96Base = OpenLibrary((CONST_STRPTR)"Picasso96API.library", 2), *CyberGfxBase = OpenLibrary((CONST_STRPTR)"cybergraphics.library", 40);
    int tenu = 0;
    if (P96Base) {
        mots(d, "Picasso96API ");
        version(d, P96Base);
        if (p96GetBitMapAttr(b, P96BMA_ISP96)) {
            ULONG f = p96GetBitMapAttr(b, P96BMA_RGBFORMAT);
            STRPTR nom = NULL;
            tenu = 1;
            mots(d, ", ");
            mots(d, f < sizeof(p96) / sizeof(p96[0]) ? p96[f] : "?");
            if (p96GetBoardDataTags(p96GetModeIDAttr(mode, P96IDA_BOARDNUMBER), P96BD_BoardName, (ULONG)&nom, TAG_END) > 0 && nom) mots(d, ", "), mots(d, (const char *)nom);
        }
        CloseLibrary(P96Base);
    }
    if (CyberGfxBase) {
        mots(d, P96Base ? " ; cybergraphics " : "cybergraphics ");
        version(d, CyberGfxBase);
        if (!tenu && GetCyberMapAttr(b, CYBRMATTR_ISCYBERGFX)) {
            ULONG f = GetCyberMapAttr(b, CYBRMATTR_PIXFMT);
            tenu = 1;
            mots(d, ", ");
            mots(d, f < sizeof(cgx) / sizeof(cgx[0]) ? cgx[f] : "?");
        }
        CloseLibrary(CyberGfxBase);
    }
    if (!tenu) mots(d, P96Base || CyberGfxBase ? " ; " : ""), mots(d, TEXTE(PUCES_AMIGA));
}

/* Un calcul toujours le même, de quoi reconnaître une machine ralentie ou un JIT éteint. */
#define TOURS 40000L
#define TEMOIN 279UL                                     /* ses millisecondes sur un A1200 à 14 MHz avec de la Fast, dans un émulateur qui en a les temps */
static ULONG calcul(void)
{
    static UBYTE t[256];
    ULONG x = 0x12345678UL;
    LONG k;
    for (k = 0; k < TOURS; k++) {
        x = (x >> 1) ^ (x & 1 ? 0xEDB88320UL : 0);
        t[x & 255] += (UBYTE)k;
        x += t[(x >> 8) & 255];
    }
    return x;
}

static ULONG microsecondes(struct Device *TimerBase, struct EClockVal *a)   /* depuis a, qui devient maintenant */
{
    struct EClockVal b;
    ULONG f = ReadEClock(&b), d = b.ev_lo - a->ev_lo;
    *a = b;
    return d > 4000000UL ? d / (f / 1000) * 1000 : d * 1000 / (f / 1000);
}

ULONG machine_calcul(struct Device *TimerBase)
{
    struct EClockVal a;
    volatile ULONG garde;
    if (!TimerBase) return 0;
    ReadEClock(&a);
    garde = calcul();
    (void)garde;
    return microsecondes(TimerBase, &a);
}

static void duree(struct Texte *d, ULONG us)
{
    nombre(d, us / 1000, 10);
    mots(d, ".");
    nombre(d, us / 100 % 10, 10);
    mots(d, " ms");
}

void machine_decrire(const struct Machine *m)
{
    struct Texte d = {"", 0};
    const struct Screen *s = m->fenetre->WScreen;
    struct BitMap *b = s->RastPort.BitMap;
    ULONG mode = GetVPModeID((struct ViewPort *)&s->ViewPort);
    struct NameInfo nom;
    struct DateTime quand = {{0}};
    char jour[LEN_DATSTRING] = "", heure[LEN_DATSTRING] = "";
    volatile ULONG garde;

    processeur(&d);
    dire(m, TEXTE(PROCESSEUR), &d);
    mots(&d, "Kickstart ");
    nombre(&d, SysBase->LibNode.lib_Version, 10);
    mots(&d, ".");
    nombre(&d, SysBase->SoftVer, 10);
    {
        struct Library *l = OpenLibrary((CONST_STRPTR)"version.library", 0);
        if (l) mots(&d, ", Workbench "), version(&d, l), CloseLibrary(l);
    }
    dire(m, TEXTE(SYSTEME), &d);
    mots(&d, "Chip ");
    memoire(&d, MEMF_CHIP);
    mots(&d, ", Fast ");
    memoire(&d, MEMF_FAST);
    dire(m, TEXTE(MEMOIRE_LIBRE), &d);

    nombre(&d, s->Width, 10);
    mots(&d, " x ");
    nombre(&d, s->Height, 10);
    mots(&d, ", ");
    nombre(&d, GetBitMapAttr(b, BMA_DEPTH), 10);
    mots(&d, " bits, ");
    if (GetDisplayInfoData(NULL, (UBYTE *)&nom, sizeof(nom), DTAG_NAME, mode) > sizeof(struct QueryHeader)) mots(&d, (const char *)nom.Name), mots(&d, ", ");
    mots(&d, "$");
    nombre(&d, mode, 16);
    dire(m, TEXTE(ECRAN), &d);
    graphique(&d, b, mode);
    dire(m, TEXTE(GRAPHIQUE), &d);
    mots(&d, m->rendu);
    dire(m, TEXTE(RENDU), &d);

    if (m->horloge) {
        struct EClockVal t = {0, 0};
        ULONG us;
        microsecondes(m->horloge, &t);
        garde = calcul();
        (void)garde;
        us = microsecondes(m->horloge, &t);
        mots(&d, TEXTE(CALCUL));
        mots(&d, " ");
        duree(&d, us);
        mots(&d, " (A1200 14 MHz : ");
        nombre(&d, TEMOIN, 10);
        mots(&d, " ms)");
        if (m->copier) {
            microsecondes(m->horloge, &t);
            m->copier(m->copie);
            us = microsecondes(m->horloge, &t);
            mots(&d, ", ");
            mots(&d, TEXTE(COPIE));
            mots(&d, " ");
            duree(&d, us);
        }
        dire(m, TEXTE(VITESSE), &d);
    }
    bibliotheque(&d, "bsdsocket.library", 4);
    mots(&d, ", ");
    bibliotheque(&d, "rivagehttp.library", 2);
    dire(m, TEXTE(RESEAU_NOM), &d);
    DateStamp(&quand.dat_Stamp);
    quand.dat_Format = FORMAT_INT;                       /* 26-12-23 : sans mots à traduire */
    quand.dat_StrDate = (STRPTR)jour;
    quand.dat_StrTime = (STRPTR)heure;
    if (DateToStr(&quand)) mots(&d, jour), mots(&d, " "), mots(&d, heure);
    dire(m, TEXTE(HORLOGE_NOM), &d);
}
