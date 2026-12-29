/* banc_image.c : chronomètre le décodeur JPEG du cœur sur l'Amiga (sonde S19).
 *
 *   banc_image FICHIER... [TRAME] [VIDE]
 *
 * Pour chaque fichier, chargé d'abord en mémoire, puis décodé aux échelles 1, 2, 4 et 8 (lignes rendues puis
 * jetées), le temps de l'horloge E de timer.device. Une ligne par fichier et par échelle :
 *   nom échelle largeur×hauteur millisecondes travail code
 * La somme de contrôle des pixels (comme les essais du cœur) permet de comparer au PC.
 * TRAME (sonde S20) : la palette de l'écran du bureau est relevée (stylos libres reconnus par ObtainPen, sans
 * changer leur couleur), les stylos libres sauf un sont demandés aux couleurs de palette_combler, puis chaque image
 * est décodée et tramée à l'échelle 1, deux fois : la table des couleurs est vide la première fois pour la première
 * image (ensuite déjà en partie remplie), puis remplie.
 * PNG et GIF (sonde S22) : un décodage à pleine taille, même ligne de résultat avec PNG ou GIF à la place de
 * l'échelle. VIDE : sans la somme de contrôle, pour chronométrer le décodeur seul. */
#include <devices/timer.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/timer.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <graphics/view.h>
#include "jpeg.h"
#include "trame.h"
#include "image.h"
#include "gif.h"
#include "png.h"

struct Device *TimerBase;
static ULONG somme;
static struct Palette palette;
static struct Trame trame;
static UBYTE stylos[4096];
static UBYTE precedente[3 * 4096];
static int tramer;                 /* 1 : chaque ligne ; 2 : la moyenne de deux lignes (hauteur divisée par deux) */

static unsigned long long maintenant(ULONG *frequence)
{
    struct EClockVal e;
    *frequence = ReadEClock(&e);
    return ((unsigned long long)e.ev_hi << 32) | e.ev_lo;
}

static int sans_somme;             /* VIDE : les lignes ne sont pas additionnées (le coût du décodeur seul) */

static int ligne(void *ctx, int y, const unsigned char *rvb, int largeur)
{
    int i;
    (void)ctx;
    (void)y;
    if (tramer == 2) {
        if (!(y & 1)) {
            for (i = 0; i < 3 * largeur; i++) precedente[i] = rvb[i];
            return 0;
        }
        for (i = 0; i < 3 * largeur; i++) precedente[i] = (UBYTE)((precedente[i] + rvb[i] + 1) >> 1);
        rvb = precedente;
    }
    if (tramer) {
        static unsigned voies[4096];
        for (i = 0; i < largeur; i++) voies[i] = VOIES(rvb[3 * i], rvb[3 * i + 1], rvb[3 * i + 2]);
        trame_ligne(&trame, voies, stylos);
        for (i = 0; i < largeur; i++) somme = somme * 31 + stylos[i];
        return 0;
    }
    if (sans_somme) return 0;
    for (i = 0; i < 3 * largeur; i++) somme = somme * 31 + rvb[i];
    return 0;
}

