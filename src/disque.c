/* disque.c : les pages du disque (disque.h, S167). Dans la tâche d'un chargeur : exec.library et dos.library, sans libc. */
#include <dos/dosextens.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "chargeur.h"
#include "disque.h"
#include "rivagehttp.h"

#define NOM 512
#define ENTREES 4000                                     /* un tiroir plus rempli est montré jusque-là */

/* --- un tampon qui grandit --- */

static int ajouter(struct Disque *d, const char *t)
{
    int n = 0;
    while (t[n]) n++;
    if (d->n + n > d->taille) {
        ULONG taille = d->taille ? d->taille * 2 : 4096;
        UBYTE *neuf;
        while (taille < d->n + n) taille *= 2;
        if (!(neuf = AllocVec(taille, MEMF_ANY))) return 0;
        if (d->tete) {
            CopyMem(d->tete, neuf, d->n);
            FreeVec(d->tete);
        }
        d->tete = neuf;
        d->taille = taille;
    }
    CopyMem((APTR)t, d->tete + d->n, (ULONG)n);
    d->n += n;
    return 1;
}

/* Un texte en Latin-1, écrit en ASCII pour du HTML : la page n'a pas à dire son codage. */
static int echapper(struct Disque *d, const char *t)
{
    int bien = 1;
    for (; *t && bien; t++) {
        UBYTE c = (UBYTE)*t;
        char s[8];
        if (c == '<' || c == '&' || c == '"' || c >= 0x7F || c < ' ') {
            s[0] = '&', s[1] = '#', s[2] = (char)('0' + c / 100), s[3] = (char)('0' + c / 10 % 10), s[4] = (char)('0' + c % 10), s[5] = ';', s[6] = 0;
        } else {
            s[0] = (char)c, s[1] = 0;
        }
        bien = ajouter(d, s);
    }
    return bien;
}

static int lien(struct Disque *d, const char *nom)       /* « <a href=…> » vers ce nom AmigaDOS */
{
    struct Url u;
    char a[CHARGEUR_ADRESSE];
    if (url_fichier(nom, &u) != URL_OK || url_ecrire(&u, a, sizeof(a)) < 0) return ajouter(d, "<a>");
    return ajouter(d, "<a href=\"") && echapper(d, a) && ajouter(d, "\">");
}

static int debut(struct Disque *d, const char *nom)
{
    return ajouter(d, "<!DOCTYPE html><title>") && echapper(d, nom) && ajouter(d, "</title>");
}

/* --- un tiroir, les volumes --- */

struct Entree { struct Entree *suivante; LONG octets; char tiroir, nom[1]; };

static int minuscule(char c) { return (c >= 'A' && c <= 'Z') || ((UBYTE)c >= 0xC0 && (UBYTE)c <= 0xDE && (UBYTE)c != 0xD7) ? (UBYTE)c + 32 : (UBYTE)c; }

/* Les tiroirs d'abord, puis par nom, sans tenir compte des majuscules. */
static int avant(const struct Entree *a, const struct Entree *b)
{
    const char *p = a->nom, *q = b->nom;
    if (a->tiroir != b->tiroir) return a->tiroir;
    while (*p && minuscule(*p) == minuscule(*q)) p++, q++;
    return minuscule(*p) <= minuscule(*q);
}

static struct Entree *entree(APTR reserve, const char *nom, int n, int tiroir, LONG octets)
{
    struct Entree *e = AllocPooled(reserve, sizeof(struct Entree) + n);
    if (!e) return NULL;
    e->suivante = NULL;
    e->octets = octets;
    e->tiroir = (char)tiroir;
    CopyMem((APTR)nom, e->nom, (ULONG)n);
    e->nom[n] = 0;
    return e;
}

