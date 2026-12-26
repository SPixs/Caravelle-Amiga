/* scripts_page.c : voir scripts_page.h (sonde S173). */
#include <dos/dostags.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "scripts_page.h"

static void copier(char *d, const char *t, int taille)
{
    int k;
    for (k = 0; t && t[k] && k < taille - 1; k++) d[k] = t[k];
    d[k] = 0;
}

void scripts_source(struct ScriptsPage *s, const UBYTE *t, ULONG n)
{
    if (s->n + n > s->place) {
        ULONG p = s->place ? s->place * 2 : 65536;
        UBYTE *q;
        if (s->n && !s->source) return;                  /* déjà perdue */
        while (p < s->n + n) p *= 2;
        q = p <= SCRIPTS_SOURCE && AvailMem(MEMF_FAST) > 5 * p ? (UBYTE *)AllocVec(p, MEMF_ANY) : NULL;
        if (q && s->n) CopyMem(s->source, q, s->n);
        if (s->source) FreeVec(s->source);
        s->source = q;
        s->place = q ? p : 0;
        if (!q) {
            s->n = 1;
            return;
        }
    }
    CopyMem((APTR)t, s->source + s->n, n);
    s->n += n;
}

static void envoyer(struct ScriptsPage *s)
{
    struct OrdreJs *o = &s->js.ordre;
    o->msg.mn_Node.ln_Type = NT_MESSAGE;
    o->msg.mn_Length = sizeof(*o);
    o->msg.mn_ReplyPort = s->js.port;
    s->js.arret = 0;
    s->perime = 0;
    s->occupe = 1;
    if (s->lance) PutMsg(s->js.ici, &o->msg);
}

void scripts_oublier(struct ScriptsPage *s, struct Ressources *r)
{
    if (s->source) FreeVec(s->source);
    s->source = NULL;
    s->n = s->place = 0;
    s->nb_file = 0;
    s->vus = s->prevus = 0;
    if (s->occupe) {
        s->perime = 1;
        s->js.arret = 1;
        res_besoin_lacher(r);
    } else if (s->la) {                                  /* sa mémoire, tout de suite */
        s->js.ordre.genre = ORDRE_OUBLIER;
        envoyer(s);
        s->perime = 1;
    }
    s->la = 0;
}

int scripts_lancer(struct ScriptsPage *s, struct MsgPort *port, const char *adresse, const char *agent, int utf8, int largeur, int hauteur, ULONG memoire)
{
    struct OrdreJs *o = &s->js.ordre;
    if (s->absent || s->occupe || !s->source) return 0;
    s->js.port = port;
    s->js.version = LIAISON_VERSION;
    o->genre = ORDRE_PAGE;
    copier(o->adresse, adresse, sizeof(o->adresse));
    o->agent = agent;
    o->html = s->tenue = s->source;
    o->n = s->n;
    s->source = NULL;
    s->place = 0;
    o->utf8 = (WORD)utf8;
    o->largeur = (WORD)largeur;
    o->hauteur = (WORD)hauteur;
    o->memoire = memoire;
    o->patience = 30000;
    o->total = 150000;
    o->mesures = 24;
    if (!s->lance) {
        BPTR code = LoadSeg((CONST_STRPTR)"PROGDIR:Caravelle.js"), sans, vers;
        struct Process *p = NULL;
        char a[12];
        ULONG v = (ULONG)&s->js;
        int k;
        for (k = 0; k < 8; k++, v <<= 4) a[k] = "0123456789ABCDEF"[v >> 28];
        a[8] = '\n';
        a[9] = 0;
        s->js.ici = NULL;
        envoyer(s);                                      /* il y trouvera son premier ordre */
        sans = Open((CONST_STRPTR)"NIL:", MODE_OLDFILE);
        vers = Open((CONST_STRPTR)"NIL:", MODE_NEWFILE);
        if (code && sans && vers)
            p = CreateNewProcTags(NP_Seglist, (ULONG)code, NP_FreeSeglist, TRUE, NP_Cli, TRUE, NP_CommandName, (ULONG)"Caravelle.js", NP_Name, (ULONG)"Caravelle scripts",
                                  NP_Arguments, (ULONG)a, NP_Input, (ULONG)sans, NP_Output, (ULONG)vers, NP_StackSize, 1200000UL, NP_Priority, (ULONG)-1L, TAG_END);
        if (!p) {
            if (sans) Close(sans);
            if (vers) Close(vers);
            if (code) UnLoadSeg(code);
            s->occupe = 0;
            s->absent = 1;
            FreeVec(s->tenue);
            s->tenue = NULL;
            return 0;
        }
        s->lance = 1;
        return 1;
    }
    envoyer(s);
    return 1;
}