int main(void)
{
    LONG args[3] = {0, 0, 0};
    struct RDArgs *rd = ReadArgs("FICHIER/A/M,TRAME/S,VIDE/S", args, NULL);
    if (!rd) return RETURN_FAIL;
    struct timerequest tr;
    if (OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_ECLOCK, (struct IORequest *)&tr, 0)) {
        FreeArgs(rd);
        return RETURN_FAIL;
    }
    TimerBase = tr.tr_node.io_Device;
    struct Screen *ecran = NULL;
    LONG obtenus[8];
    int nobtenus = 0;
    sans_somme = args[2] != 0;
    if (args[1]) {
        ULONG frequence;
        unsigned long long t0 = maintenant(&frequence);
        ecran = LockPubScreen(NULL);
        if (!ecran) return RETURN_FAIL;
        struct ColorMap *cm = ecran->ViewPort.ColorMap;
        int n, libres = 0;
        palette_ouvrir(&palette);
        for (n = 0; n < 256 && n < cm->Count; n++) {
            ULONG rgb[3];
            GetRGB32(cm, n, 1, rgb);
            LONG p = ObtainPen(cm, n, rgb[0], rgb[1], rgb[2], PEN_EXCLUSIVE);   /* même couleur : rien ne change */
            if (p == n) {
                ReleasePen(cm, n);
                libres++;
                continue;
            }
            palette_ajouter(&palette, n, (int)(rgb[0] >> 24), (int)(rgb[1] >> 24), (int)(rgb[2] >> 24));
        }
        UBYTE ajout[8][3];
        unsigned long long t1 = maintenant(&frequence);
        int k, na = palette_combler(&palette, libres > 0 ? libres - 1 : 0, ajout);
        unsigned long long t2 = maintenant(&frequence);
        for (k = 0; k < na; k++) {
            LONG p = ObtainBestPen(cm, (ULONG)ajout[k][0] * 0x01010101UL, (ULONG)ajout[k][1] * 0x01010101UL,
                                   (ULONG)ajout[k][2] * 0x01010101UL, OBP_Precision, PRECISION_EXACT, TAG_END);
            if (p < 0) continue;
            obtenus[nobtenus++] = p;
            palette_ajouter(&palette, (int)p, ajout[k][0], ajout[k][1], ajout[k][2]);
        }
        unsigned long long t = maintenant(&frequence) - t0;
        ULONG controle = 0;
        for (n = 0; n < palette.nb; n++)
            controle = controle * 31 + ((ULONG)palette.rvb[n][0] << 16 | (ULONG)palette.rvb[n][1] << 8 | palette.rvb[n][2]);
        Printf("palette : %ld couleurs, %ld stylos libres, %ld obtenus, %ld ms (stylos %ld ms, combler %ld ms), "
               "contrôle %08lx\n", (LONG)palette.nb, (LONG)libres, (LONG)nobtenus,
               (LONG)(t * 1000ULL / frequence), (LONG)((t1 - t0) * 1000ULL / frequence),
               (LONG)((t2 - t1) * 1000ULL / frequence), controle);
    }
    STRPTR *noms = (STRPTR *)args[0];
    for (; *noms; noms++) {
        BPTR f = Open(*noms, MODE_OLDFILE);
        if (!f) continue;
        Seek(f, 0, OFFSET_END);
        LONG n = Seek(f, 0, OFFSET_BEGINNING);
        UBYTE *d = n > 0 ? AllocMem((ULONG)n, MEMF_ANY) : NULL;
        LONG lu = d ? Read(f, d, n) : 0;
        Close(f);
        if (!d || lu != n) continue;
        int e, format = image_format(d, (unsigned long)n);
        if (format == IMAGE_PNG || format == IMAGE_GIF) {   /* PNG et GIF (sonde S22) : un décodage, à pleine taille */
            static const unsigned char fond_png[3] = {187, 204, 221};
            struct PngInfo pi;
            struct GifInfo gi;
            int r = format == IMAGE_PNG ? png_info(d, (unsigned long)n, &pi) : gif_info(d, (unsigned long)n, &gi);
            unsigned long tr = format == IMAGE_PNG ? pi.travail : gi.travail;
            int l = format == IMAGE_PNG ? pi.largeur : gi.largeur, h = format == IMAGE_PNG ? pi.hauteur : gi.hauteur;
            void *travail = r == JPEG_OK ? AllocVec(tr, MEMF_ANY) : NULL;
            if (travail) {
                ULONG frequence;
                somme = 0;
                unsigned long long t0 = maintenant(&frequence);
                r = format == IMAGE_PNG ? png_decoder(d, (unsigned long)n, fond_png, travail, tr, ligne, NULL)
                                        : gif_decoder(d, (unsigned long)n, fond_png, travail, tr, ligne, NULL);
                unsigned long long t = maintenant(&frequence) - t0;
                FreeVec(travail);
                Printf("%s %s %ldx%ld %ld ms travail %ld code %ld somme %08lx\n", (ULONG)*noms,
                       (ULONG)(format == IMAGE_PNG ? "PNG" : "GIF"), (LONG)l, (LONG)h, (LONG)(t * 1000ULL / frequence),
                       (LONG)tr, (LONG)r, somme);
            } else {
                Printf("%s refusé %ld\n", (ULONG)*noms, (LONG)r);
            }
            FreeMem(d, (ULONG)n);
            continue;
        }
        if (args[1]) {
            struct JpegInfo info;
            int passe;
            if (jpeg_info(d, (unsigned long)n, 1, &info) == JPEG_OK && info.largeur <= 4096) {
                void *travail = AllocMem(info.travail, MEMF_ANY);
                unsigned *erreurs = AllocMem(sizeof(*erreurs) * info.largeur, MEMF_ANY);
                for (passe = 0; passe < 3; passe++) {
                    ULONG frequence;
                    trame_ouvrir(&trame, &palette, info.largeur, erreurs);
                    tramer = passe < 2 ? 1 : 2;
                    somme = 0;
                    unsigned long long t0 = maintenant(&frequence);
                    int r = jpeg_decoder(d, (unsigned long)n, 1, travail, info.travail, ligne, NULL);
                    unsigned long long t = maintenant(&frequence) - t0;
                    tramer = 0;
                    Printf("%s décodé et tramé (%s) %ld ms code %ld somme %08lx\n", (ULONG)*noms,
                           (ULONG)(passe == 0 ? "table vide" : passe == 1 ? "table remplie" : "moitié des lignes"),
                           (LONG)(t * 1000ULL / frequence), (LONG)r, somme);
                }
                FreeMem(erreurs, sizeof(*erreurs) * info.largeur);
                FreeMem(travail, info.travail);
                /* La chaîne de Caravelle (S21) : taille affichée = largeur × hauteur / 2 (écran Classic) ; d'abord
                   avec la table vide, comme à la première grande image d'une session, puis remplie. */
                int l = info.largeur, h = (info.hauteur + 1) / 2, erreur = 0;
                unsigned long t = image_travail(d, (unsigned long)n, l, h, &erreur);
                UBYTE *zone = t ? AllocVec(t, MEMF_ANY) : NULL, *px = AllocVec((ULONG)l * h, MEMF_ANY);
                if (zone && px) {
                    int froide;
                    for (froide = 1; froide >= 0; froide--) {
                        ULONG frequence;
                        if (froide) palette_vider(&palette);
                        unsigned long long t0 = maintenant(&frequence);
                        static const unsigned char fond[3] = {187, 204, 221};
                        int r = image_preparer(d, (unsigned long)n, l, h, &palette, zone, t, px, l, fond);
                        unsigned long long dt = maintenant(&frequence) - t0;
                        int vus[256], distincts = 0, i;
                        for (i = 0; i < 256; i++) vus[i] = 0;
                        for (i = 0; i < l * h; i++) if (!vus[px[i]]++) distincts++;
                        Printf("%s image_preparer %ldx%ld (%s) : code %ld, %ld ms, %ld stylos distincts, travail %ld\n",
                               (ULONG)*noms, (LONG)l, (LONG)h, (ULONG)(froide ? "table vide" : "table remplie"), (LONG)r,
                               (LONG)(dt * 1000ULL / frequence), (LONG)distincts, (LONG)t);
                    }
                } else {
                    Printf("%s image_preparer : travail %ld, erreur %ld\n", (ULONG)*noms, (LONG)t, (LONG)erreur);
                }
                if (zone) FreeVec(zone);
                if (px) FreeVec(px);
            }
        }
        for (e = 1; e <= 8; e *= 2) {
            struct JpegInfo info;
            int r = jpeg_info(d, (unsigned long)n, e, &info);
            if (r) {
                Printf("%s 1/%ld refusé %ld\n", (ULONG)*noms, (LONG)e, (LONG)r);
                break;
            }
            void *travail = AllocMem(info.travail, MEMF_ANY);
            ULONG frequence;
            somme = 0;
            unsigned long long t0 = maintenant(&frequence);
            r = jpeg_decoder(d, (unsigned long)n, e, travail, info.travail, ligne, NULL);
            unsigned long long t = maintenant(&frequence) - t0;
            FreeMem(travail, info.travail);
            Printf("%s 1/%ld %ldx%ld %ld ms travail %ld code %ld somme %08lx\n", (ULONG)*noms, (LONG)e,
                   (LONG)((info.largeur + e - 1) / e), (LONG)((info.hauteur + e - 1) / e),
                   (LONG)(t * 1000ULL / frequence), (LONG)info.travail, (LONG)r, somme);
        }
        FreeMem(d, (ULONG)n);
    }
    if (ecran) {
        int k;
        for (k = 0; k < nobtenus; k++) ReleasePen(ecran->ViewPort.ColorMap, (ULONG)obtenus[k]);
        UnlockPubScreen(NULL, ecran);
    }
    CloseDevice((struct IORequest *)&tr);
    FreeArgs(rd);
    return RETURN_OK;
}