/* Un tri par fusion : la liste coupée en deux, chaque moitié triée. */
static struct Entree *trier(struct Entree *l, int n)
{
    struct Entree *m = l, *r = NULL, **fin = &r;
    int k;
    if (n < 2) {
        if (l) l->suivante = NULL;
        return l;
    }
    for (k = 0; k < n / 2; k++) m = m->suivante;
    m = trier(m, n - n / 2);
    l = trier(l, n / 2);
    while (l && m) {
        struct Entree **p = avant(l, m) ? &l : &m;
        *fin = *p;
        *p = (*p)->suivante;
        fin = &(*fin)->suivante;
    }
    *fin = l ? l : m;
    return r;
}

static int est_icone(const char *t, int n)               /* « .info » */
{
    static const char fin[] = ".info";
    int k;
    if (n < 5) return 0;
    for (k = 0; k < 5; k++) if (minuscule(t[n - 5 + k]) != fin[k]) return 0;
    return 1;
}

static int lister(struct Disque *d, const char *nom, struct Entree *l)
{
    char complet[NOM + 128], chiffres[12];
    int n = 0, base, bien;
    while (nom[n]) n++;
    CopyMem((APTR)nom, complet, (ULONG)n);
    base = n;
    bien = debut(d, n ? nom : "AmigaDOS") && ajouter(d, "<style>body{margin:16px 24px}td{padding:2px 24px 2px 0}</style><h1>") && echapper(d, n ? nom : "AmigaDOS") &&
           ajouter(d, "</h1><table>");
    if (n && bien) {                                     /* le tiroir au-dessus, ou la liste des volumes */
        int k = nom[n - 1] == ':' ? 0 : n;
        while (k && nom[k - 1] != '/' && nom[k - 1] != ':') k--;
        if (k && nom[k - 1] == '/') k--;
        complet[k] = 0;
        bien = ajouter(d, "<tr><td>") && lien(d, complet) && ajouter(d, "..</a>");
        CopyMem((APTR)nom, complet, (ULONG)n);
        if (nom[n - 1] != ':') complet[base++] = '/';
    }
    for (; l && bien; l = l->suivante) {
        int k;
        for (k = 0; l->nom[k] && base + k < (int)sizeof(complet) - 1; k++) complet[base + k] = l->nom[k];
        complet[base + k] = 0;
        bien = ajouter(d, "<tr><td>") && lien(d, complet) && echapper(d, l->nom) && ajouter(d, l->tiroir && n ? "/</a>" : "</a>");
        if (bien && !l->tiroir) {
            ULONG v = (ULONG)l->octets;
            chiffres[k = sizeof(chiffres) - 1] = 0;
            do chiffres[--k] = (char)('0' + v % 10); while (v /= 10);
            bien = ajouter(d, "<td align=right>") && ajouter(d, chiffres + k);
        }
    }
    return bien && ajouter(d, "</table>");
}

static LONG tiroir(struct Disque *d, const char *nom, BPTR verrou, struct FileInfoBlock *fib)
{
    APTR reserve = CreatePool(MEMF_ANY, 8192, 1024);
    struct Entree *l = NULL, *e = NULL;
    int nb = 0, bien = reserve != NULL;
    if (verrou) {
        while (bien && nb < ENTREES && ExNext(verrou, fib)) {
            int n = 0;
            while (fib->fib_FileName[n]) n++;
            if (est_icone(fib->fib_FileName, n)) continue;
            if (!(e = entree(reserve, fib->fib_FileName, n, fib->fib_DirEntryType > 0, fib->fib_Size))) bien = 0;
            else e->suivante = l, l = e, nb++;
        }
    } else if (bien) {
        struct DosList *v = LockDosList(LDF_VOLUMES | LDF_READ);
        while (bien && (v = NextDosEntry(v, LDF_VOLUMES | LDF_READ))) {
            const UBYTE *b = (const UBYTE *)BADDR(v->dol_Name);
            char t[258];
            int n = b[0];
            CopyMem((APTR)(b + 1), t, (ULONG)n);
            t[n] = ':';
            if (!(e = entree(reserve, t, n + 1, 1, 0))) bien = 0;
            else e->suivante = l, l = e, nb++;
        }
        UnLockDosList(LDF_VOLUMES | LDF_READ);
    }
    bien = bien && lister(d, nom, trier(l, nb));
    if (reserve) DeletePool(reserve);
    return bien ? 200 : RH_MEMORY;
}

