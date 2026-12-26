/* telecharge_disque.c : un fichier du réseau rangé sur le disque (telecharge_disque.h). */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/var.h>
#include <libraries/asl.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/asl.h>
#include "langue.h"
#include "telecharge_disque.h"

static int copier(char *d, int taille, const char *t)
{
    int n = 0;
    while (t[n] && n < taille - 1) d[n] = t[n], n++;
    d[n] = 0;
    return n;
}

int question(struct Window *fenetre, const char *texte, const char *oui, const char *non)
{
    struct EasyStruct q = {sizeof(struct EasyStruct), 0, (UBYTE *)"Caravelle", (UBYTE *)"%s", (UBYTE *)"%s|%s"};
    ULONG args[3];
    args[0] = (ULONG)texte;
    args[1] = (ULONG)oui;
    args[2] = (ULONG)non;
    return EasyRequestArgs(fenetre, &q, NULL, args) == 1;
}

/* Un fichier ou un tiroir de ce nom dans t->tiroir. */
static int existe(struct Telechargement *t, const char *nom)
{
    char complet[TELE_TIROIR + FICHIER_NOM];
    BPTR verrou;
    copier(complet, sizeof(complet), t->tiroir);
    if (!AddPart((STRPTR)complet, (CONST_STRPTR)nom, sizeof(complet)) || !(verrou = Lock((CONST_STRPTR)complet, ACCESS_READ))) return 0;
    UnLock(verrou);
    return 1;
}

/* Le sélecteur d'asl.library ; sans elle, le fichier va dans t->tiroir. */
static int demander_ou(struct Telechargement *t, struct Window *fenetre)
{
    struct Screen *s = fenetre->WScreen;
    LONG l = s->Width / 3 < 320 ? 320 : s->Width / 3, h = s->Height * 2 / 3;
    struct FileRequester *q;
    char nom[FICHIER_NOM];
    int pris;
    if (!AslBase) AslBase = OpenLibrary((CONST_STRPTR)"asl.library", 39);   /* rendue en quittant */
    if (!AslBase) return 1;
    q = AllocAslRequestTags(ASL_FileRequest, ASLFR_Window, (ULONG)fenetre, ASLFR_SleepWindow, TRUE, ASLFR_TitleText, (ULONG)TEXTE(ENREGISTRER_SOUS),
                            ASLFR_InitialLeftEdge, (s->Width - l) / 2, ASLFR_InitialTopEdge, (s->Height - h) / 2, ASLFR_InitialWidth, l, ASLFR_InitialHeight, h,
                            ASLFR_RejectIcons, TRUE, ASLFR_DoSaveMode, TRUE, ASLFR_InitialDrawer, (ULONG)t->tiroir, ASLFR_InitialFile, (ULONG)t->nom, TAG_END);
    if (!q) return 1;
    pris = AslRequest(q, NULL) && q->fr_File[0];
    if (pris) {
        copier(t->tiroir, sizeof(t->tiroir), (const char *)q->fr_Drawer);
        copier(nom, sizeof(nom), (const char *)FilePart(q->fr_File));
        copier(t->nom, sizeof(t->nom), nom);
    }
    FreeAslRequest(q);
    return pris && t->nom[0];
}

int tele_choisir(struct Telechargement *t, struct Window *fenetre, const char *nom)
{
    struct Process *moi = (struct Process *)FindTask(NULL);
    APTR avant = moi->pr_WindowPtr;
    char seul[TELE_TIROIR], complet[TELE_TIROIR + FICHIER_NOM];
    int direct = GetVar((CONST_STRPTR)"CaravelleTiroir", (STRPTR)seul, sizeof(seul), 0) > 0, numero, r = 1;
    t->f = 0;
    t->erreur = 0;
    t->ecrits = 0;
    t->remplacer = 0;
    copier(t->nom, sizeof(t->nom), nom);
    if (direct) copier(t->tiroir, sizeof(t->tiroir), seul);
    else if (!t->tiroir[0]) copier(t->tiroir, sizeof(t->tiroir), "RAM:");
    moi->pr_WindowPtr = (APTR)-1;                        /* ni « Insérez le volume » ni « Disque plein » : t->erreur le dira */
    if (direct) {
        for (numero = 2; existe(t, t->nom) && numero < 1000; numero++) fichier_numerote(t->nom, nom, numero);
        if (existe(t, t->nom)) r = 0;
    } else {
        do r = demander_ou(t, fenetre);
        while (r && (t->remplacer = existe(t, t->nom)) && !question(fenetre, TEXTE(EXISTE_DEJA), TEXTE(REMPLACER), TEXTE(AUTRE_NOM)));
    }
    if (r) {
        fichier_partiel(t->partiel, t->nom);
        for (numero = 2; existe(t, t->partiel) && numero < 1000; numero++) {   /* celui d'un autre téléchargement */
            char autre[FICHIER_NOM];
            fichier_numerote(autre, t->nom, numero);
            fichier_partiel(t->partiel, autre);
        }
        copier(complet, sizeof(complet), t->tiroir);
        if (AddPart((STRPTR)complet, (CONST_STRPTR)t->partiel, sizeof(complet))) t->f = Open((CONST_STRPTR)complet, MODE_NEWFILE);
        if (!t->f) {
            t->erreur = IoErr();
            r = -1;
        }
    }
    moi->pr_WindowPtr = avant;
    return r;
}

int tele_ecrire(struct Telechargement *t, const UBYTE *octets, LONG n)
{
    struct Process *moi = (struct Process *)FindTask(NULL);
    APTR avant = moi->pr_WindowPtr;
    moi->pr_WindowPtr = (APTR)-1;
    if (Write(t->f, (APTR)octets, n) == n) t->ecrits += (ULONG)n;
    else if (!(t->erreur = IoErr())) t->erreur = ERROR_DISK_FULL;
    moi->pr_WindowPtr = avant;
    return !t->erreur;
}

int tele_finir(struct Telechargement *t, int entier)
{
    struct Process *moi = (struct Process *)FindTask(NULL);
    APTR avant = moi->pr_WindowPtr;
    char complet[TELE_TIROIR + FICHIER_NOM], voulu[TELE_TIROIR + FICHIER_NOM];
    if (!t->f) return 0;
    moi->pr_WindowPtr = (APTR)-1;
    if (!Close(t->f) && !t->erreur) t->erreur = IoErr();
    t->f = 0;
    copier(complet, sizeof(complet), t->tiroir);
    copier(voulu, sizeof(voulu), t->tiroir);
    AddPart((STRPTR)complet, (CONST_STRPTR)t->partiel, sizeof(complet));
    AddPart((STRPTR)voulu, (CONST_STRPTR)t->nom, sizeof(voulu));
    entier = entier && !t->erreur;
    if (entier) {
        if (t->remplacer) DeleteFile((CONST_STRPTR)voulu);
        if (!Rename((CONST_STRPTR)complet, (CONST_STRPTR)voulu)) {
            t->erreur = IoErr();
            entier = 0;
        }
    }
    if (!entier) DeleteFile((CONST_STRPTR)complet);
    moi->pr_WindowPtr = avant;
    return entier;
}
