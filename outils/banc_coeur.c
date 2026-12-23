/* banc_coeur.c : chronomètre le cœur de Caravelle sur l'Amiga (sonde S12).
 *
 *   banc_coeur FICHIER... [GABARIT=description]
 *
 * Pour chaque fichier HTML, chargé d'abord en mémoire : E1 le décodage des octets seul, E2 la lecture HTML seule
 * (jetons comptés puis jetés), E3 la page entière (lecture, construction, mise en page), par morceaux de
 * 4 096 octets comme le réseau. Le temps vient de l'horloge E de timer.device. Une ligne par fichier :
 *   nom octets E1 E2 E3 (en nanosecondes par octet) lignes jetons mémoire_de_la_page
 * Le gabarit est celui de l'outil PC par défaut : chasse fixe de 8 pixels, 616 pixels, lignes de 10 ; ou celui d'une
 * description écrite par Caravelle (GABARIT=, S62 : les chasses de CaravelleA). E4 (S62) : la relecture, avec la
 * mesure des tableaux et la largeur de la page retenues par E3, quand la page la demande (page_a_relire). */
#include <exec/memory.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/timer.h>
#include "caracteres.h"
#include "description.h"
#include "html.h"
#include "page.h"
#include "sha256.h"

struct Device *TimerBase;

static unsigned long long maintenant(ULONG *frequence)
{
    struct EClockVal e;
    *frequence = ReadEClock(&e);
    return ((unsigned long long)e.ev_hi << 32) | e.ev_lo;
}

static void *allouer(unsigned long taille, void *ctx)
{
    (void)ctx;
    return AllocMem(taille, MEMF_ANY);
}

static void liberer(void *bloc, unsigned long taille, void *ctx)
{
    (void)ctx;
    FreeMem(bloc, taille);
}

static void compter(void *ctx, const struct Jeton *j)
{
    (void)j;
    (*(ULONG *)ctx)++;
}

static ULONG ns_par_octet(unsigned long long ticks, ULONG frequence, ULONG octets)
{
    return (ULONG)(ticks * 1000000000ULL / frequence / (octets ? octets : 1));
}

static struct LecteurHtml lecteur;
static struct Gabarit gabarit;