/* --- un fichier --- */

static int finit(const char *t, const char *const *fins)  /* l'extension du nom est-elle dans cette liste ? */
{
    int n = 0, k, i;
    while (t[n]) n++;
    for (k = n; k && t[k - 1] != '.' && t[k - 1] != '/' && t[k - 1] != ':'; k--) {}
    if (!k || t[k - 1] != '.') return 0;
    for (; *fins; fins++) {
        for (i = 0; (*fins)[i] && minuscule(t[k + i]) == (*fins)[i]; i++) {}
        if (!(*fins)[i] && !t[k + i]) return 1;
    }
    return 0;
}

/* Du HTML, à ses 1 024 premiers octets : la première balise est une de celles qui commencent une page. 1 ; 0 : un texte ; -1 : ni l'un ni l'autre. */
static int deviner(const UBYTE *t, LONG n)
{
    static const char *const debuts[] = {"<!doctype", "<html", "<head", "<title", "<body", "<meta", "<h1", "<!--", "<a ", "<p>", "<center", "<table", NULL};
    LONG i;
    int k, j;
    for (i = 0; i < n; i++) if (!t[i] || (t[i] < ' ' && t[i] != '\n' && t[i] != '\r' && t[i] != '\t' && t[i] != '\f' && t[i] != 27)) return -1;
    if (n >= 3 && t[0] == 0xEF && t[1] == 0xBB) t += 3, n -= 3;
    for (i = 0; i < n && (t[i] == ' ' || t[i] == '\n' || t[i] == '\r' || t[i] == '\t'); i++) {}
    for (k = 0; debuts[k]; k++) {
        for (j = 0; debuts[k][j] && i + j < n && minuscule((char)t[i + j]) == debuts[k][j]; j++) {}
        if (!debuts[k][j]) return 1;
    }
    return 0;
}

/* Le début d'un fichier sans « charset » est-il en Latin-1 plutôt qu'en UTF-8 ? Oui s'il n'a que de l'ASCII, ou des octets qui ne font pas de l'UTF-8 : c'est
   le cas de presque tous les textes et des vieilles pages de l'Amiga. */
static int latin(const UBYTE *t, LONG n)
{
    static const char mot[] = "charset";
    LONG i;
    int k, suites = 0;
    for (i = 0; i < n; i++) {
        for (k = 0; mot[k] && i + k < n && minuscule((char)t[i + k]) == mot[k]; k++) {}
        if (!mot[k]) return 0;
    }
    for (i = 0; i < n; i++) {
        if (t[i] < 0x80) continue;
        k = t[i] >= 0xC2 && t[i] < 0xE0 ? 1 : (t[i] & 0xF0) == 0xE0 ? 2 : t[i] >= 0xF0 && t[i] < 0xF5 ? 3 : 0;
        if (!k) return 1;
        while (k-- && ++i < n) if ((t[i] & 0xC0) != 0x80) return 1;
        suites++;
    }
    return !suites;
}

