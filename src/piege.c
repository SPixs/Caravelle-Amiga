/* piege.c : où le programme plante (essais, CARAVELLE_PIEGE seulement) : une exception du processeur dans une des tâches de Caravelle écrit
 * ses registres et le haut de sa pile dans SYS:S/Car.piege, puis la tâche s'endort, au lieu d'un redémarrage ; une alerte du système, dans
 * SYS:S/Car.alerte ; la dernière alerte d'avant ce démarrage, dans SYS:S/Car.derniere. `make OUT=… PLUS=-DCARAVELLE_PIEGE`. */
#ifdef CARAVELLE_PIEGE
#include <dos/dos.h>
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "piege.h"

extern char _stext[];
ULONG piege_regs[16], piege_num, piege_pc, piege_sr, piege_usp;
__attribute__((used)) void piege_dire(void)              /* en mode utilisateur, sur la pile de la tâche */
{
    ULONG o[256 + 24], *p = (ULONG *)piege_usp;
    struct Task *t = FindTask(NULL);
    BPTR f;
    int k;
    o[0] = piege_num;
    o[1] = piege_pc;
    o[2] = piege_sr;
    o[3] = (ULONG)_stext;
    for (k = 0; k < 16; k++) o[4 + k] = piege_regs[k];
    o[20] = (ULONG)t->tc_SPLower;
    o[21] = (ULONG)t->tc_SPUpper;
    o[22] = piege_usp;
    o[23] = (ULONG)t;
    for (k = 0; k < 256; k++) o[24 + k] = p + k < (ULONG *)t->tc_SPUpper || (ULONG)p < (ULONG)t->tc_SPLower ? p[k] : 0;
    if ((f = Open((CONST_STRPTR)"SYS:S/Car.piege", MODE_NEWFILE))) {
        Write(f, o, sizeof(o));
        Write(f, (APTR)(t->tc_Node.ln_Name ? t->tc_Node.ln_Name : "?"), 16);
        Close(f);
    }
    for (;;) Wait(0);
}
__asm__(
"   .text\n   .even\n   .globl _piege_code\n"
"_piege_code:\n"
"   movem.l %d0-%d7/%a0-%a7,_piege_regs\n"
"   move.l (%sp)+,_piege_num\n"
"   moveq #0,%d0\n"
"   move.w (%sp),%d0\n"
"   move.l %d0,_piege_sr\n"
"   move.l 2(%sp),_piege_pc\n"
"   move.l %usp,%a0\n"
"   move.l %a0,_piege_usp\n"
"   move.l #_piege_dire,2(%sp)\n"
"   clr.w 6(%sp)\n"
"   rte\n");
extern void piege_code(void);
extern struct ExecBase *SysBase;

/* Une alerte du système : son numéro, la tâche, sa pile ; écrite si la tâche peut parler à AmigaDOS. Puis la vraie alerte. */
static APTR alerte_avant;
static ULONG alerte_prise;
__attribute__((used)) __stdargs void alerte_dire(ULONG numero, ULONG *pile)
{
    static ULONG o[4 + 256];
    static char nom[40];
    struct Task *t = FindTask(NULL);
    BPTR f;
    int k;
    if (alerte_prise++) return;
    o[0] = numero;
    o[1] = (ULONG)_stext;
    o[2] = (ULONG)t;
    o[3] = (ULONG)pile;
    for (k = 0; k < 256; k++) o[4 + k] = pile[k];
    for (k = 0; k < 39 && t->tc_Node.ln_Name && t->tc_Node.ln_Name[k]; k++) nom[k] = t->tc_Node.ln_Name[k];
    if (t->tc_Node.ln_Type != NT_PROCESS) return;
    if ((f = Open((CONST_STRPTR)"SYS:S/Car.alerte", MODE_NEWFILE))) {
        Write(f, o, sizeof(o));
        Write(f, nom, sizeof(nom));
        Close(f);
    }
}
__asm__(
"   .text\n   .even\n"
"_alerte_code:\n"
"   movem.l %d0-%d7/%a0-%a6,-(%sp)\n"
"   pea 60(%sp)\n"
"   move.l %d7,-(%sp)\n"
"   jsr _alerte_dire\n"
"   addq.l #8,%sp\n"
"   movem.l (%sp)+,%d0-%d7/%a0-%a6\n"
"   move.l _alerte_avant,-(%sp)\n"
"   rts\n");
extern void alerte_code(void);

void piege_poser(void)
{
    FindTask(NULL)->tc_TrapCode = (APTR)piege_code;
    Forbid();
    if (!alerte_avant) {
        BPTR f;
        alerte_avant = SetFunction((struct Library *)SysBase, -108, (APTR)alerte_code);
        Permit();
        if ((f = Open((CONST_STRPTR)"SYS:S/Car.derniere", MODE_READWRITE))) {   /* celle d'avant ce démarrage */
            Seek(f, 0, OFFSET_END);
            Write(f, (APTR)SysBase->LastAlert, 16);
            Close(f);
        }
        return;
    }
    Permit();
}
#endif
