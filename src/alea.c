/* alea.c : l'heure Unix et la graine de 32 octets que demande HTTPS (alea.h). */
#include <dos/dos.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include "alea.h"
#include "sha256.h"

/* Du 1er janvier 1970 au 1er janvier 1978, l'origine des dates d'AmigaDOS. */
#define AMIGA_EPOQUE 252460800UL

/* L'horloge de l'Amiga est prise pour l'heure UTC. Le fuseau de locale.library n'est pas appliqué : sur le disque
   Rivage sans préférences, loc_GMTOffset vaut -300 pour le pays « USA » (mesuré le 16/12/2026), ce qui contredit le
   sens donné par les Autodocs (positif vers l'ouest) ; tant que ce sens n'est pas vérifié, l'erreur est bornée au
   décalage du fuseau (une heure en France), sans gêne pour des certificats valables des semaines. */
unsigned long heure_unix(void)
{
    struct DateStamp d;
    DateStamp(&d);
    return AMIGA_EPOQUE + (unsigned long)d.ds_Days * 86400UL + (unsigned long)d.ds_Minute * 60UL +
           (unsigned long)d.ds_Tick / TICKS_PER_SECOND;
}

static struct Sha256 reservoir;
static int reservoir_ouvert;
static unsigned long compteur;

void alea_melanger(const void *d, unsigned long n)
{
    if (!reservoir_ouvert) {
        sha256_ouvrir(&reservoir);
        reservoir_ouvert = 1;
    }
    sha256_ajouter(&reservoir, d, n);
}

void alea_instant(void)
{
    ULONG v[6];
    struct DateStamp d;
    CurrentTime(&v[0], &v[1]);
    v[2] = (ULONG)VBeamPos();
    DateStamp(&d);
    v[3] = (ULONG)d.ds_Tick;
    v[4] = AvailMem(MEMF_ANY);
    v[5] = (ULONG)FindTask(NULL);
    alea_melanger(v, sizeof(v));
}

void alea_graine(unsigned char graine[32])
{
    alea_instant();
    struct Sha256 copie = reservoir;
    compteur++;
    sha256_ajouter(&copie, &compteur, sizeof(compteur));
    sha256_finir(&copie, graine);
    /* La graine rendue ne doit pas permettre de retrouver les suivantes : le réservoir avance. */
    alea_melanger(graine, 32);
}
