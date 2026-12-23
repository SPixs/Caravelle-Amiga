/* profil.c : où le 68k passe son temps (essais, CARAVELLE_MESURES seulement) : un processus prioritaire regarde, à intervalles courts,
 * l'instruction que l'interface allait exécuter. outils/profil.py en tire les fonctions, d'après les symboles du programme. */
#ifdef CARAVELLE_MESURES
#include <devices/timer.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "mesure.h"
#include "moteur.h"

#define PROFIL_POINTS 60000
static ULONG *points;
static volatile ULONG nb_points;
static volatile int profil_marche, profil_vit;
static struct Task *cible;
static ULONG debut_code, fin_code;

static void regarder(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct timerequest *t = port ? (struct timerequest *)CreateIORequest(port, sizeof(struct timerequest)) : NULL;
    if (t && !OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)t, 0)) {
        while (profil_vit) {
            t->tr_node.io_Command = TR_ADDREQUEST;
            t->tr_time.tv_secs = 0;
            t->tr_time.tv_micro = profil_marche ? 500 : 20000;
            DoIO((struct IORequest *)t);
            if (profil_marche && cible->tc_State == TS_READY && nb_points < PROFIL_POINTS) {
                const UBYTE *p = (const UBYTE *)cible->tc_SPReg;
                ULONG v = 0;
                int k;
                for (k = 0; k < 96; k += 2) {            /* le compteur de programme, le premier de ce que Switch a empilé */
                    v = *(const ULONG *)(p + k);
                    if (v >= debut_code && v < fin_code && !(v & 1)) break;
                }
                points[nb_points++] = k < 96 ? (v - debut_code) | (ULONG)k << 24 : 0xFFFFFFFFUL;
            }
        }
        CloseDevice((struct IORequest *)t);
    }
    if (t) DeleteIORequest((struct IORequest *)t);
    if (port) DeleteMsgPort(port);
    Forbid();
    profil_vit = -1;
}

/* debut, fin : les bornes du code du programme ; les points sont relatifs au début. */
int profil_ouvrir(ULONG debut, ULONG fin)
{
    if (points) return 1;
    if (!(points = AllocVec(PROFIL_POINTS * 4UL, MEMF_ANY))) return 0;
    cible = FindTask(NULL);
    debut_code = debut;
    fin_code = fin;
    profil_vit = 1;
    return CreateNewProcTags(NP_Entry, (ULONG)regarder, NP_StackSize, 8192, NP_Name, (ULONG)"profil", NP_Priority, 30, TAG_END) != NULL;
}

void profil_marcher(int oui) {
    nb_points = 0;
    profil_marche = oui;
}

void profil_ecrire(const char *nom)
{
    BPTR f;
    profil_marche = 0;
    if (points && (f = Open((CONST_STRPTR)nom, MODE_NEWFILE))) {
        Write(f, points, (LONG)(nb_points * 4));
        Close(f);
    }
}

void profil_fermer(void)
{
    if (profil_vit == 1) {
        profil_vit = 0;
        while (profil_vit != -1) Delay(2);
    }
    if (points) FreeVec(points);
    points = NULL;
}
#endif