int main(void)
{
    LONG args[2] = {0, 0};
    struct RDArgs *rd = ReadArgs("FICHIER/A/M,GABARIT/K", args, NULL);
    if (!rd) return RETURN_FAIL;
    struct timerequest tr;
    if (OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_ECLOCK, (struct IORequest *)&tr, 0)) {
        FreeArgs(rd);
        return RETURN_FAIL;
    }
    TimerBase = tr.tr_node.io_Device;
    int s, c;
    gabarit.largeur = 616;
    gabarit.hauteur_ligne = 10;
    for (s = 0; s < MEP_TABLES; s++) for (c = 0; c < 256; c++) gabarit.chasse[s][c] = 8;
    for (s = 0; s < MEP_TAILLES; s++) gabarit.ligne_taille[s] = 10;
    if (args[1]) {                                       /* le gabarit d'une description de Caravelle (S62) */
        BPTR g = Open((STRPTR)args[1], MODE_OLDFILE);
        LONG n = 0;
        char *t = NULL;
        if (g) {
            Seek(g, 0, OFFSET_END);
            n = Seek(g, 0, OFFSET_BEGINNING);
            t = n > 0 ? AllocMem((ULONG)n + 1, MEMF_ANY) : NULL;
            if (t && Read(g, t, n) == n) {
                t[n] = 0;
                if (gabarit_lire(&gabarit, t)) PutStr("gabarit illisible\n");
                else Printf("gabarit %ld\n", (LONG)gabarit.largeur);
            }
            if (t) FreeMem(t, (ULONG)n + 1);
            Close(g);
        }
    }
    struct Page *page = AllocMem(sizeof(struct Page), MEMF_ANY | MEMF_CLEAR);
    static struct MesureTableau mesures[TABLEAU_CONNUS];
    {
        /* R2c sur 68k : SHA-256("abc"), à comparer au vecteur du NIST (ba7816bf…f20015ad). */
        struct Sha256 h;
        unsigned char e[32];
        int k;
        sha256_ouvrir(&h);
        sha256_ajouter(&h, "abc", 3);
        sha256_finir(&h, e);
        PutStr("sha256(abc) ");
        for (k = 0; k < 32; k++) Printf("%02lx", (ULONG)e[k]);
        PutStr("\n");
    }
    STRPTR *noms = (STRPTR *)args[0];
    for (; page && *noms; noms++) {
        BPTR f = Open(*noms, MODE_OLDFILE);
        if (!f) { Printf("%s illisible\n", (ULONG)*noms); continue; }
        Seek(f, 0, OFFSET_END);
        LONG taille = Seek(f, 0, OFFSET_BEGINNING);
        UBYTE *d = taille > 0 ? AllocMem((ULONG)taille, MEMF_ANY) : NULL;
        if (!d || Read(f, d, taille) != taille) {
            Printf("%s : mémoire ou lecture\n", (ULONG)*noms);
            if (d) FreeMem(d, (ULONG)taille);
            Close(f);
            continue;
        }
        Close(f);
        ULONG frequence, jetons = 0;
        LONG i;
        /* E1 */
        struct Decodeur dec;
        volatile long somme = 0;
        decodeur_ouvrir(&dec, CODAGE_UTF8);
        unsigned long long t0 = maintenant(&frequence);
        for (i = 0; i < taille; i++) somme += decodeur_octet(&dec, d[i]);
        unsigned long long t1 = maintenant(&frequence);
        /* E2 */
        html_ouvrir(&lecteur, compter, &jetons);
        html_lire(&lecteur, d, (unsigned long)taille);
        html_terminer(&lecteur);
        unsigned long long t2 = maintenant(&frequence);
        /* E3 */
        page_ouvrir(page, &gabarit, allouer, liberer, NULL, 1024UL * 1024UL);
        for (i = 0; i < taille; i += 4096)
            page_lire(page, d + i, (unsigned long)(taille - i < 4096 ? taille - i : 4096));
        page_terminer(page);
        unsigned long long t3 = maintenant(&frequence);
        ULONG lignes1 = page_nb_lignes(page), e4 = 0;
        int relire = page_a_relire(page), nb = page_nb_mesures(page), k, largeur = page_largeur(page);
        for (k = 0; k < nb; k++) mesures[k] = *page_mesure(page, k);
        page_fermer(page);
        if (relire) {                                    /* E4 : la relecture (S62) */
            unsigned long long t4 = maintenant(&frequence), t5;
            page_ouvrir(page, &gabarit, allouer, liberer, NULL, 1024UL * 1024UL);
            page_mesures_connues(page, mesures, nb, largeur, 1);
            for (i = 0; i < taille; i += 4096)
                page_lire(page, d + i, (unsigned long)(taille - i < 4096 ? taille - i : 4096));
            page_terminer(page);
            t5 = maintenant(&frequence);
            e4 = ns_par_octet(t5 - t4, frequence, (ULONG)taille);
            page_fermer(page);
        }
        Printf("%s %ld E1 %lu E2 %lu E3 %lu E4 %lu lignes %lu jetons %lu\n", (ULONG)*noms, taille,
               ns_par_octet(t1 - t0, frequence, (ULONG)taille), ns_par_octet(t2 - t1, frequence, (ULONG)taille),
               ns_par_octet(t3 - t2, frequence, (ULONG)taille), e4, lignes1, jetons);
        FreeMem(d, (ULONG)taille);
    }
    if (page) FreeMem(page, sizeof(struct Page));
    CloseDevice((struct IORequest *)&tr);
    FreeArgs(rd);
    return RETURN_OK;
}