static void suivant(struct ScriptsPage *s)
{
    struct OrdreJs *o = &s->js.ordre;
    int k;
    if (s->occupe || !s->la || !s->nb_file) return;
    o->genre = s->file[0].genre;
    o->numero = s->file[0].numero;
    copier(o->valeur, s->file[0].valeur, sizeof(o->valeur));
    s->nb_file--;
    for (k = 0; k < s->nb_file; k++) s->file[k] = s->file[k + 1];
    envoyer(s);
}

void scripts_ordre(struct ScriptsPage *s, int genre, LONG numero, const char *valeur)
{
    if (!s->la || s->nb_file == SCRIPTS_ORDRES) return;
    s->file[s->nb_file].genre = (UWORD)genre;
    s->file[s->nb_file].numero = numero;
    copier(s->file[s->nb_file++].valeur, valeur, sizeof(s->file[0].valeur));
    suivant(s);
}

static void vider(struct ScriptsPage *s)                 /* ce que l'ordre fini tenait */
{
    struct OrdreJs *o = &s->js.ordre;
    while (o->sortie) {
        struct MorceauJs *m = o->sortie;
        o->sortie = m->suivant;
        FreeVec(m);
    }
    if (o->aller) FreeVec(o->aller);
    if (s->tenue && s->js.ordre.html) FreeVec(s->tenue);   /* Caravelle.js l'a rendu, sinon (lu, js/amiga.c) */
    o->sortie = NULL;
    o->aller = NULL;
    s->tenue = NULL;
}

int scripts_message(struct ScriptsPage *s, struct Ressources *r, struct Message *m)
{
    if (m == &s->js.besoin.msg) {
        if (s->perime || s->js.arret) {
            s->js.besoin.statut = 0;
            ReplyMsg(m);
        } else {
            res_besoin(r, &s->js.besoin);
        }
        return 1;
    }
    if (m != &s->js.ordre.msg) return 0;
    s->occupe = 0;
    if (s->js.ordre.genre == ORDRE_OUBLIER || s->js.ordre.genre == ORDRE_FIN || s->js.ordre.rendu == -2) res_prets_rendus(r);
    if (s->js.ordre.genre == ORDRE_FIN || s->js.ordre.rendu == -2) s->lance = 0, s->absent = 1;
    if (!s->perime) return 2;
    vider(s);
    if (!s->absent && s->js.ordre.genre != ORDRE_OUBLIER) {   /* la page qu'il tenait n'est plus là */
        s->js.ordre.genre = ORDRE_OUBLIER;
        envoyer(s);
        s->perime = 1;
    }
    return 1;
}

/* La page que le programme tient ne servira pas : sa mémoire. */
void scripts_refuser(struct ScriptsPage *s)
{
    vider(s);
    s->nb_file = 0;
    s->la = 0;
    if (s->absent || s->occupe) return;
    s->js.ordre.genre = ORDRE_OUBLIER;
    envoyer(s);
    s->perime = 1;
}

void scripts_rendre(struct ScriptsPage *s)
{
    vider(s);
    suivant(s);
}

void scripts_fermer(struct ScriptsPage *s, struct Ressources *r, struct MsgPort *port)
{
    struct Message *m;
    scripts_oublier(s, r);
    while (s->occupe || s->lance) {
        if (!s->occupe) {
            s->js.ordre.genre = ORDRE_FIN;
            envoyer(s);
            s->perime = 1;
        }
        WaitPort(port);
        while ((m = GetMsg(port))) {
            unsigned numero;
            const struct Chargement *c;
            if (!scripts_message(s, r, m)) res_message(r, m, &numero, &c);
            else if (!s->lance) break;
        }
    }
}