LONG disque_ouvrir(struct Disque *d, const char *chemin, int brut, ULONG *octets, char *type)
{
    static const char *const pages[] = {"html", "htm", "xhtml", "shtml", NULL};
    static const char *const images[] = {"jpg", "jpeg", "png", "gif", "webp", "svg", NULL};
    char nom[NOM];
    struct FileInfoBlock *fib;
    BPTR verrou = 0;
    LONG statut = CHARGEUR_ABSENT;
    int n = url_nom_fichier(chemin, nom, sizeof(nom));
    d->f = 0;
    d->tete = NULL;
    d->taille = d->n = d->pos = 0;
    d->texte = 0;
    *octets = 0;
    if (n < 0) return CHARGEUR_ABSENT;
    if (!(fib = AllocDosObject(DOS_FIB, NULL))) return RH_MEMORY;
    if (!n) {
        if (!brut) statut = tiroir(d, nom, 0, fib);
    } else if ((verrou = Lock((CONST_STRPTR)nom, ACCESS_READ)) && Examine(verrou, fib)) {
        if (fib->fib_DirEntryType > 0) {
            if (!brut) statut = tiroir(d, nom, verrou, fib);
        } else if (!brut && finit(nom, images)) {        /* seule sur sa page, qui la demandera */
            statut = debut(d, nom) && ajouter(d, "<img src=\"\">") ? 200 : RH_MEMORY;
            if (statut == 200) {
                struct Url u;
                char a[CHARGEUR_ADRESSE];
                d->n -= 2;
                if (url_fichier(nom, &u) != URL_OK || url_ecrire(&u, a, sizeof(a)) < 0) statut = CHARGEUR_ABSENT;
                else if (!echapper(d, a) || !ajouter(d, "\">")) statut = RH_MEMORY;
            }
        } else if ((d->f = Open((CONST_STRPTR)nom, MODE_OLDFILE))) {
            statut = 200;
            *octets = (ULONG)fib->fib_Size;
            if (!brut) {
                static const char codage[] = "text/html; charset=windows-1252";
                UBYTE t[8192];
                LONG lus = Read(d->f, t, sizeof(t));
                int quoi = lus < 0 ? -1 : finit(nom, pages) ? 1 : deviner(t, lus < 1024 ? lus : 1024), k;
                Seek(d->f, 0, OFFSET_BEGINNING);
                if (quoi >= 0 && latin(t, lus)) for (k = 0; k < (int)sizeof(codage); k++) type[k] = codage[k];
                if (quoi < 0) statut = CHARGEUR_ILLISIBLE;
                else if (!quoi) {
                    d->texte = 1;
                    *octets = 0;                         /* la page en fera plus */
                    if (!debut(d, nom) || !ajouter(d, "<pre>\n")) statut = RH_MEMORY;
                }
            }
        }
    }
    if (verrou) UnLock(verrou);
    FreeDosObject(DOS_FIB, fib);
    if (statut != 200) disque_fermer(d);
    return statut;
}

LONG disque_lire(struct Disque *d, UBYTE *t, ULONG n)
{
    LONG lus, i;
    ULONG k = 0;
    UBYTE *s;
    if (d->pos < d->n) {
        if (n > d->n - d->pos) n = d->n - d->pos;
        CopyMem(d->tete + d->pos, t, n);
        d->pos += n;
        return (LONG)n;
    }
    if (!d->f) return 0;
    if (!d->texte) {
        lus = Read(d->f, t, (LONG)n);
        return lus < 0 ? RH_IO : lus;
    }
    /* Lu au bout du tampon, écrit depuis le début : un caractère en donne cinq au plus. */
    s = t + n - n / 5;
    lus = Read(d->f, s, (LONG)(n / 5));
    if (lus < 0) return RH_IO;
    for (i = 0; i < lus; i++) {
        UBYTE c = s[i];
        if (c == '<' || c == '&') {
            t[k++] = '&';
            if (c == '<') t[k++] = 'l', t[k++] = 't';
            else t[k++] = 'a', t[k++] = 'm', t[k++] = 'p';
            t[k++] = ';';
        } else {
            t[k++] = c;
        }
    }
    return (LONG)k;
}

void disque_fermer(struct Disque *d)
{
    if (d->f) Close(d->f);
    if (d->tete) FreeVec(d->tete);
    d->f = 0;
    d->tete = NULL;
}
